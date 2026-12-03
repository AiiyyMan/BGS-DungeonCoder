/* Game rules: programs, the interpreter and the dungeon simulation.
 * No drawing or input here, so it can be tested on its own. */
#ifndef SIM_H
#define SIM_H

#include <stdint.h>

#define MAX_LINES 18 /* 3 columns of 6 rows on screen */
#define MAX_W 20     /* cells; 20 x 16px fills the 320px screen */

enum {
    OP_FORWARD,
    OP_JUMP,
    OP_DUCK,
    OP_ATTACK,
    OP_REPEAT, /* arg = count 1..9 */
    OP_IF,     /* arg = danger | action << 4, see IF_ macros */
    OP_END,    /* closes a REPEAT; drawn as the foot of its bracket */
    OP_COUNT
};

#define MAX_REPEAT 9

/* Dangers an IF can look for, in the order of g_dangers. */
enum { DG_PIT, DG_FIRE, DG_BLADE, DG_BEAM, DG_GUARD, DG_CRATE, DG_COUNT };
#define IF_UNSET 15
#define IF_COND(arg) ((arg) & 15)
#define IF_ACT(arg) ((arg) >> 4)
#define IF_ARG(cond, act) ((uint8_t)((cond) | (act) << 4))

typedef struct {
    char cell;        /* map character */
    char key;         /* key that picks it after IF */
    const char *name; /* at most 5 letters */
} Danger;
extern const Danger g_dangers[DG_COUNT];

typedef struct {
    uint8_t op;
    uint8_t arg;
} Line;

typedef struct {
    Line lines[MAX_LINES];
    int n;
} Program;

/* Text shown for a line, e.g. "IF GUARD: ATTACK". buf must hold 20 chars. */
void line_text(const Line *l, char *buf);
const char *op_name(int op);
int op_is_action(int op);
/* Lines the player wrote: everything except the bracket feet. */
int prog_lines(const Program *p);
/* For every line: the REPEAT it sits inside, or -1. A REPEAT and its END
 * count as belonging to that REPEAT. */
void prog_blocks(const Program *p, int *block);
/* The matching END of the REPEAT on line i, or -1. */
int prog_end_of(const Program *p, int i);

typedef struct {
    const char *name;
    /* '.' floor  'D' door
     * '^' pit, 'f' fire: jump over     'v' blade, 'b' beam: duck under
     * 'G' guard, 'C' crate: attack first */
    const char *map;
    const char *keys;    /* command keys available on this level */
    const char *text[3]; /* intro text */
    int par;             /* lines for three stars */
    int guard_hp;
    int ghost_lead;      /* 0 = no ghost, else cells behind the start */
    int random;          /* 0, or the width of a hall that reshuffles */
    int n_pit, n_blade, n_guard; /* for random levels */
} LevelDef;

extern const LevelDef g_levels[];
extern const int g_level_count;
#define WORLD_SIZE 5 /* levels per world */

/* g_hints[level][0] is a gentle hint, [1] a strong one; up to 4 lines. */
extern const char *const g_hints[][2][4];
extern const int g_hint_count;
#define STRONG_HINT_TRIES 5

/* 1 to 3 stars for clearing a level with this many lines. */
int stars_for(const LevelDef *def, int lines);

typedef enum { ST_RUNNING, ST_WIN, ST_FAIL } Status;
typedef enum {
    FAIL_NONE,
    FAIL_PIT,
    FAIL_FIRE,
    FAIL_BLADE,
    FAIL_BEAM,
    FAIL_JUMP_LOW,
    FAIL_GUARD,
    FAIL_CRATE,
    FAIL_GHOST,
    FAIL_ENDED
} Fail;

typedef struct {
    char cell[MAX_W + 1]; /* 'g' = beaten guard, 'c' = smashed crate */
    int hp[MAX_W];
    int w, door;
    int hero, ghost, has_ghost;
    int ticks;
    Status status;
    Fail fail;
    /* what happened in the last tick, for animation */
    int from, act, swing_hit;
} World;

void world_init(World *w, const LevelDef *def, uint32_t seed);
char world_cell(const World *w, int x);
void world_step(World *w, int act);
const char *fail_text(Fail f);

typedef struct {
    const Program *p;
    int pc, cur;
    int cnt[MAX_LINES];  /* rounds still to go, per REPEAT line */
    int iter[MAX_LINES]; /* rounds started so far, per REPEAT line */
    int end_of[MAX_LINES], open_of[MAX_LINES];
} Runner;

/* Returns 0 if the program is well formed; otherwise sets err_line/msg. */
int runner_init(Runner *r, const Program *p, int *err_line, const char **msg);
/* Next action to perform (OP_FORWARD..OP_ATTACK), or -1 when the program
 * has ended. r->cur is the line that produced the action. */
int runner_next(Runner *r, const World *w);

#endif
