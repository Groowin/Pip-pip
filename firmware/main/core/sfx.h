// SPDX-License-Identifier: MIT
// Tiny synthesizer for Bota's chirps, jingles and alarms: no audio files needed. Pure C.
#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    SFX_NONE = 0,
    SFX_TAP,          /* UI click */
    SFX_POKE,         /* boop */
    SFX_GIGGLE,
    SFX_HAPPY,
    SFX_SAD,
    SFX_LOVE,
    SFX_SURPRISE,
    SFX_DIZZY,
    SFX_ANGRY,
    SFX_EAT,
    SFX_CLEAN,
    SFX_MEDICINE,
    SFX_SLEEP,
    SFX_WAKE,
    SFX_ALERT,        /* "look at me!" for needs */
    SFX_HATCH,
    SFX_EVOLVE,
    SFX_COIN,
    SFX_WIN,
    SFX_LOSE,
    SFX_SIMON_0,      /* four tones of the memory game */
    SFX_SIMON_1,
    SFX_SIMON_2,
    SFX_SIMON_3,
    SFX_TIMER_DONE,
    SFX_ALARM,
    SFX_REMINDER,
    SFX_LISTEN_START,
    SFX_LISTEN_STOP,
    SFX_ERROR,
    SFX_BREATH_IN,
    SFX_BREATH_OUT,
    SFX_COUNT,
} sfx_id_t;

typedef struct {
    sfx_id_t id;
    uint16_t note;       /* index in the sequence */
    uint32_t pos;        /* sample position inside the note */
    uint32_t len;        /* samples in the current note */
    uint32_t phase;      /* 16.16 phase accumulator */
    uint32_t rate;
    uint32_t noise;
} sfx_player_t;

void   sfx_start(sfx_player_t *p, sfx_id_t id, uint32_t sample_rate);
/* Renders up to n mono 16-bit samples. Returns how many were written; 0 = finished. */
size_t sfx_fill(sfx_player_t *p, int16_t *out, size_t n);
/* Total length in ms (for tests and UI timing). */
uint32_t sfx_duration_ms(sfx_id_t id);

#ifdef __cplusplus
}
#endif
