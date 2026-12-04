#include "sound.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define SR SND_RATE
#define PI 3.14159265358979

enum { PULSE, TRI, NOISE };

/* ---- building sounds ---- */

/* Sounds are added into this scratch buffer, then copied out. */
#define SCRATCH (SR * 16)
static float *scratch;
static int scratch_end;

static uint32_t rng = 7;
static float coin(void)
{
    rng = rng * 1664525u + 1013904223u;
    return rng & 0x800000 ? 1.0f : -1.0f;
}

/* "A4", "C#5", "Bb2" to a frequency. */
static float hz(const char *n)
{
    static const int semis[] = { 9, 11, 0, 2, 4, 5, 7 }; /* A..G */
    int s = semis[n[0] - 'A'], i = 1;
    if (n[i] == '#') { s++; i++; }
    else if (n[i] == 'b') { s--; i++; }
    return 440.0f * powf(2.0f, (s - 9 + (atoi(n + i) - 4) * 12) / 12.0f);
}

/* One voice. Everything a sound here needs is a setting of this. */
typedef struct {
    int type;
    float f0, f1;   /* frequency glides from f0 to f1 */
    float curve;    /* 1 = even glide; other values bend it */
    float dur;      /* seconds */
    float p;        /* pulse: duty; noise: steps a second */
    float vol;
    float decay;    /* how fast it dies away; below 0 = not at all */
    float fade;     /* seconds of fade-out at the end */
    float fade_in;  /* seconds of fade-in at the start */
    float wob, wob_rate; /* wobble depth and speed, for the ghost */
} Voice;

/* Adds the voice at sample `at`; returns how many samples long it is. */
static int put(int at, Voice v)
{
    int n = (int)(v.dur * SR), fade_n = (int)(v.fade * SR);
    int hold = v.type == NOISE ? (int)(SR / v.p) : 1;
    double phase = 0;
    float held = 0;

    if (hold < 1)
        hold = 1;
    if (at + n > SCRATCH)
        n = SCRATCH - at;
    for (int i = 0; i < n; i++) {
        float t = (float)i / SR, x, f;
        float u = n > 1 ? (float)i / (n - 1) : 0;

        if (v.curve != 1.0f)
            u = powf(u, v.curve);
        f = v.f0 == v.f1 ? v.f0 : v.f0 * powf(v.f1 / v.f0, u);
        if (v.wob > 0)
            f *= 1 + v.wob * sinf(2 * (float)PI * v.wob_rate * t);
        phase += f / SR;
        phase -= floor(phase);
        if (v.type == PULSE) {
            x = phase < v.p ? 1.0f : -1.0f;
        } else if (v.type == TRI) {
            x = 4 * fabsf((float)phase - 0.5f) - 1;
            x = roundf(x * 7.5f) / 7.5f; /* 16 steps, like the old chip */
        } else {
            if (i % hold == 0)
                held = coin();
            x = held;
        }
        if (v.decay >= 0) {
            float a = t / 0.002f;
            x *= expf(-v.decay * t / v.dur) * (a < 1 ? a : 1);
        }
        if (fade_n && n > fade_n && i >= n - fade_n)
            x *= (float)(n - 1 - i) / fade_n;
        if (v.fade_in > 0 && t < v.fade_in)
            x *= t / v.fade_in;
        scratch[at + i] += x * v.vol;
    }
    if (at + n > scratch_end)
        scratch_end = at + n;
    return n;
}

static int cur; /* where the next part of a sequence goes */

static void rest(float d) { cur += (int)(d * SR); }

/* A plain beep: the workhorse. */
static void tone_hz(float f, float d, float duty, float vol, float decay)
{
    cur += put(cur, (Voice){ PULSE, f, f, 1, d, duty, vol, decay, .01f, 0, 0, 0 });
}
static void tone(const char *n, float d, float duty, float vol, float decay)
{
    tone_hz(hz(n), d, duty, vol, decay);
}
static void beep(const char *n, float d) { tone(n, d, .25f, .5f, 3); }

static int glide(int at, int type, float a, float b, float curve, float d,
                 float p, float vol, float decay, float fade)
{
    return put(at, (Voice){ type, a, b, curve, d, p, vol, decay, fade, 0, 0, 0 });
}
static int hiss(int at, float d, float rate, float vol, float decay, float fade)
{
    return put(at, (Voice){ NOISE, 1, 1, 1, d, rate, vol, decay, fade, 0, 0, 0 });
}

static struct { int16_t *data; int n; } sounds[SND_COUNT];

static void begin(void)
{
    memset(scratch, 0, (size_t)scratch_end * sizeof *scratch);
    scratch_end = 0;
    cur = 0;
}

