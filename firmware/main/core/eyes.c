// SPDX-License-Identifier: MIT
#include "eyes.h"

#define BASE { .w = 118, .h = 150, .radius = 46, .gap = 176, .pupil = 0.35f }

eye_shape_t eyes_for_face(pet_face_t f)
{
    eye_shape_t e = BASE;
    switch (f) {
    case PET_FACE_HAPPY: e.lid_bot = 0.45f; break;
    case PET_FACE_LOVE: e.h = 140; e.pupil = 0.6f; break;
    case PET_FACE_SURPRISED: e.w = 132; e.h = 172; e.radius = 64; break;
    case PET_FACE_DIZZY: e.radius = 66; e.w = 110; e.h = 110; break;
    case PET_FACE_SAD: e.tilt = -0.22f; e.lid_top = 0.25f; break;
    case PET_FACE_ANGRY: e.tilt = 0.28f; e.lid_top = 0.3f; break;
    case PET_FACE_SLEEPY: e.lid_top = 0.55f; break;
    case PET_FACE_SLEEPING: e.lid_top = 0.92f; break;
    case PET_FACE_HUNGRY: e.dy = 18; e.lid_top = 0.15f; break;
    case PET_FACE_SICK: e.lid_top = 0.35f; e.dx = -6; e.dy = 8; break;
    case PET_FACE_EATING: e.lid_bot = 0.3f; e.h = 130; break;
    default: break;   /* idle and unknown values */
    }
    return e;
}

eye_shape_t eyes_lerp(const eye_shape_t *a, const eye_shape_t *b, float t)
{
    eye_shape_t r;
    const float *x = &a->w, *y = &b->w;
    float *o = &r.w;
    for (unsigned i = 0; i < sizeof(eye_shape_t) / sizeof(float); i++) o[i] = x[i] + (y[i] - x[i]) * t;
    return r;
}

float eyes_ease(float t)
{
    if (t <= 0) return 0;
    if (t >= 1) return 1;
    if (t < 0.5f) return 4 * t * t * t;
    float u = -2 * t + 2;
    return 1 - u * u * u / 2;
}

void eye_anim_go(eye_anim_t *a, const eye_shape_t *now, const eye_shape_t *to, uint32_t t_ms, uint32_t dur_ms)
{
    a->from = *now;
    a->to = *to;
    a->t0_ms = t_ms;
    a->dur_ms = dur_ms;
}

eye_shape_t eye_anim_at(const eye_anim_t *a, uint32_t t_ms)
{
    int32_t el = (int32_t)(t_ms - a->t0_ms);   /* wrap-safe */
    if (a->dur_ms == 0 || el >= (int32_t)a->dur_ms) return a->to;
    if (el <= 0) return a->from;
    return eyes_lerp(&a->from, &a->to, eyes_ease((float)el / (float)a->dur_ms));
}

static uint32_t xorshift(uint32_t *s)
{
    uint32_t x = *s ? *s : 0x9E3779B9u;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    return *s = x;
}

float eye_blink_at(eye_blink_t *b, uint32_t t_ms)
{
    const uint32_t len = EYE_BLINK_CLOSE_MS + EYE_BLINK_OPEN_MS;
    if (b->next_ms == 0) b->next_ms = t_ms + 2500 + xorshift(&b->rng) % 3501;   /* first blink */
    if ((int32_t)(t_ms - b->next_ms) >= 0) {
        b->start_ms = b->next_ms;
        b->next_ms = b->start_ms + len + 2500 + xorshift(&b->rng) % 3501;
    }
    uint32_t el = t_ms - b->start_ms;
    if (b->start_ms == 0) return 0;   /* has not blinked yet (blinks never start before 2.5 s) */
    if (el < EYE_BLINK_CLOSE_MS) return eyes_ease((float)el / EYE_BLINK_CLOSE_MS);
    if (el < len) return 1 - eyes_ease((float)(el - EYE_BLINK_CLOSE_MS) / EYE_BLINK_OPEN_MS);
    return 0;
}
