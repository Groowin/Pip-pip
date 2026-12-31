// SPDX-License-Identifier: MIT
// Edith's face: two glowing robot eyes drawn with LVGL vector primitives in a 400 x 400 design space.
// Eye shapes come from core/eyes.c and every expression change eases in over 220 ms. Each tick
// measures what the next frame will draw and invalidates only the old and new areas, so a calm face
// redraws two small rectangles, not the whole screen.
#include "face.h"

#include <math.h>
#include <string.h>

#include "eyes.h"
#include "icons.h"

LV_FONT_DECLARE(font_edith_m)
LV_FONT_DECLARE(font_edith_l)

#define TICK_MS   33        /* 30 fps: smooth on a watch, half the CPU of 60 */
#define MAX_FX    16
#define PI_F      3.14159265f
#define EXPR_MS   220       /* expression change */
#define GAZE_MS   160       /* gaze move */
#define GAZE_MAX  40.0f     /* design px */
#define EYE_Y     (-12.0f)  /* eye centre line */
#define EXT_DRAW  48        /* screen px the glow and particles may reach outside the box */
#define FX_STEP   33.0f     /* particle speeds are per 33 ms */

/* eye light per character (pet_species_t order) */
static const uint32_t EYE_COL[PET_SP_COUNT] = { 0x7FE7FF, 0x9CFF8A, 0xD6E2FF, 0xFFC94A, 0xFF8A4C };

#define C_WHITE  lv_color_hex(0xFFFFFF)
#define C_BLUSH  lv_color_hex(0xFF7FA8)
#define C_SICK   lv_color_hex(0x8BD17C)
#define C_ANGRY  lv_color_hex(0xFF4A4A)
#define C_LOVE   lv_color_hex(0xFF6FA5)
#define C_TEAR   lv_color_hex(0x7FC8FF)
#define C_METAL  lv_color_hex(0xC3CBE2)
#define C_PAGE   lv_color_hex(0xF2ECDD)
#define C_PRINT  lv_color_hex(0xB8AF99)
#define C_COVER  lv_color_hex(0x9A5B3A)
#define C_GLASS  lv_color_hex(0xE0B878)

/* thinking: hmm, then book and magnifying glass in turns */
#define HMM_MS    1500
#define BOOK_MS   7000
#define LENS_MS   4200
#define RISE_MS   320       /* the book comes up, the glass comes in */
#define LINE_MS   400       /* one line of the book */
#define LINES     3         /* on a page */
#define TURN_MS   420       /* a page turns */
typedef enum { DO_NOTHING = 0, DO_HMM, DO_BOOK, DO_LENS } doing_t;

typedef struct {
    uint8_t kind;
    float x, y, vx, vy;   /* design px, speed per 33 ms */
    uint16_t life, max;   /* ms */
    float size;
} fx_t;

typedef struct {
    face_look_t look;
    face_mode_t mode;
    uint32_t mode_t0;
    lv_timer_t *timer;
    uint32_t t;           /* face clock, ms */
    uint32_t last_tick;
    uint32_t rng;
    /* expression */
    pet_face_t react;
    uint32_t react_until;
    int shown;            /* expression and doing_t the eyes are moving to */
    eye_anim_t anim;
    eye_blink_t blink;
    float blink_v;        /* 0..1 closure this frame */
    /* gaze, design px */
    float g0x, g0y, gtx, gty;
    uint32_t g_t0;
    uint32_t look_hold_until;
    uint32_t next_glance;
    /* motion */
    uint32_t squash_start;
    float squash_amp;
    uint32_t wobble_until;
    float breath_override;  /* < 0: off */
    bool talking, listening;
    float mic_level;
    uint32_t next_zzz, next_tear;
    bool paused;
    bool own_bg;
    lv_color_t bg;
    /* redraw bookkeeping */
    bool dirty_all;
    bool have_drawn;
    lv_area_t drawn;      /* screen area the last frame covered */
    uint32_t drawn_sig;   /* what it looked like (pen_t.sig) */
    lv_area_t real;       /* everything painted since then: something else may have had it drawn in a newer state */
    fx_t fx[MAX_FX];
} face_t;

/* ---- pen: design space -> screen. layer NULL = measure only ------------------------------------- */
typedef struct {
    lv_layer_t *layer;
    lv_area_t *box;   /* grows to cover everything drawn */
    float ox, oy;     /* screen position of design (0,0) */
    float kx, ky;     /* scale */
    lv_color_t bg;    /* colour behind the face, for eyelids */
    uint32_t *sig;    /* measuring: hash of everything drawn, to skip frames that look the same */
} pen_t;

static int32_t PX(const pen_t *p, float x) { return (int32_t)lroundf(p->ox + x * p->kx); }
static int32_t PY(const pen_t *p, float y) { return (int32_t)lroundf(p->oy + y * p->ky); }

static void sig_mix(const pen_t *p, uint32_t v)
{
    if (p->sig) *p->sig = (*p->sig ^ v) * 16777619u;   /* FNV-1a */
}

static uint32_t col_key(lv_color_t c) { return ((uint32_t)c.red << 16) | ((uint32_t)c.green << 8) | c.blue; }

static void cover(const pen_t *p, int32_t x1, int32_t y1, int32_t x2, int32_t y2)
{
    sig_mix(p, (uint32_t)x1);
    sig_mix(p, (uint32_t)y1);
    sig_mix(p, (uint32_t)x2);
    sig_mix(p, (uint32_t)y2);
    lv_area_t *b = p->box;
    if (!b || x2 < x1 || y2 < y1) return;
    if (b->x2 < b->x1) {
        b->x1 = x1; b->y1 = y1; b->x2 = x2; b->y2 = y2;
        return;
    }
    if (x1 < b->x1) b->x1 = x1;
    if (y1 < b->y1) b->y1 = y1;
    if (x2 > b->x2) b->x2 = x2;
    if (y2 > b->y2) b->y2 = y2;
}

