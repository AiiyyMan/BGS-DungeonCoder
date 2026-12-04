/* Desktop preview backend (SDL2), for trying the game on a PC or Mac.
 *   DUNGEONCODER_SCALE  window zoom (default 3) */
#include <SDL.h>
#include <stdlib.h>

#include "gfx.h"
#include "plat.h"
#include "sound.h"

static SDL_Window *win;
static SDL_Renderer *ren;
static SDL_Texture *tex;
static Uint32 next_frame;
static SDL_AudioDeviceID speaker;

static void fill_audio(void *user, Uint8 *stream, int len)
{
    (void)user;
    snd_mix((int16_t *)stream, len / 2);
}

int plat_init(void)
{
    const char *e = getenv("DUNGEONCODER_SCALE");
    int scale = e ? atoi(e) : 3;

    if (scale < 1)
        scale = 1;
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO)) {
        SDL_Log("SDL_Init: %s", SDL_GetError());
        return -1;
    }
    win = SDL_CreateWindow("Dungeon Coder", SDL_WINDOWPOS_CENTERED,
                           SDL_WINDOWPOS_CENTERED, SW * scale, SH * scale, 0);
    ren = win ? SDL_CreateRenderer(win, -1, 0) : NULL;
    tex = ren ? SDL_CreateTexture(ren, SDL_PIXELFORMAT_RGB565,
                                  SDL_TEXTUREACCESS_STREAMING, SW, SH)
              : NULL;
    if (!tex) {
        SDL_Log("SDL setup: %s", SDL_GetError());
        return -1;
    }
    {
        SDL_AudioSpec want;
        SDL_zero(want);
        want.freq = SND_RATE;
        want.format = AUDIO_S16SYS;
        want.channels = 1;
        want.samples = 512;
        want.callback = fill_audio;
        speaker = SDL_OpenAudioDevice(NULL, 0, &want, NULL, 0);
        if (speaker)
            SDL_PauseAudioDevice(speaker, 0);
    }
    next_frame = SDL_GetTicks();
    return 0;
}

void plat_shutdown(void)
{
    if (speaker)
        SDL_CloseAudioDevice(speaker);
    SDL_DestroyTexture(tex);
    SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(win);
    SDL_Quit();
}

void plat_present(const uint16_t *fb)
{
    SDL_UpdateTexture(tex, NULL, fb, SW * (int)sizeof(uint16_t));
    SDL_RenderClear(ren);
    SDL_RenderCopy(ren, tex, NULL, NULL);
    SDL_RenderPresent(ren);
}

int plat_poll(void)
{
    SDL_Event ev;

    while (SDL_PollEvent(&ev)) {
        SDL_Keycode k;
        if (ev.type == SDL_QUIT)
            return K_QUIT;
        if (ev.type != SDL_KEYDOWN)
            continue;
        k = ev.key.keysym.sym;
        switch (k) {
        case SDLK_RETURN: case SDLK_KP_ENTER: return K_ENTER;
        case SDLK_BACKSPACE: case SDLK_DELETE: return K_BACK;
        case SDLK_ESCAPE: case SDLK_BACKQUOTE: return K_ESC;
        case SDLK_UP: return K_UP;
        case SDLK_DOWN: return K_DOWN;
        case SDLK_LEFT: return K_LEFT;
        case SDLK_RIGHT: return K_RIGHT;
        default:
            if (k >= 'a' && k <= 'z')
                return k - 'a' + 'A';
            if ((k >= '0' && k <= '9') || k == ';' || k == '.' || k == ',' ||
                k == '/' || k == ' ')
                return k;
            break;
        }
    }
    return 0;
}

void plat_wait_frame(void)
{
    Uint32 now = SDL_GetTicks();

    next_frame += 33;
    if (now < next_frame)
        SDL_Delay(next_frame - now);
    else
        next_frame = now;
}

const char *plat_info(void) { return "SDL2 WINDOW, RGB565"; }
