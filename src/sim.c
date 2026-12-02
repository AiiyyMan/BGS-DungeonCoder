#include "sim.h"

#include <stdio.h>
#include <string.h>

static const char *const op_names[OP_COUNT] = {
    "FORWARD", "JUMP", "DUCK", "ATTACK", "REPEAT", "IF", "",
};

const Danger g_dangers[DG_COUNT] = {
    { '^', 'P', "PIT" },   { 'f', 'F', "FIRE" },  { 'v', 'B', "BLADE" },
    { 'b', 'M', "BEAM" },  { 'G', 'G', "GUARD" }, { 'C', 'C', "CRATE" },
};

const char *op_name(int op) { return op >= 0 && op < OP_COUNT ? op_names[op] : "?"; }

void line_text(const Line *l, char *buf)
{
    if (l->op == OP_REPEAT) {
        snprintf(buf, 20, "REPEAT %d", l->arg);
    } else if (l->op == OP_IF) {
        int c = IF_COND(l->arg), a = IF_ACT(l->arg);
        if (c >= DG_COUNT)
            snprintf(buf, 20, "IF ?");
        else if (!op_is_action(a))
            snprintf(buf, 20, "IF %s: ?", g_dangers[c].name);
        else
            snprintf(buf, 20, "IF %s: %s", g_dangers[c].name, op_names[a]);
    } else {
        snprintf(buf, 20, "%s", op_name(l->op));
    }
}

int op_is_action(int op) { return op >= OP_FORWARD && op <= OP_ATTACK; }

int prog_lines(const Program *p)
{
    int n = 0;
    for (int i = 0; i < p->n; i++)
        n += p->lines[i].op != OP_END;
    return n;
}

void prog_blocks(const Program *p, int *block)
{
    int stack[MAX_LINES], sp = 0;
    for (int i = 0; i < p->n; i++) {
        int op = p->lines[i].op;
        if (op == OP_REPEAT && sp < MAX_LINES)
            stack[sp++] = i;
        block[i] = sp ? stack[sp - 1] : -1;
        if (op == OP_END && sp)
            sp--;
    }
}

int prog_end_of(const Program *p, int i)
{
    int depth = 0;
    for (int k = i; k < p->n; k++) {
        if (p->lines[k].op == OP_REPEAT)
            depth++;
        else if (p->lines[k].op == OP_END && --depth == 0)
            return k;
    }
    return -1;
}

int stars_for(const LevelDef *def, int lines)
{
    if (lines <= def->par)
        return 3;
    if (lines <= def->par + 2)
        return 2;
    return 1;
}

/* ---- world ---- */

static uint32_t rnd(uint32_t *s)
{
    *s = *s * 1664525u + 1013904223u;
    return *s >> 8;
}

static void place(World *w, uint32_t *seed, char c, int count)
{
    for (int k = 0; k < count; k++) {
        for (int tries = 0; tries < 500; tries++) {
            int p = 2 + (int)(rnd(seed) % (uint32_t)(w->w - 4)), ok = 1;
            /* two clear cells on both sides of every danger, so that
             * "deal with it, then step forward" always lands safely */
            for (int d = -2; d <= 2; d++)
                if (w->cell[p + d] != '.' && !(d == 2 && w->cell[p + d] == 'D'))
                    ok = 0;
            if (ok) {
                w->cell[p] = c;
                break;
            }
        }
    }
}

void world_init(World *w, const LevelDef *def, uint32_t seed)
{
    memset(w, 0, sizeof *w);
    if (def->random) {
        w->w = def->random > MAX_W ? MAX_W : def->random;
        memset(w->cell, '.', (size_t)w->w);
        w->cell[w->w - 1] = 'D';
        place(w, &seed, 'G', def->n_guard);
        place(w, &seed, '^', def->n_pit);
        place(w, &seed, 'v', def->n_blade);
    } else {
        w->w = (int)strlen(def->map);
        if (w->w > MAX_W)
            w->w = MAX_W;
        memcpy(w->cell, def->map, (size_t)w->w);
    }
    w->cell[w->w] = 0;
    w->door = w->w - 1;
    for (int i = 0; i < w->w; i++)
        w->hp[i] = w->cell[i] == 'G' ? def->guard_hp : w->cell[i] == 'C';
    w->has_ghost = def->ghost_lead > 0;
    w->ghost = -def->ghost_lead;
    w->status = ST_RUNNING;
    w->act = -1;
}

char world_cell(const World *w, int x)
{
    if (x < 0 || x >= w->w)
        return '#';
    return w->cell[x];
}

static void fail(World *w, Fail f)
{
    w->status = ST_FAIL;
    w->fail = f;
}

/* What stepping into a cell does to Pip. */
static Fail blocked_by(char c) /* cannot be entered at all */
{
    return c == 'G' ? FAIL_GUARD : c == 'C' ? FAIL_CRATE : FAIL_NONE;
}
static Fail must_jump(char c)
{
    return c == '^' ? FAIL_PIT : c == 'f' ? FAIL_FIRE : FAIL_NONE;
}
static Fail must_duck(char c)
{
    return c == 'v' ? FAIL_BLADE : c == 'b' ? FAIL_BEAM : FAIL_NONE;
}

