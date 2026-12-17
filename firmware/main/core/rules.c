// SPDX-License-Identifier: MIT
#include "rules.h"

#include <stdio.h>
#include <string.h>

uint32_t catch_spawn_gap_ms(int score)
{
    if (score < 0) score = 0;
    int32_t gap = CATCH_GAP_MAX_MS - score * 25;   /* signed: no wrap-around at high scores */
    return gap < CATCH_GAP_MIN_MS ? CATCH_GAP_MIN_MS : (uint32_t)gap;
}

int alarm_volume(int volume)
{
    if (volume > 100) volume = 100;
    return volume < ALARM_MIN_VOLUME ? ALARM_MIN_VOLUME : volume;
}

bool alarm_timed_out(int64_t started, int64_t now)
{
    return started > 0 && now - started >= ALARM_MAX_RING_S;
}

/* bytes in the UTF-8 sequence that starts with c (1 for stray continuation bytes) */
static size_t utf8_len(unsigned char c)
{
    if (c >= 0xF0) return 4;
    if (c >= 0xE0) return 3;
    if (c >= 0xC0) return 2;
    return 1;
}

size_t json_escape(char *dst, size_t cap, const char *src)
{
    if (!cap) return 0;
    size_t n = 0;
    const unsigned char *s = (const unsigned char *)(src ? src : "");
    while (*s) {
        char esc[8];
        size_t len;
        const char *piece;
        if (*s == '"' || *s == '\\') {
            esc[0] = '\\';
            esc[1] = (char)*s;
            len = 2;
            piece = esc;
        } else if (*s < 0x20) {
            snprintf(esc, sizeof(esc), "\\u%04x", *s);
            len = 6;
            piece = esc;
        } else {
            len = utf8_len(*s);
            for (size_t i = 1; i < len; i++)
                if (!s[i]) len = i;   /* truncated sequence at the end of src */
            piece = (const char *)s;
        }
        if (n + len >= cap) break;   /* keep room for the NUL; never split a piece */
        memcpy(dst + n, piece, len);
        n += len;
        s += piece == esc ? 1 : len;
    }
    dst[n] = 0;
    return n;
}