/* Rounded rectangle centred at (x, y). radius < 0: fully round. */
static void rrect2(const pen_t *p, float x, float y, float w, float h, float radius, lv_color_t top, lv_color_t bot,
                   lv_opa_t opa)
{
    if (w <= 0 || h <= 0) return;
    lv_area_t a = { PX(p, x - w / 2), PY(p, y - h / 2), PX(p, x + w / 2) - 1, PY(p, y + h / 2) - 1 };
    if (a.x2 < a.x1) a.x2 = a.x1;
    if (a.y2 < a.y1) a.y2 = a.y1;
    cover(p, a.x1, a.y1, a.x2, a.y2);
    sig_mix(p, col_key(top));
    sig_mix(p, col_key(bot) ^ ((uint32_t)opa << 24));
    sig_mix(p, (uint32_t)lroundf(radius));
    if (!p->layer) return;
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    float k = p->kx < p->ky ? p->kx : p->ky;
    d.radius = radius < 0 ? LV_RADIUS_CIRCLE : (int32_t)lroundf(radius * k);
    d.bg_color = top;
    d.bg_opa = opa;
    if (!lv_color_eq(top, bot)) {
        d.bg_grad.dir = LV_GRAD_DIR_VER;
        d.bg_grad.stops[0].color = top;
        d.bg_grad.stops[0].frac = 0;
        d.bg_grad.stops[0].opa = d.bg_opa;
        d.bg_grad.stops[1].color = bot;
        d.bg_grad.stops[1].frac = 255;
        d.bg_grad.stops[1].opa = d.bg_opa;
        d.bg_grad.stops_count = 2;
    }
    lv_draw_rect(p->layer, &d, &a);
}

static void rrect(const pen_t *p, float x, float y, float w, float h, float radius, lv_color_t c, lv_opa_t opa)
{
    rrect2(p, x, y, w, h, radius, c, c, opa);
}

static void blob(const pen_t *p, float x, float y, float w, float h, lv_color_t c, lv_opa_t opa)
{
    rrect2(p, x, y, w, h, -1, c, c, opa);
}

static void arc(const pen_t *p, float x, float y, float r, float a0, float a1, float width, lv_color_t c)
{
    int32_t cx = PX(p, x), cy = PY(p, y);
    int32_t rad = (int32_t)lroundf(r * p->kx);
    if (rad <= 0) return;
    cover(p, cx - rad, cy - rad, cx + rad, cy + rad);
    sig_mix(p, (uint32_t)lroundf(a0) << 16 ^ (uint32_t)lroundf(a1));
    sig_mix(p, (uint32_t)lroundf(width * p->kx) ^ col_key(c) << 8);
    if (!p->layer) return;
    lv_draw_arc_dsc_t d;
    lv_draw_arc_dsc_init(&d);
    d.center.x = cx;
    d.center.y = cy;
    d.radius = (uint16_t)rad;
    d.start_angle = (lv_value_precise_t)a0;
    d.end_angle = (lv_value_precise_t)a1;
    d.width = (int32_t)lroundf(width * p->kx);
    if (d.width < 2) d.width = 2;
    if (d.width > rad) d.width = rad;
    d.color = c;
    d.opa = LV_OPA_COVER;
    d.rounded = 1;
    lv_draw_arc(p->layer, &d);
}

static void tri(const pen_t *p, float x1, float y1, float x2, float y2, float x3, float y3, lv_color_t c)
{
    int32_t ax = PX(p, x1), ay = PY(p, y1), bx = PX(p, x2), by = PY(p, y2), qx = PX(p, x3), qy = PY(p, y3);
    cover(p, LV_MIN3(ax, bx, qx), LV_MIN3(ay, by, qy), LV_MAX3(ax, bx, qx), LV_MAX3(ay, by, qy));
    sig_mix(p, (uint32_t)ax << 16 ^ (uint32_t)ay);
    sig_mix(p, (uint32_t)bx << 16 ^ (uint32_t)by);
    sig_mix(p, (uint32_t)qx << 16 ^ (uint32_t)qy);
    sig_mix(p, col_key(c));
    if (!p->layer) return;
    lv_draw_triangle_dsc_t d;
    lv_draw_triangle_dsc_init(&d);
    d.p[0].x = ax;
    d.p[0].y = ay;
    d.p[1].x = bx;
    d.p[1].y = by;
    d.p[2].x = qx;
    d.p[2].y = qy;
    d.color = c;
    d.opa = LV_OPA_COVER;
    lv_draw_triangle(p->layer, &d);
}

static void line(const pen_t *p, float x1, float y1, float x2, float y2, float width, lv_color_t c)
{
    const int32_t ax = PX(p, x1), ay = PY(p, y1), bx = PX(p, x2), by = PY(p, y2);
    const int32_t w = LV_MAX(2, (int32_t)lroundf(width * p->kx)), r = w / 2 + 1;
    cover(p, LV_MIN(ax, bx) - r, LV_MIN(ay, by) - r, LV_MAX(ax, bx) + r, LV_MAX(ay, by) + r);
    sig_mix(p, col_key(c) ^ (uint32_t)w << 24);
    if (!p->layer) return;
    lv_draw_line_dsc_t d;
    lv_draw_line_dsc_init(&d);
    d.p1.x = ax;
    d.p1.y = ay;
    d.p2.x = bx;
    d.p2.y = by;
    d.width = w;
    d.color = c;
    d.round_start = d.round_end = 1;
    lv_draw_line(p->layer, &d);
}

