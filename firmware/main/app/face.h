// SPDX-License-Identifier: MIT
// Bota's face: a hand-drawn vector baby camel (no bitmaps), animated by its own LVGL timer.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "lvgl.h"
#include "pet.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    FX_HEART = 0,
    FX_STAR,
    FX_ZZZ,
    FX_NOTE,
    FX_SPARKLE,
    FX_CRUMB,
    FX_TEAR,
    FX_BUBBLE,
    FX_COUNT,
} face_fx_t;

/* What the pet looks like right now (from pet_t). */
typedef struct {
    pet_stage_t stage;
    pet_form_t  form;
    pet_face_t  rest;        /* resting expression from pet_face() */
    uint8_t     poop;
    bool        lights_off;
    float       hatch;       /* 0..1 while an egg: how close to hatching */
} face_look_t;

lv_obj_t *face_create(lv_obj_t *parent, int32_t size);
void face_set_look(lv_obj_t *face, const face_look_t *look);
/* Temporary expression for ms milliseconds, then back to the resting one. */
void face_react(lv_obj_t *face, pet_face_t expr, uint32_t ms);
/* Finger touched at screen point (x, y): squash, look there. */
void face_poke(lv_obj_t *face, int32_t x, int32_t y);
void face_look_at(lv_obj_t *face, int32_t x, int32_t y);
void face_burst(lv_obj_t *face, face_fx_t fx, int count);
void face_set_talking(lv_obj_t *face, bool talking);
/* Listening to the owner: ears perk up, eyes wide; level 0..1 makes it bob. */
void face_set_listening(lv_obj_t *face, bool on);
void face_set_mic_level(lv_obj_t *face, float level);
/* Breathing exercise: 0..1 how "inflated" Bota is (overrides the idle breath when >= 0). */
void face_set_breath(lv_obj_t *face, float amount);
/* Shake the whole body for ms (dizzy, scared). */
void face_wobble(lv_obj_t *face, uint32_t ms);
/* Pause the animation timer (screen off) or resume. */
void face_set_paused(lv_obj_t *face, bool paused);
pet_face_t face_current(lv_obj_t *face);

#ifdef __cplusplus
}
#endif
