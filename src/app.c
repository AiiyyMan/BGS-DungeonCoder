/* Screens, the code editor and all drawing. */
#include "app.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gfx.h"
#include "plat.h"
#include "sim.h"
#include "sound.h"


#define MAX_LEVELS 32
#define TICK_FRAMES 11
#define GHOST_GAP 1.05 /* tiles between a catching ghost and Pip */

#define TILE 16
#define FLOOR_Y 66
#define SCENE_H 88
#define STATUS_Y 88
#define PROG_Y 99
#define ROW_H 10
#define ROWS 6
#define COL_W 106
#define HINT_Y 160

enum { S_TITLE, S_INTRO, S_EDIT, S_RUN, S_DONE, S_HELP, S_HINT, S_FINISH, S_TEST };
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
    int stars[MAX_LEVELS]; /* best result per level, 0 = not cleared */
    int tries[MAX_LEVELS]; /* runs so far per level, up to 9; picks the hint */
    Program progs[MAX_LEVELS];
    int cursor;
    int if_line;    /* the IF being filled in, or -1 */
    World world;
    Runner runner;
    int anim, done_anim, frame;
    int won_stars;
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
    const char *e = getenv("DUNGEONCODER_SAVE");
    if (e)
        return e;
    e = getenv("HOME");
    snprintf(path, sizeof path, "%s/.dungeoncoder_save", e ? e : ".");
    return path;
}

/* "DC2", the highest unlocked level, stars per level, tries per level, sound on or off. A save from the
 * first version has no "DC2" and is ignored: its levels were different. */
static void save_progress(void)
{
    FILE *f = fopen(save_path(), "w");
    if (!f)
        return;
    fprintf(f, "DC2 %d\n", A.unlocked);
    for (int i = 0; i < g_level_count; i++)
        fputc('0' + A.stars[i], f);
    fputc('\n', f);
    for (int i = 0; i < g_level_count; i++)
        fputc('0' + A.tries[i], f);
    fprintf(f, "\n%s\n", snd_muted() ? "QUIET" : "SOUND");
    fclose(f);
}

static void load_progress(void)
{
    FILE *f = fopen(save_path(), "r");
    char stars[MAX_LEVELS + 1] = "", tries[MAX_LEVELS + 1] = "", sound[8] = "";
    int v = 0;
    if (f) {
        if (fscanf(f, " DC2 %d %32s %32s %7s", &v, stars, tries, sound) < 1)
            v = 0;
        fclose(f);
    }
    if (getenv("DUNGEONCODER_UNLOCK_ALL"))
        v = g_level_count - 1;
    if (v < 0)
        v = 0;
    if (v > g_level_count - 1)
        v = g_level_count - 1;
    A.unlocked = v;
    snd_set_mute(!strcmp(sound, "QUIET"));
    for (int i = 0; stars[i] && i < g_level_count; i++)
        if (stars[i] >= '1' && stars[i] <= '3')
            A.stars[i] = stars[i] - '0';
    for (int i = 0; tries[i] && i < g_level_count; i++)
        if (tries[i] >= '1' && tries[i] <= '9')
            A.tries[i] = tries[i] - '0';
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

static void remove_line(int i)
{
    Program *p = prog();
    memmove(&p->lines[i], &p->lines[i + 1],
            (size_t)(p->n - i - 1) * sizeof(Line));
    p->n--;
    if (A.cursor > i)
        A.cursor--;
}

/* An IF that was never finished is thrown away. */
static void cancel_if(void)
{
    if (A.if_line >= 0)
        remove_line(A.if_line);
    A.if_line = -1;
}

static void enter_edit(void)
{
    A.state = S_EDIT;
    A.out_of_code = 0;
    A.if_line = -1;
    world_init(&A.world, def(), A.seed);
    if (A.cursor > prog()->n)
        A.cursor = prog()->n;
}

static void start_level(int level)
{
    A.level = level;
    A.cursor = prog()->n;
    A.err_line = -1;
    A.if_line = -1;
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
        say("ADD SOME COMMANDS FIRST!", C_YELLOW);
        snd_play(SND_CANT);
        return;
    }
    if (runner_init(&A.runner, prog(), &err, &msg)) {
        A.err_line = err;
        A.cursor = err + 1;
        say(msg, C_RED);
        snd_play(SND_CANT);
        return;
    }
    A.seed = A.seed * 1103515245u + 12345u + (uint32_t)A.frame;
    world_init(&A.world, def(), A.seed);
    A.anim = 0;
    A.msg_timer = 0;
    A.out_of_code = 0;
    A.hot_line = -1;
    A.state = S_RUN;
    snd_play(SND_RUN_GO);
    if (A.tries[A.level] < 9 && ++A.tries[A.level] <= STRONG_HINT_TRIES)
        save_progress(); /* the hint depends on how often they tried */
}

/* ---- editor ---- */

