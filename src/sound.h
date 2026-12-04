/* Sound: every effect and tune is made at start-up from three 8-bit style
 * voices (pulse, triangle, noise), then mixed here. The platform asks for
 * samples with snd_mix and sends them to the speaker. */
#ifndef SOUND_H
#define SOUND_H

#include <stdint.h>

#define SND_RATE 22050 /* samples a second, one channel, 16 bits */

enum {
    /* writing code */
    SND_KEY_FORWARD, SND_KEY_JUMP, SND_KEY_DUCK, SND_KEY_ATTACK, SND_ERASE,
    SND_REPEAT_OPEN, SND_REPEAT_CLOSE, SND_IF_BUILT, SND_CANT, SND_RUN_GO,
    /* Pip moves */
    SND_STEP, SND_JUMP, SND_LAND, SND_DUCK, SND_SWING_MISS, SND_ATTACK_HIT,
    SND_GUARD_DOWN, SND_CRATE_SMASH,
    /* going wrong */
    SND_PIT_FALL, SND_BONK, SND_FIRE_OUCH, SND_GUARD_CAUGHT, SND_GHOST_COMING,
    SND_GHOST_CATCH,
    /* winning */
    SND_DOOR_OPEN, SND_STAR_1, SND_STAR_2, SND_STAR_3, SND_STAR_SPARKS,
    /* tunes, which loop */
    SND_MUSIC_TITLE, SND_MUSIC_RUNNING,
    SND_COUNT
};

void snd_init(void);
void snd_play(int id);          /* an effect, once */
void snd_music(int id);         /* loop this tune; -1 for none */
void snd_set_mute(int mute);
int snd_muted(void);
void snd_mix(int16_t *out, int n); /* the next n samples */

#endif
