// SPDX-License-Identifier: MIT
// The next turn on the way, sent by the phone's map through the Edith app or Gadgetbridge: a big arrow, how far, which
// street. The ring fills up as the turn comes closer. When the Edith app worked out the way itself, its whole shape
// comes first, then a live map: the way ahead is up, the owner an arrow low on the screen, with the speed, the limit
// and the next turn. A touch changes between the two. Nothing of it is stored or sent on.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "src/misc/cache/instance/lv_image_cache.h"

#include "app.h"
#include "hal.h"
#include "icons.h"
#include "navmap.h"
#include "ui.h"
#include "ui_ring.h"
#include "ui_slide.h"

#define ARROW_W 170
#define ARROW_H 140
#define STROKE  20
#define MAP_W 300                  /* the whole way */
#define MAP_H 216
#define MAP_PAD 16
#define MAP_MS 9000                /* that long it is shown before the first turn */
#define LIVE_TOP 126               /* the live map: from here down to the lower rim */
#define LIVE_H (UI_H - LIVE_TOP)
#define OWNER_Y 322                /* on the screen */
#define LIVE_MS 80
#define SILENT_MS 6000             /* no word from the phone for so long: the speed is not known */
#define DIAL_Y 452                 /* the plate under the speed rises from the lower rim */
#define DIAL_R 98
#define SIGN_X 88
#define SIGN_Y 346
#define PIC_SCALE 3                /* the map's own arrow: 44 px, three times as large */

static struct {
    lv_obj_t *scr, *ring, *arrow, *pic, *icon, *row, *dist, *unit, *street, *eta, *map;
    lv_timer_t *timer;
    bool map_on;
    uint32_t map_since;       /* 0: the owner asked for it, it stays */
    uint16_t path_ver;
    int16_t along;
    gb_nav_t action;
    float farthest;           /* metres to this turn when it was announced */
    char street_was[96];
    /* the live map */
    lv_obj_t *head, *glow;    /* not on it */
    lv_obj_t *live, *view, *sign, *sign_icon, *live_row, *live_dist, *live_unit, *live_street;
    lv_obj_t *kmh, *kmh_unit, *limit, *live_eta, *low;
    lv_timer_t *live_timer;
    uint16_t *px;
    lv_image_dsc_t dsc;
    nm_move_t move;
    float zoom;
    bool dirty, red;
} N;

/* The map's arrow as LVGL draws it: a byte of cover for each pixel. */
static uint8_t s_pic_px[GB_ICON * GB_ICON];
static uint8_t s_pic_from[GB_ICON_BYTES];
static const lv_image_dsc_t PIC = {
    .header = { .magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_A8, .w = GB_ICON, .h = GB_ICON, .stride = GB_ICON },
    .data_size = sizeof(s_pic_px),
    .data = s_pic_px,
};

bool ui_nav_open(void) { return N.scr != NULL; }

static void deleted_cb(lv_event_t *e)
{
    if (lv_event_get_target(e) != N.scr) return;
    if (N.timer) lv_timer_delete(N.timer);
    if (N.live_timer) lv_timer_delete(N.live_timer);
    if (N.px) {
        lv_image_cache_drop(&N.dsc);
        lv_free(N.px);
    }
    memset(&N, 0, sizeof(N));
}

/* Which way the arrow leaves, degrees clockwise from straight on. */
static int way(gb_nav_t a)
{
    switch (a) {
    case GB_NAV_LEFT: case GB_NAV_ROUND_LEFT: return -90;
    case GB_NAV_LEFT_SLIGHT: return -45;
    case GB_NAV_LEFT_SHARP: return -135;
    case GB_NAV_RIGHT: case GB_NAV_ROUND_RIGHT: return 90;
    case GB_NAV_RIGHT_SLIGHT: return 45;
    case GB_NAV_RIGHT_SHARP: return 135;
    case GB_NAV_KEEP_LEFT: return -28;
    case GB_NAV_KEEP_RIGHT: return 28;
    default: return 0;
    }
}

typedef struct {
    lv_layer_t *layer;
    float x, y, k;                                /* k: its size, 1 = the large arrow */
    lv_color_t color;
} pen_t;

