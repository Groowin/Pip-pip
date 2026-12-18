// SPDX-License-Identifier: MIT
// When the "Edith" voice engine may listen, and when a hands-free utterance ends. Pure C.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Inputs for the wake-word gate. battery < 0 means unknown (treated as fine). */
typedef struct {
    bool enabled, screen_on, audio_busy, recording, quiet_hours, charging;
    bool touching;   /* a finger is on the screen or a swipe is settling */
    int battery;
} wake_inputs_t;

/* True when the engine may run: switched on, nothing is playing or recording (so Edith's own voice
 * cannot wake it), nobody is touching the screen (the UI needs the CPU for a smooth swipe), not
 * quiet hours, and battery >= 20 % or charging. It needs no network: the
 * commands are recognised on the device. */
bool wake_gate(const wake_inputs_t *in);

/* End of a hands-free utterance. */
typedef struct {
    uint32_t start_ms, last_voice_ms;
    bool heard;
} vad_end_t;

void vad_end_start(vad_end_t *v, uint32_t now_ms);
/* Feed one frame's voice flag; true when listening should stop: silence_ms of quiet after speech
 * was heard, or max_ms after the start. */
bool vad_should_stop(vad_end_t *v, uint32_t now_ms, bool voice, uint32_t silence_ms, uint32_t max_ms);

#ifdef __cplusplus
}
#endif
