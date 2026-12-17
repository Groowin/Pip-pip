// SPDX-License-Identifier: MIT
#include <math.h>
#include <stdio.h>

#include "motion.h"

static int failures = 0, checks = 0;
#define CHECK(c)                                                                     \
    do {                                                                             \
        checks++;                                                                    \
        if (!(c)) {                                                                  \
            failures++;                                                              \
            fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #c);   \
        }                                                                            \
    } while (0)

#define DT 20   /* 50 Hz */

typedef struct {
    int counts[8];
} tally_t;

static void feed(motion_t *m, tally_t *tl, uint32_t *t, float ax, float ay, float az, float g)
{
    motion_sample_t s = { ax, ay, az, g, 0, 0, *t };
    motion_event_t e = motion_feed(m, &s);
    tl->counts[e]++;
    *t += DT;
}

static void rest(motion_t *m, tally_t *tl, uint32_t *t, int ms)
{
    for (int i = 0; i < ms / DT; i++) feed(m, tl, t, 0, 0, 1.0f, 0);
}

static void test_rest_is_quiet(void)
{
    motion_t m;
    motion_init(&m);
    tally_t tl = { 0 };
    uint32_t t = 1000;
    rest(&m, &tl, &t, 10000);
    CHECK(tl.counts[MOTION_NONE] == 500);
    CHECK(motion_take_steps(&m) == 0);
}

static void test_shake(void)
{
    motion_t m;
    motion_init(&m);
    tally_t tl = { 0 };
    uint32_t t = 1000;
    rest(&m, &tl, &t, 2000);
    for (int i = 0; i < 50; i++) {        /* 1 s of violent shaking */
        float a = (i % 5 == 0) ? 3.0f : 1.0f;
        feed(&m, &tl, &t, a, 0, 1.0f, 400);
    }
    CHECK(tl.counts[MOTION_SHAKE] == 1);
}

static void test_pickup_putdown(void)
{
    motion_t m;
    motion_init(&m);
    tally_t tl = { 0 };
    uint32_t t = 1000;
    rest(&m, &tl, &t, 3000);
    for (int i = 0; i < 40; i++) {        /* gentle lift: slow rotation and small accel */
        feed(&m, &tl, &t, 0.1f, 0.2f, 1.2f, 90);
    }
    CHECK(tl.counts[MOTION_PICKUP] == 1);
    CHECK(tl.counts[MOTION_SHAKE] == 0);
    rest(&m, &tl, &t, 3000);
    CHECK(tl.counts[MOTION_PUTDOWN] == 1);
}

static void test_flip(void)
{
    motion_t m;
    motion_init(&m);
    tally_t tl = { 0 };
    uint32_t t = 1000;
    rest(&m, &tl, &t, 1000);
    for (int i = 0; i < 100; i++) feed(&m, &tl, &t, 0, 0, -1.0f, 0);
    CHECK(tl.counts[MOTION_FLIP] == 1);
    rest(&m, &tl, &t, 1000);
    CHECK(tl.counts[MOTION_UNFLIP] == 1);
}

static void test_walking_counts_steps(void)
{
    motion_t m;
    motion_init(&m);
    tally_t tl = { 0 };
    uint32_t t = 1000;
    rest(&m, &tl, &t, 1000);
    /* 20 s walking at 2 steps/s: |a| = 1 + 0.3 sin(2 pi 2 t) */
    for (int i = 0; i < 1000; i++) {
        float ph = 2.0f * 3.14159265f * 2.0f * (i * DT / 1000.0f);
        float a = 1.0f + 0.3f * sinf(ph);
        feed(&m, &tl, &t, 0, 0, a, 20);
    }
    uint32_t steps = motion_take_steps(&m);
    CHECK(steps >= 36 && steps <= 41);
    CHECK(motion_take_steps(&m) == 0);
}

static void test_tilt(void)
{
    motion_t m;
    motion_init(&m);
    tally_t tl = { 0 };
    uint32_t t = 1000;
    for (int i = 0; i < 100; i++) feed(&m, &tl, &t, 0.5f, -0.5f, 0.7f, 0);
    float x, y;
    motion_tilt(&m, &x, &y);
    CHECK(fabsf(x - 0.5f) < 0.02f && fabsf(y + 0.5f) < 0.02f);
}

int main(void)
{
    test_rest_is_quiet();
    test_shake();
    test_pickup_putdown();
    test_flip();
    test_walking_counts_steps();
    test_tilt();
    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
