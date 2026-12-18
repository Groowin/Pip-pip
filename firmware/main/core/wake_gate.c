// SPDX-License-Identifier: MIT
#include "wake_gate.h"

#define LOW_BATTERY 20

bool wake_gate(const wake_inputs_t *in)
{
    if (!in->enabled || !in->ai_ready) return false;
    if (in->audio_busy || in->recording || in->quiet_hours) return false;
    return in->battery < 0 || in->battery >= LOW_BATTERY || in->charging;
}

void vad_end_start(vad_end_t *v, uint32_t now_ms)
{
    v->start_ms = now_ms;
    v->last_voice_ms = now_ms;
    v->heard = false;
}

bool vad_should_stop(vad_end_t *v, uint32_t now_ms, bool voice, uint32_t silence_ms, uint32_t max_ms)
{
    if (voice) {
        v->heard = true;
        v->last_voice_ms = now_ms;
    }
    if ((uint32_t)(now_ms - v->start_ms) >= max_ms) return true;   /* unsigned: survives the wrap */
    return v->heard && !voice && (uint32_t)(now_ms - v->last_voice_ms) >= silence_ms;
}
