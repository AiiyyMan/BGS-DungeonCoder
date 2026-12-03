/* Checks that every level can be solved in its three-star line count, that
 * the three-star count of the step-by-step levels is the shortest answer
 * that only jumps over pits and fire, and that wrong programs fail the right way. */
#include "../src/sim.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;

#define CHECK(cond, ...)                                                      \
    do {                                                                      \
        if (!(cond)) {                                                        \
            failures++;                                                       \
            printf("FAIL %s:%d: ", __FILE__, __LINE__);                       \
            printf(__VA_ARGS__);                                              \
            printf("\n");                                                     \
        }                                                                     \
    } while (0)

/* Program from a compact string: F J D A; a number then ( ... ) is a
 * REPEAT; ? then a map character then a move is an IF, e.g. ?^J. */
static Program prog(const char *s)
{
    Program p;
    memset(&p, 0, sizeof p);
    while (*s) {
        Line l = { 0, 0 };
        if (*s >= '0' && *s <= '9') {
            int n = 0;
            while (*s >= '0' && *s <= '9')
                n = n * 10 + (*s++ - '0');
            l.op = OP_REPEAT;
            l.arg = (uint8_t)n;
            s++; /* ( */
        } else if (*s == '?') {
            int c = 0, a = 0;
            while (g_dangers[c].cell != s[1])
                c++;
            a = s[2] == 'F' ? OP_FORWARD : s[2] == 'J' ? OP_JUMP
                : s[2] == 'D' ? OP_DUCK : OP_ATTACK;
            l.op = OP_IF;
            l.arg = IF_ARG(c, a);
            s += 3;
        } else {
            l.op = *s == 'F' ? OP_FORWARD : *s == 'J' ? OP_JUMP
                   : *s == 'D' ? OP_DUCK : *s == 'A' ? OP_ATTACK : OP_END;
            s++;
        }
        p.lines[p.n++] = l;
    }
    return p;
}

typedef struct { Status status; Fail fail; int ticks; int bad; int lines; } Result;

static Result run(int level, const char *code, uint32_t seed)
{
    Result res = { ST_FAIL, FAIL_NONE, 0, 0, 0 };
    Program p = prog(code);
    World w;
    Runner r;
    int err;
    const char *msg;

    res.lines = prog_lines(&p);
    world_init(&w, &g_levels[level], seed);
    if (runner_init(&r, &p, &err, &msg)) {
        res.bad = 1;
        return res;
    }
    for (int guard = 0; guard < 2000 && w.status == ST_RUNNING; guard++) {
        int act = runner_next(&r, &w);
        if (act < 0)
            break;
        world_step(&w, act);
    }
    res.status = w.status;
    res.fail = w.status == ST_RUNNING ? FAIL_ENDED : w.fail;
    if (w.status == ST_RUNNING)
        res.status = ST_FAIL;
    res.ticks = w.ticks;
    return res;
}

/* Fewest plain commands that win a level, jumping only over pits and
 * fire: breadth-first over worlds. */
static int shortest(int level)
{
    static World q[60000];
    static int depth[60000], parent[60000];
    static char how[60000];
    const char *keys = g_levels[level].keys;
    int head = 0, tail = 0;

    world_init(&q[tail], &g_levels[level], 1);
    depth[tail++] = 0;
    while (head < tail) {
        World cur = q[head];
        int d = depth[head++];
        if (d >= MAX_LINES)
            continue;
        for (int act = OP_FORWARD; act <= OP_ATTACK; act++) {
            World n = cur;
            int seen = 0;
            char ahead = world_cell(&cur, cur.hero + 1);
            if (!strchr(keys, "FJDA"[act]))
                continue;
            /* the star target never asks for a jump over plain floor */
            if (act == OP_JUMP && ahead != '^' && ahead != 'f')
                continue;
            world_step(&n, act);
            if (n.status == ST_WIN) {
                if (getenv("SHOW_SHORTEST")) {
                    char path[MAX_LINES + 2];
                    int len = d + 1;
                    path[len] = 0;
                    path[d] = "FJDA"[act];
                    for (int k = head - 1, j = d - 1; j >= 0; k = parent[k], j--)
                        path[j] = how[k];
                    printf("level %d: %s\n", level + 1, path);
                }
                return d + 1;
            }
            if (n.status == ST_FAIL || (act == OP_ATTACK && !n.swing_hit))
                continue;
            for (int k = 0; k < tail && !seen; k++)
                seen = q[k].hero == n.hero && q[k].ghost == n.ghost &&
                       !memcmp(q[k].cell, n.cell, sizeof n.cell) &&
                       !memcmp(q[k].hp, n.hp, sizeof n.hp);
            if (!seen && tail < 60000) {
                q[tail] = n;
                parent[tail] = head - 1;
                how[tail] = "FJDA"[act];
                depth[tail++] = d + 1;
            }
        }
    }
    return -1;
}

