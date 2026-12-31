// SPDX-License-Identifier: MIT
// What the AI may do on the device itself, as text: "volume:40;open:timer". The app on the phone (Mind.kt)
// and the bridge write these words, app.c carries them out. Pure C, host-tested.
#pragma once

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define DEVCMD_LEN 160          /* bytes for all commands of one answer, NUL included */

typedef enum {
    DC_NONE = 0,
    DC_TIMER,                   /* timer:300        a = seconds */
    DC_TIMER_PAUSE,             /* timer:pause      pauses, or goes on */
    DC_TIMER_STOP,              /* timer:stop */
    DC_ALARM,                   /* alarm:07:30, alarm:07:30:weekdays|weekend|daily   a, b = time, c = days (bit 0 = Monday) */
    DC_ALARM_ON,                /* alarm:on|off     a = on */
    DC_STOPWATCH,               /* stopwatch:start|stop|reset   a = 1, 0, -1 */
    DC_POMODORO,                /* pomodoro, pomodoro:stop      a = on */
    DC_WATER_EVERY,             /* remind:water:90  a = minutes, 0 = off */
    DC_STAND_EVERY,             /* remind:stand:60 */
    DC_BEDTIME,                 /* bedtime:22:30    a, b = time */
    DC_BEDTIME_ON,              /* bedtime:on|off */
    DC_WATER,                   /* water            one glass drunk */
    DC_VOLUME,                  /* volume:40        a = 0..100 */
    DC_VOLUME_BY,               /* volume:up|down   a = change */
    DC_BRIGHTNESS,              /* brightness:70    a = 10..100 */
    DC_BRIGHTNESS_BY,
    DC_SOUND,                   /* sound:on|off */
    DC_QUIET,                   /* quiet:on|off     no sounds at night */
    DC_LISTEN,                  /* listen:on|off    waiting for her name */
    DC_CLOCK,                   /* clock:on|off     a clock while charging */
    DC_SCREEN_AFTER,            /* screen:30        a = seconds until it goes dark, 0 = never */
    DC_SCREEN_OFF,              /* screen:off */
    DC_THEME,                   /* theme:0|1 */
    DC_GOAL,                    /* goal:8000        steps a day */
    DC_LIGHT,                   /* light:on|off */
    DC_OPEN,                    /* open:<page>      a = devpage_t */
    DC_FIND_PHONE,              /* findphone */
    DC_CLEAR,                   /* messages:clear */
    DC_RESTART,                 /* restart */
    DC_POWER_OFF,               /* poweroff */
} devcmd_id_t;

/* Pages for open:<name>, in the order of the names in devcmd.c. */
typedef enum {
    DP_HOME = 0, DP_TODAY, DP_MESSAGES, DP_TOOLS, DP_QUICK, DP_TIMER, DP_STOPWATCH, DP_ALARM, DP_CALENDAR,
    DP_REMINDERS, DP_POMODORO, DP_BREATH, DP_REPS, DP_LEVEL, DP_LIGHT, DP_ROUTE, DP_MUSIC, DP_TOSS, DP_CARD,
    DP_SETTINGS, DP_STYLE, DP_VOICE, DP_PAIR,
    DP_COUNT,
} devpage_t;

typedef struct {
    devcmd_id_t id;
    int a, b, c;
} devcmd_t;

/* The next command of the text; false at its end. Something it does not know is skipped. */
bool devcmd_next(const char **s, devcmd_t *out);

#ifdef __cplusplus
}
#endif