void world_step(World *w, int act)
{
    int x = w->hero;
    char a = world_cell(w, x + 1), b = world_cell(w, x + 2);

    if (w->status != ST_RUNNING)
        return;
    w->from = x;
    w->act = act;
    w->swing_hit = 0;
    w->ticks++;

    switch (act) {
    case OP_FORWARD:
    case OP_DUCK:
        if (blocked_by(a)) {
            fail(w, blocked_by(a));
        } else {
            w->hero = x + 1;
            if (must_jump(a))
                fail(w, must_jump(a));
            else if (must_duck(a) && act == OP_FORWARD)
                fail(w, must_duck(a));
        }
        break;
    case OP_JUMP:
        if (blocked_by(a)) {
            fail(w, blocked_by(a));
        } else if (must_duck(a)) {
            w->hero = x + 1;
            fail(w, FAIL_JUMP_LOW);
        } else if (a == 'D') {
            w->hero = x + 1;
        } else if (blocked_by(b)) {
            w->hero = x + 1;
            fail(w, must_jump(a) ? must_jump(a) : blocked_by(b));
        } else {
            w->hero = x + 2;
            if (must_jump(b))
                fail(w, must_jump(b));
            else if (must_duck(b))
                fail(w, must_duck(b));
        }
        break;
    case OP_ATTACK:
        if (a == 'G' || a == 'C') {
            w->swing_hit = 1;
            if (--w->hp[x + 1] <= 0)
                w->cell[x + 1] = a == 'G' ? 'g' : 'c';
        }
        break;
    default:
        break;
    }

    if (w->status == ST_FAIL)
        return;
    if (w->hero == w->door) {
        w->status = ST_WIN;
        return;
    }
    if (w->has_ghost) {
        w->ghost++;
        if (w->ghost >= w->hero)
            fail(w, FAIL_GHOST);
    }
}

const char *fail_text(Fail f)
{
    switch (f) {
    case FAIL_PIT: return "SPLAT! JUMP OVER THE PITS.";
    case FAIL_FIRE: return "HOT HOT HOT! JUMP OVER THE FIRE.";
    case FAIL_BLADE: return "OUCH! DUCK UNDER THE BLADES.";
    case FAIL_BEAM: return "BONK! DUCK UNDER THE BEAMS.";
    case FAIL_JUMP_LOW: return "BONK! TOO LOW TO JUMP. DUCK!";
    case FAIL_GUARD: return "THE GUARD CAUGHT YOU! ATTACK FIRST.";
    case FAIL_CRATE: return "BUMP! ATTACK THE CRATE TO SMASH IT.";
    case FAIL_GHOST: return "THE GHOST SCARED YOU STIFF!";
    case FAIL_ENDED: return "THE CODE ENDED BEFORE THE DOOR.";
    default: return "";
    }
}

/* ---- interpreter ---- */

int runner_init(Runner *r, const Program *p, int *err_line, const char **msg)
{
    int stack[MAX_LINES], sp = 0;

    memset(r, 0, sizeof *r);
    r->p = p;
    r->cur = -1;
    for (int i = 0; i < MAX_LINES; i++)
        r->end_of[i] = r->open_of[i] = -1;

    for (int i = 0; i < p->n; i++) {
        const Line *l = &p->lines[i];
        if (l->op == OP_REPEAT) {
            stack[sp++] = i;
        } else if (l->op == OP_END) {
            int o;
            if (!sp) {
                *err_line = i;
                *msg = "THIS BRACKET HAS NOTHING TO CLOSE.";
                return -1;
            }
            o = stack[--sp];
            r->end_of[o] = i;
            r->open_of[i] = o;
        } else if (l->op == OP_IF && (IF_COND(l->arg) >= DG_COUNT ||
                                      !op_is_action(IF_ACT(l->arg)))) {
            *err_line = i;
            *msg = "THIS IF IS NOT FINISHED.";
            return -1;
        }
    }
    if (sp) {
        *err_line = stack[sp - 1];
        *msg = "THIS REPEAT IS NOT CLOSED.";
        return -1;
    }
    return 0;
}

int runner_next(Runner *r, const World *w)
{
    const Program *p = r->p;

    while (r->pc < p->n) {
        int i = r->pc, op = p->lines[i].op, arg = p->lines[i].arg;

        if (op_is_action(op)) {
            r->cur = i;
            r->pc++;
            return op;
        }
        r->pc++;
        switch (op) {
        case OP_REPEAT:
            r->cnt[i] = arg;
            r->iter[i] = 1;
            if (arg < 1)
                r->pc = r->end_of[i] + 1;
            break;
        case OP_IF:
            if (world_cell(w, w->hero + 1) == g_dangers[IF_COND(arg)].cell) {
                r->cur = i;
                return IF_ACT(arg);
            }
            break;
        case OP_END: {
            int o = r->open_of[i];
            if (--r->cnt[o] > 0) {
                r->iter[o]++;
                r->pc = o + 1;
            }
            break;
        }
        default:
            break;
        }
    }
    r->cur = -1;
    return -1;
}
