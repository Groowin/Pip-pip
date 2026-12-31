// SPDX-License-Identifier: MIT
#include "ui_theme.h"

#include <math.h>
#include <string.h>

#include "src/misc/cache/instance/lv_image_cache.h"
#include "ui.h"

static const ui_palette_t PAL[UI_THEME_COUNT] = {
    [UI_THEME_CLEAN] = { 0x000000, 0x181820, 0x292C39, 0xA4ADBB, 0x2B2E3B, 0x181820 },
    [UI_THEME_SPACE] = { 0x040814, 0x0F1A33, 0x20305A, 0xA6B8D8, 0x2C3E6B, 0x2C4478 },
};
const ui_palette_t *ui_pal = &PAL[UI_THEME_CLEAN];

void ui_theme_set(ui_theme_t t) { ui_pal = &PAL[(unsigned)t < UI_THEME_COUNT ? t : UI_THEME_CLEAN]; }
bool ui_space(void) { return ui_pal == &PAL[UI_THEME_SPACE]; }
const char *ui_theme_name(ui_theme_t t) { return t == UI_THEME_SPACE ? "Ғарыш" : "Таза"; }

/* ---- noise ------------------------------------------------------------------------------------------ */
/* Soft clouds, computed once into a picture that repeats: everything here is drawn from it, because the
 * chip has no time for real noise in every pixel. */
#define FOG_N 128             /* points; 16 of them are one large cloud */
static uint8_t *s_fog;

static float lattice(int x, int y, int period)
{
    uint32_t h = (uint32_t)(x % period) * 374761393u + (uint32_t)(y % period) * 668265263u + (uint32_t)period * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return (float)((h ^ (h >> 16)) & 0xFFFF) * (1.0f / 65535.0f);
}

static float noise(float x, float y, int period)
{
    const int ix = (int)x, iy = (int)y;
    float u = x - (float)ix, v = y - (float)iy;
    u = u * u * (3 - 2 * u);
    v = v * v * (3 - 2 * v);
    const float a = lattice(ix, iy, period), b = lattice(ix + 1, iy, period);
    const float c = lattice(ix, iy + 1, period), d = lattice(ix + 1, iy + 1, period);
    return a + (b - a) * u + (c - a + (a - b - c + d) * u) * v;
}

static bool fog_ready(void)
{
    if (s_fog) return true;
    s_fog = lv_malloc(FOG_N * FOG_N);
    if (!s_fog) return false;
    for (int y = 0; y < FOG_N; y++)
        for (int x = 0; x < FOG_N; x++) {
            const float u = (float)x / 16, v = (float)y / 16;
            s_fog[y * FOG_N + x] = (uint8_t)((noise(u, v, 8) * 0.57f + noise(u * 2, v * 2, 16) * 0.28f + noise(u * 4, v * 4, 32) * 0.15f) * 255);
        }
    return true;
}

/* 0..1, most of it near the middle. One unit is one large cloud. */
static float cloud(float x, float y, uint32_t seed)
{
    const int fx = (int)((x + 64) * (16 * 256)) + (int)(seed * 9973u & 0x7FFF), fy = (int)((y + 64) * (16 * 256)) + (int)(seed * 6271u & 0x7FFF);
    const int ix = fx >> 8 & (FOG_N - 1), iy = fy >> 8 & (FOG_N - 1), jx = (ix + 1) & (FOG_N - 1), jy = (iy + 1) & (FOG_N - 1);
    const int u = fx & 255, v = fy & 255;
    const int a = s_fog[iy * FOG_N + ix] * (256 - u) + s_fog[iy * FOG_N + jx] * u;
    const int b = s_fog[jy * FOG_N + ix] * (256 - u) + s_fog[jy * FOG_N + jx] * u;
    return (float)(a * (256 - v) + b * v) * (1.0f / (65536.0f * 255.0f));
}

/* A soft wave 0..1 with the period 1; cheaper than a sine. */
static float wave(float t)
{
    t = t + 64;
    t -= (float)(int)t;
    t = t < 0.5f ? t * 2 : 2 - t * 2;
    return t * t * (3 - 2 * t);
}

static float unit(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }
static float step_in(float a, float b, float v)
{
    v = unit((v - a) / (b - a));
    return v * v * (3 - 2 * v);
}