static void stroke(const pen_t *p, float x1, float y1, float x2, float y2)
{
    lv_draw_line_dsc_t d;
    lv_draw_line_dsc_init(&d);
    d.color = p->color;
    d.width = (int32_t)(STROKE * p->k);
    d.round_start = d.round_end = 1;
    d.p1.x = (lv_value_precise_t)(p->x + x1 * p->k);
    d.p1.y = (lv_value_precise_t)(p->y + y1 * p->k);
    d.p2.x = (lv_value_precise_t)(p->x + x2 * p->k);
    d.p2.y = (lv_value_precise_t)(p->y + y2 * p->k);
    lv_draw_line(p->layer, &d);
}

static void bow(const pen_t *p, float x, float y, int r, int a1, int a2)
{
    lv_draw_arc_dsc_t d;
    lv_draw_arc_dsc_init(&d);
    d.color = p->color;
    d.width = (int32_t)(STROKE * p->k);
    d.center.x = (int32_t)(p->x + x * p->k);
    d.center.y = (int32_t)(p->y + y * p->k);
    d.radius = (uint16_t)(((float)r + STROKE / 2) * p->k);
    d.start_angle = a1;
    d.end_angle = a2;
    lv_draw_arc(p->layer, &d);
}

/* From (x, y) `len` px along `deg` (0 = up), with a head at the end. */
static void arrow_out(const pen_t *p, float x, float y, float deg, float len)
{
    const float a = deg * 0.0174533f, ex = x + sinf(a) * len, ey = y - cosf(a) * len;
    stroke(p, x, y, ex, ey);
    for (int s = -1; s <= 1; s += 2) {
        const float h = a + (float)s * 2.36f;      /* 135 degrees back */
        stroke(p, ex, ey, ex + sinf(h) * 34, ey - cosf(h) * 34);
    }
}

static void arrow_cb(lv_event_t *e)
{
    lv_area_t c;
    lv_obj_get_coords(lv_event_get_target(e), &c);
    const float k = (float)lv_area_get_width(&c) / ARROW_W;
    pen_t p = { lv_event_get_layer(e), (float)c.x1 + ARROW_W * k / 2, (float)c.y1, k, COL_TEXT };
    const int deg = way(N.action);
    switch (N.action) {
    case GB_NAV_FINISH:
    case GB_NAV_OFFROUTE: return;                 /* an icon instead */
    case GB_NAV_ROUND_UTURN:                      /* all the way round is a turn back, too */
    case GB_NAV_UTURN_LEFT:
    case GB_NAV_UTURN_RIGHT: {
        const float s = N.action == GB_NAV_UTURN_RIGHT ? 1 : -1;
        stroke(&p, -s * 32, 128, -s * 32, 44);
        bow(&p, 0, 44, 32, 180, 360);
        arrow_out(&p, s * 32, 44, 180, 62);
        return;
    }
    case GB_NAV_ROUND_LEFT:
    case GB_NAV_ROUND_RIGHT:
    case GB_NAV_ROUND_STRAIGHT: {
        const float a = (float)deg * 0.0174533f;
        p.color = COL_MUTED;                      /* the roundabout itself */
        bow(&p, 0, 76, 28, 0, 360);
        p.color = COL_TEXT;
        stroke(&p, 0, 128, 0, 106);
        arrow_out(&p, sinf(a) * 30, 76 - cosf(a) * 30, (float)deg, 36);
        return;
    }
    default: break;
    }
    if (abs(deg) > 90) {                          /* back and to the side: the way out needs room */
        const float s = deg < 0 ? 1 : -1;
        stroke(&p, s * 38, 128, s * 38, 26);
        arrow_out(&p, s * 38, 26, (float)deg, 92);
        return;
    }
    if (deg == 0) {
        arrow_out(&p, 0, 128, 0, 114);
        return;
    }
    const float my = abs(deg) == 90 ? 48 : 72;
    stroke(&p, 0, 128, 0, my);
    arrow_out(&p, 0, my, (float)deg, 62);
}

