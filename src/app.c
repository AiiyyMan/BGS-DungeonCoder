/* Screens, the code editor and all drawing. */
#include "app.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gfx.h"
#include "plat.h"
#include "sim.h"

#define MAX_LEVELS 16
#define TICK_FRAMES 11
#define GHOST_GAP 1.05 /* tiles between a catching ghost and Pip */

#define TILE 16
#define FLOOR_Y 66
#define SCENE_H 88
#define STATUS_Y 88
#define PROG_Y 99
#define ROW_H 10
#define ROWS 6
#define COL_W 80
#define HINT_Y 160

enum { S_TITLE, S_INTRO, S_EDIT, S_RUN, S_DONE, S_HELP, S_FINISH, S_TEST };
enum { P_STAND, P_RUN, P_JUMP, P_DUCK, P_ATTACK, P_DOWN, P_CHEER, P_SCARED };

#define C_BLACK RGB(0, 0, 0)
#define C_WHITE RGB(255, 255, 255)
#define C_PANEL RGB(18, 20, 34)
#define C_TEXT RGB(215, 220, 235)
#define C_DIM RGB(110, 116, 140)
#define C_YELLOW RGB(255, 214, 80)
#define C_RED RGB(235, 80, 80)
#define C_GREEN RGB(110, 220, 130)
#define C_CYAN RGB(110, 210, 235)
#define C_ORANGE RGB(245, 150, 60)
#define C_PINK RGB(235, 130, 200)

static struct {
    int state, running;
    int level, unlocked, pick;
    Program progs[MAX_LEVELS];
    int cursor;
    World world;
    Runner runner;
    int anim, done_anim, frame;
    char msg[64];
    int msg_timer;
    uint16_t msg_color;
    int err_line;
    uint32_t seed;
    /* When the code runs out before the door, the ghost comes for Pip. */
    int out_of_code;
    double ghost_x; /* ghost position in tiles while it closes in */
    int hot_line;   /* last line that ran, for the highlight */
} A;

/* ---- save file ---- */

static const char *save_path(void)
{
    static char path[512];
    const char *e = getenv("CARDPOP_SAVE");
    if (e)
        return e;
    e = getenv("HOME");
    snprintf(path, sizeof path, "%s/.cardpop_save", e ? e : ".");
    return path;
}

static void save_progress(void)
{
    FILE *f = fopen(save_path(), "w");
    if (!f)
        return;
    fprintf(f, "%d\n", A.unlocked);
    fclose(f);
}

static void load_progress(void)
{
    FILE *f = fopen(save_path(), "r");
    int v = 0;
    if (f) {
        if (fscanf(f, "%d", &v) != 1)
            v = 0;
        fclose(f);
    }
    if (getenv("CARDPOP_UNLOCK_ALL"))
        v = g_level_count - 1;
    if (v < 0)
        v = 0;
    if (v > g_level_count - 1)
        v = g_level_count - 1;
    A.unlocked = v;
}

/* ---- helpers ---- */

static const LevelDef *def(void) { return &g_levels[A.level]; }
static Program *prog(void) { return &A.progs[A.level]; }

static void say(const char *text, uint16_t color)
{
    snprintf(A.msg, sizeof A.msg, "%s", text);
    A.msg_color = color;
    A.msg_timer = 90;
}

static void enter_edit(void)
{
    A.state = S_EDIT;
    A.out_of_code = 0;
    world_init(&A.world, def(), A.seed);
    if (A.cursor > prog()->n)
        A.cursor = prog()->n;
}

static void start_level(int level)
{
    A.level = level;
    A.cursor = prog()->n;
    A.err_line = -1;
    A.msg_timer = 0;
    A.seed = A.seed * 31u + 17u + (uint32_t)A.frame;
    world_init(&A.world, def(), A.seed);
    A.state = S_INTRO;
}

static void start_run(void)
{
    const char *msg = "";
    int err = -1;

    A.err_line = -1;
    if (prog()->n == 0) {
        say("ADD SOME COMMANDS FIRST! H: HELP", C_YELLOW);
        return;
    }
    if (runner_init(&A.runner, prog(), &err, &msg)) {
        A.err_line = err;
        A.cursor = err + 1;
        say(msg, C_RED);
        return;
    }
    A.seed = A.seed * 1103515245u + 12345u + (uint32_t)A.frame;
    world_init(&A.world, def(), A.seed);
    A.anim = 0;
    A.msg_timer = 0;
    A.out_of_code = 0;
    A.hot_line = -1;
    A.state = S_RUN;
}

/* ---- editor ---- */

static int insert_line(int op, int arg)
{
    Program *p = prog();
    if (p->n >= def()->max_lines || p->n >= MAX_LINES)
        return 0;
    memmove(&p->lines[A.cursor + 1], &p->lines[A.cursor],
            (size_t)(p->n - A.cursor) * sizeof(Line));
    p->lines[A.cursor].op = (uint8_t)op;
    p->lines[A.cursor].arg = (uint8_t)arg;
    p->n++;
    A.cursor++;
    return 1;
}

static void too_long(void)
{
    char buf[64];
    snprintf(buf, sizeof buf, "ONLY %d LINES FIT HERE. USE FEWER!",
             def()->max_lines < MAX_LINES ? def()->max_lines : MAX_LINES);
    say(buf, C_YELLOW);
}

