/* Test driver: plays a scripted list of keys and saves screenshots.
 *   DUNGEONCODER_SCRIPT  keys to press. Special characters:
 *                   $ Enter   < Delete   # Esc   _ wait 10 frames   @ screenshot
 *   DUNGEONCODER_OUT     directory for shot_NN.ppm files (default ".") */
#include <stdio.h>
#include <stdlib.h>

#include "gfx.h"
#include "plat.h"

static const char *script = "";
static int frame, wait_frames, want_shot, shots, sent_this_frame;

int plat_init(void)
{
    const char *s = getenv("DUNGEONCODER_SCRIPT");
    if (s)
        script = s;
    return 0;
}

void plat_shutdown(void) {}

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
