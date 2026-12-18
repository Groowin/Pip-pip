// SPDX-License-Identifier: MIT
// Helper page and its tools: timer, pomodoro, alarm, reminders, breathing, magic ball, settings.
#include <stdio.h>
#include <string.h>

#include "app.h"
#include "hal.h"
#include "icons.h"
#include "lines.h"
#include "ui.h"

/* Widgets of the sub screen that is open right now (cleared when it is deleted). */
static struct {
    int kind;                      /* 0 none, 1 timer, 2 pomodoro, 3 breath */
    lv_obj_t *scr, *ring, *big, *sub, *presets, *controls, *pause_lbl, *face, *btn;
    lv_timer_t *anim;
    int step;
    uint32_t phase_ms;
    int cycles;
} T;

static lv_obj_t *s_helper_caps[6];

static void sub_deleted_cb(lv_event_t *e)
{
    /* a closed screen is deleted 260 ms later: by then T may belong to the next tool already */
    if (lv_event_get_target(e) != T.scr) return;
    if (T.anim) lv_timer_delete(T.anim);
    memset(&T, 0, sizeof(T));
}

static lv_obj_t *open_tool(const char *title, lv_color_t col, int kind)
{
    lv_obj_t *scr = ui_sub_screen(title, col);
    if (T.anim) lv_timer_delete(T.anim);   /* the previous tool's screen may still be alive */
    memset(&T, 0, sizeof(T));
    T.kind = kind;
    T.scr = scr;
    lv_obj_add_event_cb(scr, sub_deleted_cb, LV_EVENT_DELETE, NULL);
    return scr;
}

