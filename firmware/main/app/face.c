// SPDX-License-Identifier: MIT
// Bota the baby camel, drawn with LVGL vector primitives in a 400 x 400 design space.
#include "face.h"

#include <math.h>
#include <string.h>

#include "icons.h"

LV_FONT_DECLARE(font_bota_24)
LV_FONT_DECLARE(font_bota_32)

#define TICK_MS     33
#define MAX_FX      16
#define PI_F        3.14159265f

typedef enum { EYE_OPEN, EYE_WIDE, EYE_HAPPY, EYE_CLOSED, EYE_HALF, EYE_HEART, EYE_SPIRAL, EYE_SQUINT } eye_t;
typedef enum { M_SMILE, M_GRIN, M_O, M_FROWN, M_WAVY, M_FLAT, M_CHEW, M_DROOL, M_YAWN } mouth_t;
typedef enum { BROW_NONE, BROW_SAD, BROW_ANGRY, BROW_UP } brow_t;

typedef struct {
    eye_t eye;
    mouth_t mouth;
    brow_t brow;
    uint8_t blush;      /* 0..255 */
    bool tear, sweat, hop, green;
} expr_style_t;

static const expr_style_t STYLES[PET_FACE_COUNT] = {
    [PET_FACE_IDLE]      = { EYE_OPEN,   M_SMILE, BROW_NONE,  110, false, false, false, false },
    [PET_FACE_HAPPY]     = { EYE_HAPPY,  M_GRIN,  BROW_NONE,  170, false, false, true,  false },
    [PET_FACE_LOVE]      = { EYE_HEART,  M_GRIN,  BROW_NONE,  230, false, false, true,  false },
    [PET_FACE_SURPRISED] = { EYE_WIDE,   M_O,     BROW_UP,    90,  false, false, false, false },
    [PET_FACE_DIZZY]     = { EYE_SPIRAL, M_WAVY,  BROW_NONE,  90,  false, false, false, false },
    [PET_FACE_SAD]       = { EYE_OPEN,   M_FROWN, BROW_SAD,   60,  true,  false, false, false },
    [PET_FACE_ANGRY]     = { EYE_SQUINT, M_FROWN, BROW_ANGRY, 200, false, false, false, false },
    [PET_FACE_SLEEPY]    = { EYE_HALF,   M_FLAT,  BROW_NONE,  80,  false, false, false, false },
    [PET_FACE_SLEEPING]  = { EYE_CLOSED, M_SMILE, BROW_NONE,  90,  false, false, false, false },
    [PET_FACE_HUNGRY]    = { EYE_OPEN,   M_DROOL, BROW_SAD,   80,  false, false, false, false },
    [PET_FACE_SICK]      = { EYE_HALF,   M_WAVY,  BROW_SAD,   0,   false, true,  false, true  },
    [PET_FACE_EATING]    = { EYE_HAPPY,  M_CHEW,  BROW_NONE,  170, false, false, false, false },
};

typedef struct {
    uint8_t kind;
    float x, y, vx, vy;
    uint16_t life, max;
    float size;
    float spin;
} fx_t;

typedef struct {
    face_look_t look;
    lv_timer_t *timer;
    uint32_t t;
    uint32_t rng;
    /* expression */
    pet_face_t react;
    uint32_t react_until;
    /* blink */
    uint32_t next_blink;
    uint32_t blink_start;
    bool double_blink;
    /* gaze */
    float look_x, look_y, look_tx, look_ty;
    uint32_t look_hold_until;
    uint32_t next_glance;
    /* body motion */
    uint32_t squash_start;
    float squash_amp;
    uint32_t wobble_until;
    float breath_override;  /* < 0: off */
    bool talking, listening;
    float mic_level;
    uint32_t next_zzz;
    uint32_t next_yawn;
    uint32_t yawn_until;
    bool paused;
    fx_t fx[MAX_FX];
} face_t;

/* ---- palette --------------------------------------------------------------------------------- */
typedef struct {
    lv_color_t body_top, body_bot, tuft, ear, ear_in, muzzle, nostril, feet;
} skin_t;

