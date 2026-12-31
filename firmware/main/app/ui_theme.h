// SPDX-License-Identifier: MIT
// The styles of the interface. "Таза" is the plain one: black, flat, only what is needed. "Ғарыш" is the
// detailed one: a night sky behind every screen, each tool a small glass planet, Edith's eyes inside a
// large one. All pictures are computed here once and kept, so a frame costs a copy and not a drawing.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum { UI_THEME_CLEAN = 0, UI_THEME_SPACE, UI_THEME_COUNT } ui_theme_t;

typedef struct {
    uint32_t bg, panel, panel2, muted;
    uint32_t track;      /* an unlit mark on the rim */
    uint32_t edge;       /* thin line round a panel; same as panel = none */
} ui_palette_t;

extern const ui_palette_t *ui_pal;

void ui_theme_set(ui_theme_t t);
bool ui_space(void);
const char *ui_theme_name(ui_theme_t t);

/* The night sky, UI_W x UI_H RGB565 (NULL in the plain style or without memory). Never freed. */
const uint16_t *ui_sky(void);
/* The sky as a picture at the back of a screen; nothing in the plain style. */
void ui_sky_behind(lv_obj_t *scr);
/* Thin line round a panel, in the detailed style only. */
void ui_edge(lv_obj_t *panel);

/* A glass planet as a picture of its own. seed chooses its weather; core > 0: a calm dark middle of that
 * many percent of the radius for an icon; core < 0: that middle is open, to lie over eyes on a disc of UI_CORE.
 * halo: light around it, px. NULL without memory. */
lv_obj_t *ui_planet(lv_obj_t *parent, int32_t size, int32_t halo, lv_color_t color, uint32_t seed, int core);
void ui_planet_paint(lv_obj_t *planet, lv_color_t color, uint32_t seed);   /* other colours; not every frame */
/* The same without a halo, painted once for each slot and kept for good. */
#define UI_PLANETS_KEPT 24
lv_obj_t *ui_planet_kept(lv_obj_t *parent, int slot, int32_t size, lv_color_t color, uint32_t seed, int core);
#define UI_CORE 0x080F20                                                   /* the calm middle, and behind the open one */

#ifdef __cplusplus
}
#endif