static lv_obj_t *big_ring(lv_obj_t *scr, lv_color_t col)
{
    lv_obj_t *a = lv_arc_create(scr);
    lv_obj_set_size(a, 300, 300);
    lv_obj_align(a, LV_ALIGN_CENTER, 0, -6);
    lv_arc_set_rotation(a, 270);
    lv_arc_set_bg_angles(a, 0, 360);
    lv_arc_set_range(a, 0, 1000);
    lv_arc_set_value(a, 0);
    lv_obj_remove_style(a, NULL, LV_PART_KNOB);
    lv_obj_remove_flag(a, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_arc_width(a, 14, LV_PART_MAIN);
    lv_obj_set_style_arc_width(a, 14, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(a, COL_PANEL2, LV_PART_MAIN);
    lv_obj_set_style_arc_color(a, col, LV_PART_INDICATOR);
    return a;
}

static void fmt_mmss(char *buf, size_t n, int s)
{
    if (s < 0) s = 0;
    if (s >= 3600) snprintf(buf, n, "%d:%02d:%02d", s / 3600, (s / 60) % 60, s % 60);
    else snprintf(buf, n, "%02d:%02d", s / 60, s % 60);
}

/* ===================================== TIMER ====================================================== */
static void timer_update(void);

static void timer_preset_cb(lv_event_t *e)
{
    intptr_t min = (intptr_t)lv_event_get_user_data(e);
    app_timer_start((uint32_t)min * 60);
    ui_react(PET_FACE_HAPPY, 1200, SFX_NONE);
    timer_update();
}

static void timer_pause_cb(lv_event_t *e)
{
    (void)e;
    app_timer_pause();
    timer_update();
}

static void timer_stop_cb(lv_event_t *e)
{
    (void)e;
    app_timer_stop();
    timer_update();
}

static void timer_update(void)
{
    if (T.kind != 1) return;
    int left = app_timer_left();
    bool running = left >= 0;
    char buf[16];
    fmt_mmss(buf, sizeof(buf), running ? left : 0);
    lv_label_set_text(T.big, buf);
    uint32_t total = app()->timer_total_s ? app()->timer_total_s : 1;
    lv_arc_set_value(T.ring, running ? (int32_t)(1000 - (uint32_t)left * 1000 / total) : 0);
    if (running) {
        lv_obj_add_flag(T.presets, LV_OBJ_FLAG_HIDDEN);
        lv_obj_remove_flag(T.controls, LV_OBJ_FLAG_HIDDEN);
        lv_label_set_text(T.pause_lbl, app()->timer_paused_left ? ICON_PLAY : ICON_PAUSE);
        lv_label_set_text(T.sub, app()->timer_paused_left ? "тоқтатылды" : "қалды");
    } else {
        lv_obj_remove_flag(T.presets, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(T.controls, LV_OBJ_FLAG_HIDDEN);
        lv_label_set_text(T.sub, "уақытты таңда");
    }
}

static lv_obj_t *chip(lv_obj_t *parent, const char *txt, lv_color_t col, lv_event_cb_t cb, void *user)
{
    lv_obj_t *b = ui_pill_btn(parent, 74, 48, col, txt, cb, user);
    return b;
}

void helper_open_timer(void)
{
    lv_obj_t *scr = open_tool("Таймер", COL_FOOD, 1);
    T.ring = big_ring(scr, COL_FOOD);
    T.big = ui_label(scr, &font_bota_72, COL_TEXT, "00:00");
    lv_obj_align(T.big, LV_ALIGN_CENTER, 0, -40);
    T.sub = ui_label(scr, &font_bota_18, COL_MUTED, "");
    lv_obj_align(T.sub, LV_ALIGN_CENTER, 0, 6);

    T.presets = lv_obj_create(scr);
    lv_obj_remove_style_all(T.presets);
    lv_obj_set_size(T.presets, 250, LV_SIZE_CONTENT);
    lv_obj_align(T.presets, LV_ALIGN_CENTER, 0, 76);
    lv_obj_set_flex_flow(T.presets, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_flex_align(T.presets, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_gap(T.presets, 8, 0);
    lv_obj_remove_flag(T.presets, LV_OBJ_FLAG_SCROLLABLE);
    static const int MINS[6] = { 1, 3, 5, 10, 15, 30 };
    for (int i = 0; i < 6; i++) {
        char t[8];
        snprintf(t, sizeof(t), "%d", MINS[i]);
        chip(T.presets, t, COL_FOOD, timer_preset_cb, (void *)(intptr_t)MINS[i]);
    }

    T.controls = lv_obj_create(scr);
    lv_obj_remove_style_all(T.controls);
    lv_obj_set_size(T.controls, 220, 80);
    lv_obj_align(T.controls, LV_ALIGN_CENTER, 0, 80);
    lv_obj_set_flex_flow(T.controls, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(T.controls, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_gap(T.controls, 24, 0);
    lv_obj_t *pb = ui_round_btn(T.controls, 72, COL_FOOD, ICON_PAUSE, NULL, timer_pause_cb, NULL);
    T.pause_lbl = lv_obj_get_child(lv_obj_get_child(pb, 0), 0);
    ui_round_btn(T.controls, 72, COL_BAD, ICON_STOP, NULL, timer_stop_cb, NULL);
    timer_update();
}

/* ===================================== POMODORO =================================================== */
static void pomo_update(void);

static void pomo_toggle_cb(lv_event_t *e)
{
    (void)e;
    if (app()->pomo == POMO_IDLE) {
        app_pomo_start();
        ui_react(PET_FACE_HAPPY, 1500, SFX_HAPPY);
        ui_say("Кеттік! 25 минут зейін қоямыз.", 0);
    } else {
        app_pomo_stop();
    }
    pomo_update();
}

static void pomo_update(void)
{
    if (T.kind != 2) return;
    int left = app_pomo_left();
    char buf[16];
    fmt_mmss(buf, sizeof(buf), left >= 0 ? left : 25 * 60);
    lv_label_set_text(T.big, buf);
    pomo_phase_t ph = app()->pomo;
    int total = ph == POMO_BREAK ? 5 * 60 : 25 * 60;
    lv_arc_set_value(T.ring, left >= 0 ? (int32_t)(1000 - left * 1000 / total) : 0);
    lv_obj_set_style_arc_color(T.ring, ph == POMO_BREAK ? COL_GOOD : COL_HEALTH, LV_PART_INDICATOR);
    lv_label_set_text_fmt(T.sub, "%s   ·   бүгін: %u", ph == POMO_WORK ? "Жұмыс" : ph == POMO_BREAK ? "Демалыс" : "Дайын",
                          (unsigned)app()->today.pomodoros);
    lv_label_set_text(T.pause_lbl, ph == POMO_IDLE ? ICON_PLAY "  Бастау" : ICON_STOP "  Тоқтату");
}

void helper_open_pomodoro(void)
{
    lv_obj_t *scr = open_tool("Помодоро", COL_HEALTH, 2);
    T.ring = big_ring(scr, COL_HEALTH);
    T.big = ui_label(scr, &font_bota_72, COL_TEXT, "25:00");
    lv_obj_align(T.big, LV_ALIGN_CENTER, 0, -36);
    T.sub = ui_label(scr, &font_bota_18, COL_MUTED, "");
    lv_obj_align(T.sub, LV_ALIGN_CENTER, 0, 12);
    lv_obj_t *b = ui_pill_btn(scr, 190, 56, COL_HEALTH, "", pomo_toggle_cb, NULL);
    lv_obj_align(b, LV_ALIGN_CENTER, 0, 82);
    T.pause_lbl = lv_obj_get_child(b, 0);
    lv_obj_t *h = ui_label(scr, &font_bota_18, COL_MUTED, "25 мин жұмыс · 5 мин демалыс");
    lv_obj_align(h, LV_ALIGN_BOTTOM_MID, 0, -40);
    pomo_update();
}

/* ===================================== ALARM ====================================================== */
static lv_obj_t *s_alarm_h, *s_alarm_m, *s_alarm_sw;

static void alarm_changed_cb(lv_event_t *e)
{
    (void)e;
    settings_t *s = &app()->set;
    s->alarm_h = (uint8_t)lv_roller_get_selected(s_alarm_h);
    s->alarm_m = (uint8_t)lv_roller_get_selected(s_alarm_m);
    s->alarm_on = lv_obj_has_state(s_alarm_sw, LV_STATE_CHECKED);
    app_settings_changed();
}

static void day_cb(lv_event_t *e)
{
    lv_obj_t *b = lv_event_get_target(e);
    intptr_t d = (intptr_t)lv_event_get_user_data(e);
    settings_t *s = &app()->set;
    s->alarm_days ^= (uint8_t)(1u << d);
    bool on = s->alarm_days & (1u << d);
    lv_obj_set_style_bg_color(b, on ? COL_COIN : COL_PANEL2, 0);
    app_settings_changed();
}

static lv_obj_t *roller(lv_obj_t *parent, int max, int sel)
{
    static char opts[60 * 3 + 1];
    opts[0] = 0;
    for (int i = 0; i < max; i++) {
        char t[12];
        snprintf(t, sizeof(t), "%02d", i);
        strcat(opts, t);
        if (i != max - 1) strcat(opts, "\n");
    }
    lv_obj_t *r = lv_roller_create(parent);
    lv_roller_set_options(r, opts, LV_ROLLER_MODE_INFINITE);
    lv_roller_set_visible_row_count(r, 3);
    lv_roller_set_selected(r, (uint32_t)sel, LV_ANIM_OFF);
    lv_obj_set_width(r, 96);
    lv_obj_set_style_text_font(r, &font_bota_32, 0);
    lv_obj_set_style_bg_color(r, COL_PANEL, 0);
    lv_obj_set_style_border_width(r, 0, 0);
    lv_obj_set_style_text_color(r, COL_MUTED, 0);
    lv_obj_set_style_bg_color(r, COL_COIN, LV_PART_SELECTED);
    lv_obj_set_style_text_color(r, lv_color_hex(0x1A1522), LV_PART_SELECTED);
    lv_obj_add_event_cb(r, alarm_changed_cb, LV_EVENT_VALUE_CHANGED, NULL);
    return r;
}

void helper_open_alarm(void)
{
    lv_obj_t *scr = open_tool("Оятқыш", COL_COIN, 4);
    settings_t *s = &app()->set;
    lv_obj_t *row = lv_obj_create(scr);
    lv_obj_remove_style_all(row);
    lv_obj_set_size(row, 260, LV_SIZE_CONTENT);
    lv_obj_align(row, LV_ALIGN_CENTER, 0, -50);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_gap(row, 12, 0);
    s_alarm_h = roller(row, 24, s->alarm_h);
    ui_label(row, &font_bota_32, COL_TEXT, ":");
    s_alarm_m = roller(row, 60, s->alarm_m);

    static const char *const D[7] = { "Дс", "Сс", "Ср", "Бс", "Жм", "Сн", "Жс" };
    lv_obj_t *days = lv_obj_create(scr);
    lv_obj_remove_style_all(days);
    lv_obj_set_size(days, 340, LV_SIZE_CONTENT);
    lv_obj_align(days, LV_ALIGN_CENTER, 0, 62);
    lv_obj_set_flex_flow(days, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(days, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_gap(days, 4, 0);
    for (int i = 0; i < 7; i++) {
        lv_obj_t *b = lv_button_create(days);
        lv_obj_remove_style_all(b);
        lv_obj_set_size(b, 42, 42);
        lv_obj_set_style_radius(b, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(b, (s->alarm_days & (1u << i)) ? COL_COIN : COL_PANEL2, 0);
        lv_obj_t *l = ui_label(b, &font_bota_18, lv_color_hex(0x1A1522), D[i]);
        lv_obj_center(l);
        lv_obj_add_event_cb(b, day_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);
    }

    lv_obj_t *swrow = lv_obj_create(scr);
    lv_obj_remove_style_all(swrow);
    lv_obj_set_size(swrow, 220, 50);
    lv_obj_align(swrow, LV_ALIGN_CENTER, 0, 128);
    lv_obj_t *lbl = ui_label(swrow, &font_bota_24, COL_TEXT, "Қосулы");
    lv_obj_align(lbl, LV_ALIGN_LEFT_MID, 0, 0);
    s_alarm_sw = lv_switch_create(swrow);
    lv_obj_align(s_alarm_sw, LV_ALIGN_RIGHT_MID, 0, 0);
    lv_obj_set_style_bg_color(s_alarm_sw, COL_COIN, LV_PART_INDICATOR | LV_STATE_CHECKED);
    if (s->alarm_on) lv_obj_add_state(s_alarm_sw, LV_STATE_CHECKED);
    lv_obj_add_event_cb(s_alarm_sw, alarm_changed_cb, LV_EVENT_VALUE_CHANGED, NULL);
}

/* ===================================== REMINDERS ================================================== */
static const uint8_t INTERVALS[] = { 0, 30, 45, 60, 90, 120 };
static const char *INTERVAL_OPTS = "Өшірулі\n30 мин\n45 мин\n60 мин\n90 мин\n120 мин";
static const uint16_t GOALS[] = { 3000, 5000, 6000, 8000, 10000, 12000 };
static const char *GOAL_OPTS = "3000\n5000\n6000\n8000\n10000\n12000";

static int idx_of_u8(const uint8_t *a, int n, uint8_t v)
{
    for (int i = 0; i < n; i++)
        if (a[i] == v) return i;
    return 0;
}

static void remind_cb(lv_event_t *e)
{
    lv_obj_t *o = lv_event_get_target(e);
    intptr_t what = (intptr_t)lv_event_get_user_data(e);
    settings_t *s = &app()->set;
    uint32_t sel = lv_dropdown_get_selected(o);
    if (what == 0) s->water_min = INTERVALS[sel];
    else if (what == 1) s->stand_min = INTERVALS[sel];
    else if (what == 2) s->step_goal = GOALS[sel];
    app_settings_changed();
}

static void bed_cb(lv_event_t *e)
{
    lv_obj_t *o = lv_event_get_target(e);
    app()->set.bedtime_on = lv_obj_has_state(o, LV_STATE_CHECKED);
    app_settings_changed();
}

static lv_obj_t *setting_row(lv_obj_t *parent, const char *icon, lv_color_t col, const char *title)
{
    lv_obj_t *r = lv_obj_create(parent);
    lv_obj_remove_style_all(r);
    lv_obj_set_size(r, 320, 58);
    lv_obj_set_style_bg_color(r, COL_PANEL, 0);
    lv_obj_set_style_bg_opa(r, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(r, 20, 0);
    lv_obj_remove_flag(r, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_t *i = ui_label(r, &font_bota_24, col, icon);
    lv_obj_align(i, LV_ALIGN_LEFT_MID, 14, 0);
    lv_obj_t *t = ui_label(r, &font_bota_18, COL_TEXT, title);
    lv_obj_align(t, LV_ALIGN_LEFT_MID, 50, 0);
    return r;
}

static lv_obj_t *row_dropdown(lv_obj_t *row, const char *opts, int sel, lv_event_cb_t cb, intptr_t user)
{
    lv_obj_t *d = lv_dropdown_create(row);
    lv_dropdown_set_options_static(d, opts);
    lv_dropdown_set_selected(d, (uint32_t)sel);
    lv_obj_set_width(d, 124);
    lv_obj_set_style_text_font(d, &font_bota_18, 0);
    lv_obj_set_style_bg_color(d, COL_PANEL2, 0);
    lv_obj_set_style_border_width(d, 0, 0);
    lv_obj_align(d, LV_ALIGN_RIGHT_MID, -8, 0);
    lv_obj_t *list = lv_dropdown_get_list(d);
    lv_obj_set_style_text_font(list, &font_bota_18, 0);
    lv_obj_set_style_bg_color(list, COL_PANEL2, 0);
    lv_obj_add_event_cb(d, cb, LV_EVENT_VALUE_CHANGED, (void *)user);
    return d;
}

static lv_obj_t *row_switch(lv_obj_t *row, bool on, lv_event_cb_t cb, void *user)
{
    lv_obj_t *sw = lv_switch_create(row);
    lv_obj_align(sw, LV_ALIGN_RIGHT_MID, -12, 0);
    if (on) lv_obj_add_state(sw, LV_STATE_CHECKED);
    lv_obj_add_event_cb(sw, cb, LV_EVENT_VALUE_CHANGED, user);
    return sw;
}

static lv_obj_t *scroll_column(lv_obj_t *scr)
{
    lv_obj_t *col = lv_obj_create(scr);
    lv_obj_remove_style_all(col);
    lv_obj_set_size(col, 340, 330);
    lv_obj_align(col, LV_ALIGN_CENTER, 14, 20);
    lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(col, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(col, 10, 0);
    lv_obj_set_style_pad_bottom(col, 70, 0);
    lv_obj_set_scrollbar_mode(col, LV_SCROLLBAR_MODE_OFF);
    lv_obj_set_scroll_dir(col, LV_DIR_VER);
    return col;
}

void helper_open_reminders(void)
{
    lv_obj_t *scr = open_tool("Еске салу", COL_CLEAN, 5);
    settings_t *s = &app()->set;
    lv_obj_t *col = scroll_column(scr);
    lv_obj_t *r = setting_row(col, ICON_TINT, COL_ENERGY, "Су ішу");
    row_dropdown(r, INTERVAL_OPTS, idx_of_u8(INTERVALS, 6, s->water_min), remind_cb, 0);
    r = setting_row(col, ICON_WALK, COL_CLEAN, "Тұрып жүру");
    row_dropdown(r, INTERVAL_OPTS, idx_of_u8(INTERVALS, 6, s->stand_min), remind_cb, 1);
    r = setting_row(col, ICON_MOON, COL_AI, "Ұйқы 22:30");
    row_switch(r, s->bedtime_on, bed_cb, NULL);
    r = setting_row(col, ICON_TROPHY, COL_COIN, "Қадам мақсаты");
    int gi = 2;
    for (int i = 0; i < 6; i++)
        if (GOALS[i] == s->step_goal) gi = i;
    row_dropdown(r, GOAL_OPTS, gi, remind_cb, 2);
    lv_obj_t *h = ui_label(col, &font_bota_18, COL_MUTED, "Эдит күндіз еске салады,\nтүнде мазаламайды.");
    lv_obj_set_style_text_align(h, LV_TEXT_ALIGN_CENTER, 0);
}

/* ===================================== BREATHING ================================================== */
/* 4 s in, 4 s hold, 6 s out, 4 rounds: Edith breathes with you. */
static const uint32_t BREATH_MS[3] = { 4000, 4000, 6000 };

static void breath_tick(lv_timer_t *t)
{
    (void)t;
    if (T.kind != 3) return;
    T.phase_ms += 50;
    if (T.phase_ms >= BREATH_MS[T.step]) {
        T.phase_ms = 0;
        T.step++;
        if (T.step == 3) {
            T.step = 0;
            T.cycles++;
        }
        if (T.cycles >= 4) {
            lv_timer_delete(T.anim);
            T.anim = NULL;
            face_set_breath(T.face, -1);
            face_react(T.face, PET_FACE_LOVE, 4000);
            lv_label_set_text(T.big, line_pick(L_BREATH_DONE, hal_rand()));
            lv_label_set_text(T.sub, "");
            lv_obj_remove_flag(T.btn, LV_OBJ_FLAG_HIDDEN);
            app()->pet.xp += 2;
            app_mark_dirty();
            ui_sfx(SFX_HAPPY);
            return;
        }
        static const line_id_t L[3] = { L_BREATH_IN, L_BREATH_HOLD, L_BREATH_OUT };
        lv_label_set_text(T.big, line_pick(L[T.step], 0));
        if (T.step == 0) ui_sfx(SFX_BREATH_IN);
        if (T.step == 2) ui_sfx(SFX_BREATH_OUT);
    }
    float u = (float)T.phase_ms / BREATH_MS[T.step];
    float amount = T.step == 0 ? u : T.step == 1 ? 1.0f : 1.0f - u;
    face_set_breath(T.face, amount);
    int left = (int)((BREATH_MS[T.step] - T.phase_ms + 999) / 1000);
    lv_label_set_text_fmt(T.sub, "%d   ·   %d/4", left, T.cycles + 1);
}

static void breath_start_cb(lv_event_t *e)
{
    (void)e;
    T.step = 0;
    T.phase_ms = 0;
    T.cycles = 0;
    lv_obj_add_flag(T.btn, LV_OBJ_FLAG_HIDDEN);
    lv_label_set_text(T.big, line_pick(L_BREATH_IN, 0));
    ui_sfx(SFX_BREATH_IN);
    if (!T.anim) T.anim = lv_timer_create(breath_tick, 50, NULL);
}

void helper_open_breath(void)
{
    lv_obj_t *scr = open_tool("Тыныс алу", COL_ENERGY, 3);
    T.face = face_create(scr, 230);
    lv_obj_align(T.face, LV_ALIGN_CENTER, 0, -26);
    face_look_t look;
    face_look_from_pet(&look, &app()->pet, hal_clock());
    if (look.stage == PET_STAGE_EGG) look.stage = PET_STAGE_BABY;
    look.rest = PET_FACE_IDLE;
    look.poop = 0;
    face_set_look(T.face, &look);
    T.big = ui_label(scr, &font_bota_24, COL_TEXT, "Менімен бірге дем ал");
    lv_obj_align(T.big, LV_ALIGN_BOTTOM_MID, 0, -112);
    T.sub = ui_label(scr, &font_bota_18, COL_MUTED, "4 рет · 1 минут");
    lv_obj_align(T.sub, LV_ALIGN_BOTTOM_MID, 0, -86);
    T.btn = ui_pill_btn(scr, 160, 50, COL_ENERGY, ICON_PLAY "  Бастау", breath_start_cb, NULL);
    lv_obj_align(T.btn, LV_ALIGN_BOTTOM_MID, 0, -28);
}

/* ===================================== MAGIC BALL ================================================= */
static void magic_reveal(lv_timer_t *t)
{
    (void)t;
    T.anim = NULL;
    if (T.kind != 6) return;
    lv_label_set_text(T.big, line_pick(L_MAGIC, hal_rand()));
    face_react(T.face, (hal_rand() & 1) ? PET_FACE_HAPPY : PET_FACE_SURPRISED, 2500);
    face_burst(T.face, FX_SPARKLE, 8);
    ui_sfx(SFX_LOVE);
    lv_obj_remove_state(T.btn, LV_STATE_DISABLED);
}

static void magic_ask_cb(lv_event_t *e)
{
    (void)e;
    lv_label_set_text(T.big, "Хм-м-м...");
    face_react(T.face, PET_FACE_DIZZY, 1400);
    face_wobble(T.face, 1200);
    ui_sfx(SFX_DIZZY);
    lv_obj_add_state(T.btn, LV_STATE_DISABLED);
    T.anim = lv_timer_create(magic_reveal, 1400, NULL);
    lv_timer_set_repeat_count(T.anim, 1);
}

void helper_open_magic(void)
{
    lv_obj_t *scr = open_tool("Сиқырлы жауап", COL_AI, 6);
    T.face = face_create(scr, 210);
    lv_obj_align(T.face, LV_ALIGN_CENTER, 0, -40);
    face_look_t look;
    face_look_from_pet(&look, &app()->pet, hal_clock());
    look.stage = PET_STAGE_ADULT;
    look.rest = PET_FACE_IDLE;
    look.poop = 0;
    face_set_look(T.face, &look);
    T.big = ui_label(scr, &font_bota_24, COL_TEXT, "Сұрағыңды ойла да, бас!");
    lv_obj_set_width(T.big, 320);
    lv_label_set_long_mode(T.big, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_style_text_align(T.big, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(T.big, LV_ALIGN_BOTTOM_MID, 0, -96);
    T.btn = ui_pill_btn(scr, 160, 50, COL_AI, ICON_QUESTION "  Сұрау", magic_ask_cb, NULL);
    lv_obj_align(T.btn, LV_ALIGN_BOTTOM_MID, 0, -30);
}

/* ===================================== SETTINGS =================================================== */
static void set_slider_cb(lv_event_t *e)
{
    lv_obj_t *o = lv_event_get_target(e);
    intptr_t what = (intptr_t)lv_event_get_user_data(e);
    int v = (int)lv_slider_get_value(o);
    if (what == 0) {
        app()->set.brightness = (uint8_t)v;
        hal_set_brightness(v);
    } else {
        app()->set.volume = (uint8_t)v;
        hal_set_volume(app()->set.sound ? v : 0);
        if (lv_event_get_code(e) == LV_EVENT_RELEASED) ui_sfx(SFX_POKE);
    }
    app_mark_dirty();
}

static void set_switch_cb(lv_event_t *e)
{
    lv_obj_t *o = lv_event_get_target(e);
    intptr_t what = (intptr_t)lv_event_get_user_data(e);
    bool on = lv_obj_has_state(o, LV_STATE_CHECKED);
    if (what == 0) app()->set.sound = on;
    else if (what == 1) app()->set.quiet_night = on;
    else if (what == 2) app()->set.ai_on = on;
    else if (what == 3) app()->set.wake_word = on;
    app_settings_changed();
}

static const uint8_t SCREEN_OFF[] = { 15, 30, 60, 120, 0 };
static const char *SCREEN_OFF_OPTS = "15 сек\n30 сек\n1 мин\n2 мин\nӘрқашан";
static const int16_t TZ[] = { 4 * 60, 5 * 60, 6 * 60, 3 * 60 };
static const char *TZ_OPTS = "UTC+4\nUTC+5\nUTC+6\nUTC+3";

static void set_dd_cb(lv_event_t *e)
{
    lv_obj_t *o = lv_event_get_target(e);
    intptr_t what = (intptr_t)lv_event_get_user_data(e);
    uint32_t sel = lv_dropdown_get_selected(o);
    if (what == 0) app()->set.screen_off_s = SCREEN_OFF[sel];
    else app()->set.utc_offset_min = TZ[sel];
    app_settings_changed();
}

static void reset_confirm_cb(lv_event_t *e)
{
    lv_obj_t *mb = lv_event_get_user_data(e);
    pet_init(&app()->pet, hal_clock(), hal_rand());
    app()->last_stage = PET_STAGE_EGG;
    app()->last_legend = false;
    app_save_now();
    lv_msgbox_close(mb);
    ui_close_sub_screen();
    ui_go_home();
    ui_say("Жаңа қорап келді!", 0);
    ui_refresh();
}

static void reset_cb(lv_event_t *e)
{
    (void)e;
    lv_obj_t *mb = lv_msgbox_create(NULL);
    lv_obj_set_width(mb, 320);
    lv_obj_set_style_bg_color(mb, COL_PANEL, 0);
    lv_obj_set_style_text_font(mb, &font_bota_18, 0);
    lv_msgbox_add_title(mb, "Жаңадан бастау?");
    lv_msgbox_add_text(mb, "Эдит ұмытады, орнына жаңа қорап келеді.");
    lv_obj_t *ok = lv_msgbox_add_footer_button(mb, "Иә");
    lv_obj_add_event_cb(ok, reset_confirm_cb, LV_EVENT_CLICKED, mb);
    lv_msgbox_add_close_button(mb);
}

static lv_obj_t *slider_row(lv_obj_t *col, const char *icon, lv_color_t c, const char *title, int min, int val, intptr_t what)
{
    lv_obj_t *r = setting_row(col, icon, c, title);
    lv_obj_set_height(r, 74);
    lv_obj_t *t = lv_obj_get_child(r, 1);
    lv_obj_align(t, LV_ALIGN_TOP_LEFT, 50, 8);
    lv_obj_t *s = lv_slider_create(r);
    lv_obj_set_size(s, 240, 10);
    lv_obj_align(s, LV_ALIGN_BOTTOM_LEFT, 52, -16);
    lv_slider_set_range(s, min, 100);
    lv_slider_set_value(s, val, LV_ANIM_OFF);
    lv_obj_set_style_bg_color(s, c, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(s, c, LV_PART_KNOB);
    lv_obj_add_event_cb(s, set_slider_cb, LV_EVENT_VALUE_CHANGED, (void *)what);
    lv_obj_add_event_cb(s, set_slider_cb, LV_EVENT_RELEASED, (void *)what);
    return s;
}

static void pair_row_cb(lv_event_t *e)
{
    (void)e;
    phone_open_pairing();
}

static void forget_confirm_cb(lv_event_t *e)
{
    lv_obj_t *mb = lv_event_get_user_data(e);
    hal_phone_forget();
    lv_msgbox_close(mb);
    ui_toast("Телефон ұмытылды");
}

static void forget_row_cb(lv_event_t *e)
{
    (void)e;
    lv_obj_t *mb = lv_msgbox_create(NULL);
    lv_obj_set_width(mb, 320);
    lv_obj_set_style_bg_color(mb, COL_PANEL, 0);
    lv_obj_set_style_text_font(mb, &font_bota_18, 0);
    lv_msgbox_add_title(mb, "Телефонды ұмыту?");
    lv_msgbox_add_text(mb, "Қайта қосу үшін «Телефон қосу» керек болады.");
    lv_obj_t *ok = lv_msgbox_add_footer_button(mb, "Иә");
    lv_obj_add_event_cb(ok, forget_confirm_cb, LV_EVENT_CLICKED, mb);
    lv_msgbox_add_close_button(mb);
}

static void card_row_cb(lv_event_t *e)
{
    (void)e;
    helper_open_card();
}

static void restart_row_cb(lv_event_t *e)
{
    (void)e;
    ui_restart_ask();
}

static void power_row_cb(lv_event_t *e)
{
    (void)e;
    ui_power_off_ask();
}

static void action_row(lv_obj_t *col, const char *icon, lv_color_t c, const char *title, lv_event_cb_t cb)
{
    lv_obj_t *r = setting_row(col, icon, c, title);
    lv_obj_add_flag(r, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_bg_color(r, COL_PANEL2, LV_STATE_PRESSED);
    lv_obj_add_event_cb(r, cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *arrow = ui_label(r, &font_bota_18, COL_MUTED, ICON_RIGHT);
    lv_obj_align(arrow, LV_ALIGN_RIGHT_MID, -16, 0);
}

void helper_open_settings(void)
{
    lv_obj_t *scr = open_tool("Баптаулар", COL_MUTED, 7);
    settings_t *s = &app()->set;
    lv_obj_t *col = scroll_column(scr);

    slider_row(col, ICON_SUN, COL_FUN, "Жарықтық", 10, s->brightness, 0);
    slider_row(col, ICON_VOLUME, COL_ENERGY, "Дыбыс деңгейі", 0, s->volume, 1);
    lv_obj_t *r = setting_row(col, ICON_MUSIC, COL_CLEAN, "Дыбыстар");
    row_switch(r, s->sound, set_switch_cb, (void *)0);
    r = setting_row(col, ICON_MOON, COL_AI, "Түнгі тыныштық");
    row_switch(r, s->quiet_night, set_switch_cb, (void *)1);
    r = setting_row(col, ICON_EYE, COL_ACCENT, "Экран сөнуі");
    int si = 1;
    for (int i = 0; i < 5; i++)
        if (SCREEN_OFF[i] == s->screen_off_s) si = i;
    row_dropdown(r, SCREEN_OFF_OPTS, si, set_dd_cb, 0);
    r = setting_row(col, ICON_CLOCK, COL_FOOD, "Уақыт белдеуі");
    int ti = 1;
    for (int i = 0; i < 4; i++)
        if (TZ[i] == s->utc_offset_min) ti = i;
    row_dropdown(r, TZ_OPTS, ti, set_dd_cb, 1);
    r = setting_row(col, ICON_BRAIN, COL_AI, "AI көмекші");
    row_switch(r, s->ai_on, set_switch_cb, (void *)2);
    r = setting_row(col, ICON_MIC, COL_AI, "«Эдит» тыңдау");
    row_switch(r, s->wake_word, set_switch_cb, (void *)3);
    action_row(col, ICON_PHONE, COL_AI, "Телефон қосу", pair_row_cb);
    action_row(col, ICON_TRASH, COL_BAD, "Телефонды ұмыту", forget_row_cb);
    action_row(col, ICON_ID_CARD, COL_ACCENT, "Визитка", card_row_cb);
    action_row(col, ICON_REFRESH, COL_ENERGY, "Қайта қосу", restart_row_cb);
    action_row(col, ICON_POWER, COL_BAD, "Сөндіру", power_row_cb);

    const char *net = "Wi-Fi жоқ";
    switch (hal_net_state()) {
    case HAL_NET_CONNECTING: net = "Қосылуда..."; break;
    case HAL_NET_ONLINE: net = "Wi-Fi бар · AI сервер жоқ"; break;
    case HAL_NET_AI_READY: net = "AI дайын"; break;
    default: break;
    }
    lv_obj_t *info = ui_label(col, &font_bota_18, COL_MUTED, "");
    lv_obj_set_width(info, 300);
    lv_label_set_long_mode(info, LV_LABEL_LONG_MODE_WRAP);
    char crash[160] = "";
    if (hal_crash_count())
        snprintf(crash, sizeof(crash), "\nКенет қайта қосылу: %u рет%s%s", (unsigned)hal_crash_count(),
                 hal_crash_info()[0] ? "\n" : "", hal_crash_info());
    lv_label_set_text_fmt(info, "%s %s\n%s  ·  v%s\nАнимация: %d кадр/с%s\nWi-Fi, аты-жөні: сайттан, USB арқылы",
                          ICON_WIFI, net, hal_net_ip(), hal_version(), ui_fps(), crash);
    lv_obj_set_style_text_align(info, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_t *rb = ui_pill_btn(col, 220, 50, COL_BAD, ICON_REFRESH "  Жаңадан бастау", reset_cb, NULL);
    (void)rb;
}

/* ===================================== PAGE ======================================================= */
static void helper_cb(lv_event_t *e)
{
    intptr_t w = (intptr_t)lv_event_get_user_data(e);
    switch (w) {
    case 0: helper_open_timer(); break;
    case 1: helper_open_pomodoro(); break;
    case 2: helper_open_alarm(); break;
    case 3: helper_open_reminders(); break;
    case 4: helper_open_breath(); break;
    case 5: helper_open_magic(); break;
    case 6: helper_open_settings(); break;
    case 7: ui_open_apps(); break;
    default: break;
    }
}

void page_helper_create(lv_obj_t *tile)
{
    lv_obj_t *root = ui_page_root(tile);
    lv_obj_t *t = ui_label(root, &font_bota_24, COL_ACCENT, "Көмекші");
    lv_obj_align(t, LV_ALIGN_TOP_MID, 0, 40);

    static const char *const icons[6] = { ICON_HOURGLASS, ICON_BRAIN, ICON_BELL, ICON_TINT, ICON_WIND, ICON_QUESTION };
    static const char *const caps[6] = { "Таймер", "Помодоро", "Оятқыш", "Еске салу", "Тыныс", "Сиқыр" };
    lv_color_t cols[6] = { COL_FOOD, COL_HEALTH, COL_COIN, COL_CLEAN, COL_ENERGY, COL_AI };
    for (int i = 0; i < 6; i++) {
        lv_obj_t *b = ui_round_btn(root, 100, cols[i], icons[i], caps[i], helper_cb, (void *)(intptr_t)i);
        int cx = (i % 3 - 1) * 112;
        int cy = (i / 3) * 112 - 62;
        lv_obj_align(b, LV_ALIGN_CENTER, cx, cy);
        s_helper_caps[i] = lv_obj_get_child(lv_obj_get_child(b, 0), 1);
    }
    lv_obj_t *all = ui_round_btn(root, 64, COL_ACCENT, ICON_GRID, NULL, helper_cb, (void *)(intptr_t)7);
    lv_obj_align(all, LV_ALIGN_BOTTOM_MID, -40, -44);
    lv_obj_t *set = ui_round_btn(root, 64, COL_MUTED, ICON_SETTINGS, NULL, helper_cb, (void *)(intptr_t)6);
    lv_obj_align(set, LV_ALIGN_BOTTOM_MID, 40, -44);
}

void page_helper_tick(void)
{
    /* live countdowns on the helper buttons */
    if (s_helper_caps[0]) {
        int tl = app_timer_left();
        char buf[16];
        if (tl >= 0) {
            fmt_mmss(buf, sizeof(buf), tl);
            lv_label_set_text(s_helper_caps[0], buf);
        } else {
            lv_label_set_text(s_helper_caps[0], "Таймер");
        }
        int pl = app_pomo_left();
        if (pl >= 0) {
            fmt_mmss(buf, sizeof(buf), pl);
            lv_label_set_text(s_helper_caps[1], buf);
        } else {
            lv_label_set_text(s_helper_caps[1], "Помодоро");
        }
        if (app()->set.alarm_on) lv_label_set_text_fmt(s_helper_caps[2], "%02d:%02d", app()->set.alarm_h, app()->set.alarm_m);
        else lv_label_set_text(s_helper_caps[2], "Оятқыш");
    }
    if (T.kind == 1) timer_update();
    if (T.kind == 2) pomo_update();
}