static void add_command(int op, char key)
{
    A.err_line = -1;
    if (!strchr(def()->keys, key)) {
        say("THAT KEY UNLOCKS IN A LATER LEVEL.", C_DIM);
        return;
    }
    if (op_opens_block(op)) {
        /* a block arrives with its END, cursor left inside it */
        int limit = def()->max_lines < MAX_LINES ? def()->max_lines : MAX_LINES;
        if (prog()->n + 2 > limit) {
            too_long();
            return;
        }
        insert_line(op, op == OP_REPEAT ? 2 : 0);
        insert_line(OP_END, 0);
        A.cursor--;
        if (op == OP_REPEAT)
            say("PRESS 2-9 TO SET HOW MANY TIMES.", C_CYAN);
    } else if (!insert_line(op, 0)) {
        too_long();
    }
}

static void edit_key(int k)
{
    Program *p = prog();

    if (k >= 'a' && k <= 'z')
        k = k - 'a' + 'A';
    switch (k) {
    case 'F': add_command(OP_FORWARD, 'F'); break;
    case 'J': add_command(OP_JUMP, 'J'); break;
    case 'D': add_command(OP_DUCK, 'D'); break;
    case 'A': add_command(OP_ATTACK, 'A'); break;
    case 'R': add_command(OP_REPEAT, 'R'); break;
    case 'P': add_command(OP_IF_PIT, 'P'); break;
    case 'B': add_command(OP_IF_BLADE, 'B'); break;
    case 'G': add_command(OP_IF_GUARD, 'G'); break;
    case 'E': add_command(OP_ELSE, 'E'); break;
    case 'X': add_command(OP_END, 'R'); break;
    case K_BACK:
        A.err_line = -1;
        if (A.cursor > 0) {
            memmove(&p->lines[A.cursor - 1], &p->lines[A.cursor],
                    (size_t)(p->n - A.cursor) * sizeof(Line));
            p->n--;
            A.cursor--;
        }
        break;
    case K_UP: case ';': if (A.cursor > 0) A.cursor--; break;
    case K_DOWN: case '.': if (A.cursor < p->n) A.cursor++; break;
    case K_LEFT: case ',':
        A.cursor = A.cursor >= ROWS ? A.cursor - ROWS : 0;
        break;
    case K_RIGHT: case '/':
        A.cursor = A.cursor + ROWS <= p->n ? A.cursor + ROWS : p->n;
        break;
    case K_ENTER: start_run(); break;
    case K_ESC: A.pick = A.level; A.state = S_TITLE; break;
    case 'H': case '?': A.state = S_HELP; break;
    default:
        if (k >= '2' && k <= '9') {
            int i = -1;
            if (A.cursor > 0 && p->lines[A.cursor - 1].op == OP_REPEAT)
                i = A.cursor - 1;
            else if (A.cursor < p->n && p->lines[A.cursor].op == OP_REPEAT)
                i = A.cursor;
            if (i >= 0)
                p->lines[i].arg = (uint8_t)(k - '0');
            else
                say("PUT THE CURSOR UNDER A REPEAT FIRST.", C_DIM);
        }
        break;
    }
}

/* ---- input ---- */

void app_key(int k)
{
    if (k == K_QUIT) {
        A.running = 0;
        return;
    }
    switch (A.state) {
    case S_TEST:
        A.running = 0;
        break;
    case S_TITLE:
        if (k == K_ENTER || k == ' ')
            start_level(A.pick);
        else if ((k == K_LEFT || k == ',') && A.pick > 0)
            A.pick--;
        else if ((k == K_RIGHT || k == '/') && A.pick < A.unlocked)
            A.pick++;
        else if (k == K_ESC)
            A.running = 0;
        break;
    case S_INTRO:
        if (k == K_ESC) {
            A.pick = A.level;
            A.state = S_TITLE;
        } else {
            enter_edit();
        }
        break;
    case S_EDIT:
        edit_key(k);
        break;
    case S_RUN:
        if (k == K_ESC)
            enter_edit();
        break;
    case S_DONE:
        if (k != K_ENTER && k != K_ESC && k != ' ')
            break;
        if (A.world.status == ST_WIN && k != K_ESC) {
            if (A.level + 1 < g_level_count)
                start_level(A.level + 1);
            else
                A.state = S_FINISH;
        } else {
            enter_edit();
        }
        break;
    case S_HELP:
        A.state = S_EDIT;
        break;
    case S_FINISH:
        A.pick = A.level;
        A.state = S_TITLE;
        break;
    }
}

/* ---- update ---- */

void app_update(void)
{
    A.frame++;
    if (A.msg_timer > 0)
        A.msg_timer--;

    if (A.state == S_RUN && A.out_of_code) {
        /* the ghost glides up behind Pip and stops right at his back */
        double stop = A.world.hero - GHOST_GAP;
        A.ghost_x += 0.2;
        if (A.ghost_x >= stop) {
            A.ghost_x = stop;
            A.world.status = ST_FAIL;
            A.world.fail = FAIL_GHOST;
            A.state = S_DONE;
            A.done_anim = 0;
        }
    } else if (A.state == S_RUN) {
        if (A.anim > 0 && A.anim < TICK_FRAMES) {
            A.anim++; /* still showing the current move */
        } else if (A.anim && A.world.status != ST_RUNNING) {
            A.state = S_DONE;
            A.done_anim = 0;
            if (A.world.status == ST_WIN && A.level + 1 > A.unlocked &&
                A.level + 1 < g_level_count) {
                A.unlocked = A.level + 1;
                save_progress();
            }
        } else {
            int act = runner_next(&A.runner, &A.world);
            if (act < 0) {
                int ox = (SW - A.world.w * TILE) / 2;
                double offscreen = -(ox + TILE) / (double)TILE;
                A.out_of_code = 1;
                A.world.act = -1;
                A.anim = 0;
                A.ghost_x = A.world.has_ghost && A.world.ghost > offscreen
                                ? A.world.ghost
                                : offscreen;
                return;
            }
            world_step(&A.world, act);
            A.hot_line = A.runner.cur;
            A.anim = 1;
        }
    } else if (A.state == S_DONE) {
        A.done_anim++;
    }
}

