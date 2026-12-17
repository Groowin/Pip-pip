// SPDX-License-Identifier: MIT
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "eyes.h"

static int failures, checks;
#define CHECK(c)                                                       \
    do {                                                               \
        checks++;                                                      \
        if (!(c)) {                                                    \
            fprintf(stderr, "%s:%d: CHECK(%s)\n", __FILE__, __LINE__, #c); \
            failures++;                                                \
        }                                                              \
    } while (0)

static bool same(const eye_shape_t *a, const eye_shape_t *b)
{
    const float *x = &a->w, *y = &b->w;
    for (size_t i = 0; i < sizeof(eye_shape_t) / sizeof(float); i++)
        if (fabsf(x[i] - y[i]) > 1e-4f) return false;
    return true;
}

static void test_ease(void)
{
    CHECK(eyes_ease(0) == 0.0f);
    CHECK(eyes_ease(1) == 1.0f);
    CHECK(eyes_ease(-1) == 0.0f);
    CHECK(eyes_ease(2) == 1.0f);
    CHECK(fabsf(eyes_ease(0.5f) - 0.5f) < 1e-5f);
    CHECK(eyes_ease(0.25f) < 0.25f && eyes_ease(0.75f) > 0.75f);   /* slow in, slow out */
}

static void test_lerp_and_anim(void)
{
    eye_shape_t a = eyes_for_face(PET_FACE_IDLE), b = eyes_for_face(PET_FACE_SURPRISED);
    eye_shape_t r = eyes_lerp(&a, &b, 0);
    CHECK(same(&r, &a));
    r = eyes_lerp(&a, &b, 1);
    CHECK(same(&r, &b));

    eye_anim_t an;
    eye_anim_go(&an, &a, &b, 1000, 200);
    r = eye_anim_at(&an, 1000);
    CHECK(same(&r, &a));
    r = eye_anim_at(&an, 1200);
    CHECK(same(&r, &b));
    r = eye_anim_at(&an, 5000);
    CHECK(same(&r, &b));
    r = eye_anim_at(&an, 1100);
    CHECK(r.h > a.h && r.h < b.h);
    r = eye_anim_at(&an, 900);                 /* before the start: still the old shape */
    CHECK(same(&r, &a));
    eye_anim_go(&an, &a, &b, 0, 0);            /* zero duration jumps straight there */
    r = eye_anim_at(&an, 0);
    CHECK(same(&r, &b));
}

static void test_table(void)
{
    for (int f = 0; f < PET_FACE_COUNT; f++) {
        eye_shape_t e = eyes_for_face((pet_face_t)f);
        CHECK(e.w > 0 && e.h > 0);
        CHECK(e.lid_top >= 0 && e.lid_top <= 1);
        CHECK(e.lid_bot >= 0 && e.lid_top + e.lid_bot < 1);
        CHECK(e.gap > e.w);                    /* the two eyes never overlap */
    }
    CHECK(eyes_for_face(PET_FACE_SLEEPING).lid_top > 0.9f);
    CHECK(eyes_for_face(PET_FACE_ANGRY).tilt > 0 && eyes_for_face(PET_FACE_SAD).tilt < 0);
    eye_shape_t base = eyes_for_face(PET_FACE_IDLE);
    CHECK(base.w == 118 && base.h == 150 && base.radius == 46 && base.gap == 176);
    eye_shape_t bad = eyes_for_face((pet_face_t)99);
    CHECK(same(&bad, &base));
}

static void test_blink(void)
{
    eye_blink_t b;
    memset(&b, 0, sizeof(b));
    b.rng = 12345;
    int blinks = 0;
    bool closed = false;
    float most = 0;
    for (uint32_t t = 0; t <= 60000; t += 10) {
        float c = eye_blink_at(&b, t);
        if (c > most) most = c;
        if (c > 0.9f && !closed) blinks++;
        closed = c > 0.9f;
    }
    CHECK(blinks >= 8 && blinks <= 26);

    /* a fresh face starts with open eyes, even when the clock starts at 0 */
    eye_blink_t f;
    memset(&f, 0, sizeof(f));
    float first = 0;
    for (uint32_t t = 0; t < 2000; t += 10) {
        float c = eye_blink_at(&f, t);
        if (c > first) first = c;
    }
    CHECK(first == 0.0f);
    CHECK(most <= 1.0f && most > 0.9f);
}

int main(void)
{
    test_ease();
    test_lerp_and_anim();
    test_table();
    test_blink();
    printf("eyes: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