static skin_t skin_for(pet_form_t form)
{
    skin_t s;
    switch (form) {
    case PET_FORM_STAR:
        s.body_top = lv_color_hex(0xFFE7A3); s.body_bot = lv_color_hex(0xF6BF4F);
        s.tuft = lv_color_hex(0xE89B2E); s.ear = lv_color_hex(0xF1B24A); s.ear_in = lv_color_hex(0xFFC2B0);
        s.muzzle = lv_color_hex(0xFFF3D6); s.nostril = lv_color_hex(0xC58A3D); s.feet = lv_color_hex(0xE0A23C);
        break;
    case PET_FORM_RASCAL:
        s.body_top = lv_color_hex(0xF0B47A); s.body_bot = lv_color_hex(0xC98245);
        s.tuft = lv_color_hex(0x7A4A22); s.ear = lv_color_hex(0xC07A3E); s.ear_in = lv_color_hex(0xF2A090);
        s.muzzle = lv_color_hex(0xFBDDB8); s.nostril = lv_color_hex(0x9A6236); s.feet = lv_color_hex(0xA86A35);
        break;
    default:
        s.body_top = lv_color_hex(0xFFD8A0); s.body_bot = lv_color_hex(0xEFA65E);
        s.tuft = lv_color_hex(0xC47F3E); s.ear = lv_color_hex(0xE49B56); s.ear_in = lv_color_hex(0xFFB4A6);
        s.muzzle = lv_color_hex(0xFFEBCD); s.nostril = lv_color_hex(0xB97B4C); s.feet = lv_color_hex(0xD98E4C);
        break;
    }
    return s;
}

#define C_EYE      lv_color_hex(0x2A2238)
#define C_WHITE    lv_color_hex(0xFFFFFF)
#define C_MOUTH    lv_color_hex(0x7A2E3A)
#define C_TONGUE   lv_color_hex(0xFF7A8A)
#define C_BLUSH    lv_color_hex(0xFF8FA3)
#define C_SICK     lv_color_hex(0x8BD17C)
#define C_TEAR     lv_color_hex(0x7FC8FF)
#define C_HEARTEYE lv_color_hex(0xFF4F7B)
#define C_POOP     lv_color_hex(0x8B5A2B)
#define C_POOP_HI  lv_color_hex(0xA8743F)
#define C_SHADOW   lv_color_hex(0x2B2236)
#define C_EGG_TOP  lv_color_hex(0xFFF7E6)
#define C_EGG_BOT  lv_color_hex(0xF2D9AE)
#define C_EGG_SPOT lv_color_hex(0xE7B57A)

/* ---- pen: design space -> screen --------------------------------------------------------------- */
typedef struct {
    lv_layer_t *layer;
    float ox, oy;     /* screen position of design (0,0) */
    float kx, ky;     /* scale */
    lv_opa_t opa;     /* global (lights off dims everything) */
} pen_t;

static int32_t PX(const pen_t *p, float x) { return (int32_t)lroundf(p->ox + x * p->kx); }
static int32_t PY(const pen_t *p, float y) { return (int32_t)lroundf(p->oy + y * p->ky); }
static lv_opa_t mix_opa(const pen_t *p, lv_opa_t o) { return (lv_opa_t)((uint32_t)o * p->opa / 255); }

static void blob2(const pen_t *p, float x, float y, float w, float h, lv_color_t top, lv_color_t bot, lv_opa_t opa)
{
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    d.radius = LV_RADIUS_CIRCLE;
    d.bg_color = top;
    d.bg_opa = mix_opa(p, opa);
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
    lv_area_t a = { PX(p, x - w / 2), PY(p, y - h / 2), PX(p, x + w / 2) - 1, PY(p, y + h / 2) - 1 };
    if (a.x2 < a.x1) a.x2 = a.x1;
    if (a.y2 < a.y1) a.y2 = a.y1;
    lv_draw_rect(p->layer, &d, &a);
}

static void blob(const pen_t *p, float x, float y, float w, float h, lv_color_t c, lv_opa_t opa)
{
    blob2(p, x, y, w, h, c, c, opa);
}

static void arc(const pen_t *p, float x, float y, float r, float a0, float a1, float width, lv_color_t c)
{
    lv_draw_arc_dsc_t d;
    lv_draw_arc_dsc_init(&d);
    d.center.x = PX(p, x);
    d.center.y = PY(p, y);
    d.radius = (uint16_t)lroundf(r * p->kx);
    d.start_angle = (lv_value_precise_t)a0;
    d.end_angle = (lv_value_precise_t)a1;
    d.width = (int32_t)lroundf(width * p->kx);
    if (d.width < 2) d.width = 2;
    if (d.width > d.radius) d.width = d.radius;
    d.color = c;
    d.opa = mix_opa(p, LV_OPA_COVER);
    d.rounded = 1;
    if (d.radius > 0) lv_draw_arc(p->layer, &d);
}