/* ---- the whole way ---- */
/* Where the points lie on the page: the shape comes with its own proportions, 255 = its longer side. */
static void path_place(const lv_area_t *c, float *x0, float *y0, float *scale)
{
    const phone_t *ph = &app()->phone;
    int w = 1, h = 1;
    for (int i = 0; i < ph->path_n; i++) {
        w = LV_MAX(w, ph->path[i][0]);
        h = LV_MAX(h, ph->path[i][1]);
    }
    *scale = LV_MIN((float)(MAP_W - 2 * MAP_PAD) / (float)w, (float)(MAP_H - 2 * MAP_PAD) / (float)h);
    *x0 = (float)c->x1 + ((float)MAP_W - (float)w * *scale) / 2;
    *y0 = (float)c->y1 + ((float)MAP_H - (float)h * *scale) / 2;
}

static void map_cb(lv_event_t *e)
{
    const phone_t *ph = &app()->phone;
    if (ph->path_n < 2) return;
    lv_area_t c;
    lv_obj_get_coords(lv_event_get_target(e), &c);
    lv_layer_t *layer = lv_event_get_layer(e);
    float x0, y0, k;
    path_place(&c, &x0, &y0, &k);
    float len = 0, seg[GB_PATH_MAX] = {0};
    for (int i = 1; i < ph->path_n; i++) {
        seg[i] = hypotf((float)ph->path[i][0] - ph->path[i - 1][0], (float)ph->path[i][1] - ph->path[i - 1][1]);
        len += seg[i];
    }
    const float gone = len * (float)ph->path_along / 1000;
    lv_draw_line_dsc_t d;
    lv_draw_line_dsc_init(&d);
    d.width = 9;
    d.round_start = d.round_end = 1;
    float at = 0, mx = x0 + ph->path[0][0] * k, my = y0 + ph->path[0][1] * k;
    for (int i = 1; i < ph->path_n; i++) {
        const float ax = x0 + ph->path[i - 1][0] * k, ay = y0 + ph->path[i - 1][1] * k;
        const float bx = x0 + ph->path[i][0] * k, by = y0 + ph->path[i][1] * k;
        const float part = seg[i] > 0 ? LV_CLAMP(0.0f, (gone - at) / seg[i], 1.0f) : 1.0f;
        const float px = ax + (bx - ax) * part, py = ay + (by - ay) * part;
        at += seg[i];
        if (part > 0) {
            mx = px;
            my = py;
            d.color = COL_MUTED;
            d.p1.x = (lv_value_precise_t)ax; d.p1.y = (lv_value_precise_t)ay;
            d.p2.x = (lv_value_precise_t)px; d.p2.y = (lv_value_precise_t)py;
            lv_draw_line(layer, &d);
        }
        if (part < 1) {
            d.color = COL_ENERGY;
            d.p1.x = (lv_value_precise_t)px; d.p1.y = (lv_value_precise_t)py;
            d.p2.x = (lv_value_precise_t)bx; d.p2.y = (lv_value_precise_t)by;
            lv_draw_line(layer, &d);
        }
    }
    /* the owner, and the end */
    lv_draw_rect_dsc_t r;
    lv_draw_rect_dsc_init(&r);
    r.radius = LV_RADIUS_CIRCLE;
    const float ex = x0 + ph->path[ph->path_n - 1][0] * k, ey = y0 + ph->path[ph->path_n - 1][1] * k;
    const struct { float x, y; int size; lv_color_t c; } DOT[] = {
        { ex, ey, 26, COL_ENERGY }, { ex, ey, 12, COL_BG }, { mx, my, 28, COL_BG }, { mx, my, 20, COL_TEXT },
    };
    for (size_t i = 0; i < sizeof(DOT) / sizeof(DOT[0]); i++) {
        r.bg_color = DOT[i].c;
        const int32_t x = (int32_t)DOT[i].x - DOT[i].size / 2, y = (int32_t)DOT[i].y - DOT[i].size / 2;
        const lv_area_t a = { x, y, x + DOT[i].size - 1, y + DOT[i].size - 1 };
        lv_draw_rect(layer, &r, &a);
    }
}

/* ---- the live map ---- */
static bool live_on(void) { return !lv_obj_has_flag(N.live, LV_OBJ_FLAG_HIDDEN); }

/* The streets and the owner belong together: both of one trip. */
static bool live_fits(void)
{
    const phone_t *ph = &app()->phone;
    return ph->map_len && ph->pos_on && ph->map_trip == ph->pos_trip;
}