static const char *const solutions[] = {
    /* world 1 */ "FFFF", "FJFF", "FJFFJF", "FDFFDFF", "JDFFJDFF",
    /* world 2 */ "FAFFFFF", "AFFFJAFFF", "FJFDFJF", "DFAFFFDFAFFF",
                  "JAFFDFJAFFF",
    /* world 3 */ "FFAFFFJFFF", "FAAFFFDFFAAFFF", "JFAFFFDFFJF",
                  "AFFAFFJAFFDFAFFF", "AAFFJDFAAFFJAFFF",
    /* world 4 */ "8(F)", "5(J)", "F4(A)4(F)", "4(F)D6(F)", "3(J)4(F)A3(F)",
    /* world 5 */ "3(JF)F", "3(JDF)F", "4(AFF)F", "3(AFFJ)F", "3(JAFF)F",
    /* world 6 */ "9(?^JF)", "7(?^J?vDF)", "9(?^J?vD?GAF)",
                  "9(?^J?vD?GAF)9(?^J?vD?GAF)",
                  "9(?^J?vD?GA?GAF)9(?^J?vD?GA?GAF)",
};

int main(void)
{
    CHECK(g_level_count == (int)(sizeof solutions / sizeof solutions[0]),
          "need one solution per level");
    CHECK(g_level_count % WORLD_SIZE == 0, "levels come in whole worlds");
    CHECK(g_hint_count == g_level_count, "need hints for every level");
    for (int i = 0; i < g_hint_count; i++)
        for (int t = 0; t < 2; t++) {
            CHECK(g_hints[i][t][0][0], "level %d hint %d is empty", i + 1, t);
            for (int k = 0; k < 4; k++)
                CHECK(strlen(g_hints[i][t][k]) <= 50, "level %d hint too wide",
                      i + 1);
        }

    for (int i = 0; i < g_level_count; i++) {
        const LevelDef *d = &g_levels[i];
        int seeds = d->random ? 500 : 1;
        Program p = prog(solutions[i]);
        CHECK(p.n <= MAX_LINES, "level %d solution too long for the screen", i + 1);
        CHECK(strlen(d->map) <= MAX_W, "level %d map too wide", i + 1);
        for (int s = 1; s <= seeds; s++) {
            Result r = run(i, solutions[i], (uint32_t)s * 7919u);
            CHECK(!r.bad && r.status == ST_WIN,
                  "level %d (%s) seed %d: status %d fail %d", i + 1, d->name, s,
                  r.status, r.fail);
            CHECK(r.lines == d->par, "level %d (%s): solution is %d lines, par %d",
                  i + 1, d->name, r.lines, d->par);
        }
        if (!strchr(d->keys, 'R')) {
            int best = shortest(i);
            CHECK(best == d->par, "level %d (%s): shortest is %d, par %d", i + 1,
                  d->name, best, d->par);
        }
    }

    /* stars */
    CHECK(stars_for(&g_levels[15], 2) == 3, "par earns 3 stars");
    CHECK(stars_for(&g_levels[15], 4) == 2, "par + 2 earns 2 stars");
    CHECK(stars_for(&g_levels[15], 8) == 1, "long code earns 1 star");

    /* failure modes */
    CHECK(run(1, "FFF", 1).fail == FAIL_PIT, "walking into a pit");
    CHECK(run(3, "FFF", 1).fail == FAIL_BLADE, "walking into a blade");
    CHECK(run(3, "FJ", 1).fail == FAIL_JUMP_LOW, "jumping into a blade");
    CHECK(run(5, "FFF", 1).fail == FAIL_GUARD, "walking into a guard");
    CHECK(run(6, "F", 1).fail == FAIL_CRATE, "walking into a crate");
    CHECK(run(7, "FFF", 1).fail == FAIL_FIRE, "walking into fire");
    CHECK(run(8, "F", 1).fail == FAIL_BEAM, "walking into a beam");
    CHECK(run(0, "FF", 1).fail == FAIL_ENDED, "code ends early");
    CHECK(run(10, "AAAAFFF", 1).fail == FAIL_GHOST, "ghost catches a dawdler");
    CHECK(run(11, "FAF", 1).fail == FAIL_GUARD, "tough guard needs two hits");

    /* the interpreter */
    CHECK(run(15, "2(F", 1).bad, "unclosed repeat");
    CHECK(run(15, "F)", 1).bad, "stray bracket");
    {
        Program p = prog("F");
        Runner r;
        int err;
        const char *msg;
        p.lines[0].op = OP_IF;
        p.lines[0].arg = IF_ARG(DG_PIT, IF_UNSET);
        CHECK(runner_init(&r, &p, &err, &msg), "unfinished if");
    }
    CHECK(run(15, "9(F)", 1).status == ST_WIN, "extra rounds are harmless");
    {
        Program p = prog("F3(JF)A");
        int block[MAX_LINES];
        prog_blocks(&p, block);
        CHECK(block[0] == -1 && block[1] == 1 && block[2] == 1 && block[4] == 1 &&
                  block[5] == -1,
              "block membership");
        CHECK(prog_end_of(&p, 1) == 4, "matching bracket");
        CHECK(prog_lines(&p) == 5, "bracket feet are not counted");
    }

    if (failures) {
        printf("%d check(s) failed\n", failures);
        return 1;
    }
    printf("all checks passed (%d levels)\n", g_level_count);
    return 0;
}
