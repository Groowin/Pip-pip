// SPDX-License-Identifier: MIT
#include "ui_ring.h"

#include <math.h>
#include <string.h>

#include "src/core/lv_obj_event_private.h"            /* lv_hit_test_info_t */
#include "src/misc/cache/instance/lv_image_cache.h"
#include "ui.h"

#define CX       (UI_W / 2)
#define CY       (UI_H / 2)
#define R_OUT    225          /* outer and inner end of a mark */
#define R_IN     214
#define MARK_W   5
#define WAVE_LEN 34           /* how far a loud mark reaches inwards */
#define SECTOR   4            /* marks redrawn together: 15 areas, LVGL keeps up to 32 */
#define TRACK    (ui_pal->track)   /* an unlit mark */

/* ---- glow ------------------------------------------------------------------------------------------ */
typedef struct {
    lv_image_dsc_t dsc;
    bool marks;
} glow_t;

static const uint8_t BAYER[4][4] = { { 0, 8, 2, 10 }, { 12, 4, 14, 6 }, { 3, 11, 1, 9 }, { 15, 7, 13, 5 } };

/* The detailed style: a fine scale of 180 lines, longer every five minutes, inside a thin circle. Where its
 * pixels are is computed once; after that a new screen only mixes them in. */
#define SCALE_MAX 14000
static void paint_scale(uint16_t *px)
{
    static uint32_t *s_at;     /* pixel << 8 | strength; the strong ones are also lighter */
    static int s_n;
    if (!s_at) {
        s_at = lv_malloc(SCALE_MAX * sizeof(*s_at));
        if (!s_at) return;
        for (int y = 0; y < UI_H; y++) {
            for (int x = 0; x < UI_W; x++) {
                const int dx = x - CX, dy = y - CY, rr = dx * dx + dy * dy;
                if (rr < 203 * 203 || rr > 227 * 227 || (rr > 206 * 206 && rr < 208 * 208) || s_n == SCALE_MAX) continue;
                const float r = sqrtf((float)rr), a = atan2f((float)dx, (float)-dy) * (180 / 6.2831853f), i = roundf(a);
                const int n = ((int)i + 180) % 180;
                const bool hour = n % 15 == 0, five = n % 3 == 0;
                const float off = fabsf(a - i) * r * (6.2831853f / 180), wide = hour ? 1.5f : five ? 1.1f : 0.6f;
                const float in = hour ? 209 : five ? 214 : 219;
                float m = r > in && r < 226 ? (wide + 0.5f - off) * (hour ? 1.3f : five ? 1.0f : 0.6f) : 0;
                m = fmaxf(LV_MIN(m, hour ? 1.0f : 0.75f), (0.8f - fabsf(r - 204.0f)) * 0.55f);
                if (m > 0.02f) s_at[s_n++] = (uint32_t)(y * UI_W + x) << 8 | (uint32_t)(m * 255);
            }
        }
    }
    const lv_color_t t = lv_color_lighten(lv_color_hex(TRACK), 30);
    for (int i = 0; i < s_n; i++) {
        uint16_t *p = &px[s_at[i] >> 8];
        const uint8_t m = (uint8_t)s_at[i];
        const lv_color_t under = lv_color_make((uint8_t)((*p >> 11) << 3), (uint8_t)(((*p >> 5) & 63) << 2), (uint8_t)((*p & 31) << 3));
        *p = lv_color_to_u16(lv_color_mix(m > 200 ? lv_color_lighten(t, 90) : t, under, m));
    }
}

static void paint_marks(uint16_t *px)
{
    const lv_color_t t = lv_color_hex(TRACK);
    for (int i = 0; i < RING_N; i++) {
        const float a = (float)i * 6.2831853f / RING_N, s = sinf(a), c = -cosf(a);
        const float mid = (R_OUT + R_IN) / 2.0f, half = (R_OUT - R_IN) / 2.0f;
        const int mx = CX + (int)lroundf(s * mid), my = CY + (int)lroundf(c * mid);
        for (int y = LV_MAX(my - 10, 0); y <= my + 10 && y < UI_H; y++) {
            for (int x = LV_MAX(mx - 10, 0); x <= mx + 10 && x < UI_W; x++) {
                const float dx = (float)(x - CX) - s * mid, dy = (float)(y - CY) - c * mid;
                const float along = fmaxf(fabsf(dx * s + dy * c) - half, 0), across = dx * c - dy * s;
                const float cover = MARK_W / 2.0f + 0.5f - sqrtf(along * along + across * across);
                if (cover <= 0) continue;
                const uint8_t m = cover >= 1 ? 255 : (uint8_t)(cover * 255);
                uint16_t *p = &px[y * UI_W + x];
                const lv_color_t under = lv_color_make((uint8_t)((*p >> 11) << 3), (uint8_t)(((*p >> 5) & 63) << 2),
                                                       (uint8_t)((*p & 31) << 3));
                *p = lv_color_to_u16(lv_color_mix(t, under, m));
            }
        }
    }
}