/* ---- art ---- */

/* Blend a colour most of the way to ghostly pale blue. */
static uint16_t pale(int r, int g, int b, int frozen)
{
    if (frozen) {
        r = (r * 35 + 190 * 65) / 100;
        g = (g * 35 + 225 * 65) / 100;
        b = (b * 35 + 255 * 65) / 100;
    }
    return RGB(r, g, b);
}

/* frozen: scared stiff by the ghost, drawn pale */
static void draw_hero(int cx, int fy, int pose, int f, int frozen)
{
    const uint16_t skin = pale(204, 150, 108, frozen),
                   hood = pale(48, 184, 170, frozen),
                   tunic = pale(30, 136, 130, frozen),
                   scarf = pale(245, 150, 50, frozen),
                   boot = pale(104, 68, 44, frozen),
                   leg = pale(58, 60, 96, frozen),
                   steel = RGB(226, 232, 240);
    int by = fy; /* body baseline */

    if (pose == P_DOWN) {
        gfx_rect(cx - 9, fy - 3, 2, 3, boot);
        gfx_rect(cx - 7, fy - 4, 9, 4, tunic);
        gfx_rect(cx + 2, fy - 5, 5, 5, skin);
        gfx_rect(cx + 2, fy - 6, 5, 2, hood);
        gfx_rect(cx, fy - 4, 2, 2, scarf);
        gfx_rect(cx + 4, fy - 3, 1, 1, C_BLACK);
        gfx_rect(cx + 6, fy - 3, 1, 1, C_BLACK);
        return;
    }
    if (pose == P_DUCK) {
        gfx_rect(cx - 6, fy - 2, 3, 2, boot);
        gfx_rect(cx + 2, fy - 2, 3, 2, boot);
        gfx_rect(cx - 6, fy - 7, 10, 5, tunic);
        gfx_rect(cx - 8, fy - 7, 3, 2, scarf);
        gfx_rect(cx - 1, fy - 11, 6, 5, skin);
        gfx_rect(cx - 2, fy - 12, 6, 2, hood);
        gfx_rect(cx - 2, fy - 12, 2, 5, hood);
        gfx_rect(cx + 3, fy - 9, 1, 1, C_BLACK);
        return;
    }

    /* legs */
    if (pose == P_RUN && f == 0) {
        gfx_rect(cx - 5, by - 7, 2, 5, leg);
        gfx_rect(cx - 6, by - 2, 3, 2, boot);
        gfx_rect(cx + 2, by - 7, 2, 5, leg);
        gfx_rect(cx + 2, by - 2, 4, 2, boot);
    } else if (pose == P_RUN) {
        by -= 1;
        gfx_rect(cx - 1, by - 6, 2, 5, leg);
        gfx_rect(cx - 1, by - 1, 4, 2, boot);
        gfx_rect(cx - 4, by - 6, 2, 3, leg);
        gfx_rect(cx - 6, by - 4, 3, 2, boot);
    } else if (pose == P_JUMP) {
        gfx_rect(cx - 4, by - 7, 3, 3, leg);
        gfx_rect(cx - 6, by - 5, 3, 2, boot);
        gfx_rect(cx + 1, by - 7, 3, 3, leg);
        gfx_rect(cx + 2, by - 5, 4, 2, boot);
    } else if (pose == P_ATTACK) {
        gfx_rect(cx - 5, by - 7, 2, 5, leg);
        gfx_rect(cx - 6, by - 2, 3, 2, boot);
        gfx_rect(cx + 2, by - 7, 2, 5, leg);
        gfx_rect(cx + 2, by - 2, 4, 2, boot);
    } else {
        gfx_rect(cx - 3, by - 7, 2, 5, leg);
        gfx_rect(cx - 4, by - 2, 3, 2, boot);
        gfx_rect(cx + 1, by - 7, 2, 5, leg);
        gfx_rect(cx + 1, by - 2, 3, 2, boot);
    }

    /* body, scarf, head */
    gfx_rect(cx - 4, by - 14, 8, 8, tunic);
    gfx_rect(cx - 4, by - 9, 8, 1, boot);
    gfx_rect(cx - 4, by - 15, 8, 2, scarf);
    if (pose == P_RUN || pose == P_JUMP)
        gfx_rect(cx - 9, by - 15 - (f & 1), 5, 2, scarf);
    else
        gfx_rect(cx - 6, by - 14, 2, 4, scarf);
    gfx_rect(cx - 3, by - 20, 7, 5, skin);
    gfx_rect(cx - 4, by - 21, 8, 2, hood);
    gfx_rect(cx - 4, by - 21, 2, 6, hood);
    if (pose == P_SCARED) { /* wide eye, open mouth */
        gfx_rect(cx + 1, by - 19, 2, 2, C_WHITE);
        gfx_rect(cx + 2, by - 18, 1, 1, C_BLACK);
        gfx_rect(cx + 2, by - 16, 2, 1, C_BLACK);
    } else {
        gfx_rect(cx + 2, by - 18, 1, 2, C_BLACK);
    }

    /* arms */
    if (pose == P_SCARED) {
        gfx_rect(cx - 6, by - 20, 2, 7, hood);
        gfx_rect(cx + 4, by - 20, 2, 7, hood);
        gfx_rect(cx - 6, by - 21, 2, 1, skin);
        gfx_rect(cx + 4, by - 21, 2, 1, skin);
    } else if (pose == P_ATTACK) {
        gfx_rect(cx + 2, by - 13, 5, 2, hood);
        gfx_rect(cx + 7, by - 15, 1, 5, boot);
        gfx_rect(cx + 8, by - 13, 9, 1, steel);
        gfx_rect(cx + 8, by - 12, 7, 1, RGB(160, 168, 184));
    } else if (pose == P_CHEER) {
        gfx_rect(cx - 6, by - 19, 2, 6, hood);
        gfx_rect(cx + 4, by - 19, 2, 6, hood);
    } else if (pose == P_JUMP) {
        gfx_rect(cx + 2, by - 16, 4, 2, hood);
    } else {
        gfx_rect(cx - 1, by - 13, 2, 5, hood);
    }
}