/* Copies the scratch buffer out as sound `id`, loud but never clipping. */
static void keep(int id)
{
    float peak = 1e-9f, g;
    int n = scratch_end > cur ? scratch_end : cur;

    if (n > SCRATCH)
        n = SCRATCH;
    for (int i = 0; i < n; i++)
        if (fabsf(scratch[i]) > peak)
            peak = fabsf(scratch[i]);
    g = 0.95f / peak;
    if (g > 0.8f)
        g = 0.8f;
    sounds[id].data = malloc((size_t)n * sizeof(int16_t));
    sounds[id].n = sounds[id].data ? n : 0;
    for (int i = 0; i < sounds[id].n; i++)
        sounds[id].data[i] = (int16_t)(scratch[i] * g * 32767);
    if (scratch_end < n)
        scratch_end = n;
}

static void ding(int id, const char *n)
{
    begin();
    put(0, (Voice){ PULSE, hz(n), hz(n), 1, .16f, .125f, .4f, 4, .01f, 0, 0, 0 });
    put(0, (Voice){ PULSE, hz(n) * 2, hz(n) * 2, 1, .16f, .125f, .18f, 6, .01f, 0, 0, 0 });
    keep(id);
}

static void make_effects(void)
{
    /* writing code: each command has its own note */
    begin(); tone("C5", .05f, .5f, .35f, 5); keep(SND_KEY_FORWARD);
    begin(); tone("E5", .05f, .5f, .35f, 5); keep(SND_KEY_JUMP);
    begin(); tone("A4", .05f, .5f, .35f, 5); keep(SND_KEY_DUCK);
    begin(); tone("G5", .05f, .25f, .35f, 5); keep(SND_KEY_ATTACK);
    begin(); glide(0, PULSE, hz("E5"), hz("A4"), 1, .07f, .5f, .3f, 3, .01f);
    keep(SND_ERASE);
    begin(); tone("C5", .05f, .25f, .35f, 3); tone("G5", .08f, .25f, .35f, 3);
    keep(SND_REPEAT_OPEN);
    begin(); tone("G5", .05f, .25f, .35f, 3); tone("C5", .08f, .25f, .35f, 3);
    keep(SND_REPEAT_CLOSE);
    begin(); tone("E5", .04f, .125f, .35f, 3); tone("A5", .04f, .125f, .35f, 3);
    tone("E6", .08f, .125f, .35f, 3);
    keep(SND_IF_BUILT);
    begin(); tone("A3", .06f, .5f, .35f, 2); rest(.03f); tone("A3", .09f, .5f, .35f, 2);
    keep(SND_CANT);
    begin(); beep("C5", .06f); beep("E5", .06f); beep("G5", .06f);
    tone("C6", .14f, .25f, .5f, 4);
    keep(SND_RUN_GO);

    /* Pip moves: the sound goes the way the move goes */
    begin(); glide(0, TRI, 180, 90, 1, .05f, 0, .8f, 4, .01f); keep(SND_STEP);
    begin(); glide(0, PULSE, 220, 880, .7f, .22f, .25f, .45f, 1.5f, .01f);
    keep(SND_JUMP);
    begin(); glide(0, TRI, 160, 60, 1, .07f, 0, .9f, 4, .01f);
    hiss(0, .04f, 3000, .15f, 6, 0);
    keep(SND_LAND);
    begin(); glide(0, PULSE, 500, 170, 1, .14f, .125f, .4f, 2, .01f); keep(SND_DUCK);
    begin(); hiss(0, .10f, 9000, .3f, 3, .01f); keep(SND_SWING_MISS);
    begin(); cur += hiss(0, .06f, 9000, .3f, 2, .01f);
    hiss(cur, .10f, 2500, .5f, 6, 0);
    glide(cur, TRI, 220, 70, 1, .10f, 0, .9f, 4, 0);
    keep(SND_ATTACK_HIT);
    begin(); beep("E5", .06f); beep("C5", .06f); beep("G4", .06f);
    tone("C4", .16f, .25f, .5f, 4);
    keep(SND_GUARD_DOWN);
    begin(); hiss(0, .22f, 1800, .6f, 5, 0); hiss(0, .08f, 7000, .3f, 8, 0);
    rest(.05f); tone("G3", .05f, .5f, .3f, 6); tone("D3", .07f, .5f, .3f, 6);
    keep(SND_CRATE_SMASH);

    /* going wrong: funny, not scary */
    begin(); cur += glide(0, PULSE, 700, 110, 1.6f, .38f, .25f, .4f, -1, .01f);
    hiss(cur, .14f, 1500, .6f, 5, 0);
    glide(cur, TRI, 120, 45, 1, .14f, 0, 1, 3, 0);
    keep(SND_PIT_FALL);
    begin(); glide(0, TRI, 300, 110, 1, .16f, 0, 1, 3, 0);
    glide(0, PULSE, 300, 110, 1, .16f, .5f, .3f, 6, 0);
    hiss(0, .03f, 4000, .3f, 8, 0);
    keep(SND_BONK);
    begin(); hiss(0, .30f, 11000, .28f, 2.5f, 0);
    tone("A5", .06f, .125f, .4f, 3); tone("C6", .06f, .125f, .4f, 3);
    tone("E6", .12f, .125f, .4f, 3);
    keep(SND_FIRE_OUCH);
    begin(); tone("G4", .11f, .5f, .45f, 1.5f); tone("C#4", .26f, .5f, .45f, 1.5f);
    keep(SND_GUARD_CAUGHT);
    begin(); put(0, (Voice){ TRI, hz("E4"), hz("B4"), 1, .9f, 0, .9f, -1, .15f,
                             .25f, .05f, 6.5f });
    keep(SND_GHOST_COMING);
    begin();
    {
        static const char *const fall[] = { "B4", "Bb4", "G4", "F#4", "Eb4" };
        for (int i = 0; i < 5; i++)
            cur += put(cur, (Voice){ TRI, hz(fall[i]), hz(fall[i]), 1, .13f, 0, 1,
                                     -1, .01f, 0, .04f, 9 });
        put(cur, (Voice){ TRI, hz("D4"), hz("A3"), 1, .5f, 0, 1, 1.5f, .01f, 0,
                          .06f, 7 });
    }
    keep(SND_GHOST_CATCH);

    /* winning: each star rings higher than the last */
    begin(); beep("G4", .07f); beep("C5", .07f); beep("E5", .07f); beep("G5", .07f);
    tone("C6", .22f, .25f, .5f, 2.5f);
    keep(SND_DOOR_OPEN);
    ding(SND_STAR_1, "C6");
    ding(SND_STAR_2, "E6");
    ding(SND_STAR_3, "G6");
    begin();
    {
        static const char *const up[] = { "C6", "E6", "G6", "C7", "G6", "C7", "E7" };
        for (int i = 0; i < 7; i++)
            tone(up[i], .045f, .125f, .33f, 2);
        tone("G7", .25f, .125f, .3f, 5);
    }
    keep(SND_STAR_SPARKS);
}

