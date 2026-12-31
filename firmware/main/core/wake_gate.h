// SPDX-License-Identifier: MIT
// When the "Edith" voice engine may listen, and when a question begins and ends. Pure C.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Inputs for the wake-word gate. battery < 0 means unknown (treated as fine). */
typedef struct {
    bool enabled, screen_on, audio_busy, recording, charging;
    bool touching;   /* a finger is on the screen or a swipe is settling */
    int battery;
} wake_inputs_t;

/* True when the engine may run: switched on, nothing is playing or recording (so Edith's own voice
 * cannot wake it), nobody is touching the screen (the UI needs the CPU for a smooth swipe),
 * and battery >= 20 % or charging. It needs no network: the
 * commands are recognised on the device. */
bool wake_gate(const wake_inputs_t *in);

/* When a question that nobody holds a button for begins and ends. It is fed the loudness of every 20 ms of
 * sound and compares it with the quiet of this very room, so a soft voice and a loud fan both work. */
#define VAD_FRAME_MS 20
#define VAD_SKIP_MS  240     /* the tail of our own beep */
#define VAD_WAIT_MS  6000    /* nobody spoke by then: nothing to send */
#define VAD_PAUSE_MS 1200    /* this much quiet after speech: the question is over */
#define VAD_MAX_MS   12000

typedef enum { VAD_WAIT = 0, VAD_TALK, VAD_DONE, VAD_NOTHING } vad_state_t;

typedef struct {
    vad_state_t state;
    uint16_t frames, quiet, win_n, loud;
    float voiced;            /* recent speech, in frames; a click fades away */
    float low, low_prev;     /* the quietest of this and of the last window */
} vad_t;

/* room: how loud the quiet of the room is, 0 when not known. */
void vad_start(vad_t *v, float room);
/* rms: of one frame, in 16-bit sample units. DONE and NOTHING stay. */
vad_state_t vad_frame(vad_t *v, float rms);
/* The quiet of the room as far as it is known, for the next vad_start(). */
float vad_room(const vad_t *v);

#ifdef __cplusplus
}
#endif
