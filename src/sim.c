#include "sim.h"

#include <stdio.h>
#include <string.h>

static const char *const op_names[OP_COUNT] = {
    "FORWARD", "JUMP", "DUCK", "ATTACK", "REPEAT",
    "IF PIT", "IF BLADE", "IF GUARD", "ELSE", "END",
};

void line_text(const Line *l, char *buf)
{
    if (l->op == OP_REPEAT)
        snprintf(buf, 16, "REPEAT %d", l->arg);
    else
        snprintf(buf, 16, "%s", l->op < OP_COUNT ? op_names[l->op] : "?");
}

int op_is_action(int op) { return op >= OP_FORWARD && op <= OP_ATTACK; }

int op_opens_block(int op)
{
    return op == OP_REPEAT || op == OP_IF_PIT || op == OP_IF_BLADE ||
           op == OP_IF_GUARD;
}

void prog_indents(const Program *p, int *indent)
{
    int d = 0;
    for (int i = 0; i < p->n; i++) {
        int op = p->lines[i].op;
        if ((op == OP_END || op == OP_ELSE) && d > 0)
            d--;
        indent[i] = d;
        if (op_opens_block(op) || op == OP_ELSE)
            d++;
    }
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
            int p = 2 + (int)(rnd(seed) % (uint32_t)(w->w - 4));
            /* keep a floor cell on both sides of every hazard */
            if (w->cell[p - 1] == '.' && w->cell[p] == '.' &&
                w->cell[p + 1] == '.') {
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
        w->w = MAX_W;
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
        w->hp[i] = w->cell[i] == 'G' ? def->guard_hp : 0;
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
        if (a == 'G') {
            fail(w, FAIL_GUARD);
        } else {
            w->hero = x + 1;
            if (a == '^')
                fail(w, FAIL_PIT);
            else if (a == 'v' && act == OP_FORWARD)
                fail(w, FAIL_BLADE);
        }
        break;
    case OP_JUMP:
        if (a == 'G') {
            fail(w, FAIL_GUARD);
        } else if (a == 'v') {
            w->hero = x + 1;
            fail(w, FAIL_JUMP_BLADE);
        } else if (a == 'D') {
            w->hero = x + 1;
        } else if (b == 'G') {
            w->hero = x + 1;
            fail(w, a == '^' ? FAIL_PIT : FAIL_GUARD);
        } else {
            w->hero = x + 2;
            if (b == '^')
                fail(w, FAIL_PIT);
            else if (b == 'v')
                fail(w, FAIL_BLADE);
        }
        break;
    case OP_ATTACK:
        if (a == 'G') {
            w->swing_hit = 1;
            if (--w->hp[x + 1] <= 0)
                w->cell[x + 1] = 'g';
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
    case FAIL_BLADE: return "OUCH! DUCK UNDER THE BLADES.";
    case FAIL_JUMP_BLADE: return "OUCH! DON'T JUMP INTO BLADES.";
    case FAIL_GUARD: return "THE GUARD CAUGHT YOU! ATTACK FIRST.";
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
        r->end_of[i] = r->else_of[i] = r->open_of[i] = -1;

    for (int i = 0; i < p->n; i++) {
        int op = p->lines[i].op;
        if (op_opens_block(op)) {
            stack[sp++] = i;
        } else if (op == OP_ELSE) {
            int o = sp ? stack[sp - 1] : -1;
            if (o < 0 || p->lines[o].op == OP_REPEAT || r->else_of[o] >= 0) {
                *err_line = i;
                *msg = "THIS ELSE NEEDS AN IF ABOVE IT.";
                return -1;
            }
            r->else_of[o] = i;
            r->open_of[i] = o;
        } else if (op == OP_END) {
            int o;
            if (!sp) {
                *err_line = i;
                *msg = "THIS END HAS NOTHING TO CLOSE.";
                return -1;
            }
            o = stack[--sp];
            r->end_of[o] = i;
            r->open_of[i] = o;
            if (r->else_of[o] >= 0)
                r->end_of[r->else_of[o]] = i;
        }
    }
    if (sp) {
        *err_line = stack[sp - 1];
        *msg = "THIS BLOCK NEEDS AN END (PRESS X).";
        return -1;
    }
    return 0;
}

int runner_next(Runner *r, const World *w)
{
    const Program *p = r->p;

    while (r->pc < p->n) {
        int i = r->pc, op = p->lines[i].op;
        char ahead = world_cell(w, w->hero + 1);

        if (op_is_action(op)) {
            r->cur = i;
            r->pc++;
            return op;
        }
        switch (op) {
        case OP_REPEAT:
            r->cnt[i] = p->lines[i].arg;
            r->pc++;
            break;
        case OP_IF_PIT:
        case OP_IF_BLADE:
        case OP_IF_GUARD: {
            char want = op == OP_IF_PIT ? '^' : op == OP_IF_BLADE ? 'v' : 'G';
            if (ahead == want)
                r->pc++;
            else if (r->else_of[i] >= 0)
                r->pc = r->else_of[i] + 1;
            else
                r->pc = r->end_of[i] + 1;
            break;
        }
        case OP_ELSE: /* reached the end of the "true" branch */
            r->pc = r->end_of[i] + 1;
            break;
        case OP_END: {
            int o = r->open_of[i];
            if (p->lines[o].op == OP_REPEAT && --r->cnt[o] > 0)
                r->pc = o + 1;
            else
                r->pc++;
            break;
        }
        default:
            r->pc++;
            break;
        }
    }
    r->cur = -1;
    return -1;
}
