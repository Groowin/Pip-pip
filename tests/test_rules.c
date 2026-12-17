// SPDX-License-Identifier: MIT
#include <stdio.h>
#include <string.h>

#include "rules.h"

static int failures;
#define CHECK(c)                                                       \
    do {                                                               \
        if (!(c)) {                                                    \
            fprintf(stderr, "%s:%d: CHECK(%s)\n", __FILE__, __LINE__, #c); \
            failures++;                                                \
        }                                                              \
    } while (0)

static void test_catch_gap(void)
{
    CHECK(catch_spawn_gap_ms(0) == CATCH_GAP_MAX_MS);
    CHECK(catch_spawn_gap_ms(10) < catch_spawn_gap_ms(0));
    /* the bug: 1100 - 45*25 underflowed in uint32_t and apples stopped forever */
    CHECK(catch_spawn_gap_ms(45) == CATCH_GAP_MIN_MS);
    CHECK(catch_spawn_gap_ms(1000) == CATCH_GAP_MIN_MS);
    CHECK(catch_spawn_gap_ms(-5) == CATCH_GAP_MAX_MS);
}

static void test_alarm(void)
{
    CHECK(alarm_volume(0) == ALARM_MIN_VOLUME);     /* sounds off: still rings */
    CHECK(alarm_volume(30) == ALARM_MIN_VOLUME);
    CHECK(alarm_volume(90) == 90);
    CHECK(alarm_volume(150) == 100);
    CHECK(!alarm_timed_out(1000, 1000));
    CHECK(!alarm_timed_out(1000, 1000 + ALARM_MAX_RING_S - 1));
    CHECK(alarm_timed_out(1000, 1000 + ALARM_MAX_RING_S));
    CHECK(!alarm_timed_out(0, 5000));                /* 0 = not ringing */
}

static void test_json_escape(void)
{
    char b[64];
    CHECK(json_escape(b, sizeof(b), "Бота") == strlen("Бота") && !strcmp(b, "Бота"));
    json_escape(b, sizeof(b), "Ali \"Bek\" \\ x");
    CHECK(!strcmp(b, "Ali \\\"Bek\\\" \\\\ x"));
    json_escape(b, sizeof(b), "a\nb\x01");
    CHECK(!strcmp(b, "a\\u000ab\\u0001"));
    /* no room for the whole escape: drop it, keep the string valid */
    char s[4];
    CHECK(json_escape(s, sizeof(s), "ab\"") == 2 && !strcmp(s, "ab"));
    /* never cut a 2-byte Kazakh letter */
    char k[4];
    json_escape(k, sizeof(k), "аәб");   /* 6 bytes, room for 3 */
    CHECK(!strcmp(k, "а"));
    CHECK(json_escape(b, sizeof(b), NULL) == 0 && b[0] == 0);
    CHECK(json_escape(b, 0, "x") == 0);
}

int main(void)
{
    test_catch_gap();
    test_alarm();
    test_json_escape();
    printf("rules: %d failures\n", failures);
    return failures ? 1 : 0;
}
