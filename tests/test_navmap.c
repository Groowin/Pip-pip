// SPDX-License-Identifier: MIT
// The live map: what a tile may hold, where its lines land on the picture, and a marker that moves smoothly.
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "navmap.h"

static int failures;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

#define W 200
#define H 160
static uint16_t px[W * H];
static nm_canvas_t cv = { .px = px, .w = W, .h = H, .ox = 100, .oy = 120 };
static const nm_colors_t C = { .back = 0x0000, .way = 0x001F, .way_edge = 0x0010, .main = 0x07E0, .street = 0x0400, .path = 0x0200, .goal = 0xFFFF };

static uint8_t tile[NM_BYTES];
static size_t len;
static void put16(int v) { tile[len++] = (uint8_t)v; tile[len++] = (uint8_t)(v >> 8); }
static void origin(int32_t x, int32_t y)
{
    len = 0;
    put16((int)(x & 0xFFFF)); put16((int)(x >> 16));
    put16((int)(y & 0xFFFF)); put16((int)(y >> 16));
}
static void line(int kind, int x1, int y1, int x2, int y2)
{
    tile[len++] = (uint8_t)kind;
    tile[len++] = 2;
    put16(x1); put16(y1); put16(x2); put16(y2);
}
static uint16_t at(int x, int y) { return px[y * W + x]; }

static void tiles(void)
{
    origin(0, 0);
    CHECK(!nm_tile_ok(tile, len));                  /* nothing in it */
    line(NM_WAY, 0, 0, 0, 100);
    CHECK(nm_tile_ok(tile, len));
    CHECK(!nm_tile_ok(tile, len - 1));              /* cut off */
    tile[len] = 0;
    CHECK(!nm_tile_ok(tile, len + 1));
    tile[9] = 0;
    CHECK(!nm_tile_ok(tile, len));                  /* a line of no points */
    tile[9] = 2;
    tile[8] = NM_KINDS;
    CHECK(!nm_tile_ok(tile, len));
}

static void drawing(void)
{
    nm_eye_t eye = { .x = 1000, .y = -500, .dir = 0, .zoom = 1 };
    origin(1000, -500);
    line(NM_WAY, 0, 0, 0, 80);                      /* north of the owner */
    line(NM_STREET, 0, 40, 60, 40);                 /* to the east of the way */
    nm_draw(&cv, tile, len, &eye, &C, NULL);
    CHECK(at(100, 60) == C.way && at(100, 110) == C.way);
    CHECK(at(140, 80) == C.street && at(60, 80) == C.back);
    CHECK(at(100, 80) == C.way);                    /* the way lies over the street */
    CHECK(at(100, 20) == C.back);                   /* 80 m and no further */
    eye.dir = 90;                                   /* riding east: what was ahead is now on the left */
    nm_draw(&cv, tile, len, &eye, &C, NULL);
    CHECK(at(60, 120) == C.way && at(100, 60) == C.back);
    CHECK(at(60, 80) == C.street);
    eye.dir = 0;
    eye.zoom = 0.5f;
    nm_draw(&cv, tile, len, &eye, &C, NULL);
    CHECK(at(100, 90) == C.way && at(100, 60) == C.back);
    /* the end of the way */
    origin(1000, -500);
    tile[len++] = NM_GOAL; tile[len++] = 1; put16(0); put16(100);
    nm_draw(&cv, tile, len, &eye, &C, NULL);
    CHECK(at(100, 59) == C.goal && at(100, 70) == C.way);   /* a ring */
    /* lines from far away to far away, on every side: nothing outside the picture (the sanitizer looks) */
    for (int i = 0; i < 360; i += 7) {
        origin(1000, -500);
        line(NM_WAY, -32768, 32767, 32767, -32768);
        line(NM_MAIN, 32767, 32767, -32768, -32768);
        line(NM_PATH, 5, 5, 5, 5);
        eye.dir = (float)i;
        eye.zoom = 3;
        nm_draw(&cv, tile, len, &eye, &C, NULL);
        CHECK(at(100, 120) == C.way);
    }
    /* a picture behind it, and the upper edge that fades into it */
    static uint16_t sky[W * H];
    for (int i = 0; i < W * H; i++) sky[i] = 0x1234;
    cv.fade = 40;
    eye = (nm_eye_t){ .x = 1000, .y = -500, .dir = 0, .zoom = 1 };
    origin(1000, -500);
    line(NM_WAY, 0, 0, 0, 500);
    nm_draw(&cv, tile, len, &eye, &C, sky);
    CHECK(at(10, 100) == 0x1234 && at(100, 0) == 0x1234 && at(100, 20) != 0x1234 && at(100, 20) != C.way && at(100, 41) == C.way);
    cv.fade = 0;
}