/* The light comes from the rim, stronger from above, and is gone where the text is. Dithered: dark
 * steps of RGB565 would show as rings. */
static void paint_glow(const glow_t *g, lv_color_t color, int strength)
{
    uint16_t *px = (uint16_t *)(uintptr_t)g->dsc.data;
    static uint8_t fall[(CX * CX >> 5) + 2];   /* off the stack; only the LVGL task paints */
    const int n = (int)sizeof(fall);
    for (int i = 0; i < n; i++) {
        const float u = (sqrtf((float)(i << 5)) - 105.0f) / (CX - 105.0f);
        fall[i] = u <= 0 ? 0 : (uint8_t)(fminf(u * u, 1) * 255.0f * (float)strength / 100.0f);
    }
    const uint32_t kr = color.red * 31u * 65536u / 65025u, kg = color.green * 63u * 65536u / 65025u,
                   kb = color.blue * 31u * 65536u / 65025u;
    const uint16_t *sky = ui_sky();
    for (int y = 0; y < UI_H; y++) {
        const int dy = y - CY;
        const uint32_t row = (uint32_t)(170 - 85 * dy / CY);      /* 255 at the top, 85 at the bottom */
        uint16_t *p = &px[y * UI_W];
        for (int x = 0; x < UI_W; x++) {
            const int dx = x - CX, k = (dx * dx + dy * dy) >> 5;
            const uint32_t v = k < n ? fall[k] * row >> 8 : 0;
            const uint32_t under = sky ? sky[y * UI_W + x] : 0;
            if (!v) {
                p[x] = (uint16_t)under;
                continue;
            }
            const uint32_t d = BAYER[y & 3][x & 3] * 4096u + 2048u;
            const uint32_t r = ((v * kr + d) >> 16) + (under >> 11), gr = ((v * kg + d) >> 16) + (under >> 5 & 63),
                           b = ((v * kb + d) >> 16) + (under & 31);
            p[x] = (uint16_t)(LV_MIN(r, 31u) << 11 | LV_MIN(gr, 63u) << 5 | LV_MIN(b, 31u));
        }
    }
    if (g->marks && sky) paint_scale(px);
    else if (g->marks) paint_marks(px);
}

static void glow_deleted_cb(lv_event_t *e)
{
    glow_t *g = lv_event_get_user_data(e);
    lv_image_cache_drop(&g->dsc);
    lv_free((void *)(uintptr_t)g->dsc.data);
    lv_free(g);
}

lv_obj_t *ui_glow(lv_obj_t *scr, lv_color_t color, int strength, bool marks)
{
    lv_obj_t *o = lv_image_create(scr);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_move_to_index(o, 0);
    /* the header's own black pill would show on the light */
    for (int32_t i = 1; i < (int32_t)lv_obj_get_child_count(scr); i++) {
        lv_obj_t *h = lv_obj_get_child(scr, i);
        if (lv_obj_check_type(h, &lv_button_class)) lv_obj_set_style_bg_opa(h, LV_OPA_TRANSP, LV_STATE_DEFAULT);
    }
    glow_t *g = lv_malloc_zeroed(sizeof(*g));
    uint8_t *px = lv_malloc(UI_W * UI_H * 2);
    if (!g || !px) {              /* no memory: a plain black screen works as well */
        lv_free(g);
        lv_free(px);
        return o;
    }
    g->marks = marks;
    g->dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
    g->dsc.header.cf = LV_COLOR_FORMAT_RGB565;
    g->dsc.header.w = UI_W;
    g->dsc.header.h = UI_H;
    g->dsc.header.stride = UI_W * 2;
    g->dsc.data_size = UI_W * UI_H * 2;
    g->dsc.data = px;
    paint_glow(g, color, strength);
    lv_obj_set_user_data(o, g);
    lv_obj_add_event_cb(o, glow_deleted_cb, LV_EVENT_DELETE, g);
    lv_image_set_src(o, &g->dsc);
    lv_obj_set_pos(o, 0, 0);
    return o;
}