static void glyph(const pen_t *p, float x, float y, const char *txt, const lv_font_t *font, lv_color_t c, lv_opa_t opa)
{
    int32_t h = lv_font_get_line_height(font);
    int32_t cx = PX(p, x), cy = PY(p, y);
    lv_area_t a = { cx - 30, cy - h / 2, cx + 30, cy + h / 2 };
    cover(p, a.x1, a.y1, a.x2, a.y2);
    for (const char *c = txt; *c; c++) sig_mix(p, (uint8_t)*c);
    sig_mix(p, col_key(c) ^ (uint32_t)opa << 24 ^ (uint32_t)(uintptr_t)font);
    if (!p->layer) return;
    lv_draw_label_dsc_t d;
    lv_draw_label_dsc_init(&d);
    d.text = txt;
    d.font = font;
    d.color = c;
    d.opa = opa;
    d.align = LV_TEXT_ALIGN_CENTER;
    lv_draw_label(p->layer, &d, &a);
}

static void heart(const pen_t *p, float x, float y, float s, lv_color_t c)
{
    float r = s * 0.29f;
    blob(p, x - r * 0.95f, y - r * 0.35f, r * 2, r * 2, c, LV_OPA_COVER);
    blob(p, x + r * 0.95f, y - r * 0.35f, r * 2, r * 2, c, LV_OPA_COVER);
    tri(p, x - s * 0.55f, y - r * 0.05f, x + s * 0.55f, y - r * 0.05f, x, y + s * 0.55f, c);
}

/* ---- state helpers ----------------------------------------------------------------------------- */
static uint32_t rnd(face_t *f)
{
    uint32_t x = f->rng;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    f->rng = x;
    return x;
}

static float frand(face_t *f, float lo, float hi) { return lo + (hi - lo) * (float)(rnd(f) % 10000) / 10000.0f; }

static pet_face_t current_expr(const face_t *f)
{
    if (f->react_until && f->t < f->react_until) return f->react;
    return PET_FACE_IDLE;
}

/* What she is doing and for how long, ms. */
static doing_t doing(const face_t *f, uint32_t *since)
{
    if (f->mode != FACE_THINKING) return DO_NOTHING;
    uint32_t t = f->t - f->mode_t0;
    *since = t;
    if (t < HMM_MS) return DO_HMM;
    t = (t - HMM_MS) % (BOOK_MS + LENS_MS);
    *since = t < BOOK_MS ? t : t - BOOK_MS;
    return t < BOOK_MS ? DO_BOOK : DO_LENS;
}

static eye_shape_t eyes_doing(pet_face_t ex, doing_t d)
{
    eye_shape_t e = eyes_for_face(d == DO_NOTHING ? ex : PET_FACE_IDLE);
    if (d == DO_HMM) {
        e.lid_top = 0.16f;
        e.h = 136;
    } else if (d == DO_BOOK) {        /* smaller and higher: the book is below them */
        e.w = 104;
        e.h = 92;
        e.radius = 38;
        e.dy = -48;
    } else if (d == DO_LENS) {
        e.w = 108;
        e.h = 126;
    }
    return e;
}

static float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

static void gaze_now(const face_t *f, float *x, float *y)
{
    float u = eyes_ease((float)(f->t - f->g_t0) / GAZE_MS);
    *x = f->g0x + (f->gtx - f->g0x) * u;
    *y = f->g0y + (f->gty - f->g0y) * u;
}

static void gaze_go(face_t *f, float x, float y)
{
    gaze_now(f, &f->g0x, &f->g0y);
    f->gtx = clampf(x, -GAZE_MAX, GAZE_MAX);
    f->gty = clampf(y, -GAZE_MAX, GAZE_MAX);
    f->g_t0 = f->t;
}

static lv_color_t eye_color(const face_t *f, pet_face_t ex)
{
    unsigned sp = (unsigned)f->look.species < PET_SP_COUNT ? (unsigned)f->look.species : 0;
    lv_color_t c = lv_color_hex(EYE_COL[sp]);
    if (ex == PET_FACE_SICK) c = lv_color_mix(C_SICK, c, 150);
    else if (ex == PET_FACE_ANGRY) c = lv_color_mix(C_ANGRY, c, 200);
    else if (ex == PET_FACE_LOVE) c = lv_color_mix(C_LOVE, c, 160);
    return c;
}

/* ---- what she looks things up with ----------------------------------------------------------------- */
#define ROUND_MS (2 * LINES * LINE_MS + TURN_MS)     /* both pages, then the next ones */

/* Where in the book her eyes are: page 0 or 1, line, how far along it; page 2: the page is turning. */
static int reading(uint32_t t, int *ln, float *along)
{
    t = t % ROUND_MS;
    if (t >= 2 * LINES * LINE_MS) {
        *ln = 0;
        *along = (float)(t - 2 * LINES * LINE_MS) / TURN_MS;
        return 2;
    }
    *ln = (int)(t / LINE_MS) % LINES;
    *along = (float)(t % LINE_MS) / LINE_MS;
    return (int)(t / LINE_MS) / LINES;
}

static float rising(uint32_t t, uint32_t total)
{
    const float in = eyes_ease((float)t / RISE_MS);
    const float out = t + RISE_MS > total ? eyes_ease((float)(total - t) / RISE_MS) : 1;
    return in < out ? in : out;
}

