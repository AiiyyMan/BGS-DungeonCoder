/* Game rules: programs, the interpreter and the dungeon simulation.
 * No drawing or input here, so it can be tested on its own. */
#ifndef SIM_H
#define SIM_H

#include <stdint.h>

#define MAX_LINES 24
#define MAX_W 20 /* cells; 20 x 16px fills the 320px screen */

enum {
    OP_FORWARD,
    OP_JUMP,
    OP_DUCK,
    OP_ATTACK,
    OP_REPEAT, /* arg = count 2..9 */
    OP_IF_PIT,
    OP_IF_BLADE,
    OP_IF_GUARD,
    OP_ELSE,
    OP_END,
    OP_COUNT
};

typedef struct {
    uint8_t op;
    uint8_t arg;
} Line;

typedef struct {
    Line lines[MAX_LINES];
    int n;
} Program;

/* Text shown for a line, e.g. "REPEAT 3". buf must hold 16 chars. */
void line_text(const Line *l, char *buf);
int op_is_action(int op);
int op_opens_block(int op);
/* Indent depth of every line, for display. */
void prog_indents(const Program *p, int *indent);

typedef struct {
    const char *name;
    const char *map;      /* '.' floor '^' pit 'v' blade 'G' guard 'D' door */
    const char *keys;     /* command keys available on this level */
    const char *text[3];  /* intro text */
    int max_lines;
    int guard_hp;
    int ghost_lead;       /* 0 = no ghost, else cells behind the start */
    int random;           /* 1 = layout reshuffles on every run */
    int n_pit, n_blade, n_guard; /* for random levels */
} LevelDef;

extern const LevelDef g_levels[];
extern const int g_level_count;

typedef enum { ST_RUNNING, ST_WIN, ST_FAIL } Status;
typedef enum {
    FAIL_NONE,
    FAIL_PIT,
    FAIL_BLADE,
    FAIL_JUMP_BLADE,
    FAIL_GUARD,
    FAIL_GHOST,
    FAIL_ENDED
} Fail;

typedef struct {
    char cell[MAX_W + 1]; /* 'g' = defeated guard (walkable) */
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
    int cnt[MAX_LINES];
    int end_of[MAX_LINES], else_of[MAX_LINES], open_of[MAX_LINES];
} Runner;

/* Returns 0 if the program is well formed; otherwise sets err_line/msg. */
int runner_init(Runner *r, const Program *p, int *err_line, const char **msg);
/* Next action to perform (OP_FORWARD..OP_ATTACK), or -1 when the program
 * has ended. r->cur is the line that produced the action. */
int runner_next(Runner *r, const World *w);

#endif
