// SPDX-License-Identifier: MIT
#include <stdio.h>
#include <string.h>

#include "devcmd.h"

static int failures, checks;
#define CHECK(c) do { checks++; if (!(c)) { failures++; fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

static bool one(const char *s, devcmd_id_t id, int a, int b, int c)
{
    devcmd_t d;
    if (!devcmd_next(&s, &d)) return id == DC_NONE;
    return d.id == id && d.a == a && d.b == b && d.c == c && !devcmd_next(&s, &d);
}

int main(void)
{
    CHECK(one("timer:300", DC_TIMER, 300, 0, 0));
    CHECK(one("timer:pause", DC_TIMER_PAUSE, 0, 0, 0));
    CHECK(one("timer:stop", DC_TIMER_STOP, 0, 0, 0));
    CHECK(one("alarm:07:30", DC_ALARM, 7, 30, 0x7F));
    CHECK(one("alarm:08:05:weekdays", DC_ALARM, 8, 5, 0x1F));
    CHECK(one("alarm:off", DC_ALARM_ON, 0, 0, 0));
    CHECK(one("stopwatch:start", DC_STOPWATCH, 1, 0, 0));
    CHECK(one("pomodoro", DC_POMODORO, 1, 0, 0));
    CHECK(one("pomodoro:stop", DC_POMODORO, 0, 0, 0));
    CHECK(one("remind:water:90", DC_WATER_EVERY, 90, 0, 0));
    CHECK(one("remind:stand:0", DC_STAND_EVERY, 0, 0, 0));
    CHECK(one("bedtime:22:30", DC_BEDTIME, 22, 30, 0));
    CHECK(one("volume:up", DC_VOLUME_BY, 20, 0, 0));
    CHECK(one("volume:0", DC_VOLUME, 0, 0, 0));
    CHECK(one("brightness:3", DC_BRIGHTNESS, 10, 0, 0));       /* never a black screen */
    CHECK(one("brightness:down", DC_BRIGHTNESS_BY, -20, 0, 0));
    CHECK(one("screen:off", DC_SCREEN_OFF, 0, 0, 0));
    CHECK(one("screen:5", DC_SCREEN_AFTER, 10, 0, 0));
    CHECK(one("theme:1", DC_THEME, 1, 0, 0));
    CHECK(one("open:route", DC_OPEN, DP_ROUTE, 0, 0));
    CHECK(one("open:pair", DC_OPEN, DP_PAIR, 0, 0));
    CHECK(one("water", DC_WATER, 0, 0, 0));
    CHECK(one("messages:clear", DC_CLEAR, 0, 0, 0));
    CHECK(one("light:on", DC_LIGHT, 1, 0, 0));

    /* nothing that is almost right */
    static const char *const BAD[] = { "", ";", "feed", "timer", "timer:", "timer:-5", "timer:0", "timer:5x", "timer:99999999999999999999",
        "alarm:24:00", "alarm:7", "alarm:07:30:never", "alarm:07:30:daily:x", "volume:101", "volume:%s", "open:", "open:nowhere",
        "remind:water", "theme:2", "screen:300", "water:9", "restart:now", "sound", "stopwatch", "::::",
        "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" };
    for (size_t i = 0; i < sizeof(BAD) / sizeof(BAD[0]); i++) {
        if (!one(BAD[i], DC_NONE, 0, 0, 0)) fprintf(stderr, "taken: %s\n", BAD[i]);
        CHECK(one(BAD[i], DC_NONE, 0, 0, 0));
    }

    /* several in one answer; what it does not know does not stop the rest */
    const char *s = "volume:40; nonsense:1 ;open:timer;timer:60;";
    devcmd_t d;
    CHECK(devcmd_next(&s, &d) && d.id == DC_VOLUME && d.a == 40);
    CHECK(devcmd_next(&s, &d) && d.id == DC_OPEN && d.a == DP_TIMER);
    CHECK(devcmd_next(&s, &d) && d.id == DC_TIMER && d.a == 60);
    CHECK(!devcmd_next(&s, &d) && !*s);

    printf("devcmd: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
