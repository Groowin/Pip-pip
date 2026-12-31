// SPDX-License-Identifier: MIT
// Tools that feel how Edith is held: a level when it lies down, an angle finder when it stands on its
// edge, and a counter of repetitions held in the hand.
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "app.h"
#include "hal.h"
#include "icons.h"
#include "ui.h"
#include "ui_ring.h"

/* ---- level and angle --------------------------------------------------------------------------------- */
#define BUBBLE_R   96
#define LYING      0.50f       /* part of gravity along the screen: below = lying, above STANDING = upright */
#define STANDING   0.66f
#define KEEP_ON_S  120         /* the screen stays on this long without a touch */

static const int TARGETS[] = { 0, 15, 30, 45, 60, 90 };
#define TARGET_COUNT ((int)(sizeof(TARGETS) / sizeof(TARGETS[0])))

static struct {
    lv_obj_t *scr, *glow, *ring, *bubble, *hole, *big, *sub, *aim, *line;
    lv_timer_t *tick;
    lv_point_precise_t pts[2];
    float x, y;
    int target;
    int n;
    bool standing, exact, first;
} L;

static void level_deleted_cb(lv_event_t *e)
{
    if (lv_event_get_target(e) != L.scr) return;
    lv_timer_delete(L.tick);
    memset(&L, 0, sizeof(L));
}

static void show(lv_obj_t *o, bool on)
{
    if (on == lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) lv_obj_set_flag(o, LV_OBJ_FLAG_HIDDEN, !on);
}

static void aim_text(void)
{
    char b[32];
    snprintf(b, sizeof(b), "Мақсат %d°", TARGETS[L.target]);
    ui_set_text(lv_obj_get_child(L.aim, 0), b);
}

static void aim_cb(lv_event_t *e)
{
    (void)e;
    L.target = (L.target + 1) % TARGET_COUNT;
    aim_text();
}

static void level_tick(lv_timer_t *t)
{
    (void)t;
    float x, y;
    hal_tilt(&x, &y);
    if (L.first) {
        L.x = x;
        L.y = y;
    }
    L.x += (x - L.x) * 0.35f;       /* a hand trembles more than the reading should */
    L.y += (y - L.y) * 0.35f;
    const float len = fminf(sqrtf(L.x * L.x + L.y * L.y), 1);
    const bool standing = len > (L.standing ? LYING : STANDING);
    if (standing != L.standing || L.first) {
        L.standing = standing;
        show(L.bubble, !standing);
        show(L.hole, !standing);
        show(L.line, standing);
        show(L.aim, standing);
        lv_obj_set_style_text_font(L.big, standing ? &font_edith_clock : &font_edith_l, 0);
        lv_obj_align(L.big, LV_ALIGN_CENTER, 0, standing ? -46 : 104);
        ui_set_text(L.sub, standing ? "" : "Қырынан қойсаң,\nбұрышты өлшеймін");
    }
    L.first = false;

    char b[24];
    bool exact;
    if (standing) {
        const float a = atan2f(fabsf(L.x), fabsf(L.y)) * 57.29578f;   /* 0 upright, 90 on its side */
        const float off = fabsf(a - (float)TARGETS[L.target]);
        exact = off < (L.exact ? 1.4f : 0.8f);
        snprintf(b, sizeof(b), "%d°", exact ? TARGETS[L.target] : (int)(a + 0.5f));
        ui_ring_closeness(L.ring, exact ? 1000 : (int)(900 - fminf(off, 45) * 20));
        /* the line stays parallel to the ground */
        const float dx = -L.y / len * 120, dy = L.x / len * 120;
        const lv_point_precise_t p[2] = { { (lv_value_precise_t)(125 - dx), (lv_value_precise_t)(125 - dy) },
                                          { (lv_value_precise_t)(125 + dx), (lv_value_precise_t)(125 + dy) } };
        if (memcmp(p, L.pts, sizeof(p)) != 0) {
            memcpy(L.pts, p, sizeof(p));
            lv_line_set_points(L.line, L.pts, 2);
        }
    } else {
        const float deg = asinf(len) * 57.29578f;
        const float k = len > 0.001f ? fminf(deg / 30.0f, 1.0f) * BUBBLE_R / len : 0;   /* 30 degrees = the edge */
        lv_obj_align(L.bubble, LV_ALIGN_CENTER, (int32_t)(L.x * k), (int32_t)(L.y * k) - 6);
        exact = deg < (L.exact ? 1.5f : 1.0f);
        if (exact) snprintf(b, sizeof(b), "Түзу");
        else snprintf(b, sizeof(b), "%d°", (int)(deg + 0.5f));
        ui_ring_closeness(L.ring, exact ? 1000 : (int)(900 - fminf(deg, 30) * 30));
    }
    ui_set_text(L.big, b);
    if (exact != L.exact) {
        L.exact = exact;
        const lv_color_t c = exact ? COL_GOOD : COL_ENERGY;
        ui_glow_set(L.glow, c, exact ? 90 : 40);
        ui_ring_color(L.ring, c);
        lv_obj_set_style_bg_color(L.bubble, c, 0);
        lv_obj_set_style_line_color(L.line, c, 0);
        if (exact) ui_sfx(SFX_TAP);
    }
    if (++L.n < KEEP_ON_S * 25) ui_activity();
}