static void shapes(void)
{
    for (int i = 0; i < W * H; i++) px[i] = 0;
    nm_dot(&cv, 50, 50, 20, 0xFFFF);
    CHECK(at(50, 50) == 0xFFFF && at(50, 31) == 0xFFFF && at(50, 28) == 0 && at(65, 65) == 0);
    nm_dot(&cv, -5, 300, 90, 0xFFFF);               /* partly and wholly outside */
    nm_dot(&cv, 190, 155, 30, 0xFFFF);
    nm_arrow(&cv, 100, 100, 20, 0x001F, 0xFFFF);
    CHECK(at(100, 96) == 0x001F);                   /* its body */
    CHECK(at(100, 118) == 0);                       /* the notch at its back */
    nm_arrow(&cv, 0, 0, 30, 0x001F, 0xFFFF);
    nm_arrow(&cv, W, H, 30, 0x001F, 0xFFFF);
}

static void moving(void)
{
    nm_move_t m = {0};
    nm_move_fix(&m, 1, 0, 0, 0, 36, 1000);          /* 10 m/s to the north */
    CHECK(m.x == 0 && m.y == 0 && m.dir == 0);      /* there at once the first time */
    float y = 0, step = 0;
    for (uint32_t t = 1080; t <= 9000; t += 80) {
        if ((t - 1000) % 1000 < 80) nm_move_fix(&m, 1, 0, (float)(t - 1000) / 100, 0, 36, t);
        nm_move_step(&m, t);
        CHECK(m.y >= y);                            /* never back */
        step = fmaxf(step, m.y - y);
        y = m.y;
    }
    CHECK(step < 2.0f);                             /* 0.8 m each time, and never a leap of a whole second */
    CHECK(fabsf(y - 80) < 6);
    /* no word from the phone: on for a moment, then it waits */
    for (uint32_t t = 9000; t < 20000; t += 80) nm_move_step(&m, t);
    CHECK(m.y < 80 + 35);
    const float still = m.y;
    CHECK(!nm_move_step(&m, 20080) && m.y == still);     /* nothing to draw */
    /* the short way round: from 350 to 10 degrees over the north */
    nm_move_fix(&m, 1, 0, m.y, 350, 0, 21000);
    for (uint32_t t = 21000; t < 24000; t += 80) nm_move_step(&m, t);
    nm_move_fix(&m, 1, 0, m.y, 10, 0, 24000);
    nm_move_step(&m, 24080);
    CHECK(m.dir > 349 || m.dir < 11);
    for (uint32_t t = 24160; t < 28000; t += 80) nm_move_step(&m, t);
    CHECK(fabsf(m.dir - 10) < 1);
    nm_move_fix(&m, 1, 0, m.y, -1, 0, 28000);       /* standing: no direction, the last one stays */
    nm_move_step(&m, 28080);
    CHECK(fabsf(m.dir - 10) < 1);
    nm_move_fix(&m, 1, 5000, 5000, 0, 0, 29000);    /* far off: no flight over the town */
    CHECK(m.x == 5000 && m.y == 5000);
    nm_move_fix(&m, 2, 5001, 5001, 90, 0, 30000);   /* another way with its own origin */
    CHECK(m.x == 5001 && m.dir == 90);
    /* a clock that stands still or goes round */
    nm_move_fix(&m, 2, 5001, 5001, 90, 36, 0xFFFFFFF0u);
    nm_move_step(&m, 0xFFFFFFF0u);
    nm_move_step(&m, 64);
    CHECK(m.x > 5001 && m.x < 5003);
}

static void zooming(void)
{
    CHECK(nm_zoom(0) > nm_zoom(30) && nm_zoom(30) > nm_zoom(60) && nm_zoom(60) > nm_zoom(110));
    CHECK(nm_zoom(-1) == nm_zoom(0) && nm_zoom(300) == nm_zoom(110) && nm_zoom(300) > 0.2f);
}

int main(void)
{
    tiles();
    drawing();
    shapes();
    moving();
    zooming();
    printf("navmap: %d failures\n", failures);
    return failures != 0;
}