static void draw_guard(int cx, int fy, int hp, int flash, int dead)
{
    uint16_t armor = RGB(126, 82, 170), dark = RGB(78, 50, 112),
             helm = RGB(158, 160, 184), wood = RGB(170, 126, 76);

    if (dead) {
        gfx_rect(cx - 8, fy - 1, 16, 1, wood);
        gfx_rect(cx - 6, fy - 4, 10, 3, dark);
        gfx_rect(cx + 2, fy - 6, 5, 5, helm);
        return;
    }
    if (flash)
        armor = dark = helm = C_WHITE;
    gfx_rect(cx - 8, fy - 25, 1, 25, wood); /* spear */
    gfx_rect(cx - 9, fy - 28, 3, 4, RGB(226, 232, 240));
    gfx_rect(cx - 4, fy - 6, 3, 6, dark);
    gfx_rect(cx + 1, fy - 6, 3, 6, dark);
    gfx_rect(cx - 5, fy - 15, 10, 9, armor);
    gfx_rect(cx - 6, fy - 15, 12, 2, dark);
    gfx_rect(cx - 7, fy - 12, 3, 2, dark); /* arm on the spear */
    gfx_rect(cx - 4, fy - 21, 8, 6, helm);
    gfx_rect(cx - 4, fy - 19, 6, 1, C_BLACK);
    gfx_rect(cx - 3, fy - 19, 1, 1, C_RED);
    gfx_rect(cx - 1, fy - 19, 1, 1, C_RED);
    gfx_rect(cx - 1, fy - 24, 4, 3, C_RED); /* plume */
    for (int i = 0; i < hp && hp > 1; i++) /* tough guards show hit points */
        gfx_rect(cx - 3 + i * 4, fy - 32, 3, 3, C_RED);
}

static void draw_ghost(int cx, int fy, int f, int grin)
{
    const uint16_t body = RGB(196, 230, 255), shade = RGB(140, 180, 225);
    int bob = (int)(sin(f * 0.25) * 2.0);
    int y = fy - 2 + bob;

    gfx_rect(cx - 4, y - 20, 8, 2, body);
    gfx_rect(cx - 6, y - 18, 12, 14, body);
    gfx_rect(cx - 6, y - 18, 2, 14, shade);
    for (int i = 0; i < 3; i++)
        gfx_rect(cx - 6 + i * 4 + ((f / 4) & 1), y - 4, 3, 3, body);
    gfx_rect(cx, y - 15, 2, 4, C_BLACK);
    gfx_rect(cx + 3, y - 15, 2, 4, C_BLACK);
    gfx_rect(cx, y - 9, 5, 1, C_BLACK);
    if (grin) {
        gfx_rect(cx - 1, y - 10, 1, 1, C_BLACK);
        gfx_rect(cx + 5, y - 10, 1, 1, C_BLACK);
    }
}

static void draw_pit(int x)
{
    gfx_rect(x, FLOOR_Y, TILE, SCENE_H - FLOOR_Y, RGB(8, 8, 14));
    for (int s = 0; s < 3; s++)
        for (int r = 0; r < 8; r++) {
            int half = r / 3; /* spike widens toward its base */
            gfx_rect(x + 3 + s * 5 - half, SCENE_H - 9 + r, 1 + half * 2, 1,
                     r < 2 ? C_WHITE : RGB(170, 176, 192));
        }
}

static void draw_blade(int x)
{
    static const int width[] = { 4, 8, 12, 14, 14, 12, 10, 8, 6, 2 };
    const uint16_t steel = RGB(196, 206, 220), edge = RGB(240, 246, 255);
    int cx = x + TILE / 2;

    gfx_rect(cx - 6, 0, 12, 3, RGB(96, 98, 116));
    gfx_rect(cx - 1, 3, 2, 31, RGB(96, 98, 116));
    for (int i = 0; i < 10; i++) {
        gfx_rect(cx - width[i] / 2, 34 + i * 2, width[i], 2, steel);
        gfx_rect(cx - width[i] / 2, 34 + i * 2, 1, 2, edge);
    }
    gfx_rect(cx - 1, 52, 2, 2, edge);
}

