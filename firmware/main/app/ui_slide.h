// SPDX-License-Identifier: MIT
// Moving a whole screen: it is drawn once into a picture, and only the picture moves. A frame then costs a copy
// whatever is on the screen: text, arcs and rounded corners are not drawn again for every step. What lies
// under it stays where it is.
#pragma once

#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum { SLIDE_RIGHT = 0, SLIDE_LEFT, SLIDE_TOP, SLIDE_BOTTOM } slide_side_t;

/* Draws the screen (shown or not) into the picture. false: no memory, change screens without moving. */
bool slide_take(lv_obj_t *scr);
/* Puts the picture over a screen, so many pixels (0..466) from its place, on the side it comes from. */
void slide_put(lv_obj_t *over, slide_side_t side, int32_t away);
/* Moves it from there to its place (in) or out of sight, and calls done. */
void slide_run(bool in, uint32_t ms, void (*done)(void));
bool slide_busy(void);                 /* a picture is on the screen */
void slide_finish(void);               /* to the end at once; done is called */

#ifdef __cplusplus
}
#endif
