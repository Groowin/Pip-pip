// SPDX-License-Identifier: MIT
// The one line under Edith's eyes: what matters right now. Several things could be shown; exactly
// one is, picked by urgency, so a glance is enough. Pure C, host-tested.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    NOW_STEPS = 0,
    NOW_WEATHER,
    NOW_EVENT,
    NOW_UNREAD,
    NOW_NEED,
    NOW_BATTERY,
    NOW_FOCUS,
    NOW_TIMER,
    NOW_STOPWATCH,
    NOW_NAV,
} now_kind_t;

typedef struct {
    int  timer_left;         /* s, -1 = no timer */
    bool timer_paused;
    int  focus_left;         /* s, -1 = no pomodoro */
    bool focus_break;
    int  stopwatch_s;        /* running stopwatch, -1 = not running */
    int  battery;            /* %, -1 = unknown */
    bool charging;
    int  event_in_min;       /* minutes to today's next event (0 = started), -1 = none */
    int  event_h, event_m;
    bool event_all_day;
    const char *event_title;
    const char *nav_text;    /* the next turn while a route is followed, NULL = none */
    const char *need;        /* what Edith asks for ("Қуат керек"), NULL = nothing */
    int  unread;
    bool weather_ok;
    int  temp_c;
    const char *sky;
    uint32_t steps, step_goal;
} now_in_t;

#define NOW_EVENT_SOON_MIN 60
#define NOW_BATTERY_LOW    15

now_kind_t now_pick(const now_in_t *in, char *text, size_t n);
/* "4 230": thousands apart, so a long number reads at a glance. */
void now_fmt_count(char *buf, size_t n, uint32_t v);
/* Whole %, 0..100; a goal of 0 counts as reached only with something done. */
int  now_percent(uint32_t v, uint32_t goal);

#ifdef __cplusplus
}
#endif