static void draw_door(int x, int open)
{
    gfx_rect(x, 38, TILE, FLOOR_Y - 38, RGB(74, 52, 36));
    gfx_rect(x + 2, 36, TILE - 4, 2, RGB(74, 52, 36));
    gfx_rect(x + 2, 40, TILE - 4, FLOOR_Y - 40,
             open ? RGB(255, 236, 150) : RGB(150, 104, 62));
    if (!open) {
        gfx_rect(x + 7, 40, 1, FLOOR_Y - 40, RGB(110, 76, 46));
        gfx_rect(x + 11, 53, 2, 2, C_YELLOW);
    }
}

static void draw_scene(void)
{
    const World *w = &A.world;
    int ox = (SW - w->w * TILE) / 2;
    int running = A.state == S_RUN;
    int done = A.state == S_DONE;
    double t = running ? (double)A.anim / TICK_FRAMES : 1.0;

    gfx_clip(0, 0, SW, SCENE_H);

    /* wall */
    gfx_rect(0, 0, SW, FLOOR_Y, RGB(30, 32, 54));
    for (int y = 10, row = 0; y < FLOOR_Y; y += 11, row++) {
        gfx_rect(0, y, SW, 1, RGB(40, 43, 70));
        for (int x = (row & 1) ? 12 : 0; x < SW; x += 24)
            gfx_rect(x, y - 10, 1, 10, RGB(40, 43, 70));
    }
    for (int x = 46; x < SW; x += 114) { /* torches */
        int fl = ((A.frame / 4 + x) & 1);
        gfx_rect(x, 26, 2, 7, RGB(110, 80, 50));
        gfx_rect(x - 1, 20 - fl, 4, 6 + fl, C_ORANGE);
        gfx_rect(x, 22 - fl, 2, 4, C_YELLOW);
    }

    /* floor */
    gfx_rect(0, FLOOR_Y, SW, SCENE_H - FLOOR_Y, RGB(92, 86, 106));
    gfx_rect(0, FLOOR_Y, SW, 2, RGB(138, 132, 152));
    for (int x = ox % TILE; x < SW; x += TILE)
        gfx_rect(x, FLOOR_Y + 2, 1, SCENE_H - FLOOR_Y, RGB(74, 70, 88));

    /* end wall behind the door */
    {
        int wx = ox + w->w * TILE;
        gfx_rect(wx, 0, SW, SCENE_H, RGB(58, 56, 76));
        gfx_rect(wx, 0, 2, SCENE_H, RGB(96, 92, 114));
        for (int y = 8, row = 0; y < SCENE_H; y += 9, row++) {
            gfx_rect(wx + 2, y, SW, 1, RGB(40, 39, 56));
            for (int x = wx + ((row & 1) ? 10 : 20); x < SW; x += 20)
                gfx_rect(x, y - 8, 1, 8, RGB(40, 39, 56));
        }
    }

    for (int i = 0; i < w->w; i++) {
        int x = ox + i * TILE;
        char c = w->cell[i];
        if (c == '^')
            draw_pit(x);
        else if (c == 'v')
            draw_blade(x);
        else if (c == 'D')
            draw_door(x, w->status == ST_WIN && (done || A.anim > 6));
        else if (c == 'G')
            draw_guard(x + 8, FLOOR_Y, w->hp[i],
                       running && w->swing_hit && A.anim < 5 &&
                           i == w->hero + 1,
                       0);
        else if (c == 'g')
            draw_guard(x + 8, FLOOR_Y, 0, 0, 1);
    }

    /* ghost */
    if (A.out_of_code) {
        draw_ghost(ox + (int)(A.ghost_x * TILE) + 8, FLOOR_Y, A.frame,
                   A.state == S_DONE);
    } else if (w->has_ghost) {
        double g = w->ghost;
        int caught = w->status == ST_FAIL && w->fail == FAIL_GHOST;
        if (running && w->ticks > 0 && w->status != ST_WIN)
            g = w->ghost - 1 + t;
        if (caught && g > w->hero - GHOST_GAP)
            g = w->hero - GHOST_GAP; /* stop at Pip's back, not on top */
        draw_ghost(ox + (int)(g * TILE) + 8, FLOOR_Y, A.frame, caught);
    }

    /* hero */
    {
        double hx = w->hero;
        int pose = P_STAND, fy = FLOOR_Y, f = 0;
        int moving = running && w->act >= 0;
        int frozen = 0, cx;
        char here;

        if (moving)
            hx = w->from + (w->hero - w->from) * t;
        here = world_cell(w, w->hero);
        if (here == 'v')
            pose = P_DUCK;
        if (moving) {
            switch (w->act) {
            case OP_FORWARD:
                pose = P_RUN;
                f = (A.anim / 3) & 1;
                break;
            case OP_JUMP:
                pose = P_JUMP;
                f = (A.anim / 3) & 1;
                if (w->hero != w->from)
                    fy -= (int)(sin(t * 3.14159) * 16.0);
                break;
            case OP_DUCK:
                pose = P_DUCK;
                break;
            case OP_ATTACK:
                pose = A.anim < 8 ? P_ATTACK : P_STAND;
                break;
            }
        }
        if (w->status == ST_WIN && (done || t >= 1.0)) {
            pose = P_CHEER;
            fy -= (A.done_anim / 5) & 1;
        }
        cx = ox + (int)(hx * TILE) + 8;
        if (w->status == ST_FAIL && (done || t > 0.75)) {
            if (w->fail == FAIL_GHOST) {
                /* scared stiff: pale, hands up, shivering */
                int s = (A.frame / 3) & 1;
                pose = P_SCARED;
                frozen = 1;
                gfx_rect(cx - 10 - s, FLOOR_Y - 18, 1, 5, RGB(190, 225, 255));
                gfx_rect(cx - 12 + s, FLOOR_Y - 11, 1, 5, RGB(190, 225, 255));
                gfx_rect(cx + 9 + s, FLOOR_Y - 18, 1, 5, RGB(190, 225, 255));
                gfx_rect(cx + 11 - s, FLOOR_Y - 11, 1, 5, RGB(190, 225, 255));
                cx += s;
            } else if (w->fail == FAIL_GUARD) {
                /* caught: hands up and a red mark over his head */
                pose = P_SCARED;
                if (!done || (A.done_anim / 6) % 4 != 3) {
                    gfx_rect(cx - 1, fy - 33, 2, 6, C_RED);
                    gfx_rect(cx - 1, fy - 25, 2, 2, C_RED);
                }
            } else {
                pose = P_DOWN;
                if (w->fail == FAIL_PIT) {
                    int drop = done ? A.done_anim * 2 : 0;
                    fy += drop > 14 ? 14 : drop;
                }
            }
        }
        if (A.out_of_code && !done) { /* "..." while he waits */
            gfx_rect(cx - 6, fy - 36, 13, 9, C_WHITE);
            gfx_rect(cx - 2, fy - 27, 3, 2, C_WHITE);
            for (int k = 0; k < 3; k++)
                if ((A.frame / 6) % 4 > k)
                    gfx_rect(cx - 4 + k * 4, fy - 32, 2, 2, C_BLACK);
        }
        draw_hero(cx, fy, pose, f, frozen);
    }
    gfx_noclip();
}