static const uint8_t BAYER[4][4] = { { 0, 8, 2, 10 }, { 12, 4, 14, 6 }, { 3, 11, 1, 9 }, { 15, 7, 13, 5 } };

/* 0..255 floats to RGB565; dithered, or dark steps would show as rings. */
static uint16_t pack(float r, float g, float b, int x, int y)
{
    const float d = ((float)BAYER[y & 3][x & 3] + 0.5f) / 16.0f;
    const int ri = (int)(r * (31.0f / 255) + d), gi = (int)(g * (63.0f / 255) + d), bi = (int)(b * (31.0f / 255) + d);
    return (uint16_t)(LV_CLAMP(0, ri, 31) << 11 | LV_CLAMP(0, gi, 63) << 5 | LV_CLAMP(0, bi, 31));
}

/* ---- the sky ---------------------------------------------------------------------------------------- */
static uint16_t *s_sky;
static lv_image_dsc_t s_sky_img;

static void star(int x, int y, int bright)
{
    static const uint8_t CROSS[3][3] = { { 0, 70, 0 }, { 70, 255, 70 }, { 0, 70, 0 } };
    for (int j = -1; j <= 1; j++)
        for (int i = -1; i <= 1; i++) {
            const int k = CROSS[j + 1][i + 1] * bright / 255;
            if ((i || j) && bright < 150) continue;     /* the faint ones are a single point */
            uint16_t *p = &s_sky[(y + j) * UI_W + x + i];
            const int r = (*p >> 11) + k * 26 / 255, g = (*p >> 5 & 63) + k * 56 / 255, b = (*p & 31) + k * 31 / 255;
            *p = (uint16_t)(LV_MIN(r, 31) << 11 | LV_MIN(g, 63) << 5 | LV_MIN(b, 31));
        }
}

const uint16_t *ui_sky(void)
{
    if (!ui_space()) return NULL;
    if (s_sky) return s_sky;
    if (!fog_ready()) return NULL;
    s_sky = lv_malloc(UI_W * UI_H * 2);
    if (!s_sky) return NULL;
    /* clouds are soft: every eighth point is computed, the rest lies between */
    enum { STEP = 8, N = UI_W / STEP + 3 };
    static float fog[N][3], next[N][3];
    for (int y = 0; y < UI_H; y++) {
        if (y % STEP == 0) {
            if (y) memcpy(fog, next, sizeof(fog));
            for (int pass = y ? 1 : 0; pass < 2; pass++) {
                float (*row)[3] = pass ? next : fog;
                for (int i = 0; i < N; i++) {
                    const float u = (float)(i * STEP) / 150.0f, v = (float)(y + pass * STEP) / 150.0f;
                    const float w = cloud(u + 3, v, 11) * 1.4f;
                    row[i][0] = step_in(0.44f, 0.74f, cloud(u + w, v - w, 5));     /* violet */
                    row[i][1] = step_in(0.46f, 0.80f, cloud(u - w, v + w, 23));    /* blue green */
                    row[i][2] = cloud(u * 2 + w, v * 2, 31);                       /* dust */
                }
            }
        }
        const float ty = (float)(y % STEP) / STEP;
        for (int x = 0; x < UI_W; x++) {
            const int i = x / STEP;
            const float tx = (float)(x % STEP) / STEP;
            float f[3];
            for (int k = 0; k < 3; k++) {
                const float a = fog[i][k] + (fog[i + 1][k] - fog[i][k]) * tx, b = next[i][k] + (next[i + 1][k] - next[i][k]) * tx;
                f[k] = a + (b - a) * ty;
            }
            const float dx = (float)(x - UI_W / 2) / (UI_W / 2), dy = (float)(y - UI_H / 2) / (UI_H / 2);
            const float rr = dx * dx + dy * dy;
            const float lit = (0.35f + 0.65f * unit(rr)) * (0.7f + 0.6f * f[2]);   /* calmer where the text is */
            s_sky[y * UI_W + x] = pack(4 + (6 + 62 * f[0] + 4 * f[1]) * lit, 8 + (12 + 14 * f[0] + 46 * f[1]) * lit,
                                       18 + (34 + 72 * f[0] + 52 * f[1]) * lit, x, y);
        }
    }
    uint32_t r = 0x2545F491;
    for (int i = 0; i < 230; i++) {
        r = r * 1664525u + 1013904223u;
        const int x = 2 + (int)((r >> 8) % (UI_W - 4));
        r = r * 1664525u + 1013904223u;
        const int y = 2 + (int)((r >> 8) % (UI_H - 4));
        r = r * 1664525u + 1013904223u;
        star(x, y, i % 9 == 0 ? 255 : 30 + (int)((r >> 8) % 100));
    }
    s_sky_img.header.magic = LV_IMAGE_HEADER_MAGIC;
    s_sky_img.header.cf = LV_COLOR_FORMAT_RGB565;
    s_sky_img.header.w = UI_W;
    s_sky_img.header.h = UI_H;
    s_sky_img.header.stride = UI_W * 2;
    s_sky_img.data_size = UI_W * UI_H * 2;
    s_sky_img.data = (const uint8_t *)s_sky;
    return s_sky;
}