/* It stays while another way is worked out: the picture waits for the new streets. */
static bool live_ready(void) { return app()->phone.nav_on && (live_fits() || (live_on() && app()->phone.pos_on)); }

static uint16_t c16(uint32_t hex) { return lv_color_to_u16(lv_color_hex(hex)); }

static void live_draw(void)
{
    const phone_t *ph = &app()->phone;
    const bool sky = ui_space();
    const nm_colors_t col = {
        .back = c16(N.red ? 0x4A0A14 : ui_pal->bg),
        .way = c16(0x5EB0FF), .way_edge = c16(0x1B4B80),
        .main = c16(N.red ? 0x9A4653 : sky ? 0x66719C : 0x5A6678),
        .street = c16(N.red ? 0x74303B : sky ? 0x454E78 : 0x3A4350),
        .path = c16(N.red ? 0x5E222C : sky ? 0x3A4268 : 0x262C34),
        .goal = c16(0xF6F8FB),
    };
    const nm_canvas_t cv = { N.px, UI_W, LIVE_H, UI_W / 2, OWNER_Y - LIVE_TOP, 44 };
    const nm_eye_t eye = { N.move.x, N.move.y, N.move.dir, N.zoom };
    const uint16_t *behind = N.red ? NULL : ui_sky();
    nm_draw(&cv, ph->map, ph->map_len, &eye, &col, behind ? behind + LIVE_TOP * UI_W : NULL);
    nm_dot(&cv, UI_W / 2, DIAL_Y - LIVE_TOP, DIAL_R, c16(N.red ? 0xFFC2C8 : sky ? 0x3A4268 : 0x303741));
    nm_dot(&cv, UI_W / 2, DIAL_Y - LIVE_TOP, DIAL_R - 3, c16(N.red ? 0xD92B3C : sky ? UI_CORE : ui_pal->bg));
    if (ph->limit) {
        nm_dot(&cv, SIGN_X, SIGN_Y - LIVE_TOP, 38, c16(0xE5202E));
        nm_dot(&cv, SIGN_X, SIGN_Y - LIVE_TOP, 29, c16(0xFFFFFF));
    }
    nm_arrow(&cv, UI_W / 2, OWNER_Y - LIVE_TOP, 21, c16(0xF6F8FB), c16(0x0C1420));
    lv_obj_invalidate(N.view);
}

static void live_timer_cb(lv_timer_t *t)
{
    if (!ui_screen_on() || slide_busy() || lv_screen_active() != N.scr) return;
    const phone_t *ph = &app()->phone;
    const uint32_t now = hal_millis();
    bool moved = nm_move_step(&N.move, now);
    const bool known = ph->kmh >= 0 && now - ph->pos_ms < SILENT_MS;
    const float zoom = nm_zoom(known ? ph->kmh : 0);
    if (fabsf(zoom - N.zoom) > 0.01f) {
        N.zoom += (zoom - N.zoom) * 0.06f;
        moved = true;
    }
    if (!known) ui_set_text(N.kmh, "-");
    if ((!moved && !N.dirty) || !live_fits()) return;
    N.dirty = false;
    live_draw();
    /* never more than a third of the time, whatever there is to draw */
    lv_timer_set_period(t, LV_CLAMP(LIVE_MS, (hal_millis() - now) * 3, 400));
}

/* The colours of too fast, on the whole screen. */
static void live_red(bool red)
{
    if (red == N.red) return;
    N.red = red;
    lv_obj_set_style_bg_color(N.scr, red ? lv_color_hex(0x4A0A14) : COL_BG, 0);
    lv_obj_set_style_bg_image_opa(N.scr, red ? LV_OPA_TRANSP : LV_OPA_COVER, 0);
}

