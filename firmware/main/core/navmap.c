// SPDX-License-Identifier: MIT
#include "navmap.h"

#include <math.h>
#include <string.h>

#define HEAD 8
#define ON_MS 2500           /* so long it goes on without a word from the phone */
#define LEAP 150.0f          /* metres: further than that it does not fly, it is there */

static int rd16(const uint8_t *p) { return (int16_t)(uint16_t)(p[0] | p[1] << 8); }
static int32_t rd32(const uint8_t *p)
{
    return (int32_t)((uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24);
}

bool nm_tile_ok(const uint8_t *t, size_t len)
{
    if (len <= HEAD || len > NM_BYTES) return false;
    size_t i = HEAD;
    while (i < len) {
        if (len - i < 6 || t[i] >= NM_KINDS || !t[i + 1]) return false;
        const size_t n = 2 + (size_t)t[i + 1] * 4;
        if (len - i < n) return false;
        i += n;
    }
    return true;
}

/* ---- drawing ---- */
static inline uint16_t mix(uint16_t below, uint16_t above, uint32_t a32)
{
    const uint32_t b = (below | (uint32_t)below << 16) & 0x07E0F81Fu, f = (above | (uint32_t)above << 16) & 0x07E0F81Fu;
    const uint32_t m = ((((f - b) * a32) >> 5) + b) & 0x07E0F81Fu;
    return (uint16_t)(m | m >> 16);
}

static inline void dab(uint16_t *p, uint16_t color, float cover)
{
    if (cover >= 0.97f) *p = color;
    else if (cover > 0.03f) *p = mix(*p, color, (uint32_t)(cover * 32));
}

typedef struct { float l, r; } span_t;

static void widen(span_t *s, float x)
{
    if (x < s->l) s->l = x;
    if (x > s->r) s->r = x;
}

/* The part of row y inside a line with round ends, R wide to each side; l > r: none. (nx, ny): its normal. */
static span_t row_of(float ax, float ay, float bx, float by, float nx, float ny, float R, float y)
{
    span_t s = { 1e9f, -1e9f };
    const float da = y - ay, db = y - by;
    if (da * da <= R * R) {
        const float q = sqrtf(R * R - da * da);
        widen(&s, ax - q);
        widen(&s, ax + q);
    }
    if (db * db <= R * R) {
        const float q = sqrtf(R * R - db * db);
        widen(&s, bx - q);
        widen(&s, bx + q);
    }
    const float dy = by - ay;
    if (fabsf(dy) > 1e-3f) {
        for (int k = -1; k <= 1; k += 2) {                  /* its two long edges */
            const float t = (y - (ay + (float)k * ny * R)) / dy;
            if (t >= 0 && t <= 1) widen(&s, ax + (float)k * nx * R + (bx - ax) * t);
        }
    }
    return s;
}

/* Cuts a line to what can be seen with a margin; false: nothing of it. */
static bool cut(const nm_canvas_t *c, float m, float *ax, float *ay, float *bx, float *by)
{
    const float dx = *bx - *ax, dy = *by - *ay;
    const float p[4] = { -dx, dx, -dy, dy };
    const float q[4] = { *ax + m, (float)c->w + m - *ax, *ay + m, (float)c->h + m - *ay };
    float t0 = 0, t1 = 1;
    for (int i = 0; i < 4; i++) {
        if (fabsf(p[i]) < 1e-6f) {
            if (q[i] < 0) return false;
            continue;
        }
        const float t = q[i] / p[i];
        if (p[i] < 0) t0 = fmaxf(t0, t);
        else t1 = fminf(t1, t);
    }
    if (t0 > t1) return false;
    const float x = *ax, y = *ay;
    *ax = x + dx * t0; *ay = y + dy * t0;
    *bx = x + dx * t1; *by = y + dy * t1;
    return true;
}

static void stroke(const nm_canvas_t *c, float ax, float ay, float bx, float by, float r, uint16_t color)
{
    if (!cut(c, r + 2, &ax, &ay, &bx, &by)) return;
    const float dx = bx - ax, dy = by - ay, len2 = dx * dx + dy * dy, len = sqrtf(len2);
    const float nx = len > 1e-3f ? -dy / len : 0, ny = len > 1e-3f ? dx / len : 0;
    int y0 = (int)floorf(fminf(ay, by) - r - 1), y1 = (int)ceilf(fmaxf(ay, by) + r + 1);
    if (y0 < 0) y0 = 0;
    if (y1 > c->h - 1) y1 = c->h - 1;
    for (int y = y0; y <= y1; y++) {
        const span_t out = row_of(ax, ay, bx, by, nx, ny, r + 0.5f, (float)y);
        if (out.l > out.r) continue;
        const span_t in = r > 0.5f ? row_of(ax, ay, bx, by, nx, ny, r - 0.5f, (float)y) : (span_t){ 1e9f, -1e9f };
        int x = (int)ceilf(fmaxf(out.l, 0));
        const int xe = (int)floorf(fminf(out.r, (float)(c->w - 1)));
        const int s0 = in.l <= in.r ? (int)ceilf(fmaxf(in.l, 0)) : xe + 1;
        const int s1 = in.l <= in.r ? (int)floorf(fminf(in.r, (float)(c->w - 1))) : xe;
        uint16_t *row = c->px + (size_t)y * (size_t)c->w;
        while (x <= xe) {
            if (x >= s0 && x <= s1) {
                for (; x <= s1; x++) row[x] = color;
                continue;
            }
            const float px = (float)x - ax, py = (float)y - ay;
            float t = len2 > 1e-6f ? (px * dx + py * dy) / len2 : 0;
            t = t < 0 ? 0 : t > 1 ? 1 : t;
            const float ex = px - dx * t, ey = py - dy * t;
            dab(&row[x], color, r + 0.5f - sqrtf(ex * ex + ey * ey));
            x++;
        }
    }
}

void nm_dot(const nm_canvas_t *c, float x, float y, float r, uint16_t color) { stroke(c, x, y, x, y, r, color); }

typedef struct { float ox, oy, ex, ey, s, c, k, cx, cy; } view_t;

static void place(const view_t *v, const uint8_t *p, float *x, float *y)
{
    const float e = v->ox + (float)rd16(p) - v->ex, n = v->oy + (float)rd16(p + 2) - v->ey;
    *x = v->cx + (e * v->c - n * v->s) * v->k;
    *y = v->cy - (e * v->s + n * v->c) * v->k;
}

static void lines(const nm_canvas_t *c, const uint8_t *t, size_t len, const view_t *v, int kind, float r, uint16_t color)
{
    for (size_t i = HEAD; i < len; i += 2 + (size_t)t[i + 1] * 4) {
        if (t[i] != kind) continue;
        const uint8_t *p = t + i + 2;
        float ax, ay;
        place(v, p, &ax, &ay);
        if (t[i + 1] == 1) nm_dot(c, ax, ay, r, color);
        for (int k = 1; k < t[i + 1]; k++) {
            float bx, by;
            place(v, p + k * 4, &bx, &by);
            stroke(c, ax, ay, bx, by, r, color);
            ax = bx;
            ay = by;
        }
    }
}

void nm_draw(const nm_canvas_t *c, const uint8_t *tile, size_t len, const nm_eye_t *eye, const nm_colors_t *col,
             const uint16_t *behind)
{
    const size_t n = (size_t)c->w * (size_t)c->h;
    if (behind) memcpy(c->px, behind, n * 2);
    else for (size_t i = 0; i < n; i++) c->px[i] = col->back;
    const float a = eye->dir * 0.01745329f;
    const view_t v = { (float)rd32(tile), (float)rd32(tile + 4), eye->x, eye->y, sinf(a), cosf(a), eye->zoom,
                       (float)c->ox, (float)c->oy };
    lines(c, tile, len, &v, NM_PATH, 1.2f, col->path);
    lines(c, tile, len, &v, NM_STREET, 3.0f, col->street);
    lines(c, tile, len, &v, NM_MAIN, 5.0f, col->main);
    lines(c, tile, len, &v, NM_WAY, 11.0f, col->way_edge);
    lines(c, tile, len, &v, NM_WAY, 8.0f, col->way);
    lines(c, tile, len, &v, NM_GOAL, 15.0f, col->goal);
    lines(c, tile, len, &v, NM_GOAL, 8.0f, col->way);
    for (int y = 0; y < c->fade && y < c->h; y++) {
        uint16_t *row = c->px + (size_t)y * (size_t)c->w;
        const uint32_t a32 = (uint32_t)(32 * y / c->fade);
        const uint16_t *b = behind ? behind + (size_t)y * (size_t)c->w : NULL;
        for (int x = 0; x < c->w; x++) {
            const uint16_t from = b ? b[x] : col->back;
            if (row[x] != from) row[x] = mix(from, row[x], a32);
        }
    }
}

/* An arrow head with a notch, point up, and an edge around it. By the distance to its four sides. */
void nm_arrow(const nm_canvas_t *c, float cx, float cy, float size, uint16_t fill, uint16_t edge)
{
    const float P[4][2] = { { 0, -1.15f * size }, { 0.85f * size, 0.95f * size }, { 0, 0.5f * size }, { -0.85f * size, 0.95f * size } };
    const int R = (int)(size * 1.2f) + 6;
    for (int j = -R; j <= R; j++) {
        const int y = (int)cy + j;
        if (y < 0 || y >= c->h) continue;
        for (int i = -R; i <= R; i++) {
            const int x = (int)cx + i;
            if (x < 0 || x >= c->w) continue;
            float d2 = 1e9f;
            bool in = false;
            for (int k = 0, l = 3; k < 4; l = k++) {
                const float ax = P[k][0], ay = P[k][1], ux = P[l][0] - ax, uy = P[l][1] - ay;
                const float wx = (float)i - ax, wy = (float)j - ay;
                float t = (wx * ux + wy * uy) / (ux * ux + uy * uy);
                t = t < 0 ? 0 : t > 1 ? 1 : t;
                const float ex = wx - ux * t, ey = wy - uy * t;
                d2 = fminf(d2, ex * ex + ey * ey);
                if ((ay > (float)j) != (P[l][1] > (float)j) && (float)i < ux * ((float)j - ay) / uy + ax) in = !in;
            }
            const float d = in ? -sqrtf(d2) : sqrtf(d2);
            uint16_t *p = &c->px[(size_t)y * (size_t)c->w + (size_t)x];
            dab(p, edge, 4.5f - d);
            dab(p, fill, 0.5f - d);
        }
    }
}

float nm_zoom(float kmh)
{
    static const float AT[][2] = { { 0, 1.5f }, { 12, 1.35f }, { 30, 1.0f }, { 60, 0.68f }, { 110, 0.42f } };
    if (kmh <= 0) return AT[0][1];
    for (int i = 1; i < 5; i++) {
        if (kmh < AT[i][0])
            return AT[i - 1][1] + (AT[i][1] - AT[i - 1][1]) * (kmh - AT[i - 1][0]) / (AT[i][0] - AT[i - 1][0]);
    }
    return AT[4][1];
}

/* ---- moving ---- */
void nm_move_fix(nm_move_t *m, int64_t trip, float x, float y, float dir, float kmh, uint32_t now)
{
    const bool fresh = !m->on || m->trip != trip || hypotf(x - m->x, y - m->y) > LEAP;
    m->fx = x;
    m->fy = y;
    if (dir >= 0) m->fdir = dir;
    m->v = kmh > 1 ? kmh / 3.6f : 0;
    m->told = now;
    if (fresh) {
        m->on = true;
        m->trip = trip;
        m->x = x;
        m->y = y;
        m->dir = m->fdir;
        m->last = now;
    }
}

bool nm_move_step(nm_move_t *m, uint32_t now)
{
    if (!m->on) return false;
    const uint32_t ms = now - m->last;
    if (!ms) return false;
    m->last = now;
    const float dt = ms > 500 ? 0.5f : (float)ms / 1000;
    /* where the owner must be by now, if nothing changed */
    const uint32_t since = now - m->told < ON_MS ? now - m->told : ON_MS;
    const float a = m->fdir * 0.01745329f, gone = m->v * (float)since / 1000;
    const float tx = m->fx + sinf(a) * gone, ty = m->fy + cosf(a) * gone;
    const float k = 1 - expf(-dt / 0.45f);
    float turn = fmodf(m->fdir - m->dir + 540, 360) - 180;
    if (fabsf(turn) < 0.3f && fabsf(tx - m->x) < 0.1f && fabsf(ty - m->y) < 0.1f) return false;
    m->x += (tx - m->x) * k;
    m->y += (ty - m->y) * k;
    m->dir = fmodf(m->dir + turn * k + 360, 360);
    return true;
}