static void line(const pen_t *p, float x1, float y1, float x2, float y2, float w, lv_color_t c)
{
    lv_draw_line_dsc_t d;
    lv_draw_line_dsc_init(&d);
    d.p1.x = PX(p, x1);
    d.p1.y = PY(p, y1);
    d.p2.x = PX(p, x2);
    d.p2.y = PY(p, y2);
    d.width = (int32_t)lroundf(w * p->kx);
    if (d.width < 1) d.width = 1;
    d.color = c;
    d.opa = mix_opa(p, LV_OPA_COVER);
    d.round_start = 1;
    d.round_end = 1;
    lv_draw_line(p->layer, &d);
}

static void tri(const pen_t *p, float x1, float y1, float x2, float y2, float x3, float y3, lv_color_t c)
{
    lv_draw_triangle_dsc_t d;
    lv_draw_triangle_dsc_init(&d);
    d.p[0].x = PX(p, x1);
    d.p[0].y = PY(p, y1);
    d.p[1].x = PX(p, x2);
    d.p[1].y = PY(p, y2);
    d.p[2].x = PX(p, x3);
    d.p[2].y = PY(p, y3);
    d.color = c;
    d.opa = mix_opa(p, LV_OPA_COVER);
    lv_draw_triangle(p->layer, &d);
}

static void glyph(const pen_t *p, float x, float y, const char *txt, const lv_font_t *font, lv_color_t c, lv_opa_t opa)
{
    lv_draw_label_dsc_t d;
    lv_draw_label_dsc_init(&d);
    d.text = txt;
    d.font = font;
    d.color = c;
    d.opa = mix_opa(p, opa);
    d.align = LV_TEXT_ALIGN_CENTER;
    int32_t h = lv_font_get_line_height(font);
    int32_t cx = PX(p, x), cy = PY(p, y);
    lv_area_t a = { cx - 60, cy - h / 2, cx + 60, cy + h / 2 };
    lv_draw_label(p->layer, &d, &a);
}

static void heart(const pen_t *p, float x, float y, float s, lv_color_t c)
{
    float r = s * 0.29f;
    blob(p, x - r * 0.95f, y - r * 0.35f, r * 2, r * 2, c, LV_OPA_COVER);
    blob(p, x + r * 0.95f, y - r * 0.35f, r * 2, r * 2, c, LV_OPA_COVER);
    tri(p, x - s * 0.55f, y - r * 0.05f, x + s * 0.55f, y - r * 0.05f, x, y + s * 0.55f, c);
}

/* ---- parts ------------------------------------------------------------------------------------- */
static float ease_blink(const face_t *f)
{
    if (f->blink_start == 0) return 0;
    uint32_t dt = f->t - f->blink_start;
    const uint32_t dur = 150;
    if (dt >= dur) return 0;
    float u = (float)dt / dur;
    return u < 0.5f ? u * 2 : (1 - u) * 2;
}

static void draw_eye(const pen_t *p, const face_t *f, float x, float y, eye_t eye, float blink, int side)
{
    float lx = f->look_x * 9, ly = f->look_y * 7;
    switch (eye) {
    case EYE_OPEN:
    case EYE_WIDE:
    case EYE_SQUINT: {
        float w = eye == EYE_WIDE ? 60 : 52;
        float h = eye == EYE_WIDE ? 74 : (eye == EYE_SQUINT ? 40 : 64);
        h *= (1 - blink);
        if (h < 8) {
            line(p, x - w / 2 + lx, y + ly, x + w / 2 + lx, y + ly, 7, C_EYE);
            break;
        }
        blob(p, x + lx, y + ly, w, h, C_EYE, LV_OPA_COVER);
        if (h > 26) {
            float hs = eye == EYE_WIDE ? 22 : 18;
            blob(p, x + lx - w * 0.2f + lx * 0.3f, y + ly - h * 0.22f, hs, hs, C_WHITE, LV_OPA_COVER);
            blob(p, x + lx + w * 0.22f, y + ly + h * 0.2f, hs * 0.45f, hs * 0.45f, C_WHITE, 220);
        }
        if (eye != EYE_SQUINT) {
            /* camel lashes on the outer top corner */
            float sx = side < 0 ? -1.0f : 1.0f;
            float ex = x + lx + sx * w * 0.42f, ey = y + ly - h * 0.38f;
            line(p, ex, ey, ex + sx * 14, ey - 10, 5, C_EYE);
            line(p, ex - sx * 8, ey - 6, ex - sx * 2, ey - 20, 5, C_EYE);
        }
        break;
    }
    case EYE_HAPPY:
        arc(p, x, y + 14, 25, 200, 340, 9, C_EYE);
        break;
    case EYE_CLOSED:
        arc(p, x, y - 10, 22, 25, 155, 8, C_EYE);
        break;
    case EYE_HALF: {
        float h = 52 * (1 - blink * 0.8f);
        blob(p, x + lx * 0.5f, y + 10, 52, h * 0.55f, C_EYE, LV_OPA_COVER);
        blob(p, x + lx * 0.5f - 10, y + 6, 10, 8, C_WHITE, 200);
        line(p, x - 30, y + 10 - h * 0.25f, x + 30, y + 10 - h * 0.25f, 7, C_EYE);
        break;
    }
    case EYE_HEART: {
        float beat = 1.0f + 0.08f * sinf((float)f->t / 120.0f);
        heart(p, x, y, 64 * beat, C_HEARTEYE);
        blob(p, x - 13, y - 12, 12, 12, C_WHITE, 220);
        break;
    }
    case EYE_SPIRAL: {
        float rot = (float)(f->t % 1200) * 0.3f;
        arc(p, x, y, 26, rot, rot + 300, 6, C_EYE);
        arc(p, x, y, 16, rot + 120, rot + 400, 6, C_EYE);
        arc(p, x, y, 6, rot + 240, rot + 500, 5, C_EYE);
        break;
    }
    }
}