void ui_nav_moved(void)
{
    if (!N.scr) return;
    const phone_t *ph = &app()->phone;
    nm_move_fix(&N.move, ph->pos_trip, ph->pos_x, ph->pos_y, ph->pos_dir, ph->kmh, hal_millis());
    if (!live_on()) {
        if (!N.map_on && live_ready()) ui_nav_changed();
        return;
    }
    live_red(ph->over);
    char t[40] = "-";
    if (ph->kmh >= 0) snprintf(t, sizeof(t), "%d", ph->kmh);
    ui_set_text(N.kmh, t);
    t[0] = 0;
    if (ph->limit) snprintf(t, sizeof(t), "%d", ph->limit);
    if (strcmp(t, lv_label_get_text(N.limit)) != 0) N.dirty = true;
    ui_set_text(N.limit, t);
    lv_obj_set_flag(N.low, LV_OBJ_FLAG_HIDDEN, !ph->low);
    if (ph->low) {
        snprintf(t, sizeof(t), "Телефон заряды %d%%", ph->low);
        ui_set_text(N.low, t);
    }
}

/* "1,2 km": the number large, its unit small. */
static void set_distance(lv_obj_t *number, lv_obj_t *unit, const char *text)
{
    const size_t k = strspn(text, "0123456789.,");
    char num[16];
    snprintf(num, sizeof(num), "%.*s", (int)LV_MIN(k, sizeof(num) - 1), text);
    ui_set_text(number, num);
    const char *u = text + k;
    while (*u == ' ') u++;
    ui_set_text(unit, u);
}

static bool live_show(bool on)
{
    if (on && !N.px) {
        N.px = lv_malloc((size_t)UI_W * LIVE_H * 2);
        if (!N.px) return false;                  /* the turn alone, then */
        N.dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
        N.dsc.header.cf = LV_COLOR_FORMAT_RGB565;
        N.dsc.header.w = UI_W;
        N.dsc.header.h = LIVE_H;
        N.dsc.header.stride = UI_W * 2;
        N.dsc.data_size = UI_W * LIVE_H * 2;
        N.dsc.data = (const uint8_t *)N.px;
        N.zoom = nm_zoom(app()->phone.kmh);
        live_draw();
        lv_image_set_src(N.view, &N.dsc);
    }
    if (on == live_on()) return on;
    lv_obj_set_flag(N.live, LV_OBJ_FLAG_HIDDEN, !on);
    lv_obj_t *const REST[] = { N.head, N.glow, N.ring, N.street, N.eta };
    for (size_t i = 0; i < sizeof(REST) / sizeof(REST[0]); i++) lv_obj_set_flag(REST[i], LV_OBJ_FLAG_HIDDEN, on);
    if (on) {
        N.dirty = true;
        lv_timer_resume(N.live_timer);
        ui_nav_moved();
    } else {
        live_red(false);
        lv_timer_pause(N.live_timer);
    }
    return on;
}

static void live_turn(void)
{
    const phone_t *ph = &app()->phone;
    const gb_nav_t act = ph->nav_action;
    const bool pic = act == GB_NAV_FINISH || act == GB_NAV_OFFROUTE;
    if (act != N.action) {
        N.action = act;
        lv_obj_invalidate(N.sign);
    }
    lv_obj_set_flag(N.sign, LV_OBJ_FLAG_HIDDEN, pic);
    lv_obj_set_flag(N.sign_icon, LV_OBJ_FLAG_HIDDEN, !pic);
    ui_set_text(N.sign_icon, act == GB_NAV_FINISH ? ICON_FLAG : ICON_QUESTION);
    set_distance(N.live_dist, N.live_unit, ph->nav_dist);
    ui_set_text(N.live_street, act == GB_NAV_OFFROUTE ? "Жаңа жол іздеудемін" : ph->nav_street[0] ? ph->nav_street : act == GB_NAV_FINISH ? "Жеттің!" : "");
    lv_obj_set_flag(N.live_eta, LV_OBJ_FLAG_HIDDEN, !ph->nav_eta[0]);
    ui_set_text(N.live_eta, ph->nav_eta);
    static uint16_t drawn;
    if (drawn != ph->map_ver) N.dirty = true;
    drawn = ph->map_ver;
}

/* The first turn is there: after a look at the whole way it takes the page. */
static void map_timer_cb(lv_timer_t *t)
{
    (void)t;
    if (!N.map_on || !N.map_since || hal_millis() - N.map_since < MAP_MS) return;
    N.map_on = false;
    ui_nav_changed();
}

static void touched_cb(lv_event_t *e)
{
    (void)e;
    if (app()->phone.path_n < 2) return;
    N.map_on = !N.map_on;
    N.map_since = 0;
    ui_sfx(SFX_TAP);
    ui_nav_changed();
}