static void draw_book(const pen_t *p, uint32_t t, lv_color_t light)
{
    static const float LEN[2][LINES] = { { 78, 70, 78 }, { 78, 78, 46 } };
    const float up = rising(t, BOOK_MS);
    const float y = 108 + (1 - up) * 60;
    if (up <= 0.05f) return;
    const lv_opa_t o = (lv_opa_t)(255 * up);
    int ln;
    float along;
    const int page = reading(t, &ln, &along);

    rrect(p, 0, y + 4, 226, 88, 14, C_COVER, o);
    for (int side = 0; side < 2; side++) {
        const float x = side ? 53 : -53;
        rrect(p, x, y, 102, 76, 7, C_PAGE, o);
        for (int i = 0; i < LINES; i++) {
            const float w = LEN[side][i], left = x - 39, ly = y - 20 + 20 * i;
            rrect(p, left + w / 2, ly, w, 7, 3, C_PRINT, o);
            if (page == side && i <= ln) {     /* what she has read of this page is lit */
                const float done = i < ln ? w : 8 + (w - 8) * along;
                rrect(p, left + done / 2, ly, done, 7, 3, lv_color_mix(light, lv_color_hex(0x20405A), 120), o);
            }
        }
    }
    if (page == 2) {                           /* a page goes over from right to left */
        const float c = cosf(along * PI_F), w = 102 * fabsf(c);
        const float h = 76 + 14 * sinf(along * PI_F);
        rrect(p, c > 0 ? w / 2 + 2 : -w / 2 - 2, y - (h - 76) / 2, w, h, 7, lv_color_hex(c > 0 ? 0xFFFBF0 : 0xE2DAC6), o);
    }
    rrect(p, 0, y, 5, 78, 2, lv_color_hex(0xCFC5AE), o);
}

static void draw_glasses(const pen_t *p, const float *cx, float cy, float up)
{
    const float r = 74, y = cy - (1 - up) * 40;
    for (int i = 0; i < 2; i++) arc(p, cx[i], y, r, 0, 360, 8, C_GLASS);
    arc(p, (cx[0] + cx[1]) / 2, y + 2, 17, 200, 340, 8, C_GLASS);
}

static float lens_x(uint32_t t) { return 104 * sinf((float)t / 560.0f); }

static void draw_lens(const pen_t *p, uint32_t t, float cy)
{
    const float out = (1 - rising(t, LENS_MS)) * 260;
    const float x = lens_x(t) + out, y = cy + 8 * sinf((float)t / 300.0f) + out * 0.4f, r = 84;
    blob(p, x, y, 2 * r - 8, 2 * r - 8, C_WHITE, 26);
    line(p, x + r * 0.72f, y + r * 0.72f, x + r * 0.72f + 52, y + r * 0.72f + 52, 22, C_COVER);
    arc(p, x, y, r, 0, 360, 12, C_METAL);
    arc(p, x, y, r - 22, 200, 245, 7, C_WHITE);
}

static void draw_hmm(const pen_t *p, uint32_t t)
{
    for (int i = 0; i < 3; i++) {
        const float u = clampf(((float)t - 250.0f * i - 150) / 180.0f, 0, 1);
        if (u > 0) blob(p, 44 + 34.0f * i, -126 - 9.0f * i, 22 * u, 22 * u, C_WHITE, 235);
    }
}

/* ---- particles --------------------------------------------------------------------------------- */
static void draw_fx(const pen_t *p, const face_t *f)
{
    for (int i = 0; i < MAX_FX; i++) {
        const fx_t *e = &f->fx[i];
        if (!e->life) continue;
        float u = (float)e->life / e->max;          /* 1 -> 0 */
        lv_opa_t o = (lv_opa_t)(u < 0.3f ? 255 * u / 0.3f : 255);
        switch (e->kind) {
        case FX_HEART: glyph(p, e->x, e->y, ICON_HEART, &font_edith_l, lv_color_hex(0xFF5C8A), o); break;
        case FX_STAR: glyph(p, e->x, e->y, ICON_STAR, &font_edith_m, lv_color_hex(0xFFD54A), o); break;
        case FX_SPARKLE: glyph(p, e->x, e->y, ICON_STAR, &font_edith_m, lv_color_hex(0xFFFFFF), o); break;
        case FX_NOTE: glyph(p, e->x, e->y, ICON_MUSIC, &font_edith_m, lv_color_hex(0x7FE3FF), o); break;
        case FX_ZZZ: glyph(p, e->x, e->y, e->size > 1.1f ? "Z" : "z", &font_edith_l, lv_color_hex(0xB9A8FF), o); break;
        case FX_TEAR: blob(p, e->x, e->y, 12, 18, C_TEAR, o); break;
        case FX_BUBBLE: arc(p, e->x, e->y, 10 * e->size, 0, 360, 3, lv_color_hex(0xBDEBFF)); break;
        default: break;
        }
    }
}

static void spawn(face_t *f, face_fx_t kind, float x, float y)
{
    for (int i = 0; i < MAX_FX; i++) {
        fx_t *e = &f->fx[i];
        if (e->life) continue;
        memset(e, 0, sizeof(*e));
        e->kind = (uint8_t)kind;
        e->x = x;
        e->y = y;
        e->size = frand(f, 0.8f, 1.3f);
        uint16_t steps;
        switch (kind) {
        case FX_ZZZ: e->vx = 0.6f; e->vy = -0.9f; steps = 90; break;
        case FX_TEAR: e->vx = 0; e->vy = 1.5f; steps = 40; break;
        case FX_STAR: e->vx = frand(f, -3, 3); e->vy = frand(f, -3, 3); steps = 45; break;
        default: e->vx = frand(f, -1.2f, 1.2f); e->vy = frand(f, -3.2f, -1.6f); steps = 60; break;
        }
        e->max = (uint16_t)(steps * (uint16_t)FX_STEP);
        e->life = e->max;
        return;
    }
}

