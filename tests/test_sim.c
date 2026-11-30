/* Checks that every level is solvable within its line limit, that wrong
 * programs fail the right way, and that the interpreter rejects bad code. */
#include "../src/sim.h"

#include <stdio.h>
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

/* Program from a compact string: F J D A, 2-9 = REPEAT n, P B G = IF,
 * E = ELSE, X = END. */
static Program prog(const char *s)
{
    Program p;
    memset(&p, 0, sizeof p);
    for (; *s; s++) {
        Line l = { 0, 0 };
        switch (*s) {
        case 'F': l.op = OP_FORWARD; break;
        case 'J': l.op = OP_JUMP; break;
        case 'D': l.op = OP_DUCK; break;
        case 'A': l.op = OP_ATTACK; break;
        case 'P': l.op = OP_IF_PIT; break;
        case 'B': l.op = OP_IF_BLADE; break;
        case 'G': l.op = OP_IF_GUARD; break;
        case 'E': l.op = OP_ELSE; break;
        case 'X': l.op = OP_END; break;
        default: l.op = OP_REPEAT; l.arg = (uint8_t)(*s - '0'); break;
        }
        p.lines[p.n++] = l;
    }
    return p;
}

typedef struct { Status status; Fail fail; int ticks; int bad; } Result;

static Result run(int level, const char *code, uint32_t seed)
{
    Result res = { ST_FAIL, FAIL_NONE, 0, 0 };
    Program p = prog(code);
    World w;
    Runner r;
    int err;
    const char *msg;

    world_init(&w, &g_levels[level], seed);
    if (runner_init(&r, &p, &err, &msg)) {
        res.bad = 1;
        return res;
    }
    while (w.status == ST_RUNNING) {
        int act = runner_next(&r, &w);
        if (act < 0) {
            w.status = ST_FAIL;
            w.fail = FAIL_ENDED;
            break;
        }
        world_step(&w, act);
        if (w.ticks > 2000)
            break;
    }
    res.status = w.status;
    res.fail = w.fail;
    res.ticks = w.ticks;
    return res;
}

static const char *const solutions[] = {
    "FFFF",
    "FJFJF",
    "FDFJDFF",
    "FAFFJAFFFF",
    "8FX",
    "5JXF",
    "3DFJXF",
    "FFAAFFFFJFAAFFFFF",
    "9PJXFX",
    "9PJXBDXGAXFX",
    "93GAXBDEPJEFXXXX",
    "93GAAXBDEPJEFXXXX",
};

int main(void)
{
    int n = (int)(sizeof solutions / sizeof solutions[0]);

    CHECK(n == g_level_count, "have %d solutions for %d levels", n,
          g_level_count);

    for (int i = 0; i < n && i < g_level_count; i++) {
        int seeds = g_levels[i].random ? 500 : 1;
        int len = (int)strlen(solutions[i]);
        CHECK(len <= g_levels[i].max_lines, "level %d: solution %d > limit %d",
              i + 1, len, g_levels[i].max_lines);
        CHECK(len <= MAX_LINES, "level %d: solution too long", i + 1);
        for (int k = 0; k < (int)strlen(solutions[i]); k++) {
            char c = solutions[i][k];
            if (c >= '2' && c <= '9')
                c = 'R';
            if (c == 'X')
                continue;
            CHECK(strchr(g_levels[i].keys, c) != NULL,
                  "level %d: solution uses locked key %c", i + 1, c);
        }
        for (int s = 0; s < seeds; s++) {
            Result r = run(i, solutions[i], (uint32_t)s * 7919u + 1u);
            CHECK(!r.bad && r.status == ST_WIN,
                  "level %d seed %d: status %d fail %d", i + 1, s, r.status,
                  r.fail);
        }
    }

    /* the else-style general solution also clears the random levels */
    for (int s = 0; s < 200; s++) {
        Result r = run(10, "93PJEBDEGAEFXXXXX", (uint32_t)s + 5u);
        CHECK(r.status == ST_WIN, "else solution seed %d fail %d", s, r.fail);
    }

    /* doing two moves per loop without looking again is a real bug */
    {
        int lost = 0;
        for (int s = 0; s < 200; s++)
            lost += run(10, "93PJXBDXGAXFXX", (uint32_t)s + 5u).status != ST_WIN;
        CHECK(lost > 0, "naive solution should not always survive");
    }

    /* failure modes */
    CHECK(run(1, "FFF", 1).fail == FAIL_PIT, "walk into pit");
    CHECK(run(1, "FJFF", 1).status == ST_FAIL, "run out before door");
    CHECK(run(0, "FF", 1).fail == FAIL_ENDED, "program ends early");
    CHECK(run(2, "FF", 1).fail == FAIL_BLADE, "walk into blade");
    CHECK(run(2, "FJ", 1).fail == FAIL_JUMP_BLADE, "jump into blade");
    CHECK(run(3, "FF", 1).fail == FAIL_GUARD, "walk into guard");
    CHECK(run(3, "J", 1).fail == FAIL_GUARD, "jump onto guard");
    CHECK(run(7, "FFAAAFFFFJFAAAFFFFF", 1).fail == FAIL_GHOST,
          "wasted moves let the ghost catch up");
    CHECK(run(7, "FFAF", 1).fail == FAIL_GUARD, "tough guard needs 2 hits");
    CHECK(run(0, "FFFFFFFF", 1).status == ST_WIN, "extra code after the door");
    CHECK(run(0, "FFFJ", 1).status == ST_WIN, "jump straight to the door");

    /* syntax errors */
    CHECK(run(4, "8F", 1).bad, "missing END");
    CHECK(run(4, "FX", 1).bad, "stray END");
    CHECK(run(9, "2EX", 1).bad, "ELSE inside REPEAT");
    CHECK(run(9, "PFEFEFX", 1).bad, "two ELSEs");
    CHECK(!run(9, "2X", 1).bad, "empty repeat is fine");

    /* nested repeats multiply */
    {
        Result r = run(4, "24FXX", 1);
        CHECK(r.status == ST_WIN && r.ticks == 8, "nested repeat ticks %d",
              r.ticks);
    }

    /* indentation */
    {
        Program p = prog("2PFEFXX");
        int ind[MAX_LINES];
        static const int want[] = { 0, 1, 2, 1, 2, 1, 0 };
        prog_indents(&p, ind);
        for (int i = 0; i < p.n; i++)
            CHECK(ind[i] == want[i], "indent line %d = %d", i, ind[i]);
    }

    if (failures) {
        printf("%d check(s) failed\n", failures);
        return 1;
    }
    printf("all sim tests passed\n");
    return 0;
}