static void draw_brows(const pen_t *p, float ex, float ey, brow_t b, int side, bool rascal)
{
    float s = (float)side;   /* -1 left eye, +1 right eye; inner side is -s */
    switch (b) {
    case BROW_SAD:
        line(p, ex + s * 26, ey - 48, ex - s * 20, ey - 62, 8, C_EYE);
        break;
    case BROW_ANGRY:
        line(p, ex + s * 28, ey - 62, ex - s * 22, ey - 42, 9, C_EYE);
        break;
    case BROW_UP:
        arc(p, ex, ey - 40, 30, 225, 315, 7, C_EYE);
        break;
    default:
        if (rascal && side > 0) line(p, ex - 24, ey - 54, ex + 26, ey - 64, 8, C_EYE);   /* cheeky raised brow */
        break;
    }
}

static void draw_mouth(const pen_t *p, const face_t *f, mouth_t m, bool talking)
{
    const float x = 0, y = 96;
    if (talking) {
        float open = 0.5f + 0.5f * sinf((float)f->t / 65.0f) * sinf((float)f->t / 23.0f + 1.0f);
        if (open < 0.1f) open = 0.1f;
        float h = 10 + 30 * open;
        blob(p, x, y, 44, h, C_MOUTH, LV_OPA_COVER);
        if (h > 22) blob(p, x, y + h * 0.25f, 24, h * 0.4f, C_TONGUE, LV_OPA_COVER);
        return;
    }
    switch (m) {
    case M_SMILE:
        arc(p, x, y - 16, 22, 30, 150, 7, C_MOUTH);
        break;
    case M_GRIN:
        arc(p, x, y - 10, 24, 0, 180, 24, C_MOUTH);
        blob(p, x, y + 6, 22, 10, C_TONGUE, LV_OPA_COVER);
        break;
    case M_O:
        blob(p, x, y, 24, 30, C_MOUTH, LV_OPA_COVER);
        break;
    case M_FROWN:
        arc(p, x, y + 18, 20, 215, 325, 7, C_MOUTH);
        break;
    case M_WAVY: {
        float px = -26, py = y;
        for (int i = 1; i <= 4; i++) {
            float nx = -26 + i * 13.0f, ny = y + ((i & 1) ? 6.0f : -6.0f);
            line(p, px, py, nx, ny, 6, C_MOUTH);
            px = nx;
            py = ny;
        }
        break;
    }
    case M_FLAT:
        line(p, x - 14, y, x + 14, y, 7, C_MOUTH);
        break;
    case M_CHEW: {
        bool open = ((f->t / 160) & 1) != 0;
        if (open) blob(p, x, y, 30, 22, C_MOUTH, LV_OPA_COVER);
        else arc(p, x, y - 12, 18, 30, 150, 7, C_MOUTH);
        break;
    }
    case M_DROOL:
        blob(p, x, y, 22, 20, C_MOUTH, LV_OPA_COVER);
        blob(p, x + 16, y + 18 + 4 * sinf((float)f->t / 300.0f), 9, 15, C_TEAR, LV_OPA_COVER);
        break;
    case M_YAWN:
        blob(p, x, y, 36, 44, C_MOUTH, LV_OPA_COVER);
        blob(p, x, y + 10, 20, 14, C_TONGUE, LV_OPA_COVER);
        break;
    }
}

static void draw_poop(const pen_t *p, float x, float y, float s)
{
    blob(p, x, y + 10 * s, 46 * s, 20 * s, C_POOP, LV_OPA_COVER);
    blob(p, x, y - 4 * s, 34 * s, 18 * s, C_POOP, LV_OPA_COVER);
    blob(p, x + 2 * s, y - 16 * s, 20 * s, 14 * s, C_POOP_HI, LV_OPA_COVER);
    blob(p, x - 6 * s, y - 2 * s, 6 * s, 6 * s, C_WHITE, 120);
}