/* "1,2 km" -> 1200; 0 when there is no number. */
static float metres(const char *d)
{
    float v = 0, unit = 1;
    bool frac = false;
    const char *s = d;
    for (; *s && (strchr("0123456789., ", *s) != NULL); s++) {
        if (*s == '.' || *s == ',') frac = true;
        else if (*s != ' ') {
            v = v * 10 + (float)(*s - '0');
            if (frac) unit *= 10;
        }
    }
    const bool km = strstr(s, "km") || strstr(s, "км");
    return v / unit * (km ? 1000 : 1);
}

void ui_nav_changed(void)
{
    if (!N.scr) return;
    const phone_t *ph = &app()->phone;
    const bool on = ph->nav_on;
    const gb_nav_t act = on ? ph->nav_action : GB_NAV_CONTINUE;
    if (on && ph->path_n >= 2 && ph->path_ver != N.path_ver) {
        N.path_ver = ph->path_ver;
        N.map_on = !live_on();                    /* another way while driving: eyes stay on the road */
        N.map_since = hal_millis() | 1;
        lv_obj_invalidate(N.map);
    }
    if (!on || ph->path_n < 2) N.map_on = false;
    if (N.map_on && ph->path_along != N.along) lv_obj_invalidate(N.map);
    N.along = ph->path_along;
    lv_obj_set_flag(N.map, LV_OBJ_FLAG_HIDDEN, !N.map_on);
    if (live_show(!N.map_on && live_ready())) {
        lv_obj_t *const turn[] = { N.pic, N.arrow, N.icon, N.row };
        for (size_t i = 0; i < sizeof(turn) / sizeof(turn[0]); i++) lv_obj_add_flag(turn[i], LV_OBJ_FLAG_HIDDEN);
        live_turn();
        return;
    }
    if (N.map_on) {
        lv_obj_t *const turn[] = { N.pic, N.arrow, N.icon, N.row };
        for (size_t i = 0; i < sizeof(turn) / sizeof(turn[0]); i++) lv_obj_add_flag(turn[i], LV_OBJ_FLAG_HIDDEN);
        ui_set_text(N.street, ph->path_to);
        char t[80];
        snprintf(t, sizeof(t), "%s%s%s", ph->path_len, ph->path_len[0] && ph->path_time[0] ? "  ·  " : "", ph->path_time);
        ui_set_text(N.eta, t);
        ui_ring_progress(N.ring, ph->path_along);
        return;
    }
    const bool pic = on && (act == GB_NAV_FINISH || act == GB_NAV_OFFROUTE);
    if (act != N.action) {
        N.action = act;
        lv_obj_invalidate(N.arrow);
    }
    const bool own = on && ph->nav_pic;           /* Google Maps names no turn, it draws it */
    if (own && memcmp(s_pic_from, ph->nav_icon, sizeof(s_pic_from)) != 0) {
        memcpy(s_pic_from, ph->nav_icon, sizeof(s_pic_from));
        for (int i = 0; i < GB_ICON * GB_ICON; i++)
            s_pic_px[i] = (uint8_t)(((s_pic_from[i / 4] >> (6 - 2 * (i % 4))) & 3) * 85);
        lv_obj_invalidate(N.pic);
    }
    lv_obj_set_flag(N.pic, LV_OBJ_FLAG_HIDDEN, !own);
    lv_obj_set_flag(N.arrow, LV_OBJ_FLAG_HIDDEN, !on || pic || own);
    lv_obj_set_flag(N.icon, LV_OBJ_FLAG_HIDDEN, on && (!pic || own));
    lv_obj_set_flag(N.row, LV_OBJ_FLAG_HIDDEN, !on);
    ui_set_text(N.icon, !on ? ICON_ROUTE : act == GB_NAV_FINISH ? ICON_FLAG : ICON_QUESTION);
    if (!on) {
        ui_set_text(N.street, "«Эдит, Арбатқа апар» де:\nжолды өзім тауып,\nосында көрсетемін.");
        ui_set_text(N.eta, "");
        ui_set_text(N.dist, "");
        ui_ring_progress(N.ring, 0);
        return;
    }
    set_distance(N.dist, N.unit, ph->nav_dist);
    const char *street = ph->nav_street[0] ? ph->nav_street : act == GB_NAV_FINISH ? "Жеттің!" : "";
    ui_set_text(N.street, act == GB_NAV_OFFROUTE ? "Жолдан шықтың" : street);
    char b[48] = "";
    if (ph->nav_eta[0]) snprintf(b, sizeof(b), ICON_CLOCK "  %s", ph->nav_eta);
    ui_set_text(N.eta, b);

    const float m = metres(ph->nav_dist);
    if (strcmp(N.street_was, ph->nav_street) != 0 || m > N.farthest) {
        snprintf(N.street_was, sizeof(N.street_was), "%s", ph->nav_street);
        N.farthest = m;
    }
    ui_ring_progress(N.ring, N.farthest > 0 ? (int)(1000 - m * 1000 / N.farthest) : 0);
}