/* ---- the robot ---------------------------------------------------------------------------------- */
static void render(const face_t *f, const pen_t *world)
{
    const pet_face_t ex = current_expr(f);
    uint32_t since = 0;
    const doing_t act = doing(f, &since);
    const bool sleeping = ex == PET_FACE_SLEEPING && act == DO_NOTHING;
    const float t = (float)f->t;
    eye_shape_t e = eye_anim_at(&f->anim, f->t);
    const lv_color_t col = eye_color(f, ex);

    /* whole-face motion; slow idle motion moves in 200 ms steps so a calm face repaints ~5 times a
     * second instead of every frame (sub-pixel drift of many edges changed some pixel every frame) */
    const float slow = (float)(f->t - f->t % 200);
    float sc = 1;
    if (f->breath_override >= 0) sc *= 0.85f + 0.30f * clampf(f->breath_override, 0, 1);
    else sc *= 1 + 0.012f * sinf(slow / (sleeping ? 1100.0f : 700.0f));
    float sq = 0;
    if (f->squash_amp > 0) {
        float u = (float)(f->t - f->squash_start);
        sq = f->squash_amp * expf(-u / 220.0f) * cosf(u / 50.0f);
    }
    float bx = 0, by = 3 * sinf(slow / 900.0f);
    if (f->wobble_until && f->t < f->wobble_until) bx += sinf(t / 28.0f) * 10;
    if (act == DO_NOTHING && ex == PET_FACE_DIZZY) bx += sinf(t / 200.0f) * 8;
    if (act == DO_NOTHING && (ex == PET_FACE_HAPPY || ex == PET_FACE_LOVE)) {
        /* two little hops every 4 s, calm in between (a non-stop bounce repaints every frame) */
        float ph = (float)(f->t % 4000);
        if (ph < 170.0f * 2 * PI_F) by -= fabsf(sinf(ph / 170.0f)) * 10;
    }
    if (f->talking && !sleeping) {
        float lvl = f->mic_level > 0 ? f->mic_level : 1;
        by -= 6 * lvl * fabsf(sinf(t / 110.0f));
    }
    if (f->listening && !sleeping) {
        e.h *= 1.1f;
        e.w *= 1.04f;
        by -= 8 + 6 * f->mic_level;   /* lean toward the microphone */
    }
    float gx, gy;
    gaze_now(f, &gx, &gy);
    if (act == DO_HMM) {              /* up to one side, then to the other */
        const float side = eyes_ease(((float)since - 650) / 260.0f) * 2 - 1;
        const float in = eyes_ease((float)since / 200.0f);
        gx = 34 * side * in;
        gy = -34 * in;
    } else if (act == DO_BOOK) {
        int ln;
        float along;
        const int page = reading(since, &ln, &along);
        const float k = rising(since, BOOK_MS);
        gx = k * (page == 2 ? 26 - 62 * eyes_ease(along) : (page ? 0.0f : -36.0f) + 26 * along);
        gy = k * (8 + 5.0f * (float)ln);
    } else if (act == DO_LENS) {
        gx = lens_x(since) * 0.22f;
        gy = 0;
    }

    pen_t p = *world;
    p.kx = world->kx * sc * (1 + sq);
    p.ky = world->ky * sc * (1 - sq);
    p.ox = world->ox + bx * world->kx;
    p.oy = world->oy + by * world->ky;

    const float h = e.h * (1 - 0.9f * f->blink_v);
    float cx[2], cy[2], lid[2], ew[2], eh[2];
    for (int i = 0; i < 2; i++) {
        float s = i ? 1.0f : -1.0f;
        cx[i] = s * e.gap / 2 + e.dx + gx;
        cy[i] = EYE_Y + e.dy + gy;
        lid[i] = e.lid_top;
        if (act == DO_HMM && i == 1) lid[i] += 0.16f;      /* one eye narrower: a raised brow */
        lid[i] = clampf(lid[i], 0, 0.95f);
        ew[i] = e.w;
        eh[i] = h;
        if (act == DO_LENS) {                              /* what is behind the glass looks larger */
            const float off = fabsf(lens_x(since) + (1 - rising(since, LENS_MS)) * 260 - cx[i]);
            const float k = 1 + 0.26f * clampf(1.3f - off / 80, 0, 1);
            ew[i] *= k;
            eh[i] *= k;
        }
    }

    /* eyes, then what is inside them, then the lids on top */
    for (int i = 0; i < 2; i++) rrect(&p, cx[i], cy[i], ew[i], eh[i], e.radius, col, LV_OPA_COVER);
    for (int i = 0; i < 2; i++) {
        if (h < e.h * 0.5f) continue;
        if (act == DO_NOTHING && ex == PET_FACE_LOVE) {
            heart(&p, cx[i], cy[i] + 4, e.w * 0.55f, lv_color_hex(0xFFE3EE));
        } else if (act == DO_NOTHING && ex == PET_FACE_DIZZY) {
            float r = (e.w < h ? e.w : h) * 0.32f, a = fmodf(t * 0.4f, 360);
            arc(&p, cx[i], cy[i], r, a, a + 260, 9, p.bg);
            arc(&p, cx[i], cy[i], r * 0.45f, a + 180, a + 400, 7, p.bg);
        } else {
            float hs = ew[i] * e.pupil * 0.42f;
            blob(&p, cx[i] - ew[i] * 0.2f + gx * 0.15f, cy[i] - eh[i] * 0.22f, hs, hs, C_WHITE, 220);
            blob(&p, cx[i] + ew[i] * 0.2f, cy[i] + eh[i] * 0.22f, hs * 0.4f, hs * 0.4f, C_WHITE, 170);
        }
    }
    for (int i = 0; i < 2; i++) {
        float s = i ? 1.0f : -1.0f;
        float top = cy[i] - eh[i] / 2, bot = cy[i] + eh[i] / 2;
        float l = cx[i] - ew[i] / 2 - 3, r = cx[i] + ew[i] / 2 + 3;
        float d = tanf(e.tilt) * ew[i] / 2;   /* + : inner corner lower */
        if (lid[i] > 0.01f || fabsf(d) > 0.5f) {
            float y0 = top + lid[i] * eh[i];
            float yin = y0 + d, yout = y0 - d;
            float xin = s < 0 ? r : l, xout = s < 0 ? l : r;
            float ymin = yin < yout ? yin : yout;
            if (ymin > top - 4) rrect2(&p, (l + r) / 2, (top - 4 + ymin) / 2, r - l, ymin - top + 4, 0, p.bg, p.bg,
                                       LV_OPA_COVER);
            if (yin > yout) tri(&p, xout, yout, xin, yout, xin, yin, p.bg);
            else if (yout > yin) tri(&p, xin, yin, xout, yin, xout, yout, p.bg);
        }
        if (e.lid_bot > 0.01f) {
            float bw = ew[i] * 1.45f, bh = eh[i] * 1.6f;
            float ytop = bot - e.lid_bot * eh[i];
            rrect2(&p, cx[i], ytop + bh / 2, bw, bh, -1, p.bg, p.bg, LV_OPA_COVER);
        }
    }

    if (act == DO_HMM) draw_hmm(world, since);
    if (act == DO_BOOK) {
        const float up = rising(since, BOOK_MS);
        const float gl[2] = { -e.gap / 2 + gx * 0.4f, e.gap / 2 + gx * 0.4f };
        if (up > 0.3f) draw_glasses(&p, gl, EYE_Y + e.dy + 4, up);
        draw_book(world, since, col);
    }
    if (act == DO_LENS) draw_lens(world, since, EYE_Y);

    /* cheeks, mouth light */
    if (act == DO_NOTHING && (ex == PET_FACE_HAPPY || ex == PET_FACE_LOVE)) {
        lv_opa_t o = ex == PET_FACE_LOVE ? 200 : 150;
        for (int i = 0; i < 2; i++)
            blob(&p, cx[i] + (i ? 18.0f : -18.0f), cy[i] + h / 2 + 24, 46, 20, C_BLUSH, o);
    }
    const float my = EYE_Y + e.h / 2 + 46;
    if (f->talking && !sleeping) {
        float lvl = f->mic_level > 0 ? f->mic_level : 1;
        rrect(&p, 0, my, 44, 8 + 22 * lvl * fabsf(sinf(t / 85.0f)), -1, col, LV_OPA_COVER);
    } else if (f->listening && !sleeping) {
        arc(&p, 0, my, 11 + 6 * f->mic_level, 0, 360, 5, col);
    }

    draw_fx(world, f);
}

