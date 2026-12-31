// SPDX-License-Identifier: MIT
// The light ring: sixty marks on the rim of the round screen, and a glow in the colour of the tool that
// fades out before it reaches the text. One mark is a second, a minute, a repetition or a loud syllable:
// every tool that has something to count or to show live uses the same ring.
#pragma once

#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

#define RING_N 60

/* Backdrop of a screen: glow of the given strength (0..100) and, with marks, the sixty unlit marks. It is
 * painted once into an opaque picture, so drawing over it later costs a copy, not a gradient. */
lv_obj_t *ui_glow(lv_obj_t *scr, lv_color_t color, int strength, bool marks);
void      ui_glow_set(lv_obj_t *glow, lv_color_t color, int strength);   /* repaints; not every frame */
/* A soft round light (264 px) to put behind an icon; changing its colour is cheap. */
lv_obj_t *ui_spot(lv_obj_t *parent, lv_color_t color);
void      ui_spot_color(lv_obj_t *spot, lv_color_t color);

lv_obj_t *ui_ring(lv_obj_t *parent, lv_color_t color);                   /* full screen, touches pass through */
void ui_ring_color(lv_obj_t *ring, lv_color_t color);
void ui_ring_progress(lv_obj_t *ring, int permille);                     /* lit clockwise from the top */
void ui_ring_mark(lv_obj_t *ring, int mark);                             /* a single lit mark, -1 = none */
void ui_ring_closeness(lv_obj_t *ring, int permille);                    /* lit from the bottom up both sides */
void ui_ring_wave(lv_obj_t *ring, float (*level)(void));                 /* the voice runs up both sides */
void ui_ring_spin(lv_obj_t *ring);                                       /* a light that goes round: busy */
/* Dragging along the rim: angle in degrees clockwise from the top. Touches further in than r_min pass. */
typedef enum { RING_PRESS = 0, RING_MOVE, RING_RELEASE } ring_touch_t;
void ui_ring_on_touch(lv_obj_t *ring, int32_t r_min, void (*cb)(ring_touch_t what, float deg));

#ifdef __cplusplus
}
#endif