void ui_sky_behind(lv_obj_t *scr)
{
    if (!ui_sky()) return;
    /* as the background of the screen itself: no child whose place in the order would matter */
    lv_obj_set_style_bg_image_src(scr, &s_sky_img, 0);
}

void ui_edge(lv_obj_t *panel)
{
    if (ui_pal->edge == ui_pal->panel) return;
    lv_obj_set_style_border_width(panel, 1, 0);
    lv_obj_set_style_border_color(panel, lv_color_hex(ui_pal->edge), 0);
}

/* ---- planets ---------------------------------------------------------------------------------------- */
typedef struct {
    lv_image_dsc_t dsc;
    int32_t halo;
    int core;
} planet_t;

static void planet_deleted_cb(lv_event_t *e)
{
    planet_t *p = lv_event_get_user_data(e);
    lv_image_cache_drop(&p->dsc);
    lv_free((void *)(uintptr_t)p->dsc.data);
    lv_free(p);
}

/* How strong the bright part of the surface is at a point of the ball: four kinds of weather. */
static float surface(float u, float v, uint32_t seed)
{
    const float w = cloud(u * 1.7f + 4, v * 1.7f + 9, seed);
    switch (seed & 3) {
    case 0: return wave((v + w * 0.8f) * 1.5f);                                                   /* bands */
    case 1: return step_in(0.42f, 0.58f, cloud(u * 2.2f + w, v * 2.2f, seed + 7));               /* land */
    case 2: return unit(1.25f - 5.0f * fabsf(cloud(u * 1.8f + w, v * 1.8f - w, seed + 3) - 0.5f)); /* currents */
    default: return wave((u * 0.7f + v * 0.5f + w * 1.8f) * 1.2f);           /* swirls */
    }
}