/* ---- LVGL glue --------------------------------------------------------------------------------- */
static lv_color_t bg_behind(lv_obj_t *obj)
{
    for (lv_obj_t *o = lv_obj_get_parent(obj); o; o = lv_obj_get_parent(o))
        if (lv_obj_get_style_bg_opa(o, LV_PART_MAIN) >= LV_OPA_COVER) return lv_obj_get_style_bg_color(o, LV_PART_MAIN);
    return lv_color_black();
}

static pen_t world_pen(lv_obj_t *obj, const face_t *f, lv_layer_t *layer, lv_area_t *box)
{
    lv_area_t c;
    lv_obj_get_coords(obj, &c);
    const float size = (float)lv_area_get_width(&c);
    const float k = size / 400.0f;
    pen_t p = { .layer = layer, .box = box, .ox = c.x1 + size / 2, .oy = c.y1 + size / 2, .kx = k, .ky = k, .bg = lv_color_black() };
    return p;
}

static void draw_cb(lv_event_t *e)
{
    lv_obj_t *obj = lv_event_get_target(e);
    face_t *f = lv_obj_get_user_data(obj);
    if (!f) return;
    pen_t p = world_pen(obj, f, lv_event_get_layer(e), &f->real);
    p.bg = f->own_bg ? f->bg : bg_behind(obj);
    render(f, &p);
}

static void ext_size_cb(lv_event_t *e) { lv_event_set_ext_draw_size(e, EXT_DRAW); }

static bool inside(const lv_area_t *a, const lv_area_t *b)
{
    return a->x1 >= b->x1 && a->y1 >= b->y1 && a->x2 <= b->x2 && a->y2 <= b->y2;
}

static lv_area_t joined(const lv_area_t *a, const lv_area_t *b)
{
    return (lv_area_t){ LV_MIN(a->x1, b->x1), LV_MIN(a->y1, b->y1), LV_MAX(a->x2, b->x2), LV_MAX(a->y2, b->y2) };
}

/* Invalidate what the last frame covered and what the next one will, but only when the next frame
 * differs from the last one in whole pixels, colour or opacity: slow idle motion (breathing, bobbing)
 * then repaints a few times a second instead of every frame. */
