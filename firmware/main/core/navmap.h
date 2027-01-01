// SPDX-License-Identifier: MIT
// The live map of the way: streets around the owner, turned so that the way ahead is up. The phone sends the lines
// (a "tile") and once a second where the owner is; here they become a picture, and the marker moves between two
// words from the phone. Its own small line drawing, because LVGL's slanted lines are too slow for a whole map
// several times a second. Pure C, host-tested.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* A tile: origin x, y (int32, metres from where the trip began: east, north), then lines: kind, number of points,
 * and for each point x, y (int16, metres from the origin). Little endian. */
#define NM_BYTES 2047
typedef enum { NM_WAY = 0, NM_MAIN, NM_STREET, NM_PATH, NM_GOAL, NM_KINDS } nm_kind_t;

typedef struct {
    uint16_t *px;        /* w x h, RGB565 */
    int w, h;
    int ox, oy;          /* where the owner is on it */
    int fade;            /* so many rows at the top go over into the background */
} nm_canvas_t;

typedef struct { float x, y, dir, zoom; } nm_eye_t;         /* metres, degrees from north, px per metre */
typedef struct { uint16_t back, way, way_edge, main, street, path, goal; } nm_colors_t;

bool  nm_tile_ok(const uint8_t *tile, size_t len);
/* behind: a picture of the same size in place of the back colour, or NULL. The tile must be ok. */
void  nm_draw(const nm_canvas_t *c, const uint8_t *tile, size_t len, const nm_eye_t *eye, const nm_colors_t *col,
              const uint16_t *behind);
void  nm_dot(const nm_canvas_t *c, float x, float y, float r, uint16_t color);
void  nm_arrow(const nm_canvas_t *c, float x, float y, float size, uint16_t fill, uint16_t edge);   /* the owner, going up */
float nm_zoom(float kmh);                                    /* the faster, the further one looks */

typedef struct {
    bool     on;
    int64_t  trip;
    float    x, y, dir;          /* shown now */
    float    fx, fy, fdir, v;    /* told by the phone; m/s */
    uint32_t told, last;         /* ms */
} nm_move_t;

/* dir < 0: not known, the last one stays. trip: another number has another origin. */
void  nm_move_fix(nm_move_t *m, int64_t trip, float x, float y, float dir, float kmh, uint32_t now);
bool  nm_move_step(nm_move_t *m, uint32_t now);              /* false: nothing moved */

#ifdef __cplusplus
}
#endif
