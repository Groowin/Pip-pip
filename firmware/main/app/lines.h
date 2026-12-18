// SPDX-License-Identifier: MIT
// What Edith says without the AI bridge: short Kazakh lines per situation, picked at random.
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    L_HELLO = 0, L_HATCH, L_EVOLVE, L_MORNING, L_NIGHT,
    L_POKE, L_CUDDLE, L_SHAKE, L_PICKUP, L_PUTDOWN, L_FLIP, L_TAP,
    L_FEED_OK, L_SNACK_OK, L_FRUIT_OK, L_FULL, L_ASLEEP, L_NO_COINS,
    L_CLEAN_OK, L_ALREADY_CLEAN, L_MED_OK, L_NOT_SICK, L_SLEEP_OK, L_WAKE_OK, L_TIRED,
    L_NEED_FOOD, L_NEED_FUN, L_NEED_SLEEP, L_NEED_CLEAN, L_NEED_MED, L_NEED_LOVE,
    L_WIN, L_LOSE, L_STEPS,
    L_WATER, L_STAND, L_BEDTIME, L_TIMER_DONE, L_POMO_WORK_DONE, L_POMO_BREAK_DONE, L_ALARM,
    L_LISTENING, L_THINKING, L_OFFLINE, L_AI_ERROR,
    L_BREATH_IN, L_BREATH_HOLD, L_BREATH_OUT, L_BREATH_DONE,
    L_MAGIC, L_EGG,
    L_EGG_INTRO, L_EGG_ROCK, L_EGG_DARK, L_EGG_TAP, L_EGG_SHAKE, L_LEGEND,
    L_PHONE_ON, L_PHONE_OFF, L_FIND, L_NOTIF,
    L_COUNT,
} line_id_t;

/* A random line for the situation (never the same as last time when there are several). */
const char *line_pick(line_id_t id, uint32_t rnd);

#ifdef __cplusplus
}
#endif