void ui_glow_set(lv_obj_t *glow, lv_color_t color, int strength)
{
    glow_t *g = lv_obj_get_user_data(glow);
    if (!g) return;
    paint_glow(g, color, strength);
    lv_obj_invalidate(glow);
}

/* ---- spot ------------------------------------------------------------------------------------------ */
#define SPOT 264
static lv_image_dsc_t s_spot;

lv_obj_t *ui_spot(lv_obj_t *parent, lv_color_t color)
{
    if (!s_spot.data) {           /* one alpha picture for all of them, kept */
        uint8_t *a = lv_malloc(SPOT * SPOT);
        if (a) {
            for (int y = 0; y < SPOT; y++)
                for (int x = 0; x < SPOT; x++) {
                    const float dx = (float)x - SPOT / 2 + 0.5f, dy = (float)y - SPOT / 2 + 0.5f;
                    const float u = fmaxf(1 - sqrtf(dx * dx + dy * dy) / (SPOT / 2), 0);
                    const float v = u * u * (3 - 2 * u) * 104.0f;
                    a[y * SPOT + x] = v <= 0 ? 0 : (uint8_t)(v + (float)BAYER[y & 3][x & 3] * 0.6f);
                }
            s_spot.header.magic = LV_IMAGE_HEADER_MAGIC;
            s_spot.header.cf = LV_COLOR_FORMAT_A8;
            s_spot.header.w = s_spot.header.h = s_spot.header.stride = SPOT;
            s_spot.data_size = SPOT * SPOT;
            s_spot.data = a;
        }
    }
    lv_obj_t *o = lv_image_create(parent);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
    if (s_spot.data) lv_image_set_src(o, &s_spot);
    ui_spot_color(o, color);
    return o;
}

void ui_spot_color(lv_obj_t *spot, lv_color_t color)
{
    lv_obj_set_style_image_recolor(spot, color, 0);
    lv_obj_set_style_image_recolor_opa(spot, LV_OPA_COVER, 0);
}

/* ---- ring ------------------------------------------------------------------------------------------ */
typedef enum { M_STILL = 0, M_WAVE, M_SPIN } ring_mode_t;

typedef struct {
    lv_color_t color;
    uint8_t lit[RING_N];      /* 0 = off, 255 = full colour */
    uint8_t len[RING_N];      /* extra length towards the middle, px */
    ring_mode_t mode;
    lv_timer_t *timer;
    float (*level)(void);
    uint8_t hist[RING_N / 2 + 1];
    int pos;
    int32_t r_min;
    void (*touch)(ring_touch_t, float);
} ring_t;

static void mark_ends(const lv_area_t *c, int i, int len, lv_point_precise_t *out, lv_point_precise_t *in)
{
    const int32_t a = i * 360 / RING_N;
    const int32_t s = lv_trigo_sin((int16_t)a), k = lv_trigo_cos((int16_t)a), r = R_IN - len;
    out->x = c->x1 + CX + s * R_OUT / 32768;
    out->y = c->y1 + CY - k * R_OUT / 32768;
    in->x = c->x1 + CX + s * r / 32768;
    in->y = c->y1 + CY - k * r / 32768;
}

static void ring_draw_cb(lv_event_t *e)
{
    lv_obj_t *o = lv_event_get_target(e);
    const ring_t *g = lv_obj_get_user_data(o);
    lv_layer_t *layer = lv_event_get_layer(e);
    lv_area_t c;
    lv_obj_get_coords(o, &c);
    lv_draw_line_dsc_t d;
    lv_draw_line_dsc_init(&d);
    d.width = ui_space() ? 3 : MARK_W;
    d.round_start = d.round_end = 1;
    for (int i = 0; i < RING_N; i++) {
        if (!g->lit[i]) continue;
        d.color = lv_color_mix(g->color, lv_color_hex(TRACK), g->lit[i]);
        mark_ends(&c, i, g->len[i], &d.p1, &d.p2);
        lv_draw_line(layer, &d);
    }
}

