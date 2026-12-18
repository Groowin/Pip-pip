// SPDX-License-Identifier: MIT
// Edith's eyes as numbers: a resting shape per face, smooth eased transitions and natural blinking.
// Pure C (no LVGL), so the motion can be tested on the host; app/face.c draws the result.
#pragma once

#include <stdint.h>

#include "pet.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    float w, h;          /* eye size, px at 466 px screen */
    float radius;        /* corner radius, px */
    float lid_top;       /* 0..1 fraction of height covered from the top */
    float lid_bot;       /* 0..1 from the bottom (happy "smile" eyes) */
    float tilt;          /* radians, + = inner corner down (angry), - = sad */
    float gap;           /* distance between eye centres, px */
    float dx, dy;        /* gaze offset of both eyes, px */
    float pupil;         /* 0..1 highlight size */
} eye_shape_t;

#define EYE_BLINK_CLOSE_MS 120
#define EYE_BLINK_OPEN_MS  140

eye_shape_t eyes_for_face(pet_face_t f);                                      /* resting shape table */
eye_shape_t eyes_lerp(const eye_shape_t *a, const eye_shape_t *b, float t);  /* t 0..1 */
float       eyes_ease(float t);                                               /* ease-in-out cubic, clamps */

typedef struct { eye_shape_t from, to; uint32_t t0_ms, dur_ms; } eye_anim_t;
void        eye_anim_go(eye_anim_t *a, const eye_shape_t *now, const eye_shape_t *to, uint32_t t_ms, uint32_t dur_ms);
eye_shape_t eye_anim_at(const eye_anim_t *a, uint32_t t_ms);

/* Blink: returns lid closure 0..1 to add on top; schedules the next blink 2.5..6 s later.
 * Start from a zeroed struct (set rng to any seed). */
typedef struct { uint32_t next_ms, start_ms; uint32_t rng; } eye_blink_t;
float       eye_blink_at(eye_blink_t *b, uint32_t t_ms);

#ifdef __cplusplus
}
#endif