/* ---- panels ---- */

static void draw_status(void)
{
    char buf[64];

    gfx_rect(0, STATUS_Y, SW, 11, RGB(44, 46, 74));
    if (A.state == S_DONE) {
        int win = A.world.status == ST_WIN;
        gfx_rect(0, STATUS_Y, SW, 11, win ? RGB(24, 96, 52) : RGB(120, 34, 40));
        if (win)
            snprintf(buf, sizeof buf, "LEVEL CLEAR WITH %d LINES!", prog()->n);
        else
            snprintf(buf, sizeof buf, "%s",
                     A.out_of_code ? "OUT OF CODE! THE GHOST SCARED YOU STIFF."
                                   : fail_text(A.world.fail));
        gfx_text(4, STATUS_Y + 2, buf, C_WHITE, 1);
        gfx_text(SW - 4 - gfx_textw(win ? "ENTER: NEXT" : "ENTER: FIX", 1),
                 STATUS_Y + 2, win ? "ENTER: NEXT" : "ENTER: FIX", C_YELLOW, 1);
        return;
    }
    if (A.out_of_code) {
        gfx_text(4, STATUS_Y + 2, "OUT OF CODE... THE GHOST IS COMING!",
                 C_YELLOW, 1);
        return;
    }
    if (A.msg_timer > 0) {
        gfx_text(4, STATUS_Y + 2, A.msg, A.msg_color, 1);
        return;
    }
    snprintf(buf, sizeof buf, "%d: %s", A.level + 1, def()->name);
    gfx_text(4, STATUS_Y + 2, buf, C_TEXT, 1);
    if (A.state == S_RUN && A.world.has_ghost) {
        snprintf(buf, sizeof buf, "GHOST %d BEHIND",
                 A.world.hero - A.world.ghost);
        gfx_text(SW - 4 - gfx_textw(buf, 1), STATUS_Y + 2, buf, C_CYAN, 1);
    } else {
        int max = def()->max_lines < MAX_LINES ? def()->max_lines : MAX_LINES;
        snprintf(buf, sizeof buf, "LINES %d/%d", prog()->n, max);
        gfx_text(SW - 4 - gfx_textw(buf, 1), STATUS_Y + 2, buf,
                 prog()->n >= max ? C_YELLOW : C_DIM, 1);
    }
}

static uint16_t op_color(int op)
{
    if (op == OP_REPEAT)
        return C_ORANGE;
    if (op == OP_IF_PIT || op == OP_IF_BLADE || op == OP_IF_GUARD ||
        op == OP_ELSE)
        return C_PINK;
    if (op == OP_END)
        return C_DIM;
    return C_TEXT;
}