static void draw_egg(const pen_t *p, const face_t *f)
{
    float hatch = f->look.hatch;
    float wob = hatch > 0.55f ? sinf((float)f->t / (hatch > 0.85f ? 60.0f : 140.0f)) * (6 + 12 * hatch) : 0;
    pen_t q = *p;
    q.ox += wob * p->kx;
    blob(&q, 0, 160, 170, 26, C_SHADOW, LV_OPA_COVER);
    /* egg silhouette: wide round bottom, narrower top, joined smoothly */
    blob2(&q, 0, -40, 160, 190, C_EGG_TOP, C_EGG_TOP, LV_OPA_COVER);
    blob2(&q, 0, 40, 214, 216, C_EGG_TOP, C_EGG_BOT, LV_OPA_COVER);
    blob(&q, 0, -10, 186, 120, C_EGG_TOP, LV_OPA_COVER);
    blob(&q, -50, -40, 36, 30, C_EGG_SPOT, LV_OPA_COVER);
    blob(&q, 46, 10, 46, 38, C_EGG_SPOT, LV_OPA_COVER);
    blob(&q, -30, 80, 30, 26, C_EGG_SPOT, LV_OPA_COVER);
    blob(&q, 30, -88, 22, 18, C_EGG_SPOT, LV_OPA_COVER);
    blob(&q, -40, -70, 26, 50, C_WHITE, 90);   /* shine */
    if (hatch > 0.35f) {
        /* zigzag crack grows with progress */
        int segs = (int)(2 + (hatch - 0.35f) * 14);
        if (segs > 10) segs = 10;
        float x = -95, y = 0;
        for (int i = 0; i < segs; i++) {
            float nx = x + 19, ny = (i & 1) ? 0 : -18;
            line(&q, x, y, nx, ny, 5, lv_color_hex(0x8A6A4A));
            x = nx;
            y = ny;
        }
    }
}

static void draw_fx(const pen_t *p, face_t *f)
{
    for (int i = 0; i < MAX_FX; i++) {
        fx_t *e = &f->fx[i];
        if (!e->life) continue;
        float u = (float)e->life / e->max;          /* 1 -> 0 */
        lv_opa_t o = (lv_opa_t)(u < 0.3f ? 255 * u / 0.3f : 255);
        switch (e->kind) {
        case FX_HEART: glyph(p, e->x, e->y, ICON_HEART, &font_bota_32, lv_color_hex(0xFF5C8A), o); break;
        case FX_STAR: glyph(p, e->x, e->y, ICON_STAR, &font_bota_24, lv_color_hex(0xFFD54A), o); break;
        case FX_SPARKLE: glyph(p, e->x, e->y, ICON_STAR, &font_bota_24, lv_color_hex(0xFFFFFF), o); break;
        case FX_NOTE: glyph(p, e->x, e->y, ICON_MUSIC, &font_bota_24, lv_color_hex(0x7FE3FF), o); break;
        case FX_ZZZ: glyph(p, e->x, e->y, e->size > 1.1f ? "Z" : "z", &font_bota_32, lv_color_hex(0xB9A8FF), o); break;
        case FX_CRUMB: blob(p, e->x, e->y, 10 * e->size, 9 * e->size, lv_color_hex(0xC98A4B), o); break;
        case FX_TEAR: blob(p, e->x, e->y, 12, 18, C_TEAR, o); break;
        case FX_BUBBLE: arc(p, e->x, e->y, 10 * e->size, 0, 360, 3, lv_color_hex(0xBDEBFF)); break;
        default: break;
        }
    }
}

static pet_face_t current_expr(const face_t *f)
{
    if (f->react_until && f->t < f->react_until) return f->react;
    return f->look.rest;
}

static float stage_scale(pet_stage_t s)
{
    switch (s) {
    case PET_STAGE_BABY: return 0.74f;
    case PET_STAGE_CHILD: return 0.85f;
    case PET_STAGE_TEEN: return 0.94f;
    default: return 1.0f;
    }
}

