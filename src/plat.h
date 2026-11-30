/* What the game needs from the machine it runs on. */
#ifndef PLAT_H
#define PLAT_H

#include <stdint.h>

enum {
    K_UP = 256,
    K_DOWN,
    K_LEFT,
    K_RIGHT,
    K_ENTER,
    K_BACK,
    K_ESC,
    K_QUIT
};

int plat_init(void);                    /* 0 on success */
void plat_shutdown(void);
void plat_present(const uint16_t *fb);  /* SW x SH, RGB565 */
int plat_poll(void);                    /* next key (ASCII or K_*), 0 if none */
void plat_wait_frame(void);             /* sleep to hold ~30 fps */

const char *plat_info(void);            /* one line about the screen */

#endif