static void draw_program(void)
{
    const Program *p = prog();
    int indent[MAX_LINES];
    int live = A.state == S_RUN || A.state == S_DONE;

    gfx_rect(0, PROG_Y, SW, HINT_Y - PROG_Y, C_PANEL);
    prog_indents(p, indent);
    for (int i = 0; i < p->n; i++) {
        char buf[16];
        int x = (i / ROWS) * COL_W + 3, y = PROG_Y + (i % ROWS) * ROW_H;
        uint16_t c = op_color(p->lines[i].op);

        line_text(&p->lines[i], buf);
        if (live && i == A.hot_line) {
            int bad = A.state == S_DONE && A.world.status == ST_FAIL;
            gfx_rect(x - 2, y, COL_W - 2, ROW_H - 1,
                     bad ? RGB(150, 40, 46) : RGB(190, 150, 30));
            c = bad ? C_WHITE : C_BLACK;
        } else if (i == A.err_line) {
            gfx_rect(x - 2, y, COL_W - 2, ROW_H - 1, RGB(150, 40, 46));
            c = C_WHITE;
        }
        gfx_text(x + indent[i] * 5, y + 1, buf, c, 1);
    }
    if (A.state == S_EDIT) {
        if (p->n == 0) {
            gfx_text(14, PROG_Y + 1, "YOUR CODE GOES HERE.", C_DIM, 1);
            gfx_text(14, PROG_Y + 11, "PRESS A KEY BELOW TO ADD A COMMAND.",
                     C_DIM, 1);
        }
        if ((A.frame / 8) & 1) {
            /* cursor: where the next command will be inserted */
            int i = A.cursor < MAX_LINES ? A.cursor : MAX_LINES - 1;
            int x = (i / ROWS) * COL_W + 1, y = PROG_Y + (i % ROWS) * ROW_H;
            if (A.cursor >= MAX_LINES)
                y += ROW_H;
            gfx_rect(x, y - 1, COL_W - 2, 1, C_YELLOW);
            gfx_rect(x, y - 2, 2, 3, C_YELLOW);
        }
    }
}

static const struct { char key; const char *word; const char *what; } key_info[] = {
    { 'F', "FORWARD", "WALK 1 TILE" },
    { 'J', "JUMP", "LEAP 2 TILES" },
    { 'D', "DUCK", "SLIDE UNDER" },
    { 'A', "ATTACK", "HIT A GUARD" },
    { 'R', "REPEAT", "DO IT 2-9 TIMES" },
    { 'P', "IF PIT", "PIT IS NEXT?" },
    { 'B', "IF BLADE", "BLADE IS NEXT?" },
    { 'G', "IF GUARD", "GUARD IS NEXT?" },
    { 'E', "ELSE", "IF NOT, DO THIS" },
};
#define N_KEYS ((int)(sizeof key_info / sizeof key_info[0]))

static int keycap(int x, int y, const char *label, uint16_t bg)
{
    int w = gfx_textw(label, 1) + 4;
    gfx_rect(x, y, w, 9, bg);
    gfx_text(x + 2, y + 1, label, C_BLACK, 1);
    return x + w;
}

static void draw_hints(void)
{
    int x = 2, y = HINT_Y;
    const char *keys = def()->keys;
    int few = strlen(keys) <= 4;

    gfx_rect(0, HINT_Y - 1, SW, SH - HINT_Y + 1, RGB(44, 46, 74));
    if (A.state == S_RUN) {
        gfx_text(4, y + 1, "RUNNING YOUR CODE...   ESC: STOP", C_DIM, 1);
        return;
    }
    if (A.state == S_DONE)
        return;
    for (int i = 0; i < N_KEYS; i++) {
        char cap[2] = { key_info[i].key, 0 };
        if (!strchr(keys, key_info[i].key))
            continue;
        x = keycap(x, y, cap, C_YELLOW) + 2;
        if (few) {
            gfx_text(x, y + 1, key_info[i].word + 1, C_TEXT, 1);
            x += gfx_textw(key_info[i].word + 1, 1) + 6;
        } else {
            x += 1;
        }
    }
    x = SW - 2 - (gfx_textw("ENTER", 1) + 4) - 4 - gfx_textw("RUN", 1) -
        (few ? 0 : gfx_textw("H HELP ", 1) + 12);
    if (!few) {
        x = keycap(x, y, "H", C_CYAN) + 3;
        gfx_text(x, y + 1, "HELP", C_TEXT, 1);
        x += gfx_textw("HELP", 1) + 8;
    }
    x = keycap(x, y, "ENTER", C_GREEN) + 3;
    gfx_text(x, y + 1, "RUN", C_TEXT, 1);
}

static void draw_help(void)
{
    static const char *const edit[][2] = {
        { "ENTER", "RUN THE CODE" },  { "DEL", "ERASE A LINE" },
        { "ARROWS", "MOVE CURSOR" },   { "FN", "+ F Z X C = ARROWS" },
        { "2-9", "REPEAT COUNT" },    { "X", "END (CLOSE A BLOCK)" },
        { "ESC", "LEVEL MENU" },
    };
    int y = 16;

    gfx_clear(C_PANEL);
    gfx_text(6, 4, "COMMANDS", C_YELLOW, 1);
    gfx_text(176, 4, "EDITING", C_YELLOW, 1);
    for (int i = 0; i < N_KEYS; i++) {
        char cap[2] = { key_info[i].key, 0 };
        int have = strchr(def()->keys, key_info[i].key) != 0;
        keycap(6, y, cap, have ? C_YELLOW : C_DIM);
        gfx_text(20, y + 1, key_info[i].word, have ? C_TEXT : C_DIM, 1);
        gfx_text(74, y + 1, have ? key_info[i].what : "LOCKED", C_DIM, 1);
        y += 12;
    }
    y = 16;
    for (unsigned i = 0; i < sizeof edit / sizeof edit[0]; i++) {
        int x = keycap(176, y, edit[i][0], C_CYAN);
        gfx_text(x + 4, y + 1, edit[i][1], C_TEXT, 1);
        y += 12;
    }
    gfx_text(176, 108, "CODE RUNS TOP TO", C_DIM, 1);
    gfx_text(176, 118, "BOTTOM, ONE MOVE", C_DIM, 1);
    gfx_text(176, 128, "AT A TIME.", C_DIM, 1);
    gfx_text_center(SW / 2, 158, "PRESS ANY KEY TO GO BACK", C_GREEN, 1);
}