static void sector_dirty(lv_obj_t *o, int s, int len)
{
    lv_area_t c, a = { INT32_MAX / 2, INT32_MAX / 2, INT32_MIN / 2, INT32_MIN / 2 };
    lv_obj_get_coords(o, &c);
    for (int i = s * SECTOR; i < (s + 1) * SECTOR; i++) {
        lv_point_precise_t p[2];
        mark_ends(&c, i, len, &p[0], &p[1]);
        for (int k = 0; k < 2; k++) {
            a.x1 = LV_MIN(a.x1, (int32_t)p[k].x);
            a.y1 = LV_MIN(a.y1, (int32_t)p[k].y);
            a.x2 = LV_MAX(a.x2, (int32_t)p[k].x);
            a.y2 = LV_MAX(a.y2, (int32_t)p[k].y);
        }
    }
    lv_area_increase(&a, MARK_W, MARK_W);
    lv_obj_invalidate_area(o, &a);
}

/* Shows a new state; only the parts of the rim that changed are drawn again. */
static void ring_apply(lv_obj_t *o, const uint8_t *lit, const uint8_t *len)
{
    ring_t *g = lv_obj_get_user_data(o);
    for (int s = 0; s < RING_N / SECTOR; s++) {
        const int k = s * SECTOR;
        int deep = 0;
        bool changed = false;
        for (int i = k; i < k + SECTOR; i++) {
            changed |= lit[i] != g->lit[i] || len[i] != g->len[i];
            deep = LV_MAX3(deep, len[i], g->len[i]);
        }
        if (!changed) continue;
        memcpy(&g->lit[k], &lit[k], SECTOR);
        memcpy(&g->len[k], &len[k], SECTOR);
        sector_dirty(o, s, deep);
    }
}

static void ring_mode(lv_obj_t *o, ring_mode_t m)
{
    ring_t *g = lv_obj_get_user_data(o);
    if (g->timer && m == M_STILL) {
        lv_timer_delete(g->timer);
        g->timer = NULL;
    }
    g->mode = m;
}

static void ring_timer_cb(lv_timer_t *t)
{
    lv_obj_t *o = lv_timer_get_user_data(t);
    ring_t *g = lv_obj_get_user_data(o);
    uint8_t lit[RING_N] = { 0 }, len[RING_N] = { 0 };
    if (g->mode == M_WAVE) {
        memmove(&g->hist[1], g->hist, sizeof(g->hist) - 1);
        g->hist[0] = (uint8_t)(LV_CLAMP(0.0f, g->level ? g->level() : 0.0f, 1.0f) * 255);
        for (int i = 0; i < RING_N; i++) {
            const int d = LV_ABS(i - RING_N / 2), v = g->hist[d] * (RING_N * 2 / 3 - d) / (RING_N * 2 / 3);
            lit[i] = (uint8_t)(70 + v * 185 / 255);
            len[i] = (uint8_t)(v * WAVE_LEN / 255);
        }
    } else {
        g->pos = (g->pos + 1) % RING_N;
        for (int k = 0; k < 16; k++) lit[(g->pos - k + RING_N) % RING_N] = (uint8_t)(255 - k * 15);
    }
    ring_apply(o, lit, len);
}

static void ring_run(lv_obj_t *o, ring_mode_t m, uint32_t ms)
{
    ring_t *g = lv_obj_get_user_data(o);
    if (g->mode == m) return;
    ring_mode(o, m);
    if (!g->timer) g->timer = lv_timer_create(ring_timer_cb, ms, o);
    lv_timer_set_period(g->timer, ms);
    ring_timer_cb(g->timer);
}

void ui_ring_wave(lv_obj_t *o, float (*level)(void))
{
    ring_t *g = lv_obj_get_user_data(o);
    if (g->mode != M_WAVE) memset(g->hist, 0, sizeof(g->hist));
    g->level = level;
    ring_run(o, M_WAVE, 60);
}

void ui_ring_spin(lv_obj_t *o) { ring_run(o, M_SPIN, 33); }

void ui_ring_progress(lv_obj_t *o, int permille)
{
    uint8_t lit[RING_N] = { 0 };
    static const uint8_t none[RING_N];
    const int v = LV_CLAMP(0, permille, 1000) * RING_N * 255 / 1000;
    for (int i = 0; i < RING_N; i++) lit[i] = (uint8_t)LV_CLAMP(0, v - i * 255, 255);
    ring_mode(o, M_STILL);
    ring_apply(o, lit, none);
}

