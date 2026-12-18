// SPDX-License-Identifier: MIT
#include <stdio.h>
#include <string.h>

#include "stopwatch.h"

static int failures, checks;
#define CHECK(c)                                                       \
    do {                                                               \
        checks++;                                                      \
        if (!(c)) {                                                    \
            fprintf(stderr, "%s:%d: CHECK(%s)\n", __FILE__, __LINE__, #c); \
            failures++;                                                \
        }                                                              \
    } while (0)

static void test_run_pause(void)
{
    stopwatch_t sw;
    sw_reset(&sw);
    CHECK(!sw.running);
    CHECK(sw_elapsed(&sw, 5000) == 0);
    sw_start(&sw, 1000);
    CHECK(sw.running);
    CHECK(sw_elapsed(&sw, 3500) == 2500);
    sw_start(&sw, 3000);                 /* already running: keeps counting from 1000 */
    CHECK(sw_elapsed(&sw, 3500) == 2500);
    sw_stop(&sw, 4000);
    CHECK(!sw.running);
    CHECK(sw_elapsed(&sw, 9000) == 3000); /* frozen while stopped */
    sw_stop(&sw, 9000);
    CHECK(sw_elapsed(&sw, 9000) == 3000);
    sw_start(&sw, 10000);
    CHECK(sw_elapsed(&sw, 10500) == 3500);
    sw_reset(&sw);
    CHECK(sw_elapsed(&sw, 20000) == 0 && !sw.running && sw.nlaps == 0);
}

static void test_wrap(void)
{
    stopwatch_t sw;
    sw_reset(&sw);
    sw_start(&sw, 0xFFFFFF00u);
    CHECK(sw_elapsed(&sw, 0x100u) == 0x200u);   /* the ms clock wrapped */
}

static void test_laps(void)
{
    stopwatch_t sw;
    sw_reset(&sw);
    CHECK(!sw_lap(&sw, 100));            /* stopped: no lap */
    sw_start(&sw, 0);
    CHECK(sw_lap(&sw, 1000));
    CHECK(sw_lap(&sw, 2500));
    CHECK(sw.nlaps == 2);
    CHECK(sw.laps[0] == 1000 && sw.laps[1] == 2500);
    CHECK(sw_lap_split(&sw, 0) == 1000);
    CHECK(sw_lap_split(&sw, 1) == 1500);
    CHECK(sw_lap_split(&sw, 2) == 0);    /* out of range */
    CHECK(sw_lap_split(&sw, -1) == 0);
    for (int i = 2; i < SW_LAPS; i++) CHECK(sw_lap(&sw, 3000u + (uint32_t)i));
    CHECK(!sw_lap(&sw, 90000));          /* full */
    CHECK(sw.nlaps == SW_LAPS);
}

static void test_format(void)
{
    char b[16];
    sw_format(0, b, sizeof(b));
    CHECK(!strcmp(b, "00:00.00"));
    sw_format(61234, b, sizeof(b));
    CHECK(!strcmp(b, "01:01.23"));
    sw_format(3599999, b, sizeof(b));
    CHECK(!strcmp(b, "59:59.99"));
    sw_format(3600000, b, sizeof(b));
    CHECK(!strcmp(b, "1:00:00"));
    sw_format(36000000u + 61000u, b, sizeof(b));
    CHECK(!strcmp(b, "10:01:01"));
    char tiny[4];
    sw_format(61234, tiny, sizeof(tiny));
    CHECK(strlen(tiny) == 3);            /* cut, still terminated */
}

int main(void)
{
    test_run_pause();
    test_wrap();
    test_laps();
    test_format();
    printf("stopwatch: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
