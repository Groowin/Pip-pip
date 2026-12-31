// SPDX-License-Identifier: MIT
#include "wake_gate.h"

#define LOW_BATTERY 20

bool wake_gate(const wake_inputs_t *in)
{
    if (!in->enabled) return false;
    if (in->audio_busy || in->recording || in->touching) return false;
    return in->battery < 0 || in->battery >= LOW_BATTERY || in->charging;
}

#define FRAMES(ms) ((ms) / VAD_FRAME_MS)
#define WINDOW     FRAMES(1000)
#define FLOOR_MIN  50.0f     /* the microphone's own hiss */
#define ABOVE      2.6f      /* speech is this much louder than the room */
#define ENOUGH     FRAMES(180)

void vad_start(vad_t *v, float room)
{
    *v = (vad_t){ .low = 1e9f, .low_prev = room > 0 ? room : 1e9f };
}

float vad_room(const vad_t *v)
{
    const float low = v->low < v->low_prev ? v->low : v->low_prev;
    return low > 1e8f ? 0 : low < FLOOR_MIN ? FLOOR_MIN : low;
}

vad_state_t vad_frame(vad_t *v, float rms)
{
    if (v->state >= VAD_DONE) return v->state;
    v->frames++;
    if (v->frames <= FRAMES(VAD_SKIP_MS)) return v->state;
    v->loud = rms > 1000 ? v->loud + 1 : v->loud;
    if (rms < v->low) v->low = rms;
    if (++v->win_n >= WINDOW) {   /* speech dips to the room's level every second or so */
        v->win_n = 0;
        v->low_prev = v->low;
        v->low = 1e9f;
    }
    const bool voice = rms > vad_room(v) * ABOVE + 40;
    if (voice) v->voiced += 1;
    else v->voiced *= 0.97f;
    if (v->state == VAD_WAIT) {
        if (v->voiced >= ENOUGH) v->state = VAD_TALK;
        else if (v->frames >= FRAMES(VAD_WAIT_MS)) v->state = v->loud >= FRAMES(1000) ? VAD_DONE : VAD_NOTHING;   /* loud all along: let the listener judge */
    } else {
        v->quiet = voice ? 0 : v->quiet + 1;
        if (v->quiet >= FRAMES(VAD_PAUSE_MS) || v->frames >= FRAMES(VAD_MAX_MS)) v->state = VAD_DONE;
    }
    return v->state;
}