static void draw_cb(lv_event_t *e)
{
    lv_obj_t *obj = lv_event_get_target(e);
    face_t *f = lv_obj_get_user_data(obj);
    if (!f) return;
    lv_layer_t *layer = lv_event_get_layer(e);
    lv_area_t c;
    lv_obj_get_coords(obj, &c);
    const float size = (float)lv_area_get_width(&c);
    const float base_k = size / 400.0f;

    pen_t world = { layer, c.x1 + size / 2, c.y1 + size / 2, base_k, base_k,
                    f->look.lights_off ? 110 : 255 };

    if (f->look.stage == PET_STAGE_EGG) {
        draw_egg(&world, f);
        draw_fx(&world, f);
        return;
    }

    const pet_face_t ex = current_expr(f);
    const expr_style_t *st = &STYLES[ex];
    const skin_t sk = skin_for(f->look.form);
    const bool rascal = f->look.form == PET_FORM_RASCAL;
    const bool sleeping = ex == PET_FACE_SLEEPING;

    /* floor: shadow and poop stay put, the pet bounces */
    float sc = stage_scale(f->look.stage);
    blob(&world, 0, 172, 230 * sc, 26, C_SHADOW, LV_OPA_COVER);
    static const float POOP_X[PET_MAX_POOP] = { -150, 150, -112, 116 };
    static const float POOP_Y[PET_MAX_POOP] = { 150, 150, 178, 178 };
    for (int i = 0; i < f->look.poop && i < PET_MAX_POOP; i++) draw_poop(&world, POOP_X[i], POOP_Y[i], 0.9f);

    /* body motion */
    float t = (float)f->t;
    float breath = f->breath_override >= 0 ? f->breath_override * 0.12f
                                            : 0.018f * sinf(t / (sleeping ? 900.0f : 620.0f));
    float squash = 0;
    if (f->squash_amp > 0) {
        float u = (float)(f->t - f->squash_start);
        squash = f->squash_amp * expf(-u / 220.0f) * cosf(u / 50.0f);
    }
    float hop = 0;
    if (st->hop) hop = -fabsf(sinf(t / 170.0f)) * 18;
    if (f->listening) hop = -fabsf(sinf(t / 120.0f)) * 10 * (0.3f + f->mic_level);
    float wob = (f->wobble_until && f->t < f->wobble_until) ? sinf(t / 28.0f) * 10 : 0;
    if (ex == PET_FACE_DIZZY) wob += sinf(t / 200.0f) * 8;

    pen_t p = world;
    p.kx = base_k * sc * (1 + squash + breath * 0.4f);
    p.ky = base_k * sc * (1 - squash + breath);
    p.ox = world.ox + wob * base_k;
    /* keep the feet on the floor while squashing: anchor at y = 150 */
    p.oy = world.oy + (150 * base_k * sc - 150 * p.ky) + (hop + 18 * (1 - sc)) * base_k;

    if (f->look.form == PET_FORM_STAR) blob(&p, 0, 0, 360, 330, lv_color_hex(0xFFD54A), 40);   /* glow */

    /* ears (behind the head) */
    float ear_y = f->listening ? -132 : -100;
    float ear_tilt = f->listening ? 0 : 10;
    blob(&p, -118, ear_y + ear_tilt, 64, 86, sk.ear, LV_OPA_COVER);
    blob(&p, 118, ear_y + ear_tilt, 64, 86, sk.ear, LV_OPA_COVER);
    blob(&p, -118, ear_y + ear_tilt + 6, 34, 52, sk.ear_in, LV_OPA_COVER);
    blob(&p, 118, ear_y + ear_tilt + 6, 34, 52, sk.ear_in, LV_OPA_COVER);

    /* feet */
    blob(&p, -62, 138, 70, 40, sk.feet, LV_OPA_COVER);
    blob(&p, 62, 138, 70, 40, sk.feet, LV_OPA_COVER);

    /* head + body: one round fluffy shape */
    blob2(&p, 0, 8, 300, 276, sk.body_top, sk.body_bot, LV_OPA_COVER);
    blob(&p, -70, -78, 90, 50, C_WHITE, 45);   /* soft top-left shine */

    /* tuft of fuzz on top */
    if (rascal) {
        tri(&p, -40, -118, -18, -178, 0, -120, sk.tuft);
        tri(&p, -10, -122, 12, -192, 30, -122, sk.tuft);
        tri(&p, 20, -120, 44, -168, 50, -112, sk.tuft);
    } else {
        blob(&p, -26, -128, 50, 44, sk.tuft, LV_OPA_COVER);
        blob(&p, 24, -128, 50, 44, sk.tuft, LV_OPA_COVER);
        blob(&p, 0, -146, 56, 50, sk.tuft, LV_OPA_COVER);
    }
    if (f->look.form == PET_FORM_STAR) glyph(&p, 0, -96, ICON_STAR, &font_bota_32, lv_color_hex(0xFFF6C2), 255);

    /* muzzle */
    blob(&p, 0, 76, 180, 112, sk.muzzle, LV_OPA_COVER);
    /* camel nostrils: slanted slits */
    line(&p, -36, 48, -20, 58, 7, sk.nostril);
    line(&p, 36, 48, 20, 58, 7, sk.nostril);

    /* cheeks */
    if (st->green) {
        blob(&p, -110, 34, 56, 32, C_SICK, 170);
        blob(&p, 110, 34, 56, 32, C_SICK, 170);
    } else if (st->blush) {
        blob(&p, -110, 36, 56, 30, C_BLUSH, st->blush);
        blob(&p, 110, 36, 56, 30, C_BLUSH, st->blush);
    }

    /* eyes */
    float blink = ease_blink(f);
    eye_t eye = st->eye;
    if (f->listening && !sleeping) eye = EYE_WIDE;
    draw_eye(&p, f, -70, -22, eye, blink, -1);
    draw_eye(&p, f, 70, -22, eye, blink, 1);
    draw_brows(&p, -70, -22, st->brow, -1, rascal);
    draw_brows(&p, 70, -22, st->brow, 1, rascal);

    if (st->tear) blob(&p, -92, 26 + (float)((f->t / 30) % 40), 14, 20, C_TEAR, LV_OPA_COVER);
    if (st->sweat) blob(&p, 112, -70 + 3 * sinf(t / 250.0f), 16, 24, C_TEAR, LV_OPA_COVER);

    /* mouth */
    mouth_t m = st->mouth;
    if (f->listening) m = M_O;
    if (f->yawn_until && f->t < f->yawn_until) m = M_YAWN;
    draw_mouth(&p, f, m, f->talking && !sleeping);

    draw_fx(&world, f);
}