static void invalidate_moving(lv_obj_t *obj, face_t *f)
{
    lv_area_t box = { 1, 1, 0, 0 };
    uint32_t sig = 2166136261u;
    pen_t p = world_pen(obj, f, NULL, &box);
    p.sig = &sig;
    render(f, &p);
    if (box.x2 >= box.x1) lv_area_increase(&box, 2, 2);   /* antialiased edges */
    if (!f->dirty_all && f->have_drawn && sig == f->drawn_sig &&
        box.x1 == f->drawn.x1 && box.y1 == f->drawn.y1 && box.x2 == f->drawn.x2 && box.y2 == f->drawn.y2 &&
        (f->real.x2 < f->real.x1 || inside(&f->real, &box)))
        return;
    f->drawn_sig = sig;
    if (f->dirty_all) {
        lv_obj_invalidate(obj);
        f->dirty_all = false;
    } else {
        if (f->have_drawn) {
            lv_area_t old = f->drawn;
            lv_area_increase(&f->real, 2, 2);
            if (f->real.x2 >= f->real.x1 + 4) old = joined(&old, &f->real);
            lv_obj_invalidate_area(obj, &old);
        }
        if (box.x2 >= box.x1) {
            lv_area_t now = box;
            lv_obj_invalidate_area(obj, &now);
        }
    }
    f->drawn = box;
    f->real = (lv_area_t){ 1, 1, 0, 0 };
    f->have_drawn = box.x2 >= box.x1;
}

static void tick_cb(lv_timer_t *tm)
{
    lv_obj_t *obj = lv_timer_get_user_data(tm);
    face_t *f = lv_obj_get_user_data(obj);
    if (!f || f->paused) return;
    uint32_t now = lv_tick_get();
    uint32_t dt = now - f->last_tick;
    f->last_tick = now;
    if (dt == 0) return;
    if (dt > 100) dt = 100;   /* after a stall, do not jump */
    f->t += dt;

    if (f->react_until && f->t >= f->react_until) f->react_until = 0;
    const pet_face_t ex = current_expr(f);
    uint32_t since;
    const doing_t act = doing(f, &since);
    const int show = act == DO_NOTHING ? (int)ex : PET_FACE_COUNT + (int)act;
    if (show != f->shown) {
        eye_shape_t from = eye_anim_at(&f->anim, f->t), to = eyes_doing(ex, act);
        eye_anim_go(&f->anim, &from, &to, f->t, EXPR_MS);
        f->shown = show;
    }

    bool can_blink = act != DO_NOTHING || (ex != PET_FACE_SLEEPING && ex != PET_FACE_HAPPY && ex != PET_FACE_LOVE &&
                     ex != PET_FACE_DIZZY);
    float b = eye_blink_at(&f->blink, f->t);
    f->blink_v = can_blink ? b : 0;

    /* gaze: follow the finger, otherwise glance around every 3..7 s */
    if (f->t > f->look_hold_until && f->t >= f->next_glance) {
        bool centre = (rnd(f) % 3) == 0;
        gaze_go(f, centre ? 0 : frand(f, -1, 1) * GAZE_MAX * 0.8f, centre ? 0 : frand(f, -0.6f, 0.6f) * GAZE_MAX);
        f->next_glance = f->t + 3000 + rnd(f) % 4001;
    }
    if (f->squash_amp > 0 && f->t - f->squash_start > 1500) f->squash_amp = 0;

    /* ambient particles */
    if (act == DO_NOTHING) {
        if (ex == PET_FACE_SLEEPING && f->t >= f->next_zzz) {
            spawn(f, FX_ZZZ, 70, -120);
            f->next_zzz = f->t + 1300;
        }
        if (ex == PET_FACE_SAD && f->t >= f->next_tear) {
            spawn(f, FX_TEAR, -88, 70);
            f->next_tear = f->t + 1400;
        }
        if (ex == PET_FACE_LOVE && (f->t % 700) < dt) spawn(f, FX_HEART, frand(f, -120, 120), -110);
        if (ex == PET_FACE_DIZZY && (f->t % 400) < dt) spawn(f, FX_STAR, frand(f, -60, 60), -150);
    }

    const float k = (float)dt / FX_STEP;
    for (int i = 0; i < MAX_FX; i++) {
        fx_t *e = &f->fx[i];
        if (!e->life) continue;
        e->x += e->vx * k;
        e->y += e->vy * k;
        if (e->kind == FX_TEAR) e->vy += 0.35f * k;
        if (e->kind == FX_ZZZ) e->x += sinf((float)e->life / 200.0f) * 0.8f * k;
        e->life = e->life > dt ? (uint16_t)(e->life - dt) : 0;
    }

    invalidate_moving(obj, f);
}

static void delete_cb(lv_event_t *e)
{
    lv_obj_t *obj = lv_event_get_target(e);
    face_t *f = lv_obj_get_user_data(obj);
    if (!f) return;
    if (f->timer) lv_timer_delete(f->timer);
    lv_free(f);
    lv_obj_set_user_data(obj, NULL);
}

/* After a change from outside: whatever gets redrawn before the next tick already shows it. */
static void changed(lv_obj_t *obj, face_t *f)
{
    if (!f->paused) invalidate_moving(obj, f);
}

/* ---- public ------------------------------------------------------------------------------------ */
void face_set_bg(lv_obj_t *obj, lv_color_t c)
{
    face_t *f = lv_obj_get_user_data(obj);
    if (!f) return;
    f->own_bg = true;
    f->bg = c;
    f->dirty_all = true;
}