/* The REPEAT the cursor is inside, or -1. Repeats are never nested. */
static int block_at_cursor(void)
{
    const Program *p = prog();
    for (int i = A.cursor - 1; i >= 0; i--) {
        if (p->lines[i].op == OP_END)
            return -1;
        if (p->lines[i].op == OP_REPEAT)
            return i;
    }
    return -1;
}

/* Can the player look for this danger on this level? */
static int level_has(int danger)
{
    const LevelDef *d = def();
    if (d->random)
        return (danger == DG_PIT && d->n_pit) ||
               (danger == DG_BLADE && d->n_blade) ||
               (danger == DG_GUARD && d->n_guard);
    return strchr(d->map, g_dangers[danger].cell) != 0;
}

static int insert_line(int op, int arg)
{
    Program *p = prog();
    if (p->n >= MAX_LINES)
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
    say(strchr(def()->keys, 'R') ? "THE PAGE IS FULL. TRY A REPEAT!"
                                 : "THE PAGE IS FULL. ERASE A LINE FIRST.",
        C_YELLOW);
    snd_play(SND_CANT);
}

static void add_command(int op, char key)
{
    A.err_line = -1;
    if (!strchr(def()->keys, key)) {
        say("THAT KEY UNLOCKS IN A LATER LEVEL.", C_DIM);
        snd_play(SND_CANT);
        return;
    }
    if (op == OP_REPEAT) {
        if (block_at_cursor() >= 0) {
            say("PRESS SPACE TO FINISH THIS REPEAT FIRST.", C_YELLOW);
            snd_play(SND_CANT);
            return;
        }
        if (prog()->n + 2 > MAX_LINES) {
            too_long();
            return;
        }
        /* the bracket arrives closed, with the cursor left inside it */
        insert_line(OP_REPEAT, 2);
        insert_line(OP_END, 0);
        A.cursor--;
        say("PRESS A NUMBER: HOW MANY TIMES?", C_CYAN);
        snd_play(SND_REPEAT_OPEN);
    } else if (op == OP_IF) {
        if (insert_line(OP_IF, IF_ARG(IF_UNSET, IF_UNSET))) {
            A.if_line = A.cursor - 1;
            snd_play(SND_REPEAT_OPEN);
        } else {
            too_long();
        }
    } else if (!insert_line(op, 0)) {
        too_long();
    } else {
        /* each command has its own note, so typing code makes a tune */
        snd_play(op == OP_FORWARD ? SND_KEY_FORWARD : op == OP_JUMP ? SND_KEY_JUMP
                 : op == OP_DUCK ? SND_KEY_DUCK : SND_KEY_ATTACK);
    }
}

/* IF is built in three presses: I, then a danger, then a move. */
static void if_key(int k)
{
    Line *l = &prog()->lines[A.if_line];
    int cond = IF_COND(l->arg);

    if (k == K_BACK || k == K_ESC) {
        cancel_if();
        snd_play(SND_ERASE);
        return;
    }
    if (cond >= DG_COUNT) {
        for (int d = 0; d < DG_COUNT; d++)
            if (k == g_dangers[d].key && level_has(d)) {
                l->arg = IF_ARG(d, IF_UNSET);
                snd_play(SND_KEY_FORWARD);
                return;
            }
    } else {
        static const char moves[] = "FJDA";
        const char *m = k > 0 && k < 128 ? strchr(moves, k) : 0;
        if (m && *m && strchr(def()->keys, k)) {
            l->arg = IF_ARG(cond, (int)(m - moves));
            A.if_line = -1;
            snd_play(SND_IF_BUILT);
            return;
        }
    }
    say("PICK ONE OF THE YELLOW KEYS BELOW.", C_YELLOW);
    snd_play(SND_CANT);
}

static void digit_key(int d)
{
    Program *p = prog();
    int b = block_at_cursor(), v;

    if (b < 0) {
        if (strchr(def()->keys, 'R'))
            say("PUT THE CURSOR INSIDE A REPEAT FIRST.", C_DIM);
        return;
    }
    v = d;
    if (v < 1 || v > MAX_REPEAT)
        return;
    p->lines[b].arg = (uint8_t)v;
    snd_play(SND_KEY_JUMP);
}