/* ---- tunes ---- */

/* One line of a tune, written as "A4:2 C5:1 -:2": note and length in
 * steps; "-" is a rest. */
static void track(const char *notes, float step, int type, float duty, float vol,
                  float decay)
{
    int at = 0;
    while (*notes) {
        char name[8];
        int k = 0;
        float beats;

        while (*notes == ' ')
            notes++;
        if (!*notes)
            break;
        while (*notes && *notes != ':' && k < 7)
            name[k++] = *notes++;
        name[k] = 0;
        beats = (float)atof(notes + 1);
        while (*notes && *notes != ' ')
            notes++;
        if (name[0] != '-')
            put(at, (Voice){ type, hz(name), hz(name), 1, beats * step * .9f, duty,
                             vol, decay, .01f, 0, 0, 0 });
        at += (int)(beats * step * SR);
    }
    if (at > cur)
        cur = at;
}

/* k = kick, s = snare, h = hat, one letter a step. */
static void drums(const char *pattern, int repeats, float step)
{
    int at = 0, len = (int)strlen(pattern);
    for (int i = 0; i < len * repeats; i++, at += (int)(step * SR)) {
        char c = pattern[i % len];
        if (c == 'k')
            glide(at, TRI, 150, 50, 1, .08f, 0, .9f, 4, 0);
        else if (c == 's')
            hiss(at, .09f, 5000, .32f, 5, 0);
        else if (c == 'h')
            hiss(at, .03f, 11000, .14f, 6, 0);
    }
}

/* A bass line: for each root note, one bar of the pattern (semitones up). */
static void bass(const char *const *roots, int n, const int *pattern, float step,
                 float decay)
{
    int at = 0;
    for (int r = 0; r < n; r++)
        for (int i = 0; i < 8; i++, at += (int)(step * SR)) {
            float f = hz(roots[r]) * powf(2.0f, pattern[i] / 12.0f);
            put(at, (Voice){ TRI, f, f, 1, step * .9f, 0, .55f, decay, .01f, 0, 0,
                             0 });
        }
}