/* ---- animation --------------------------------------------------------------------------------- */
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
        switch (kind) {
        case FX_ZZZ: e->vx = 0.6f; e->vy = -0.9f; e->max = 90; break;
        case FX_CRUMB: e->vx = frand(f, -2.5f, 2.5f); e->vy = frand(f, -4.0f, -1.5f); e->max = 40; break;
        case FX_TEAR: e->vx = 0; e->vy = 1.5f; e->max = 40; break;
        case FX_STAR: e->vx = frand(f, -3, 3); e->vy = frand(f, -3, 3); e->max = 45; break;
        default: e->vx = frand(f, -1.2f, 1.2f); e->vy = frand(f, -3.2f, -1.6f); e->max = 60; break;
        }
        e->life = e->max;
        return;
    }
}

static void tick_cb(lv_timer_t *tm)
{
    lv_obj_t *obj = lv_timer_get_user_data(tm);
    face_t *f = lv_obj_get_user_data(obj);
    if (!f || f->paused) return;
    f->t += TICK_MS;

    pet_face_t ex = current_expr(f);
    if (f->react_until && f->t >= f->react_until) f->react_until = 0;

    /* blink */
    bool can_blink = ex != PET_FACE_SLEEPING && ex != PET_FACE_HAPPY && ex != PET_FACE_LOVE &&
                     ex != PET_FACE_DIZZY && ex != PET_FACE_EATING;
    if (can_blink && f->t >= f->next_blink) {
        f->blink_start = f->t;
        if (f->double_blink) {
            f->next_blink = f->t + 220;
            f->double_blink = false;
        } else {
            f->next_blink = f->t + 2200 + rnd(f) % 3800;
            f->double_blink = (rnd(f) % 5) == 0;
        }
    }
    if (f->blink_start && f->t - f->blink_start > 200) f->blink_start = 0;

    /* gaze: follow the finger, otherwise glance around now and then */
    if (f->t > f->look_hold_until) {
        if (f->t >= f->next_glance) {
            bool centre = (rnd(f) % 3) == 0;
            f->look_tx = centre ? 0 : frand(f, -1, 1);
            f->look_ty = centre ? 0 : frand(f, -0.6f, 0.6f);
            f->next_glance = f->t + 1500 + rnd(f) % 3500;
        }
    }
    f->look_x += (f->look_tx - f->look_x) * 0.2f;
    f->look_y += (f->look_ty - f->look_y) * 0.2f;

    /* ambient particles */
    if (ex == PET_FACE_SLEEPING && f->t >= f->next_zzz) {
        spawn(f, FX_ZZZ, 70, -120);
        f->next_zzz = f->t + 1300;
    }
    if (ex == PET_FACE_SLEEPY && f->t >= f->next_yawn) {
        f->yawn_until = f->t + 1400;
        f->next_yawn = f->t + 7000 + rnd(f) % 6000;
    }
    if (ex == PET_FACE_EATING && (f->t % 330) < TICK_MS) spawn(f, FX_CRUMB, frand(f, -20, 20), 110);
    if (ex == PET_FACE_LOVE && (f->t % 700) < TICK_MS) spawn(f, FX_HEART, frand(f, -120, 120), -100);
    if (ex == PET_FACE_DIZZY && (f->t % 400) < TICK_MS) spawn(f, FX_STAR, frand(f, -60, 60), -150);

    for (int i = 0; i < MAX_FX; i++) {
        fx_t *e = &f->fx[i];
        if (!e->life) continue;
        e->x += e->vx;
        e->y += e->vy;
        if (e->kind == FX_CRUMB || e->kind == FX_TEAR) e->vy += 0.35f;
        if (e->kind == FX_ZZZ) e->x += sinf((float)e->life / 6.0f) * 0.8f;
        e->life--;
    }

    lv_obj_invalidate(obj);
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

/* ---- public ------------------------------------------------------------------------------------ */
lv_obj_t *face_create(lv_obj_t *parent, int32_t size)
{
    lv_obj_t *obj = lv_obj_create(parent);
    lv_obj_remove_style_all(obj);
    lv_obj_set_size(obj, size, size);
    lv_obj_remove_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(obj, LV_OBJ_FLAG_CLICKABLE);
    /* particles and the bounce reach a little outside the box */
    lv_obj_set_style_pad_all(obj, 0, 0);
    lv_obj_add_flag(obj, LV_OBJ_FLAG_OVERFLOW_VISIBLE);

    face_t *f = lv_malloc_zeroed(sizeof(face_t));
    LV_ASSERT_MALLOC(f);
    f->rng = 0x5EED1234u ^ (uint32_t)(uintptr_t)obj;
    f->look.stage = PET_STAGE_BABY;
    f->look.rest = PET_FACE_IDLE;
    f->next_blink = 1500;
    f->next_glance = 2500;
    f->next_yawn = 5000;
    f->breath_override = -1;
    lv_obj_set_user_data(obj, f);
    lv_obj_add_event_cb(obj, draw_cb, LV_EVENT_DRAW_MAIN, NULL);
    lv_obj_add_event_cb(obj, delete_cb, LV_EVENT_DELETE, NULL);
    f->timer = lv_timer_create(tick_cb, TICK_MS, obj);
    return obj;
}

void face_set_look(lv_obj_t *obj, const face_look_t *look)
{
    face_t *f = lv_obj_get_user_data(obj);
    if (!f) return;
    if (memcmp(&f->look, look, sizeof(*look)) == 0) return;
    f->look = *look;
    lv_obj_invalidate(obj);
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
    if (expr == PET_FACE_SAD) spawn(f, FX_TEAR, -92, 20);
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
    float dx = (x - cx) / hw, dy = (y - cy) / hw;
    if (dx > 1) dx = 1;
    if (dx < -1) dx = -1;
    if (dy > 1) dy = 1;
    if (dy < -1) dy = -1;
    f->look_tx = dx;
    f->look_ty = dy;
    f->look_hold_until = f->t + 1500;
}

void face_burst(lv_obj_t *obj, face_fx_t fx, int count)
{
    face_t *f = lv_obj_get_user_data(obj);
    if (!f) return;
    for (int i = 0; i < count; i++) {
        float x = frand(f, -110, 110);
        float y = fx == FX_CRUMB ? 100 : frand(f, -130, -40);
        spawn(f, fx, x, y);
    }
}

void face_set_talking(lv_obj_t *obj, bool talking)
{
    face_t *f = lv_obj_get_user_data(obj);
    if (f) f->talking = talking;
}

void face_set_listening(lv_obj_t *obj, bool on)
{
    face_t *f = lv_obj_get_user_data(obj);
    if (!f) return;
    f->listening = on;
    if (on) {
        f->look_tx = 0;
        f->look_ty = -0.2f;
        f->look_hold_until = f->t + 60000;
    } else {
        f->look_hold_until = f->t;
    }
}

void face_set_mic_level(lv_obj_t *obj, float level)
{
    face_t *f = lv_obj_get_user_data(obj);
    if (f) f->mic_level = level < 0 ? 0 : (level > 1 ? 1 : level);
}

void face_set_breath(lv_obj_t *obj, float amount)
{
    face_t *f = lv_obj_get_user_data(obj);
    if (f) f->breath_override = amount;
}

void face_wobble(lv_obj_t *obj, uint32_t ms)
{
    face_t *f = lv_obj_get_user_data(obj);
    if (f) f->wobble_until = f->t + ms;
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
}

pet_face_t face_current(lv_obj_t *obj)
{
    face_t *f = lv_obj_get_user_data(obj);
    return f ? current_expr(f) : PET_FACE_IDLE;
}
