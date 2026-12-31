// SPDX-License-Identifier: MIT
#include "devcmd.h"

#include <stdlib.h>
#include <string.h>

static const char *const PAGE[DP_COUNT] = {
    "home", "today", "messages", "tools", "quick", "timer", "stopwatch", "alarm", "calendar",
    "reminders", "pomodoro", "breath", "reps", "level", "light", "route", "music", "toss", "card",
    "settings", "style", "voice", "pair",
};

/* A number that is the whole of the text, within limits. */
static bool num(const char *s, int lo, int hi, int *out)
{
    if (!s || *s < '0' || *s > '9') return false;
    char *end;
    const long v = strtol(s, &end, 10);
    if (*end || v < lo || v > hi) return false;
    *out = (int)v;
    return true;
}

static bool on_off(const char *s, int *out)
{
    if (!s) return false;
    *out = !strcmp(s, "on");
    return *out || !strcmp(s, "off");
}

static bool set(devcmd_t *c, devcmd_id_t id, int a, int b, int d)
{
    c->id = id;
    c->a = a;
    c->b = b;
    c->c = d;
    return true;
}

/* w[0] = the word, the rest what follows it after colons (NULL when missing). */
static bool parse(char *const w[4], devcmd_t *c)
{
    static const struct {
        const char *word;
        devcmd_id_t id;
    } PLAIN[] = { { "water", DC_WATER }, { "findphone", DC_FIND_PHONE }, { "restart", DC_RESTART }, { "poweroff", DC_POWER_OFF } },
      SWITCH[] = { { "alarm", DC_ALARM_ON }, { "bedtime", DC_BEDTIME_ON }, { "sound", DC_SOUND }, { "quiet", DC_QUIET },
                   { "listen", DC_LISTEN }, { "clock", DC_CLOCK }, { "light", DC_LIGHT } };
    const char *k = w[0], *v = w[1];
    int a, b;
    for (size_t i = 0; i < sizeof(PLAIN) / sizeof(PLAIN[0]); i++)
        if (!v && !strcmp(k, PLAIN[i].word)) return set(c, PLAIN[i].id, 0, 0, 0);
    if (!strcmp(k, "pomodoro")) return (!v || !strcmp(v, "start") || !strcmp(v, "stop")) && set(c, DC_POMODORO, !v || strcmp(v, "stop"), 0, 0);
    if (!v) return false;
    for (size_t i = 0; i < sizeof(SWITCH) / sizeof(SWITCH[0]); i++)
        if (!w[2] && !strcmp(k, SWITCH[i].word) && on_off(v, &a)) return set(c, SWITCH[i].id, a, 0, 0);
    if (!strcmp(k, "remind")) {
        if (!num(w[2], 0, 240, &a)) return false;
        if (!strcmp(v, "water")) return set(c, DC_WATER_EVERY, a, 0, 0);
        return !strcmp(v, "stand") && set(c, DC_STAND_EVERY, a, 0, 0);
    }
    if (!strcmp(k, "alarm") || !strcmp(k, "bedtime")) {
        if (!num(v, 0, 23, &a) || !num(w[2], 0, 59, &b)) return false;
        if (*k == 'b') return !w[3] && set(c, DC_BEDTIME, a, b, 0);
        const int days = !w[3] || !strcmp(w[3], "daily") ? 0x7F : !strcmp(w[3], "weekdays") ? 0x1F : !strcmp(w[3], "weekend") ? 0x60 : 0;
        return days && set(c, DC_ALARM, a, b, days);
    }
    if (w[2]) return false;
    if (!strcmp(k, "timer")) {
        if (!strcmp(v, "stop")) return set(c, DC_TIMER_STOP, 0, 0, 0);
        if (!strcmp(v, "pause")) return set(c, DC_TIMER_PAUSE, 0, 0, 0);
        return num(v, 1, 86400, &a) && set(c, DC_TIMER, a, 0, 0);
    }
    if (!strcmp(k, "stopwatch")) {
        if (!strcmp(v, "start")) return set(c, DC_STOPWATCH, 1, 0, 0);
        if (!strcmp(v, "stop")) return set(c, DC_STOPWATCH, 0, 0, 0);
        return !strcmp(v, "reset") && set(c, DC_STOPWATCH, -1, 0, 0);
    }
    if (!strcmp(k, "volume") || !strcmp(k, "brightness")) {
        const bool vol = *k == 'v';
        if (!strcmp(v, "up")) return set(c, vol ? DC_VOLUME_BY : DC_BRIGHTNESS_BY, 20, 0, 0);
        if (!strcmp(v, "down")) return set(c, vol ? DC_VOLUME_BY : DC_BRIGHTNESS_BY, -20, 0, 0);
        if (!num(v, 0, 100, &a)) return false;
        return set(c, vol ? DC_VOLUME : DC_BRIGHTNESS, vol || a >= 10 ? a : 10, 0, 0);
    }
    if (!strcmp(k, "screen")) {
        if (!strcmp(v, "off")) return set(c, DC_SCREEN_OFF, 0, 0, 0);
        return num(v, 0, 255, &a) && set(c, DC_SCREEN_AFTER, a && a < 10 ? 10 : a, 0, 0);
    }
    if (!strcmp(k, "theme")) return num(v, 0, 1, &a) && set(c, DC_THEME, a, 0, 0);
    if (!strcmp(k, "goal")) return num(v, 500, 60000, &a) && set(c, DC_GOAL, a, 0, 0);
    if (!strcmp(k, "messages")) return !strcmp(v, "clear") && set(c, DC_CLEAR, 0, 0, 0);
    if (!strcmp(k, "open"))
        for (int i = 0; i < DP_COUNT; i++)
            if (!strcmp(v, PAGE[i])) return set(c, DC_OPEN, i, 0, 0);
    return false;
}

bool devcmd_next(const char **s, devcmd_t *out)
{
    while (**s) {
        const size_t n = strcspn(*s, ";");
        char word[48], *w[4] = { word };
        const bool fits = n < sizeof(word);
        if (fits) {
            size_t k = 0;
            for (size_t i = 0; i < n; i++)
                if ((*s)[i] != ' ') word[k++] = (*s)[i];
            word[k] = 0;
        }
        *s += n;
        if (**s) (*s)++;
        if (!fits) continue;
        int parts = 1;
        bool many = false;
        for (char *p = word; *p; p++) {
            if (*p != ':') continue;
            *p = 0;
            if (parts == 4) many = true;
            else w[parts++] = p + 1;
        }
        if (!many && parse(w, out)) return true;
    }
    return false;
}
