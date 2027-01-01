// SPDX-License-Identifier: MIT
// A small made-up town as the phone would send it: blocks of streets, two wide roads and a way through them.
#pragma once
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef struct { uint8_t b[2048]; size_t n; } tile_t;

static void tile_16(tile_t *t, int v) { t->b[t->n++] = (uint8_t)v; t->b[t->n++] = (uint8_t)(v >> 8); }
static void tile_line(tile_t *t, int kind, int n, const int (*p)[2])
{
    if (t->n + 2 + (size_t)n * 4 > 2047) return;
    t->b[t->n++] = (uint8_t)kind;
    t->b[t->n++] = (uint8_t)n;
    for (int i = 0; i < n; i++) { tile_16(t, p[i][0]); tile_16(t, p[i][1]); }
}

/* The whole line for sim_phone_push(). */
static const char *tile_town(int trip)
{
    static char out[3000];
    tile_t t = { .n = 0 };
    for (int i = 0; i < 4; i++) tile_16(&t, 0);
    for (int i = -4; i <= 4; i++) {
        const int a[2][2] = { { i * 130, -500 }, { i * 130 + 40, 700 } }, b[2][2] = { { -560, i * 140 }, { 560, i * 140 - 30 } };
        tile_line(&t, i == -2 ? 1 : 2, 2, a);
        tile_line(&t, i == 1 ? 1 : 2, 2, b);
    }
    const int park[6][2] = { { 30, 20 }, { 60, 60 }, { 110, 70 }, { 120, 110 }, { 70, 125 }, { 40, 90 } };
    tile_line(&t, 3, 6, park);
    const int way[7][2] = { { 0, -300 }, { 17, 139 }, { 60, 138 }, { 146, 135 }, { 150, 275 }, { 165, 400 }, { 330, 396 } };
    tile_line(&t, 0, 7, way);
    const int goal[1][2] = { { 330, 396 } };
    tile_line(&t, 4, 1, goal);
    static const char A[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    size_t n = (size_t)snprintf(out, sizeof(out), "GB({\"t\":\"map\",\"id\":%d,\"icon\":\"", trip);
    for (size_t i = 0; i < t.n; i += 3) {
        const uint32_t v = (uint32_t)t.b[i] << 16 | (i + 1 < t.n ? (uint32_t)t.b[i + 1] << 8 : 0) | (i + 2 < t.n ? t.b[i + 2] : 0);
        out[n++] = A[v >> 18]; out[n++] = A[v >> 12 & 63];
        out[n++] = i + 1 < t.n ? A[v >> 6 & 63] : '='; out[n++] = i + 2 < t.n ? A[v & 63] : '=';
    }
    strcpy(out + n, "\"})");
    return out;
}
