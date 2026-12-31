// SPDX-License-Identifier: MIT
// Edith's face: two glowing robot eyes (colour by personality, glow when legendary) or, before it
// switches on, a box with a loading bar. Vector drawing, no bitmaps, animated by its own 16 ms timer
// that redraws only what moved.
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
    pet_species_t species;
    bool        legend;
    pet_species_t egg_lean;  /* box: who would switch on now (tints the slot light) */
} face_look_t;

/* Fills look from the pet (rest expression, stage, species ...). now = epoch s. */
void face_look_from_pet(face_look_t *look, const pet_t *p, int64_t now);

lv_obj_t *face_create(lv_obj_t *parent, int32_t size);
void face_set_look(lv_obj_t *face, const face_look_t *look);
/* Temporary expression for ms milliseconds, then back to the resting one. */
void face_react(lv_obj_t *face, pet_face_t expr, uint32_t ms);
/* Finger touched at screen point (x, y): eyes squash and look there. */
void face_poke(lv_obj_t *face, int32_t x, int32_t y);
void face_look_at(lv_obj_t *face, int32_t x, int32_t y);
void face_burst(lv_obj_t *face, face_fx_t fx, int count);
void face_set_talking(lv_obj_t *face, bool talking);
/* Listening to the owner: eyes widen and lean toward the mic; level 0..1 makes them bob. */
void face_set_listening(lv_obj_t *face, bool on);
void face_set_bg(lv_obj_t *face, lv_color_t c);  /* what is behind the eyes, when it is a picture */
lv_color_t face_tint(lv_obj_t *face);          /* the colour of the eyes at rest */
void face_set_mic_level(lv_obj_t *face, float level);
/* Breathing exercise: 0..1 how "inflated" Edith is, eye scale 0.85..1.15 (overrides idle breath when >= 0). */
void face_set_breath(lv_obj_t *face, float amount);
/* Shake the eyes +-10 px for ms (dizzy, scared). */
void face_wobble(lv_obj_t *face, uint32_t ms);
/* Pause the animation timer (screen off) or resume. */
void face_set_paused(lv_obj_t *face, bool paused);
pet_face_t face_current(lv_obj_t *face);

#ifdef __cplusplus
}
#endif