static void edit_key(int k)
{
    Program *p = prog();

    if (k >= 'a' && k <= 'z')
        k = k - 'a' + 'A';
    if (A.if_line >= 0) {
        if_key(k);
        return;
    }
    switch (k) {
    case 'F': add_command(OP_FORWARD, 'F'); break;
    case 'J': add_command(OP_JUMP, 'J'); break;
    case 'D': add_command(OP_DUCK, 'D'); break;
    case 'A': add_command(OP_ATTACK, 'A'); break;
    case 'R': add_command(OP_REPEAT, 'R'); break;
    case 'I': add_command(OP_IF, 'I'); break;
    case ' ': {
        int b = block_at_cursor();
        if (b >= 0) {
            A.cursor = prog_end_of(p, b) + 1;
            snd_play(SND_REPEAT_CLOSE);
        }
        break;
    }
    case K_BACK:
        A.err_line = -1;
        if (A.cursor > 0) {
            int i = A.cursor - 1;
            if (p->lines[i].op == OP_END) {
                A.cursor--; /* step back inside the bracket */
            } else if (p->lines[i].op == OP_REPEAT) {
                remove_line(prog_end_of(p, i)); /* its lines stay */
                remove_line(i);
            } else {
                remove_line(i);
            }
            snd_play(SND_ERASE);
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
    case 'H': A.state = S_HINT; break;
    case '?': A.state = S_HELP; break;
    default:
        if (k >= '0' && k <= '9') {
            digit_key(k - '0');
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
        else if (k == 'm' || k == 'M') {
            snd_set_mute(!snd_muted());
            save_progress();
            snd_play(SND_STAR_1);
        } else if (k == K_ESC)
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
        if ((k == 'h' || k == 'H') && A.world.status != ST_WIN) {
            enter_edit();
            A.state = S_HINT;
            break;
        }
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
    case S_HINT:
        A.state = k == 'k' || k == 'K' ? S_HELP : S_EDIT;
        break;
    case S_FINISH:
        A.pick = A.level;
        A.state = S_TITLE;
        break;
    }
}

/* ---- update ---- */

#define STAR_FIRST 14 /* frames after the win before the first star */
#define STAR_STEP 13  /* frames between stars */

/* The sound of the move Pip just made, or of how it went wrong. */
static void step_sound(void)
{
    const World *w = &A.world;

    if (w->status == ST_FAIL) {
        switch (w->fail) {
        case FAIL_PIT: snd_play(SND_PIT_FALL); break;
        case FAIL_FIRE: snd_play(SND_FIRE_OUCH); break;
        case FAIL_GUARD: snd_play(SND_GUARD_CAUGHT); break;
        case FAIL_GHOST: snd_play(SND_GHOST_CATCH); break;
        default: snd_play(SND_BONK); break;
        }
        return;
    }
    switch (w->act) {
    case OP_FORWARD: snd_play(SND_STEP); break;
    case OP_JUMP: snd_play(SND_JUMP); break;
    case OP_DUCK: snd_play(SND_DUCK); break;
    case OP_ATTACK: {
        char hit = w->cell[w->hero + 1];
        snd_play(!w->swing_hit ? SND_SWING_MISS : hit == 'g' ? SND_GUARD_DOWN
                 : hit == 'c' ? SND_CRATE_SMASH : SND_ATTACK_HIT);
        break;
    }
    default: break;
    }
}

void app_update(void)
{
    A.frame++;
    if (A.msg_timer > 0)
        A.msg_timer--;
    /* a tune on the title and while the code runs; quiet for thinking */
    snd_music(A.state == S_TITLE || A.state == S_INTRO || A.state == S_FINISH
                  ? SND_MUSIC_TITLE
              : A.state == S_RUN && !A.out_of_code ? SND_MUSIC_RUNNING : -1);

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
            snd_play(SND_GHOST_CATCH);
        }
    } else if (A.state == S_RUN) {
        if (A.anim > 0 && A.anim < TICK_FRAMES) {
            A.anim++; /* still showing the current move */
            if (A.anim == TICK_FRAMES - 2 && A.world.act == OP_JUMP &&
                A.world.status != ST_FAIL)
                snd_play(SND_LAND);
        } else if (A.anim && A.world.status != ST_RUNNING) {
            A.state = S_DONE;
            A.done_anim = 0;
            if (A.world.status == ST_WIN) {
                snd_play(SND_DOOR_OPEN);
                A.won_stars = stars_for(def(), prog_lines(prog()));
                if (A.won_stars > A.stars[A.level])
                    A.stars[A.level] = A.won_stars;
                if (A.level + 1 > A.unlocked && A.level + 1 < g_level_count)
                    A.unlocked = A.level + 1;
                save_progress();
            }
        } else {
            int act = runner_next(&A.runner, &A.world);
            if (act < 0) {
                int ox = (SW - A.world.w * TILE) / 2;
                double offscreen = -(ox + TILE) / (double)TILE;
                A.out_of_code = 1;
                snd_play(SND_GHOST_COMING);
                A.world.act = -1;
                A.anim = 0;
                A.ghost_x = A.world.has_ghost && A.world.ghost > offscreen
                                ? A.world.ghost
                                : offscreen;
                return;
            }
            world_step(&A.world, act);
            step_sound();
            A.hot_line = A.runner.cur;
            A.anim = 1;
        }
    } else if (A.state == S_DONE) {
        A.done_anim++;
        if (A.world.status == ST_WIN) { /* each star rings higher */
            int i = (A.done_anim - STAR_FIRST) / STAR_STEP;
            if (A.done_anim >= STAR_FIRST && i < A.won_stars &&
                (A.done_anim - STAR_FIRST) % STAR_STEP == 0) {
                snd_play(SND_STAR_1 + i);
                if (i == 2)
                    snd_play(SND_STAR_SPARKS);
            }
        }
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

static void draw_crate(int x, int flash, int broken)
{
    uint16_t wood = RGB(176, 124, 66), dark = RGB(112, 74, 40),
             lite = RGB(214, 166, 100);

    if (broken) {
        gfx_rect(x + 1, FLOOR_Y - 2, 6, 2, dark);
        gfx_rect(x + 9, FLOOR_Y - 3, 5, 3, wood);
        gfx_rect(x + 5, FLOOR_Y - 4, 3, 2, lite);
        return;
    }
    if (flash)
        wood = dark = lite = C_WHITE;
    gfx_rect(x + 1, FLOOR_Y - 14, 14, 14, wood);
    gfx_rect(x + 1, FLOOR_Y - 14, 14, 2, dark);
    gfx_rect(x + 1, FLOOR_Y - 2, 14, 2, dark);
    gfx_rect(x + 1, FLOOR_Y - 14, 2, 14, dark);
    gfx_rect(x + 13, FLOOR_Y - 14, 2, 14, dark);
    for (int i = 0; i < 10; i++) /* cross plank */
        gfx_rect(x + 3 + i, FLOOR_Y - 12 + i, 2, 1, lite);
}

/* A thick wooden beam at head height: duck under it. */
static void draw_beam(int x)
{
    const uint16_t wood = RGB(150, 100, 56), dark = RGB(96, 62, 34),
                   iron = RGB(96, 98, 116);

    gfx_rect(x + 2, 0, 2, 38, iron);
    gfx_rect(x + 12, 0, 2, 38, iron);
    gfx_rect(x - 1, 38, TILE + 2, 15, wood);
    gfx_rect(x - 1, 38, TILE + 2, 2, RGB(190, 138, 84));
    gfx_rect(x - 1, 51, TILE + 2, 2, dark);
    gfx_rect(x + 3, 44, 6, 1, dark);
    gfx_rect(x + 8, 47, 5, 1, dark);
}

static void draw_fire(int x, int f)
{
    static const int tall[2][5] = { { 6, 11, 8, 12, 5 }, { 9, 7, 12, 8, 7 } };
    const int *h = tall[(f / 4) & 1];

    gfx_rect(x + 1, FLOOR_Y, 14, 3, RGB(40, 30, 30));
    for (int i = 0; i < 5; i++) {
        gfx_rect(x + 1 + i * 3, FLOOR_Y - h[i], 3, h[i], RGB(235, 90, 40));
        gfx_rect(x + 1 + i * 3, FLOOR_Y - h[i] * 2 / 3, 3, h[i] * 2 / 3, C_ORANGE);
        gfx_rect(x + 2 + i * 3, FLOOR_Y - h[i] / 3, 1, h[i] / 3, C_YELLOW);
    }
}

static const char *const star_big[] = {
    "......#......", "......#......", ".....###.....", ".....###.....",
    "#############", ".###########.", "..#########..", "...#######...",
    "...#######...", "..####.####..", "..###...###..", ".##.......##.", 0,
};
static const char *const star_small[] = {
    "...#...", "...#...", "#######", ".#####.", "..###..", ".##.##.",
    ".#...#.", 0,
};

/* Draws a star centred on cx, cy. */
static void draw_star(const char *const *rows, int cx, int cy, int scale,
                      uint16_t c)
{
    int w = (int)strlen(rows[0]), h = 0;
    while (rows[h])
        h++;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++)
            if (rows[y][x] == '#')
                gfx_rect(cx - w * scale / 2 + x * scale,
                         cy - h * scale / 2 + y * scale, scale, scale, c);
}

/* After a win the code panel makes way for the three stars. They count
 * up one by one and the last one earned throws sparks. */
static void draw_win_stars(void)
{
    const uint16_t empty = RGB(58, 60, 92);
    const int cy = PROG_Y + 24;
    int n = A.won_stars, t = A.done_anim;
    int last_at = STAR_FIRST + (n - 1) * STAR_STEP;

    gfx_rect(0, PROG_Y, SW, SH - PROG_Y, C_PANEL);
    for (int i = 0; i < 3; i++) {
        int cx = SW / 2 + (i - 1) * 56, age = t - (STAR_FIRST + i * STAR_STEP);
        if (i < n && age >= 0)
            draw_star(star_big, cx, cy - (age < 3 ? 2 : 0), 3,
                      age < 3 ? C_WHITE : C_YELLOW);
        else
            draw_star(star_big, cx, cy, 3, empty);
    }
    if (t >= last_at) {
        int cx = SW / 2 + (n - 2) * 56, age = t - last_at;
        char buf[56];

        snprintf(buf, sizeof buf, "%d OF 3 STARS", n);
        gfx_text_center(SW / 2, PROG_Y + 48, buf, n == 3 ? C_YELLOW : C_TEXT, 1);
        if (n < 3 && age > 2 * STAR_STEP) {
            snprintf(buf, sizeof buf, "FOR 3 STARS USE %d LINES.   ESC: TRY AGAIN",
                     def()->par);
            gfx_text_center(SW / 2, PROG_Y + 60, buf, C_DIM, 1);
        }
        if (age < 26) { /* the burst */
            for (int k = 0; k < 14; k++) {
                double a = k * 0.4488 + 0.2, r = 14.0 + age * 2.2;
                int px = cx + (int)(cos(a) * r), py = cy + (int)(sin(a) * r * 0.75);
                int size = age < 9 ? 3 : age < 18 ? 2 : 1;
                if (py >= PROG_Y)
                    gfx_rect(px, py, size, size,
                             (k + age / 3) & 1 ? C_WHITE : C_YELLOW);
            }
        } else if ((age / 5) % 4 == 0) { /* then a slow twinkle */
            int k = (age / 20) % 4;
            int px = cx + (k & 1 ? 20 : -21), py = cy + (k & 2 ? 14 : -16);
            gfx_rect(px - 2, py, 5, 1, C_WHITE);
            gfx_rect(px, py - 2, 1, 5, C_WHITE);
        }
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
        else if (c == 'C' || c == 'c')
            draw_crate(x,
                       running && w->swing_hit && A.anim < 5 &&
                           i == w->hero + 1,
                       c == 'c');
        else if (c == 'b')
            draw_beam(x);
        else if (c == 'f')
            draw_fire(x, A.frame);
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
        if (here == 'v' || here == 'b')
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
            } else if (w->fail == FAIL_FIRE) {
                /* hopping about with hot feet */
                pose = P_SCARED;
                fy -= 3 + ((A.frame / 3) & 1) * 4;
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
            snprintf(buf, sizeof buf, "LEVEL CLEAR WITH %d LINES!",
                     prog_lines(prog()));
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
    snprintf(buf, sizeof buf, "%d-%d %s", A.level / WORLD_SIZE + 1,
             A.level % WORLD_SIZE + 1, def()->name);
    gfx_text(4, STATUS_Y + 2, buf, C_TEXT, 1);
    if (A.state == S_RUN && A.world.has_ghost) {
        snprintf(buf, sizeof buf, "GHOST %d BEHIND",
                 A.world.hero - A.world.ghost);
        gfx_text(SW - 4 - gfx_textw(buf, 1), STATUS_Y + 2, buf, C_CYAN, 1);
    } else {
        /* "LINES 5", then three little stars and the count that earns them */
        int n = prog_lines(prog()), x;
        snprintf(buf, sizeof buf, "= %d", def()->par);
        x = SW - 4 - gfx_textw(buf, 1);
        gfx_text(x, STATUS_Y + 2, buf, C_DIM, 1);
        for (int i = 0; i < 3; i++)
            draw_star(star_small, x - 7 - i * 8, STATUS_Y + 5, 1, C_YELLOW);
        snprintf(buf, sizeof buf, "LINES %d", n);
        gfx_text(x - 36 - gfx_textw(buf, 1), STATUS_Y + 2, buf,
                 n <= def()->par ? C_TEXT : C_DIM, 1);
    }
}

static uint16_t op_color(int op)
{
    if (op == OP_REPEAT)
        return C_ORANGE;
    if (op == OP_IF)
        return C_PINK;
    return C_TEXT;
}

#define BLOCK_IN 8 /* how far the lines inside a bracket are pushed right */

static void draw_program(void)
{
    const Program *p = prog();
    int block[MAX_LINES];
    int live = A.state == S_RUN || A.state == S_DONE;

    gfx_rect(0, PROG_Y, SW, HINT_Y - PROG_Y, C_PANEL);
    prog_blocks(p, block);
    for (int i = 0; i < p->n; i++) {
        char buf[20];
        int op = p->lines[i].op;
        int x = (i / ROWS) * COL_W + 3, y = PROG_Y + (i % ROWS) * ROW_H;
        int in = block[i] >= 0 && op != OP_REPEAT ? BLOCK_IN : 0;
        uint16_t c = op_color(op);

        line_text(&p->lines[i], buf);
        if (live && i == A.hot_line) {
            int bad = A.state == S_DONE && A.world.status == ST_FAIL;
            gfx_rect(x + in - 2, y, COL_W - in + 1, ROW_H - 1,
                     bad ? RGB(150, 40, 46) : RGB(190, 150, 30));
            c = bad ? C_WHITE : C_BLACK;
        } else if (i == A.err_line) {
            gfx_rect(x + in - 2, y, COL_W - in + 1, ROW_H - 1, RGB(150, 40, 46));
            c = C_WHITE;
        } else if (i == A.if_line && A.state == S_EDIT) {
            gfx_rect(x + in - 2, y, COL_W - in + 1, ROW_H - 1, RGB(92, 44, 80));
            c = C_WHITE;
        }
        if (op != OP_END)
            gfx_text(x + in, y + 1, buf, c, 1);

        /* the bracket that holds a REPEAT's lines */
        if (op == OP_REPEAT) {
            int n = p->lines[i].arg, dx = x + gfx_textw(buf, 1) + 5;
            int done = live ? A.runner.iter[i] : 0;
            gfx_rect(x + 1, y + 8, 2, 2, C_ORANGE);
            for (int k = 0; k < n; k++) /* one dot per round, lit as they run */
                gfx_rect(dx + k * 5, y + 2, 3, 4,
                         k < done ? C_YELLOW
                                  : live ? RGB(96, 62, 34) : RGB(170, 104, 44));
        } else if (op == OP_END) {
            gfx_rect(x + 1, y, 2, 4, C_ORANGE);
            gfx_rect(x + 1, y + 3, 9, 2, C_ORANGE);
        } else if (block[i] >= 0) {
            gfx_rect(x + 1, y, 2, ROW_H, C_ORANGE);
        }
    }
    if (A.state == S_EDIT) {
        if (p->n == 0) {
            gfx_text(14, PROG_Y + 1, "YOUR CODE GOES HERE.", C_DIM, 1);
            gfx_text(14, PROG_Y + 11, "PRESS A KEY BELOW TO ADD A COMMAND.",
                     C_DIM, 1);
        }
        if (((A.frame / 8) & 1) && A.if_line < 0) {
            /* cursor: where the next command will be inserted */
            int i = A.cursor < MAX_LINES ? A.cursor : MAX_LINES - 1;
            int in = block_at_cursor() >= 0 ? BLOCK_IN - 2 : 0;
            int x = (i / ROWS) * COL_W + 1 + in,
                y = PROG_Y + (i % ROWS) * ROW_H;
            if (A.cursor >= MAX_LINES)
                y += ROW_H;
            gfx_rect(x, y - 1, COL_W - 4 - in, 1, C_YELLOW);
            gfx_rect(x, y - 2, 2, 3, C_YELLOW);
        }
    }
}

static const struct { char key; const char *word; const char *what; } key_info[] = {
    { 'F', "FORWARD", "WALK 1 TILE" },
    { 'J', "JUMP", "LEAP 2 TILES" },
    { 'D', "DUCK", "SLIDE UNDER" },
    { 'A', "ATTACK", "HIT WHAT IS NEXT" },
    { 'R', "REPEAT", "DO IT AGAIN" },
    { 'I', "IF", "ONLY IF PIP SEES IT" },
};
#define N_KEYS ((int)(sizeof key_info / sizeof key_info[0]))

static int keycap(int x, int y, const char *label, uint16_t bg)
{
    int w = gfx_textw(label, 1) + 4;
    gfx_rect(x, y, w, 9, bg);
    gfx_text(x + 2, y + 1, label, C_BLACK, 1);
    return x + w;
}

/* A key and its word. The key's own letter is not printed twice. */
static int key_word(int x, int y, char key, const char *word)
{
    char cap[2] = { key, 0 };
    x = keycap(x, y, cap, C_YELLOW) + 2;
    if (word[0] == key)
        word++;
    else
        x += 2;
    gfx_text(x, y + 1, word, C_TEXT, 1);
    return x + gfx_textw(word, 1) + 6;
}

static void draw_hints(void)
{
    int x = 2, y = HINT_Y;
    const char *keys = def()->keys;
    int in_block = A.state == S_EDIT && block_at_cursor() >= 0;
    int wide = 0;

    gfx_rect(0, HINT_Y - 1, SW, SH - HINT_Y + 1, RGB(44, 46, 74));
    if (A.state == S_RUN) {
        gfx_text(4, y + 1, "RUNNING YOUR CODE...   ESC: STOP", C_DIM, 1);
        return;
    }
    if (A.state == S_DONE) {
        x = keycap(x, y, "H", C_CYAN) + 3;
        gfx_text(x, y + 1, "HINT", C_TEXT, 1);
        return;
    }
    if (A.if_line >= 0) { /* filling in an IF */
        int cond = IF_COND(prog()->lines[A.if_line].arg);
        if (cond >= DG_COUNT) {
            gfx_text(x + 2, y + 1, "IF WHAT?", C_PINK, 1);
            x += gfx_textw("IF WHAT?", 1) + 10;
            for (int d = 0; d < DG_COUNT; d++)
                if (level_has(d))
                    x = key_word(x, y, g_dangers[d].key, g_dangers[d].name);
        } else {
            gfx_text(x + 2, y + 1, "THEN DO?", C_PINK, 1);
            x += gfx_textw("THEN DO?", 1) + 10;
            for (int i = 0; i < 4; i++)
                if (strchr(keys, key_info[i].key))
                    x = key_word(x, y, key_info[i].key, key_info[i].word);
        }
        return;
    }
    for (int i = 0; i < N_KEYS; i++) /* do the full words fit? */
        if (strchr(keys, key_info[i].key))
            wide += 18 + 6 * ((int)strlen(key_info[i].word) - 1);
    for (int i = 0; i < N_KEYS; i++) {
        if (!strchr(keys, key_info[i].key))
            continue;
        if (wide > 222 && !in_block) { /* just the keys */
            char cap[2] = { key_info[i].key, 0 };
            x = keycap(x, y, cap, C_YELLOW) + 3;
        } else if (in_block) { /* short keys make room for the SPACE hint */
            char cap[2] = { key_info[i].key, 0 };
            if (key_info[i].key != 'R')
                x = keycap(x, y, cap, C_YELLOW) + 3;
        } else {
            x = key_word(x, y, key_info[i].key, key_info[i].word);
        }
    }
    if (in_block) {
        x = keycap(x + 4, y, "SPACE", C_ORANGE) + 3;
        gfx_text(x, y + 1, "DONE REPEATING", C_TEXT, 1);
    }
    x = SW - 2 - (gfx_textw("ENTER", 1) + 4) - 3 - gfx_textw("RUN", 1);
    if (!in_block) {
        int hx = keycap(x - 43, y, "H", C_CYAN) + 3;
        gfx_text(hx, y + 1, "HINT", C_TEXT, 1);
    }
    x = keycap(x, y, "ENTER", C_GREEN) + 3;
    gfx_text(x, y + 1, "RUN", C_TEXT, 1);
}

static void draw_help(void)
{
    static const char *const edit[][2] = {
        { "ENTER", "RUN THE CODE" },  { "DEL", "ERASE A LINE" },
        { "ARROWS", "MOVE CURSOR" },   { "FN", "+ F Z X C = ARROWS" },
        { "1-9", "HOW MANY REPEATS" }, { "SPACE", "FINISH A REPEAT" },
        { "H", "HINT" },               { "ESC", "LEVEL MENU" },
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
        gfx_text(70, y + 1, have ? key_info[i].what : "LOCKED", C_DIM, 1);
        y += 12;
    }
    gfx_text(6, y + 6, "JUMP: PITS, FIRE", C_DIM, 1);
    gfx_text(6, y + 16, "DUCK: BLADES, BEAMS", C_DIM, 1);
    gfx_text(6, y + 26, "ATTACK: GUARDS, CRATES", C_DIM, 1);
    y = 16;
    for (unsigned i = 0; i < sizeof edit / sizeof edit[0]; i++) {
        int x = keycap(176, y, edit[i][0], C_CYAN);
        gfx_text(x + 4, y + 1, edit[i][1], C_TEXT, 1);
        y += 12;
    }
    gfx_text(176, 118, "FEWER LINES EARN", C_DIM, 1);
    gfx_text(176, 128, "MORE STARS.", C_DIM, 1);
    gfx_text_center(SW / 2, 158, "PRESS ANY KEY TO GO BACK", C_GREEN, 1);
}

static const char *const world_names[] = {
    "ONE STEP AT A TIME", "PICK THE RIGHT MOVE", "PLAN AHEAD",
    "DO IT AGAIN",        "FIND THE PATTERN",    "LOOK, THEN DECIDE",
};

static void draw_title(void)
{
    char buf[64];
    int world = A.pick / WORLD_SIZE, total = 0, x;

    for (int i = 0; i < g_level_count; i++)
        total += A.stars[i];

    gfx_clear(RGB(22, 24, 42));
    gfx_text_center(SW / 2, 8, "DUNGEON CODER", C_YELLOW, 3);
    gfx_text_center(SW / 2, 35, "WRITE THE CODE. ESCAPE THE DUNGEON.", C_TEXT,
                    1);
    gfx_rect(0, 80, SW, 2, RGB(138, 132, 152));
    gfx_rect(0, 82, SW, 8, RGB(92, 86, 106));
    draw_ghost(84, 80, A.frame, 0);
    draw_hero(150, 80, P_RUN, (A.frame / 5) & 1, 0);
    draw_guard(236, 80, 1, 0, 0);

    snprintf(buf, sizeof buf, "WORLD %d: %s", world + 1,
             world < (int)(sizeof world_names / sizeof world_names[0])
                 ? world_names[world] : "");
    gfx_text_center(SW / 2, 97, buf, C_CYAN, 1);
    snprintf(buf, sizeof buf, "%sLEVEL %d: %s%s", A.pick > 0 ? "< " : "  ",
             A.pick % WORLD_SIZE + 1, g_levels[A.pick].name,
             A.pick < A.unlocked ? " >" : "  ");
    gfx_text_center(SW / 2, 110, buf, C_WHITE, 1);
    for (int i = 0; i < 3; i++)
        draw_star(star_small, SW / 2 + (i - 1) * 10, 126, 1,
                  i < A.stars[A.pick] ? C_YELLOW : RGB(64, 66, 98));
    gfx_text_center(SW / 2, 137, "ENTER: PLAY", C_GREEN, 1);
    gfx_text(4, 157, snd_muted() ? "LEFT, RIGHT: LEVEL  M: SOUND OFF  ESC: QUIT"
                                 : "LEFT, RIGHT: LEVEL  M: SOUND ON  ESC: QUIT",
             C_DIM, 1);
    snprintf(buf, sizeof buf, "%d/%d", total, g_level_count * 3);
    x = SW - 4 - gfx_textw(buf, 1);
    gfx_text(x, 157, buf, C_YELLOW, 1);
    draw_star(star_small, x - 7, 160, 1, C_YELLOW);
}

static void draw_intro(void)
{
    char buf[32];
    const LevelDef *d = def();

    draw_scene();
    gfx_rect(0, SCENE_H, SW, SH - SCENE_H, C_PANEL);
    snprintf(buf, sizeof buf, "LEVEL %d-%d", A.level / WORLD_SIZE + 1,
             A.level % WORLD_SIZE + 1);
    gfx_text(8, 94, buf, C_DIM, 1);
    gfx_text(8 + gfx_textw(buf, 1) + 10, 94, d->name, C_YELLOW, 1);
    for (int i = 0; i < 3; i++)
        gfx_text(8, 110 + i * 12, d->text[i], C_TEXT, 1);
    if ((A.frame / 12) & 1)
        gfx_text(8, 156, "PRESS ANY KEY TO START CODING", C_GREEN, 1);
}

/* Hints grow with effort: none before a first try, a question after
 * that, and close to a walkthrough after several tries. */
static void draw_hint(void)
{
    static const char *const first[4] = {
        "HAVE A GO FIRST!", "WRITE SOME CODE AND PRESS ENTER.",
        "WATCH WHAT PIP DOES. IF HE GETS STUCK,", "COME BACK HERE FOR A HINT.",
    };
    int tries = A.tries[A.level];
    int strong = tries >= STRONG_HINT_TRIES;
    const char *const *text = !tries ? first : g_hints[A.level][strong];

    draw_scene();
    gfx_rect(0, SCENE_H, SW, SH - SCENE_H, C_PANEL);
    gfx_rect(0, SCENE_H, SW, 11, RGB(30, 78, 96));
    gfx_text(8, SCENE_H + 2, !tries ? "TRY IT FIRST" : strong ? "BIG HINT" : "HINT",
             C_WHITE, 1);
    for (int i = 0; i < 4; i++)
        gfx_text(8, 104 + i * 11, text[i], i == 0 && !tries ? C_YELLOW : C_TEXT, 1);
    if (tries && !strong)
        gfx_text(8, 149, "STILL STUCK AFTER A FEW MORE TRIES? ASK AGAIN.",
                 C_DIM, 1);
    gfx_text(8, 160, "ANY KEY: BACK", C_GREEN, 1);
    gfx_text(SW - 8 - gfx_textw("K: ALL THE KEYS", 1), 160, "K: ALL THE KEYS",
             C_DIM, 1);
}

static void draw_finish(void)
{
    char buf[40];
    int total = 0;

    for (int i = 0; i < g_level_count; i++)
        total += A.stars[i];
    gfx_clear(RGB(22, 24, 42));
    gfx_text_center(SW / 2, 20, "YOU ESCAPED!", C_YELLOW, 3);
    draw_hero(SW / 2, 92 - ((A.frame / 6) & 1) * 3, P_CHEER, 0, 0);
    gfx_text_center(SW / 2, 104, "PIP IS FREE, AND YOU CAN CODE:", C_TEXT, 1);
    gfx_text_center(SW / 2, 116, "STEPS, LOOPS AND IFS.", C_CYAN, 1);
    snprintf(buf, sizeof buf, "YOU HAVE %d OF %d STARS.", total,
             g_level_count * 3);
    gfx_text_center(SW / 2, 132, buf, C_YELLOW, 1);
    gfx_text_center(SW / 2, 152, "PRESS ANY KEY", C_GREEN, 1);
}


/* Colour bars plus the screen format, to check the display is driven
 * correctly (run with: dungeoncoder --test). */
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
    case S_HINT: draw_hint(); break;
    case S_FINISH: draw_finish(); break;
    default:
        draw_scene();
        draw_status();
        if (A.state == S_DONE && A.world.status == ST_WIN) {
            draw_win_stars();
        } else {
            draw_program();
            draw_hints();
        }
        break;
    }
}

void app_init(int test_screen)
{
    memset(&A, 0, sizeof A);
    A.running = 1;
    A.err_line = A.if_line = -1;
    A.seed = 12345u;
    load_progress();
    A.pick = A.unlocked;
    A.state = test_screen ? S_TEST : S_TITLE;
    snd_init();
}

int app_running(void) { return A.running; }