static void draw_title(void)
{
    char buf[64];

    gfx_clear(RGB(22, 24, 42));
    gfx_text_center(SW / 2, 12, "DUNGEON CODER", C_YELLOW, 3);
    gfx_text_center(SW / 2, 40, "WRITE THE CODE. ESCAPE THE DUNGEON.", C_TEXT,
                    1);
    gfx_rect(0, 96, SW, 2, RGB(138, 132, 152));
    gfx_rect(0, 98, SW, 10, RGB(92, 86, 106));
    draw_ghost(84, 96, A.frame, 0);
    draw_hero(150, 96, P_RUN, (A.frame / 5) & 1, 0);
    draw_guard(236, 96, 1, 0, 0);
    snprintf(buf, sizeof buf, "%sLEVEL %d: %s%s", A.pick > 0 ? "< " : "  ",
             A.pick + 1, g_levels[A.pick].name,
             A.pick < A.unlocked ? " >" : "  ");
    gfx_text_center(SW / 2, 120, buf, C_WHITE, 1);
    gfx_text_center(SW / 2, 140, "ENTER: PLAY", C_GREEN, 1);
    gfx_text_center(SW / 2, 154, "LEFT, RIGHT: PICK A LEVEL    ESC: QUIT", C_DIM, 1);
}

static void draw_intro(void)
{
    char buf[32];
    const LevelDef *d = def();

    draw_scene();
    gfx_rect(0, SCENE_H, SW, SH - SCENE_H, C_PANEL);
    snprintf(buf, sizeof buf, "LEVEL %d", A.level + 1);
    gfx_text(8, 94, buf, C_DIM, 1);
    gfx_text(8 + gfx_textw(buf, 1) + 10, 94, d->name, C_YELLOW, 1);
    for (int i = 0; i < 3; i++)
        gfx_text(8, 110 + i * 12, d->text[i], C_TEXT, 1);
    if ((A.frame / 12) & 1)
        gfx_text(8, 156, "PRESS ANY KEY TO START CODING", C_GREEN, 1);
}

static void draw_finish(void)
{
    gfx_clear(RGB(22, 24, 42));
    gfx_text_center(SW / 2, 20, "YOU ESCAPED!", C_YELLOW, 3);
    draw_hero(SW / 2, 92 - ((A.frame / 6) & 1) * 3, P_CHEER, 0, 0);
    gfx_text_center(SW / 2, 108, "PIP IS FREE, AND YOU CAN CODE:", C_TEXT, 1);
    gfx_text_center(SW / 2, 122, "SEQUENCES, LOOPS AND IF-ELSE.", C_CYAN, 1);
    gfx_text_center(SW / 2, 150, "PRESS ANY KEY", C_GREEN, 1);
}

/* Colour bars plus the screen format, to check the display is driven
 * correctly (run with: cardpop --test). */
static void draw_test(void)
{
    static const struct { const char *name; uint16_t c; } bars[] = {
        { "RED", RGB(255, 0, 0) },     { "GREEN", RGB(0, 255, 0) },
        { "BLUE", RGB(0, 0, 255) },    { "YELLOW", RGB(255, 255, 0) },
        { "WHITE", RGB(255, 255, 255) }, { "BLACK", RGB(0, 0, 0) },
    };

    gfx_clear(C_BLACK);
    for (int i = 0; i < 6; i++) {
        gfx_rect(4 + i * 52, 4, 50, 60, bars[i].c);
        gfx_text(6 + i * 52, 68, bars[i].name, C_WHITE, 1);
    }
    for (int i = 0; i < 32; i++) { /* dark-to-light ramps */
        int v = i * 255 / 31;
        gfx_rect(4 + i * 9, 82, 9, 12, RGB(v, v, v));
        gfx_rect(4 + i * 9, 96, 9, 8, RGB(v, 0, 0));
        gfx_rect(4 + i * 9, 106, 9, 8, RGB(0, v, 0));
        gfx_rect(4 + i * 9, 116, 9, 8, RGB(0, 0, v));
    }
    gfx_text(4, 132, plat_info(), C_WHITE, 1);
    gfx_text(4, 146, "RAMPS SHOULD GO SMOOTHLY FROM BLACK", C_DIM, 1);
    gfx_text(4, 158, "PRESS ANY KEY TO QUIT", C_GREEN, 1);
}

void app_render(void)
{
    switch (A.state) {
    case S_TEST: draw_test(); break;
    case S_TITLE: draw_title(); break;
    case S_INTRO: draw_intro(); break;
    case S_HELP: draw_help(); break;
    case S_FINISH: draw_finish(); break;
    default:
        draw_scene();
        draw_status();
        draw_program();
        draw_hints();
        break;
    }
}

void app_init(int test_screen)
{
    memset(&A, 0, sizeof A);
    A.running = 1;
    A.err_line = -1;
    A.seed = 12345u;
    load_progress();
    A.pick = A.unlocked;
    A.state = test_screen ? S_TEST : S_TITLE;
}

int app_running(void) { return A.running; }
