// SPDX-License-Identifier: MIT
#include <stdio.h>
#include <string.h>

#include "now.h"

static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { failures++; fprintf(stderr, "%s:%d: CHECK(%s)\n", __FILE__, __LINE__, #c); } } while (0)
static char t[96];
#define IS(kind, text_) do { now_kind_t k_ = now_pick(&in, t, sizeof(t)); CHECK(k_ == (kind)); CHECK(!strcmp(t, text_)); \
                             if (strcmp(t, text_)) fprintf(stderr, "  got \"%s\"\n", t); } while (0)

int main(void)
{
    now_in_t in = { .timer_left = -1, .focus_left = -1, .stopwatch_s = -1, .battery = 80, .event_in_min = -1,
                    .steps = 4230, .step_goal = 6000 };
    IS(NOW_STEPS, "4 230 қадам");
    in.weather_ok = true; in.temp_c = -3; in.sky = "қар";
    IS(NOW_WEATHER, "-3°, қар");
    in.temp_c = 5;
    IS(NOW_WEATHER, "+5°, қар");
    in.temp_c = 0; in.sky = "";
    IS(NOW_WEATHER, "0°");
    /* an event later today beats the weather */
    in.event_in_min = 180; in.event_h = 9; in.event_m = 5; in.event_title = "Математика";
    IS(NOW_EVENT, "09:05 Математика");
    in.event_all_day = true;
    IS(NOW_EVENT, "Бүгін: Математика");
    in.event_all_day = false;
    in.unread = 2;
    IS(NOW_UNREAD, "2 жаңа хабарлама");
    in.need = "Қуат керек";
    IS(NOW_NEED, "Қуат керек");
    in.battery = 15;
    IS(NOW_BATTERY, "Батарея 15%");
    in.charging = true;                       /* already on the charger: nothing to do */
    IS(NOW_NEED, "Қуат керек");
    in.charging = false; in.battery = -1;     /* no battery to read */
    IS(NOW_NEED, "Қуат керек");
    /* soon: before everything that is not running */
    in.event_in_min = 60; in.battery = 10;
    IS(NOW_EVENT, "60 мин: Математика");
    in.event_in_min = 0;
    IS(NOW_EVENT, "Қазір: Математика");
    in.stopwatch_s = 75;
    IS(NOW_STOPWATCH, "01:15");
    in.focus_left = 1500;
    IS(NOW_FOCUS, "Фокус 25:00");
    in.focus_break = true;
    IS(NOW_FOCUS, "Демалыс 25:00");
    in.timer_left = 3725;
    IS(NOW_TIMER, "1:02:05");
    in.timer_paused = true; in.timer_left = 5;
    IS(NOW_TIMER, "00:05 кідірді");

    in.nav_text = "650 m, Абай даңғылы";      /* on the road nothing matters more */
    IS(NOW_NAV, "650 m, Абай даңғылы");

    char b[16];
    now_fmt_count(b, sizeof(b), 0); CHECK(!strcmp(b, "0"));
    now_fmt_count(b, sizeof(b), 999); CHECK(!strcmp(b, "999"));
    now_fmt_count(b, sizeof(b), 12005); CHECK(!strcmp(b, "12 005"));
    now_fmt_count(b, sizeof(b), 1000000); CHECK(!strcmp(b, "1 000 000"));

    CHECK(now_percent(0, 8) == 0 && now_percent(4, 8) == 50 && now_percent(9, 8) == 100);
    CHECK(now_percent(0, 0) == 0 && now_percent(1, 0) == 100);
    CHECK(now_percent(4000000000u, 4000000000u) == 100);   /* no overflow */

    /* a tiny buffer is cut on a letter, never in the middle of one */
    char s[12];
    in.timer_left = in.focus_left = in.stopwatch_s = -1;
    now_pick(&in, s, sizeof(s));
    CHECK(strlen(s) < sizeof(s));
    size_t n = strlen(s), k = 0;
    while (k < n) {
        unsigned char c = (unsigned char)s[k];
        size_t w = c < 0x80 ? 1 : (c & 0xE0) == 0xC0 ? 2 : 3;
        CHECK(k + w <= n);
        k += w;
    }
    printf("now: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
