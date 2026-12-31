// SPDX-License-Identifier: MIT
// What Edith says without the AI bridge: short Kazakh lines per situation, picked at random.
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    L_HELLO = 0, L_MORNING, L_SHAKE, L_FLIP, L_STEPS,
    L_WATER, L_STAND, L_BEDTIME, L_TIMER_DONE, L_POMO_WORK_DONE, L_POMO_BREAK_DONE, L_ALARM,
    L_LISTENING, L_OFFLINE, L_AI_ERROR,
    L_BREATH_IN, L_BREATH_HOLD, L_BREATH_OUT, L_BREATH_DONE,
    L_PHONE_ON, L_PHONE_OFF, L_FIND,
    L_COUNT,
} line_id_t;

/* A random line for the situation (never the same as last time when there are several). */
const char *line_pick(line_id_t id, uint32_t rnd);

#ifdef __cplusplus
}
#endif
