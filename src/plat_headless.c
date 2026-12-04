/* Test driver: plays a scripted list of keys and saves screenshots.
 *   DUNGEONCODER_SCRIPT  keys to press. Special characters:
 *                   $ Enter   < Delete   # Esc   _ wait 10 frames   @ screenshot
 *   DUNGEONCODER_OUT     directory for shot_NN.ppm files (default ".")
 *   DUNGEONCODER_WAV     file to record the game's sound into */
#include <stdio.h>
#include <stdlib.h>

#include "gfx.h"
#include "plat.h"
#include "sound.h"

static const char *script = "";
static int frame, wait_frames, want_shot, shots, sent_this_frame;
static FILE *wav;
static long wav_samples;

static void put32(FILE *f, long v)
{
    for (int i = 0; i < 4; i++)
        fputc((int)(v >> (8 * i)) & 255, f);
}

static void wav_header(void)
{
    rewind(wav);
    fputs("RIFF", wav); put32(wav, 36 + wav_samples * 2);
    fputs("WAVEfmt ", wav); put32(wav, 16);
    put32(wav, 1 | (1 << 16)); /* PCM, one channel */
    put32(wav, SND_RATE); put32(wav, SND_RATE * 2);
    put32(wav, 2 | (16 << 16));
    fputs("data", wav); put32(wav, wav_samples * 2);
}

int plat_init(void)
{
    const char *s = getenv("DUNGEONCODER_SCRIPT");
    if (s)
        script = s;
    s = getenv("DUNGEONCODER_WAV");
    if (s && (wav = fopen(s, "wb")) != NULL)
        wav_header();
    return 0;
}

void plat_shutdown(void)
{
    if (wav) {
        wav_header();
        fclose(wav);
    }
}

int plat_poll(void)
{
    if (sent_this_frame || wait_frames > 0 || want_shot)
        return 0;
    sent_this_frame = 1;
    for (;;) {
        char c = *script;
        if (!c)
            return K_QUIT;
        script++;
        switch (c) {
        case '$': return K_ENTER;
        case '<': return K_BACK;
        case '#': return K_ESC;
        case '_': wait_frames = 10; return 0;
        case '@': want_shot = 1; return 0;
        default: return c;
        }
    }
}

void plat_present(const uint16_t *fb)
{
    frame++;
    sent_this_frame = 0;
    if (wav) { /* one frame of sound: a thirtieth of a second */
        int16_t buf[SND_RATE / 30];
        snd_mix(buf, SND_RATE / 30);
        for (int i = 0; i < SND_RATE / 30; i++) {
            fputc(buf[i] & 255, wav);
            fputc((buf[i] >> 8) & 255, wav);
        }
        wav_samples += SND_RATE / 30;
    }
    if (wait_frames > 0)
        wait_frames--;
    if (want_shot) {
        char path[512];
        const char *dir = getenv("DUNGEONCODER_OUT");
        FILE *f;
        snprintf(path, sizeof path, "%s/shot_%02d.ppm", dir ? dir : ".",
                 shots++);
        f = fopen(path, "wb");
        if (f) {
            fprintf(f, "P6\n%d %d\n255\n", SW, SH);
            for (int i = 0; i < SW * SH; i++) {
                uint16_t p = fb[i];
                fputc((p >> 11) << 3, f);
                fputc(((p >> 5) & 63) << 2, f);
                fputc((p & 31) << 3, f);
            }
            fclose(f);
        }
        want_shot = 0;
    }
}

void plat_wait_frame(void) {}

const char *plat_info(void) { return "HEADLESS, RGB565"; }
