// SPDX-License-Identifier: MIT
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include "reps.h"

static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { failures++; fprintf(stderr, "%s:%d: CHECK(%s)\n", __FILE__, __LINE__, #c); } } while (0)

static reps_t r;
static uint32_t t;
static float noise(void) { return ((float)rand() / (float)RAND_MAX - 0.5f) * 0.06f; }

static void feed(float x, float y, float z)
{
    reps_feed(&r, x + noise(), y + noise(), z + noise(), t);
    t += 20;
}

static void rest(float deg, int ms)
{
    const float a = deg * 0.0174533f;
    for (int i = 0; i < ms / 20; i++) feed(0, sinf(a), cosf(a));
}

/* A curl: the forearm swings from 0 to `deg` and back, once per period. */
static void curls(int n, int period_ms, float deg)
{
    const int steps = period_ms / 20;
    for (int k = 0; k < n; k++)
        for (int i = 0; i < steps; i++) {
            const float a = deg * 0.0174533f * (1 - cosf(6.2831853f * (float)i / (float)steps)) / 2;
            feed(0, sinf(a), cosf(a));
        }
}

int main(void)
{
    srand(7);
    reps_init(&r);
    rest(0, 4000);
    CHECK(r.count == 0);                      /* lying still is not an exercise */
    curls(12, 2500, 100);
    rest(0, 600);
    CHECK(r.count == 12);
    rest(0, 10000);
    CHECK(r.count == 12);
    curls(5, 4000, 80);                       /* the next set, slower */
    rest(0, 600);
    CHECK(r.count == 17);

    reps_init(&r);
    curls(10, 1300, 90);                      /* quick */
    rest(0, 600);
    CHECK(r.count == 10);

    reps_init(&r);                            /* small sway in a held hand */
    curls(20, 2000, 8);
    CHECK(r.count == 0);

    reps_init(&r);                            /* walking: 2 steps a second, up and down */
    for (int i = 0; i < 1000; i++) feed(0, 0.1f, 1 + 0.35f * sinf(6.2831853f * 2 * (float)i / 50));
    CHECK(r.count == 0);

    reps_init(&r);                            /* picked up once and held: no repetition */
    rest(0, 1000);
    rest(80, 9000);
    CHECK(r.count == 0);

    reps_init(&r);                            /* the clock wraps */
    t = UINT32_MAX - 5000;
    curls(6, 2000, 90);
    rest(0, 600);
    CHECK(r.count == 6);

    printf("test_reps: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
