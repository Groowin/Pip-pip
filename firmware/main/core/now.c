// SPDX-License-Identifier: MIT
#include "now.h"

#include <stdio.h>
#include <string.h>

static void fmt_time(char *b, size_t n, int s)
{
    if (s >= 3600) snprintf(b, n, "%d:%02d:%02d", s / 3600, s / 60 % 60, s % 60);
    else snprintf(b, n, "%02d:%02d", s / 60, s % 60);
}

void now_fmt_count(char *buf, size_t n, uint32_t v)
{
    if (v >= 1000000) snprintf(buf, n, "%u %03u %03u", (unsigned)(v / 1000000), (unsigned)(v / 1000 % 1000), (unsigned)(v % 1000));
    else if (v >= 1000) snprintf(buf, n, "%u %03u", (unsigned)(v / 1000), (unsigned)(v % 1000));
    else snprintf(buf, n, "%u", (unsigned)v);
}

int now_percent(uint32_t v, uint32_t goal)
{
    if (!goal) return v ? 100 : 0;
    const uint64_t p = (uint64_t)v * 100 / goal;
    return p > 100 ? 100 : (int)p;
}

/* snprintf may stop inside a two-byte letter. */
static void trim_utf8(char *s)
{
    size_t n = strlen(s), k = n;
    while (k && ((unsigned char)s[k - 1] & 0xC0) == 0x80) k--;
    if (!k) return;
    const unsigned char c = (unsigned char)s[k - 1];
    const size_t w = c < 0x80 ? 1 : (c & 0xE0) == 0xC0 ? 2 : (c & 0xF0) == 0xE0 ? 3 : 4;
    if (k - 1 + w > n) s[k - 1] = 0;
}

static now_kind_t pick(const now_in_t *in, char *text, size_t n)
{
    char t[24];
    if (in->nav_text) {
        snprintf(text, n, "%s", in->nav_text);
        return NOW_NAV;
    }
    if (in->timer_left >= 0) {
        fmt_time(t, sizeof(t), in->timer_left);
        snprintf(text, n, "%s%s", t, in->timer_paused ? " кідірді" : "");
        return NOW_TIMER;
    }
    if (in->focus_left >= 0) {
        fmt_time(t, sizeof(t), in->focus_left);
        snprintf(text, n, "%s %s", in->focus_break ? "Демалыс" : "Фокус", t);
        return NOW_FOCUS;
    }
    if (in->stopwatch_s >= 0) {
        fmt_time(t, sizeof(t), in->stopwatch_s);
        snprintf(text, n, "%s", t);
        return NOW_STOPWATCH;
    }
    const char *title = in->event_title ? in->event_title : "";
    if (in->event_in_min >= 0 && in->event_in_min <= NOW_EVENT_SOON_MIN && !in->event_all_day) {
        if (in->event_in_min == 0) snprintf(text, n, "Қазір: %s", title);
        else snprintf(text, n, "%d мин: %s", in->event_in_min, title);
        return NOW_EVENT;
    }
    if (in->battery >= 0 && in->battery <= NOW_BATTERY_LOW && !in->charging) {
        snprintf(text, n, "Батарея %d%%", in->battery);
        return NOW_BATTERY;
    }
    if (in->need) {
        snprintf(text, n, "%s", in->need);
        return NOW_NEED;
    }
    if (in->unread > 0) {
        snprintf(text, n, "%d жаңа хабарлама", in->unread);
        return NOW_UNREAD;
    }
    if (in->event_in_min >= 0) {
        if (in->event_all_day) snprintf(text, n, "Бүгін: %s", title);
        else snprintf(text, n, "%02d:%02d %s", in->event_h, in->event_m, title);
        return NOW_EVENT;
    }
    if (in->weather_ok) {
        const bool sky = in->sky && in->sky[0];
        snprintf(text, n, "%s%d°%s%s", in->temp_c > 0 ? "+" : "", in->temp_c, sky ? ", " : "", sky ? in->sky : "");
        return NOW_WEATHER;
    }
    now_fmt_count(t, sizeof(t), in->steps);
    snprintf(text, n, "%s қадам", t);
    return NOW_STEPS;
}

now_kind_t now_pick(const now_in_t *in, char *text, size_t n)
{
    const now_kind_t k = pick(in, text, n);
    trim_utf8(text);
    return k;
}