lv_obj_t *face_create(lv_obj_t *parent, int32_t size)
{
    lv_obj_t *obj = lv_obj_create(parent);
    lv_obj_remove_style_all(obj);
    lv_obj_set_size(obj, size, size);
    lv_obj_remove_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(obj, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_pad_all(obj, 0, 0);

    face_t *f = lv_malloc_zeroed(sizeof(face_t));
    if (!f) return obj;       /* no memory: a screen without eyes, everything below copes with that */
    f->rng = 0x5EED1234u ^ (uint32_t)(uintptr_t)obj;
    f->blink.rng = f->rng ^ 0xB1B1B1B1u;
    f->shown = PET_FACE_IDLE;
    eye_shape_t idle = eyes_for_face(PET_FACE_IDLE);
    eye_anim_go(&f->anim, &idle, &idle, 0, 0);
    f->next_glance = 2500;
    f->breath_override = -1;
    f->dirty_all = true;
    f->last_tick = lv_tick_get();
    lv_obj_set_user_data(obj, f);
    lv_obj_add_event_cb(obj, draw_cb, LV_EVENT_DRAW_MAIN, NULL);
    lv_obj_add_event_cb(obj, ext_size_cb, LV_EVENT_REFR_EXT_DRAW_SIZE, NULL);
    lv_obj_add_event_cb(obj, delete_cb, LV_EVENT_DELETE, NULL);
    lv_obj_refresh_ext_draw_size(obj);
    f->timer = lv_timer_create(tick_cb, TICK_MS, obj);
    return obj;
}

void face_set_look(lv_obj_t *obj, const face_look_t *look)
{
    face_t *f = lv_obj_get_user_data(obj);
    if (!f) return;
    if (memcmp(&f->look, look, sizeof(*look)) == 0) return;
    f->look = *look;
    f->dirty_all = true;
    lv_obj_invalidate(obj);
}

void face_set_mode(lv_obj_t *obj, face_mode_t mode)
{
    face_t *f = lv_obj_get_user_data(obj);
    if (!f || f->mode == mode) return;
    f->mode = mode;
    f->mode_t0 = f->t;
    if (mode == FACE_PLAIN) gaze_go(f, 0, 0);
    changed(obj, f);
}

void face_react(lv_obj_t *obj, pet_face_t expr, uint32_t ms)
{
    face_t *f = lv_obj_get_user_data(obj);
    if (!f || expr >= PET_FACE_COUNT) return;
    f->react = expr;
    f->react_until = f->t + ms;
    if (expr == PET_FACE_SURPRISED || expr == PET_FACE_HAPPY) {
        f->squash_start = f->t;
        f->squash_amp = 0.10f;
    }
    if (expr == PET_FACE_SAD) spawn(f, FX_TEAR, -88, 70);
    changed(obj, f);
}

void face_poke(lv_obj_t *obj, int32_t x, int32_t y)
{
    face_t *f = lv_obj_get_user_data(obj);
    if (!f) return;
    f->squash_start = f->t;
    f->squash_amp = 0.13f;
    face_look_at(obj, x, y);
}

void face_look_at(lv_obj_t *obj, int32_t x, int32_t y)
{
    face_t *f = lv_obj_get_user_data(obj);
    if (!f) return;
    lv_area_t c;
    lv_obj_get_coords(obj, &c);
    float cx = (c.x1 + c.x2) / 2.0f, cy = (c.y1 + c.y2) / 2.0f;
    float hw = lv_area_get_width(&c) / 2.0f;
    if (hw <= 0) return;
    float dx = clampf((x - cx) / hw, -1, 1), dy = clampf((y - cy) / hw, -1, 1);
    gaze_go(f, dx * GAZE_MAX, dy * GAZE_MAX);
    f->look_hold_until = f->t + 1500;
    changed(obj, f);
}

void face_burst(lv_obj_t *obj, face_fx_t fx, int count)
{
    face_t *f = lv_obj_get_user_data(obj);
    if (!f) return;
    for (int i = 0; i < count; i++) {
        float x = frand(f, -110, 110);
        float y = frand(f, -130, -40);
        spawn(f, fx, x, y);
    }
    changed(obj, f);
}

void face_set_talking(lv_obj_t *obj, bool talking)
{
    face_t *f = lv_obj_get_user_data(obj);
    if (!f || f->talking == talking) return;
    f->talking = talking;
    changed(obj, f);
}

void face_set_listening(lv_obj_t *obj, bool on)
{
    face_t *f = lv_obj_get_user_data(obj);
    if (!f) return;
    f->listening = on;
    if (on) {
        gaze_go(f, 0, 0);
        f->look_hold_until = f->t + 60000;
    } else {
        f->look_hold_until = f->t;
    }
    changed(obj, f);
}

lv_color_t face_tint(lv_obj_t *obj)
{
    const face_t *f = lv_obj_get_user_data(obj);
    return f ? eye_color(f, PET_FACE_IDLE) : lv_color_white();
}

void face_set_mic_level(lv_obj_t *obj, float level)
{
    face_t *f = lv_obj_get_user_data(obj);
    if (!f) return;
    f->mic_level = clampf(level, 0, 1);
    changed(obj, f);
}

void face_set_breath(lv_obj_t *obj, float amount)
{
    face_t *f = lv_obj_get_user_data(obj);
    if (!f) return;
    f->breath_override = amount;
    changed(obj, f);
}

void face_wobble(lv_obj_t *obj, uint32_t ms)
{
    face_t *f = lv_obj_get_user_data(obj);
    if (!f) return;
    f->wobble_until = f->t + ms;
    changed(obj, f);
}

void face_set_paused(lv_obj_t *obj, bool paused)
{
    face_t *f = lv_obj_get_user_data(obj);
    if (!f) return;
    f->paused = paused;
    if (f->timer) {
        if (paused) lv_timer_pause(f->timer);
        else lv_timer_resume(f->timer);
    }
    if (!paused) {
        f->last_tick = lv_tick_get();
        f->dirty_all = true;
    }
}

pet_face_t face_current(lv_obj_t *obj)
{
    face_t *f = lv_obj_get_user_data(obj);
    return f ? current_expr(f) : PET_FACE_IDLE;
}
