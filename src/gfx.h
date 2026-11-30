/* Tiny software renderer: everything is drawn into a 320x170 RGB565
 * buffer which the platform layer copies to the screen. */
#ifndef GFX_H
#define GFX_H

#include <stdint.h>

#define SW 320
#define SH 170

#define RGB(r, g, b) \
    ((uint16_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3)))

extern uint16_t g_fb[SW * SH];

void gfx_clip(int x0, int y0, int x1, int y1); /* x1,y1 exclusive */
void gfx_noclip(void);
void gfx_clear(uint16_t c);
void gfx_rect(int x, int y, int w, int h, uint16_t c);
void gfx_frame(int x, int y, int w, int h, uint16_t c);
void gfx_text(int x, int y, const char *s, uint16_t c, int scale);
int gfx_textw(const char *s, int scale);
void gfx_text_center(int cx, int y, const char *s, uint16_t c, int scale);

#endif