void helper_open_level(void)
{
    lv_obj_t *scr = ui_sub_screen("Деңгей", COL_TEXT);
    if (L.tick) lv_timer_delete(L.tick);
    memset(&L, 0, sizeof(L));
    L.scr = scr;
    L.first = true;
    lv_obj_add_event_cb(scr, level_deleted_cb, LV_EVENT_DELETE, NULL);
    L.glow = ui_glow(scr, COL_ENERGY, 40, true);
    L.ring = ui_ring(scr, COL_ENERGY);

    L.hole = lv_obj_create(scr);
    lv_obj_remove_style_all(L.hole);
    lv_obj_set_size(L.hole, 76, 76);
    lv_obj_set_style_radius(L.hole, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_width(L.hole, 3, 0);
    lv_obj_set_style_border_color(L.hole, COL_PANEL2, 0);
    lv_obj_remove_flag(L.hole, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_align(L.hole, LV_ALIGN_CENTER, 0, -6);
    L.bubble = lv_obj_create(scr);
    lv_obj_remove_style_all(L.bubble);
    lv_obj_set_size(L.bubble, 60, 60);
    lv_obj_set_style_radius(L.bubble, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(L.bubble, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(L.bubble, COL_ENERGY, 0);
    lv_obj_remove_flag(L.bubble, LV_OBJ_FLAG_CLICKABLE);

    L.line = lv_line_create(scr);
    lv_obj_set_size(L.line, 250, 250);
    lv_obj_align(L.line, LV_ALIGN_CENTER, 0, 34);
    lv_obj_set_style_line_width(L.line, 6, 0);
    lv_obj_set_style_line_rounded(L.line, true, 0);
    lv_obj_set_style_line_color(L.line, COL_ENERGY, 0);
    lv_obj_set_style_line_opa(L.line, LV_OPA_COVER, 0);

    L.big = ui_label(scr, &font_edith_l, COL_TEXT, "");
    L.sub = ui_label(scr, &font_edith_s, COL_MUTED, "");
    lv_obj_set_width(L.sub, 240);
    lv_label_set_long_mode(L.sub, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_style_text_align(L.sub, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(L.sub, LV_ALIGN_CENTER, 0, 150);
    L.aim = ui_pill_btn(scr, 200, 58, COL_PANEL2, "", aim_cb, NULL);
    lv_obj_set_style_text_color(lv_obj_get_child(L.aim, 0), COL_TEXT, 0);
    lv_obj_align(L.aim, LV_ALIGN_CENTER, 0, 138);
    aim_text();
    level_tick(NULL);
    L.tick = lv_timer_create(level_tick, 40, NULL);
}

/* ---- repetitions --------------------------------------------------------------------------------------- */
#define COL_REPS lv_color_hex(0xFF8A4C)

static struct {
    lv_obj_t *scr, *glow, *ring, *big, *sub, *set;
    lv_timer_t *tick;
    uint32_t base;     /* the counter when this set began */
    int shown, sets, n;
} P;
static int s_goal = 12;

bool ui_reps_open(void) { return P.scr != NULL; }

static void reps_deleted_cb(lv_event_t *e)
{
    if (lv_event_get_target(e) != P.scr) return;
    lv_timer_delete(P.tick);
    memset(&P, 0, sizeof(P));
    hal_reps_enable(false);
}

static void reps_show(int count)
{
    const bool was = P.shown >= s_goal, done = count >= s_goal;
    if (P.shown >= 0 && count > P.shown && !done) ui_sfx(SFX_TAP);
    if (P.shown >= 0 && done && !was) {
        ui_sfx(SFX_HAPPY);
        app()->pet.xp += 2;
        app_mark_dirty();
    }
    if (P.shown < 0 || was != done) {
        ui_glow_set(P.glow, done ? COL_GOOD : COL_REPS, done ? 90 : 45);
        ui_ring_color(P.ring, done ? COL_GOOD : COL_REPS);
        lv_obj_set_style_text_color(P.sub, done ? COL_GOOD : COL_REPS, 0);
    }
    P.shown = count;
    lv_label_set_text_fmt(P.big, "%d", count);
    if (done) lv_label_set_text(P.sub, "Керемет!");
    else lv_label_set_text_fmt(P.sub, "мақсат %d", s_goal);
    lv_label_set_text_fmt(P.set, "%d-сет", P.sets);
    ui_ring_progress(P.ring, count * 1000 / s_goal);
}

static void reps_tick(lv_timer_t *t)
{
    (void)t;
    const int c = (int)(hal_reps_count() - P.base);
    if (c != P.shown) {
        P.n = 0;
        reps_show(c);
    }
    if (++P.n < KEEP_ON_S * 10) ui_activity();
}

static void goal_cb(lv_event_t *e)
{
    s_goal = LV_CLAMP(2, s_goal + (int)(intptr_t)lv_event_get_user_data(e), 50);
    const int c = P.shown;
    P.shown = -1;                   /* a new goal is neither a repetition nor a success */
    reps_show(c);
}

static void next_set_cb(lv_event_t *e)
{
    (void)e;
    if (P.shown > 0) P.sets++;
    P.base = hal_reps_count();
    P.shown = -1;
    reps_show(0);
}

void helper_open_reps(void)
{
    lv_obj_t *scr = ui_sub_screen("Жаттығу", COL_REPS);
    if (P.tick) lv_timer_delete(P.tick);
    memset(&P, 0, sizeof(P));
    P.scr = scr;
    P.sets = 1;
    P.shown = -1;
    lv_obj_add_event_cb(scr, reps_deleted_cb, LV_EVENT_DELETE, NULL);
    P.glow = ui_glow(scr, COL_REPS, 1, true);
    P.ring = ui_ring(scr, COL_REPS);
    P.set = ui_label(scr, &font_edith_s, COL_MUTED, "");
    lv_obj_align(P.set, LV_ALIGN_CENTER, 0, -134);
    P.big = ui_label(scr, &font_edith_clock, COL_TEXT, "0");
    lv_obj_align(P.big, LV_ALIGN_CENTER, 0, -66);
    P.sub = ui_label(scr, &font_edith_m, COL_REPS, "");
    lv_obj_align(P.sub, LV_ALIGN_CENTER, 0, 8);
    lv_obj_align(ui_round_btn(scr, 64, COL_MUTED, ICON_MINUS, NULL, goal_cb, (void *)-1), LV_ALIGN_CENTER, -122, 76);
    lv_obj_align(ui_round_btn(scr, 64, COL_MUTED, ICON_PLUS, NULL, goal_cb, (void *)1), LV_ALIGN_CENTER, 122, 76);
    lv_obj_t *nx = ui_pill_btn(scr, 164, 60, COL_REPS, "Келесі сет", next_set_cb, NULL);
    lv_obj_align(nx, LV_ALIGN_CENTER, 0, 76);
    lv_obj_t *h = ui_label(scr, &font_edith_s, COL_MUTED, "Мені қолыңа ұстап\nжаттығу жаса");
    lv_obj_set_style_text_align(h, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(h, LV_ALIGN_CENTER, 0, 146);
    hal_reps_enable(true);
    P.base = hal_reps_count();
    reps_show(0);
    P.tick = lv_timer_create(reps_tick, 100, NULL);
}