static void make_music(void)
{
    float e;

    /* Title: adventurous, A minor, 140 beats a minute, 8 bars */
    e = 60.0f / 140 / 2;
    begin();
    track("A4:2 C5:1 E5:2 A5:1 G5:1 E5:1 "
          "F5:2 E5:1 C5:2 A4:1 C5:2 "
          "D5:2 G5:1 B5:2 A5:1 G5:1 D5:1 "
          "E5:3 G#5:1 B5:2 E5:2 "
          "A5:2 E5:1 C6:2 B5:1 A5:1 E5:1 "
          "F5:2 A5:1 C6:2 A5:1 F5:2 "
          "D5:1 F5:1 A5:2 G#5:1 E5:1 B4:2 "
          "A4:4 -:2 E5:1 G5:1",
          e, PULSE, .25f, .30f, 2.5f);
    {
        static const char *const chords[8][3] = {
            { "A3", "C4", "E4" }, { "F3", "A3", "C4" }, { "G3", "B3", "D4" },
            { "E3", "G#3", "B3" }, { "A3", "C4", "E4" }, { "F3", "A3", "C4" },
            { "D3", "F3", "A3" }, { "A3", "C4", "E4" } };
        static const char *const roots[] = { "A2", "F2", "G2", "E2",
                                             "A2", "F2", "D2", "A2" };
        static const int pattern[] = { 0, 0, 7, 0, 12, 0, 7, 0 };
        int at = 0;
        for (int c = 0; c < 8; c++)
            for (int i = 0; i < 16; i++, at += (int)(e * .5f * SR)) {
                float f = hz(chords[c][i % 3]);
                put(at, (Voice){ PULSE, f, f, 1, e * .45f, .125f, .09f, 4, .01f,
                                 0, 0, 0 });
            }
        bass(roots, 8, pattern, e, 1.5f);
    }
    drums("khshkhsh", 8, e);
    keep(SND_MUSIC_TITLE);

    /* Running the code: brisk, E minor, 132 beats a minute, 4 bars */
    e = 60.0f / 132 / 2;
    begin();
    track("E5:1 -:1 G5:1 E5:1 -:1 B4:1 D5:2 "
          "E5:1 -:1 G5:1 A5:1 -:1 G5:1 E5:2 "
          "C5:1 -:1 E5:1 G5:1 -:1 E5:1 C5:2 "
          "D5:1 -:1 F#5:1 A5:1 B5:1 A5:1 F#5:1 D5:1",
          e, PULSE, .25f, .26f, 3);
    {
        static const char *const roots[] = { "E2", "E2", "C2", "D2" };
        static const int pattern[] = { 0, 12, 0, 12, 0, 12, 7, 12 };
        bass(roots, 4, pattern, e, 2);
    }
    drums("khshkhshkhshkhss", 2, e);
    keep(SND_MUSIC_RUNNING);
}

/* ---- playing ---- */

#define VOICES 6
static struct { int id, pos; } playing[VOICES];
static int music = -1, music_pos, muted;

void snd_init(void)
{
    for (int i = 0; i < VOICES; i++)
        playing[i].id = -1;
    scratch = calloc(SCRATCH, sizeof *scratch);
    if (!scratch)
        return;
    scratch_end = SCRATCH;
    make_effects();
    make_music();
    free(scratch);
    scratch = 0;
}

void snd_play(int id)
{
    int slot = 0, most = -1;

    if (id < 0 || id >= SND_COUNT || !sounds[id].n)
        return;
    for (int i = 0; i < VOICES; i++) {
        if (playing[i].id < 0) {
            slot = i;
            break;
        }
        if (playing[i].pos > most) { /* else take over the oldest */
            most = playing[i].pos;
            slot = i;
        }
    }
    playing[slot].id = id;
    playing[slot].pos = 0;
}

void snd_music(int id)
{
    if (id == music)
        return;
    music = id >= 0 && id < SND_COUNT && sounds[id].n ? id : -1;
    music_pos = 0;
}

void snd_set_mute(int mute) { muted = mute; }
int snd_muted(void) { return muted; }

void snd_mix(int16_t *out, int n)
{
    for (int i = 0; i < n; i++) {
        int v = 0;

        if (music >= 0) {
            v += sounds[music].data[music_pos] * 3 / 10; /* under the effects */
            if (++music_pos >= sounds[music].n)
                music_pos = 0;
        }
        for (int k = 0; k < VOICES; k++)
            if (playing[k].id >= 0) {
                v += sounds[playing[k].id].data[playing[k].pos] * 7 / 10;
                if (++playing[k].pos >= sounds[playing[k].id].n)
                    playing[k].id = -1;
            }
        if (muted)
            v = 0;
        out[i] = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
    }
}