static lv_obj_t *pass(lv_obj_t *o)          /* touches go through to the screen */
{
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    return o;
}

static void live_build(lv_obj_t *scr)
{
    N.live = pass(lv_obj_create(scr));
    lv_obj_remove_style_all(N.live);
    lv_obj_set_size(N.live, UI_W, UI_H);
    lv_obj_add_flag(N.live, LV_OBJ_FLAG_HIDDEN);
    N.view = pass(lv_image_create(N.live));
    lv_obj_align(N.view, LV_ALIGN_TOP_LEFT, 0, LIVE_TOP);

    N.live_row = pass(lv_obj_create(N.live));
    lv_obj_remove_style_all(N.live_row);
    lv_obj_set_size(N.live_row, LV_SIZE_CONTENT, 76);
    lv_obj_set_flex_flow(N.live_row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(N.live_row, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
    lv_obj_set_style_pad_column(N.live_row, 8, 0);
    lv_obj_align(N.live_row, LV_ALIGN_TOP_MID, 0, 20);
    N.sign = pass(lv_obj_create(N.live_row));
    lv_obj_remove_style_all(N.sign);
    lv_obj_set_size(N.sign, ARROW_W / 2, ARROW_H / 2);
    lv_obj_add_event_cb(N.sign, arrow_cb, LV_EVENT_DRAW_MAIN, NULL);
    N.sign_icon = ui_label(N.live_row, &font_edith_icon, COL_ENERGY, "");
    N.live_dist = ui_label(N.live_row, &font_edith_xl, COL_TEXT, "");
    N.live_unit = ui_label(N.live_row, &font_edith_l, COL_ENERGY, "");
    lv_obj_set_style_pad_bottom(N.live_unit, 10, 0);

    N.live_street = ui_label(N.live, &font_edith_m, COL_TEXT, "");
    lv_obj_set_size(N.live_street, 350, lv_font_get_line_height(&font_edith_m));
    lv_label_set_long_mode(N.live_street, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_style_text_align(N.live_street, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(N.live_street, LV_ALIGN_TOP_MID, 0, 100);

    N.kmh = ui_label(N.live, &font_edith_xl, COL_TEXT, "");
    lv_obj_align(N.kmh, LV_ALIGN_TOP_MID, 0, 366);
    N.kmh_unit = ui_label(N.live, &font_edith_s, COL_TEXT, "км/сағ");
    lv_obj_align(N.kmh_unit, LV_ALIGN_TOP_MID, 0, 428);
    N.limit = ui_label(N.live, &font_edith_l, COL_INK, "");
    lv_obj_align(N.limit, LV_ALIGN_CENTER, SIGN_X - UI_W / 2, SIGN_Y - UI_H / 2);
    N.live_eta = ui_label(N.live, &font_edith_m, COL_TEXT, "");
    N.low = ui_label(N.live, &font_edith_s, COL_INK, "");
    lv_obj_t *const PLATE[] = { N.live_eta, N.low };
    for (int i = 0; i < 2; i++) {
        lv_obj_set_style_bg_opa(PLATE[i], LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(PLATE[i], i ? COL_ACCENT : COL_PANEL2, 0);
        lv_obj_set_style_radius(PLATE[i], 20, 0);
        lv_obj_set_style_pad_hor(PLATE[i], 14, 0);
        lv_obj_set_style_pad_ver(PLATE[i], 5, 0);
    }
    lv_obj_align(N.live_eta, LV_ALIGN_CENTER, UI_W / 2 - SIGN_X, SIGN_Y - UI_H / 2);
    lv_obj_align(N.low, LV_ALIGN_TOP_MID, 0, 146);
    N.live_timer = lv_timer_create(live_timer_cb, LIVE_MS, NULL);
    lv_timer_pause(N.live_timer);
}

void helper_open_nav(void)
{
    lv_obj_t *scr = ui_sub_screen("Жол", COL_ENERGY);
    memset(&N, 0, sizeof(N));
    N.scr = scr;
    lv_obj_add_event_cb(scr, deleted_cb, LV_EVENT_DELETE, NULL);
    N.head = lv_obj_get_child(scr, 0);
    N.glow = ui_glow(scr, COL_ENERGY, 50, true);
    N.ring = ui_ring(scr, COL_ENERGY);

    N.arrow = lv_obj_create(scr);
    lv_obj_remove_style_all(N.arrow);
    lv_obj_set_size(N.arrow, ARROW_W, ARROW_H);
    lv_obj_align(N.arrow, LV_ALIGN_TOP_MID, 0, 88);
    lv_obj_remove_flag(N.arrow, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(N.arrow, arrow_cb, LV_EVENT_DRAW_MAIN, NULL);
    N.pic = lv_image_create(scr);
    lv_image_set_src(N.pic, &PIC);
    lv_image_set_scale(N.pic, 256 * PIC_SCALE);
    lv_obj_set_style_image_recolor(N.pic, COL_TEXT, 0);
    lv_obj_set_style_image_recolor_opa(N.pic, LV_OPA_COVER, 0);
    lv_obj_align(N.pic, LV_ALIGN_TOP_MID, 0, 88 + ARROW_H / 2 - GB_ICON / 2);
    lv_obj_add_flag(N.pic, LV_OBJ_FLAG_HIDDEN);
    N.map = lv_obj_create(scr);
    lv_obj_remove_style_all(N.map);
    lv_obj_set_size(N.map, MAP_W, MAP_H);
    lv_obj_align(N.map, LV_ALIGN_TOP_MID, 0, 84);
    lv_obj_remove_flag(N.map, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(N.map, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_event_cb(N.map, map_cb, LV_EVENT_DRAW_MAIN, NULL);
    lv_obj_add_event_cb(scr, touched_cb, LV_EVENT_CLICKED, NULL);
    N.timer = lv_timer_create(map_timer_cb, 500, NULL);
    N.icon = ui_label(scr, &font_edith_icon, COL_ENERGY, "");
    lv_obj_align(N.icon, LV_ALIGN_TOP_MID, 0, 120);

    N.row = lv_obj_create(scr);
    lv_obj_remove_style_all(N.row);
    lv_obj_set_size(N.row, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(N.row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(N.row, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
    lv_obj_set_style_pad_column(N.row, 8, 0);
    lv_obj_align(N.row, LV_ALIGN_TOP_MID, 0, 230);
    lv_obj_remove_flag(N.row, LV_OBJ_FLAG_CLICKABLE);
    N.dist = ui_label(N.row, &font_edith_xl, COL_TEXT, "");
    N.unit = ui_label(N.row, &font_edith_l, COL_ENERGY, "");
    lv_obj_set_style_pad_bottom(N.unit, 10, 0);

    N.street = ui_label(scr, &font_edith_m, COL_TEXT, "");
    lv_obj_set_width(N.street, 330);
    lv_obj_set_style_max_height(N.street, 3 * lv_font_get_line_height(&font_edith_m), 0);
    lv_label_set_long_mode(N.street, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_style_text_align(N.street, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(N.street, LV_ALIGN_TOP_MID, 0, 314);
    N.eta = ui_label(scr, &font_edith_s, COL_MUTED, "");
    lv_obj_align(N.eta, LV_ALIGN_BOTTOM_MID, 0, -40);
    live_build(scr);
    if (app()->phone.pos_on) ui_nav_moved();
    N.action = GB_NAV_COUNT;
    /* opened again on the way: the turn, not the map */
    if (app()->phone.path_along > 0) N.path_ver = app()->phone.path_ver;
    ui_nav_changed();
}