void ui_planet_paint(lv_obj_t *o, lv_color_t color, uint32_t seed)
{
    planet_t *p = o ? lv_obj_get_user_data(o) : NULL;
    if (!p) return;
    const int n = p->dsc.header.w;
    uint16_t *px = (uint16_t *)(uintptr_t)p->dsc.data;
    uint8_t *al = (uint8_t *)(px + n * n);
    const float mid = (float)n / 2 - 0.5f, rad = (float)n / 2 - (float)p->halo - 0.5f;
    const lv_color_t base = lv_color_hex(UI_CORE);
    const float far = (1 + ((float)p->halo + 1) / rad) * (1 + ((float)p->halo + 1) / rad);
    const float cr = color.red, cg = color.green, cb = color.blue;
    /* the second hue: towards blue for warm colours, towards violet for cold ones */
    const bool warm = color.red > color.blue;
    const float dr = warm ? cr * 0.62f : cr * 0.45f + 70, dg = warm ? cg * 0.30f : cg * 0.38f, db = warm ? cb * 0.4f + 60 : cb * 0.85f;
    for (int y = 0; y < n; y++) {
        for (int x = 0; x < n; x++) {
            uint16_t *q = &px[y * n + x];
            uint8_t *a = &al[y * n + x];
            const float dx = ((float)x - mid) / rad, dy = ((float)y - mid) / rad, rr = dx * dx + dy * dy;
            if (rr > far) {
                *q = 0;
                *a = 0;
                continue;
            }
            const float r = sqrtf(rr);
            const float cover = unit((1 - r) * rad + 0.5f);
            if (cover <= 0) {      /* the light around it */
                const float g = p->halo > 1 ? unit(1 - (r - 1) * rad / (float)p->halo) : 0;
                const float up = 0.75f - 0.25f * dy;
                *q = pack(cr, cg, cb, x, y);
                *a = (uint8_t)LV_MIN(g * g * up * 120.0f + (float)BAYER[y & 3][x & 3] / 16.0f, 255.0f);
                if (g <= 0) *a = 0;
                continue;
            }
            *a = (uint8_t)(cover * 255);
            const float in = (float)LV_ABS(p->core) / 100.0f, calm = p->core ? step_in(in, LV_MIN(in + 0.32f, 1.0f), r) : 1;
            if (calm <= 0) {
                *q = lv_color_to_u16(base);
                if (p->core < 0) *a = 0;
                continue;
            }
            const float z = sqrtf(unit(1 - rr)), bulge = 1.0f / (0.55f + 0.45f * z);
            const float s = surface(dx * bulge, dy * bulge, seed);
            const float light = unit(0.30f + 0.75f * (z * 0.62f - dx * 0.42f - dy * 0.55f));
            const float rim = r * r * r * r * r * r * (0.45f + 0.35f * unit(-dy * 0.8f - dx * 0.4f + 0.5f));
            const float k = (0.25f + 0.75f * light) * calm;
            if (p->core < 0) *a = (uint8_t)(cover * unit(calm * 1.6f) * 255);
            const float shine = step_in(0.80f, 1.0f, 1 - ((dx + 0.42f) * (dx + 0.42f) + (dy + 0.55f) * (dy + 0.55f)) * 5.0f) * 60.0f;
            const float vr = (dr + (cr - dr) * s) * k * 0.72f + cr * rim + shine, vg = (dg + (cg - dg) * s) * k * 0.72f + cg * rim + shine,
                        vb = (db + (cb - db) * s) * k * 0.72f + cb * rim + shine;
            *q = pack(base.red * (1 - k) + vr, base.green * (1 - k) + vg, base.blue * (1 - k) + vb, x, y);
        }
    }
    lv_image_cache_drop(&p->dsc);
    lv_obj_invalidate(o);
}

lv_obj_t *ui_planet(lv_obj_t *parent, int32_t size, int32_t halo, lv_color_t color, uint32_t seed, int core)
{
    const int32_t n = size + 2 * halo;
    if (!fog_ready()) return NULL;
    planet_t *p = lv_malloc_zeroed(sizeof(*p));
    uint8_t *px = lv_malloc((size_t)(n * n * 3));
    if (!p || !px) {
        lv_free(p);
        lv_free(px);
        return NULL;
    }
    p->halo = halo;
    p->core = core;
    p->dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
    p->dsc.header.cf = LV_COLOR_FORMAT_RGB565A8;
    p->dsc.header.w = p->dsc.header.h = (uint32_t)n;
    p->dsc.header.stride = (uint32_t)n * 2;
    p->dsc.data_size = (uint32_t)(n * n * 3);
    p->dsc.data = px;
    lv_obj_t *o = lv_image_create(parent);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_user_data(o, p);
    lv_obj_add_event_cb(o, planet_deleted_cb, LV_EVENT_DELETE, p);
    ui_planet_paint(o, color, seed);
    lv_image_set_src(o, &p->dsc);
    return o;
}

/* The planets of the menu: painted the first time and kept, the menu is opened often. */
lv_obj_t *ui_planet_kept(lv_obj_t *parent, int slot, int32_t size, lv_color_t color, uint32_t seed, int core)
{
    static lv_image_dsc_t kept[UI_PLANETS_KEPT];
    if (slot < 0 || slot >= UI_PLANETS_KEPT) return NULL;
    if (!kept[slot].data) {
        lv_obj_t *o = ui_planet(parent, size, 0, color, seed, core);
        if (!o) return NULL;
        planet_t *p = lv_obj_get_user_data(o);
        kept[slot] = p->dsc;
        p->dsc.data = NULL;            /* the picture stays when this object goes */
        lv_obj_delete(o);
    }
    lv_obj_t *o = lv_image_create(parent);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
    lv_image_set_src(o, &kept[slot]);
    return o;
}