void ui_ring_mark(lv_obj_t *o, int mark)
{
    uint8_t lit[RING_N] = { 0 };
    static const uint8_t none[RING_N];
    if (mark >= 0) lit[mark % RING_N] = 255;
    ring_mode(o, M_STILL);
    ring_apply(o, lit, none);
}

void ui_ring_closeness(lv_obj_t *o, int permille)
{
    uint8_t lit[RING_N];
    static const uint8_t none[RING_N];
    const int v = LV_CLAMP(0, permille, 1000) * (RING_N / 2 + 1) * 255 / 1000;
    for (int i = 0; i < RING_N; i++) lit[i] = (uint8_t)LV_CLAMP(0, v - LV_ABS(i - RING_N / 2) * 255, 255);
    ring_mode(o, M_STILL);
    ring_apply(o, lit, none);
}

void ui_ring_color(lv_obj_t *o, lv_color_t color)
{
    ring_t *g = lv_obj_get_user_data(o);
    if (lv_color_eq(g->color, color)) return;
    g->color = color;
    lv_obj_invalidate(o);
}

static ring_t s_no_ring;     /* stands in when there is no memory for one: the screen opens, its rim stays dark */

static void ring_deleted_cb(lv_event_t *e)
{
    ring_t *g = lv_event_get_user_data(e);
    if (g->timer) lv_timer_delete(g->timer);
    g->timer = NULL;
    if (g == &s_no_ring) return;
    lv_free(g);
}

lv_obj_t *ui_ring(lv_obj_t *parent, lv_color_t color)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_size(o, UI_W, UI_H);
    lv_obj_set_pos(o, 0, 0);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    ring_t *g = lv_malloc_zeroed(sizeof(*g));
    if (!g) {
        g = &s_no_ring;
        memset(g, 0, sizeof(*g));
    }
    g->color = color;
    lv_obj_set_user_data(o, g);
    lv_obj_add_event_cb(o, ring_deleted_cb, LV_EVENT_DELETE, g);
    lv_obj_add_event_cb(o, ring_draw_cb, LV_EVENT_DRAW_MAIN, NULL);
    return o;
}

/* ---- touch on the rim -------------------------------------------------------------------------------- */
static void ring_touch_cb(lv_event_t *e)
{
    lv_obj_t *o = lv_event_get_target(e);
    const ring_t *g = lv_obj_get_user_data(o);
    lv_area_t c;
    lv_obj_get_coords(o, &c);
    const lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_HIT_TEST) {
        lv_hit_test_info_t *h = lv_event_get_param(e);
        const int32_t dx = h->point->x - c.x1 - CX, dy = h->point->y - c.y1 - CY;
        h->res = dx * dx + dy * dy >= g->r_min * g->r_min;
        return;
    }
    lv_indev_t *in = lv_indev_active();
    if (!in) return;
    lv_point_t p;
    lv_indev_get_point(in, &p);
    float deg = atan2f((float)(p.x - c.x1 - CX), (float)(c.y1 + CY - p.y)) * 57.29578f;
    if (deg < 0) deg += 360;
    g->touch(code == LV_EVENT_PRESSED ? RING_PRESS : code == LV_EVENT_PRESSING ? RING_MOVE : RING_RELEASE, deg);
}

void ui_ring_on_touch(lv_obj_t *o, int32_t r_min, void (*cb)(ring_touch_t, float))
{
    ring_t *g = lv_obj_get_user_data(o);
    g->r_min = r_min;
    g->touch = cb;
    lv_obj_add_flag(o, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_ADV_HITTEST | LV_OBJ_FLAG_PRESS_LOCK);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_GESTURE_BUBBLE | LV_OBJ_FLAG_SCROLL_CHAIN);   /* a drag is not a swipe */
    lv_obj_add_event_cb(o, ring_touch_cb, LV_EVENT_HIT_TEST, NULL);
    lv_obj_add_event_cb(o, ring_touch_cb, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(o, ring_touch_cb, LV_EVENT_PRESSING, NULL);
    lv_obj_add_event_cb(o, ring_touch_cb, LV_EVENT_RELEASED, NULL);
}
