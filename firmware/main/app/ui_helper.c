// SPDX-License-Identifier: MIT
// The tools: timer, pomodoro, alarm, reminders, breathing, learning a voice, settings.
#include <stdio.h>
#include <string.h>

#include "app.h"
#include "hal.h"
#include "icons.h"
#include "lines.h"
#include "ui.h"
#include "ui_ring.h"

/* Widgets of the sub screen that is open right now (cleared when it is deleted). */
static struct {
    int kind;                      /* 0 none, 1 timer, 2 pomodoro, 3 breath, 9 learning the voice */
    lv_obj_t *scr, *ring, *big, *sub, *presets, *controls, *pause_lbl, *face, *btn, *dots[KWS_LESSONS];
    lv_timer_t *anim;
    int step;
    uint32_t phase_ms;
    int cycles;
    int pick;                      /* timer: minutes chosen on the rim, 0 = not touched */
} T;

static void leave_tool(void)
{
    if (T.anim) lv_timer_delete(T.anim);
    if (T.kind == 9) {
        hal_name_learn(false);
        app()->learning = false;
    }
    memset(&T, 0, sizeof(T));
}

static void sub_deleted_cb(lv_event_t *e)
{
    /* a closed screen is deleted after it has slid away: by then T may belong to the next tool already */
    if (lv_event_get_target(e) != T.scr) return;
    leave_tool();
}

static void fmt_mmss(char *buf, size_t n, int s);

static lv_obj_t *open_tool(const char *title, lv_color_t col, int kind)
{
    lv_obj_t *scr = ui_sub_screen(title, col);
    leave_tool();                          /* the previous tool's screen may still be alive */
    T.kind = kind;
    T.scr = scr;
    lv_obj_add_event_cb(scr, sub_deleted_cb, LV_EVENT_DELETE, NULL);
    return scr;
}

/* Edith on a tool's screen. In front of the stars she needs something dark behind her: a lid is painted in it. */
static lv_obj_t *tool_face(lv_obj_t *scr, int32_t size, int32_t y)
{
    if (ui_space()) {
        size = size * 8 / 10;
        lv_obj_t *deep = lv_obj_create(scr);
        lv_obj_remove_style_all(deep);
        lv_obj_set_size(deep, size + 48, size + 48);
        lv_obj_set_style_radius(deep, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(deep, lv_color_hex(UI_CORE), 0);
        lv_obj_set_style_bg_opa(deep, LV_OPA_COVER, 0);
        ui_edge(deep);
        lv_obj_remove_flag(deep, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_align(deep, LV_ALIGN_CENTER, 0, y - 6);
        y -= 6;
    }
    lv_obj_t *f = face_create(scr, size);
    if (ui_space()) face_set_bg(f, lv_color_hex(UI_CORE));
    lv_obj_align(f, LV_ALIGN_CENTER, 0, y);
    const face_look_t look = { .species = app()->pet.species };
    face_set_look(f, &look);
    return f;
}

/* The time that is left: large while it fits, and a full ring that runs out. */
static void show_left(int left, int total)
{
    char buf[16];
    fmt_mmss(buf, sizeof(buf), left);
    const lv_font_t *f = left >= 3600 ? &font_edith_xl : &font_edith_clock;
    if (lv_obj_get_style_text_font(T.big, 0) != f) lv_obj_set_style_text_font(T.big, f, 0);
    ui_set_text(T.big, buf);
    ui_ring_progress(T.ring, (int)((int64_t)left * 1000 / (total > 0 ? total : 1)));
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
    if (running) show_left(left, (int)app()->timer_total_s);
    else show_left(T.pick * 60, 3600);        /* an hour goes round the rim: a mark is a minute */
    lv_obj_set_flag(T.btn, LV_OBJ_FLAG_HIDDEN, running || !T.pick);
    if (running) {
        lv_obj_add_flag(T.presets, LV_OBJ_FLAG_HIDDEN);
        lv_obj_remove_flag(T.controls, LV_OBJ_FLAG_HIDDEN);
        lv_label_set_text(T.pause_lbl, app()->timer_paused_left ? ICON_PLAY : ICON_PAUSE);
        lv_label_set_text(T.sub, app()->timer_paused_left ? "тоқтатылды" : "қалды");
    } else {
        lv_obj_set_flag(T.presets, LV_OBJ_FLAG_HIDDEN, T.pick > 0);
        lv_obj_add_flag(T.controls, LV_OBJ_FLAG_HIDDEN);
        lv_label_set_text(T.sub, "Шетін саусақпен айналдыр");
    }
}

static void timer_go_cb(lv_event_t *e)
{
    (void)e;
    if (!T.pick) return;
    app_timer_start((uint32_t)T.pick * 60);
    ui_react(PET_FACE_HAPPY, 1200, SFX_NONE);
    timer_update();
}

static void timer_rim_cb(ring_touch_t what, float deg)
{
    if (T.kind != 1 || what == RING_RELEASE || app_timer_left() >= 0) return;
    int m = (int)(deg / 6.0f + 0.5f) % 60;
    if (what == RING_MOVE && T.pick) {
        /* over the top the hand stops at the hour or at one minute instead of jumping */
        if (T.pick > 45 && m < 15) m = 60;
        else if (T.pick < 15 && m > 45) m = 1;
    }
    if (m == 0) m = 60;
    if (m == T.pick) return;
    T.pick = m;
    timer_update();
}

static lv_obj_t *chip(lv_obj_t *parent, const char *txt, lv_color_t col, lv_event_cb_t cb, void *user)
{
    lv_obj_t *b = ui_pill_btn(parent, 80, 54, col, txt, cb, user);
    return b;
}

void helper_open_timer(void)
{
    lv_obj_t *scr = open_tool("Таймер", COL_FOOD, 1);
    T.ring = ui_ring(scr, COL_FOOD);
    lv_obj_move_to_index(T.ring, 0);      /* under the title: that stays the back button */
    ui_glow(scr, COL_FOOD, 45, true);
    ui_ring_on_touch(T.ring, 172, timer_rim_cb);
    T.big = ui_label(scr, &font_edith_clock, COL_TEXT, "00:00");
    lv_obj_align(T.big, LV_ALIGN_CENTER, 0, -72);
    T.sub = ui_label(scr, &font_edith_s, COL_MUTED, "");
    lv_obj_align(T.sub, LV_ALIGN_CENTER, 0, -4);

    T.presets = lv_obj_create(scr);
    lv_obj_remove_style_all(T.presets);
    lv_obj_set_size(T.presets, 262, LV_SIZE_CONTENT);
    lv_obj_align(T.presets, LV_ALIGN_CENTER, 0, 86);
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
    lv_obj_align(T.controls, LV_ALIGN_CENTER, 0, 82);
    lv_obj_set_flex_flow(T.controls, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(T.controls, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_gap(T.controls, 24, 0);
    lv_obj_t *pb = ui_round_btn(T.controls, 72, COL_FOOD, ICON_PAUSE, NULL, timer_pause_cb, NULL);
    T.pause_lbl = lv_obj_get_child(lv_obj_get_child(pb, 0), 0);
    ui_round_btn(T.controls, 72, COL_BAD, ICON_STOP, NULL, timer_stop_cb, NULL);
    T.btn = ui_pill_btn(scr, 200, 64, COL_FOOD, ICON_PLAY "  Бастау", timer_go_cb, NULL);
    lv_obj_align(T.btn, LV_ALIGN_CENTER, 0, 82);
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
    const int left = app_pomo_left();
    const pomo_phase_t ph = app()->pomo;
    const int total = ph == POMO_BREAK ? 5 * 60 : 25 * 60;
    ui_ring_color(T.ring, ph == POMO_BREAK ? COL_GOOD : COL_HEALTH);
    show_left(left >= 0 ? left : total, total);
    lv_label_set_text_fmt(T.sub, "%s\nбүгін %u рет",
                          ph == POMO_WORK    ? ICON_BELL_SLASH " Хабарламалар үнсіз"
                          : ph == POMO_BREAK ? "Демалыс"
                                             : "25 минут жұмыс, 5 минут демалыс",
                          (unsigned)app()->today.pomodoros);
    lv_label_set_text(T.pause_lbl, ph == POMO_IDLE ? ICON_PLAY "  Бастау" : ICON_STOP "  Тоқтату");
}

void helper_open_pomodoro(void)
{
    lv_obj_t *scr = open_tool("Фокус", COL_HEALTH, 2);
    ui_glow(scr, COL_HEALTH, 55, true);
    T.ring = ui_ring(scr, COL_HEALTH);
    T.big = ui_label(scr, &font_edith_clock, COL_TEXT, "25:00");
    lv_obj_align(T.big, LV_ALIGN_CENTER, 0, -58);
    T.sub = ui_label(scr, &font_edith_s, COL_MUTED, "");
    lv_obj_set_style_text_align(T.sub, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(T.sub, LV_ALIGN_CENTER, 0, 28);
    lv_obj_t *b = ui_pill_btn(scr, 200, 64, COL_HEALTH, "", pomo_toggle_cb, NULL);
    lv_obj_align(b, LV_ALIGN_CENTER, 0, 108);
    T.pause_lbl = lv_obj_get_child(b, 0);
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
    lv_obj_set_style_text_color(lv_obj_get_child(b, 0), on ? COL_INK : COL_MUTED, 0);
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
    lv_obj_set_style_text_font(r, &font_edith_l, 0);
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
    lv_obj_align(row, LV_ALIGN_CENTER, 0, -72);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_gap(row, 12, 0);
    s_alarm_h = roller(row, 24, s->alarm_h);
    ui_label(row, &font_edith_l, COL_TEXT, ":");
    s_alarm_m = roller(row, 60, s->alarm_m);

    static const char *const D[7] = { "Дс", "Сс", "Ср", "Бс", "Жм", "Сб", "Жс" };
    lv_obj_t *days = lv_obj_create(scr);
    lv_obj_remove_style_all(days);
    lv_obj_set_size(days, 400, LV_SIZE_CONTENT);
    lv_obj_align(days, LV_ALIGN_CENTER, 0, 50);
    lv_obj_set_flex_flow(days, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(days, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_gap(days, 4, 0);
    for (int i = 0; i < 7; i++) {
        lv_obj_t *b = lv_button_create(days);
        lv_obj_remove_style_all(b);
        lv_obj_set_size(b, 52, 52);
        lv_obj_set_style_radius(b, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(b, (s->alarm_days & (1u << i)) ? COL_COIN : COL_PANEL2, 0);
        lv_obj_t *l = ui_label(b, &font_edith_s, (s->alarm_days & (1u << i)) ? COL_INK : COL_MUTED, D[i]);
        lv_obj_center(l);
        lv_obj_add_event_cb(b, day_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);
    }

    lv_obj_t *swrow = lv_obj_create(scr);
    lv_obj_remove_style_all(swrow);
    lv_obj_set_size(swrow, 220, 50);
    lv_obj_align(swrow, LV_ALIGN_CENTER, 0, 126);
    lv_obj_t *lbl = ui_label(swrow, &font_edith_m, COL_TEXT, "Қосулы");
    lv_obj_align(lbl, LV_ALIGN_LEFT_MID, 0, 0);
    s_alarm_sw = lv_switch_create(swrow);
    lv_obj_set_size(s_alarm_sw, 78, 44);
    lv_obj_align(s_alarm_sw, LV_ALIGN_RIGHT_MID, 0, 0);
    lv_obj_set_style_bg_color(s_alarm_sw, COL_PANEL2, LV_PART_MAIN);
    lv_obj_set_style_bg_color(s_alarm_sw, COL_COIN, LV_PART_INDICATOR | LV_STATE_CHECKED);
    if (s->alarm_on) lv_obj_add_state(s_alarm_sw, LV_STATE_CHECKED);
    lv_obj_add_event_cb(s_alarm_sw, alarm_changed_cb, LV_EVENT_VALUE_CHANGED, NULL);
}

/* ===================================== REMINDERS ================================================== */
static const uint8_t INTERVALS[] = { 0, 30, 45, 60, 90, 120 };
static const char *INTERVAL_OPTS = "Өшірулі\n30 мин\n45 мин\n60 мин\n90 мин\n120 мин";
static const uint16_t GOALS[] = { 3000, 5000, 6000, 8000, 10000, 12000 };
static const uint8_t CUPS[] = { 4, 6, 8, 10, 12 };
static const char *CUPS_OPTS = "4\n6\n8\n10\n12";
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
    else if (what == 3) s->water_goal = CUPS[sel];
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
    return ui_list_row(parent, icon, col, title, "", NULL, NULL);
}

static lv_obj_t *row_dropdown(lv_obj_t *row, const char *opts, int sel, lv_event_cb_t cb, intptr_t user)
{
    lv_obj_t *d = lv_dropdown_create(row);
    lv_dropdown_set_options_static(d, opts);
    lv_dropdown_set_selected(d, (uint32_t)sel);
    lv_obj_set_width(d, 126);
    lv_obj_set_style_text_font(d, &font_edith_s, 0);
    lv_obj_set_style_radius(d, 22, 0);
    lv_obj_set_style_text_color(d, COL_TEXT, 0);
    lv_obj_set_style_bg_color(d, COL_PANEL2, 0);
    lv_obj_set_style_border_width(d, 0, 0);
    lv_obj_align(d, LV_ALIGN_RIGHT_MID, -8, 0);
    lv_obj_t *list = lv_dropdown_get_list(d);
    lv_obj_set_style_text_font(list, &font_edith_s, 0);
    lv_obj_set_style_bg_color(list, COL_PANEL2, 0);
    lv_obj_add_event_cb(d, cb, LV_EVENT_VALUE_CHANGED, (void *)user);
    return d;
}

static lv_obj_t *row_switch(lv_obj_t *row, bool on, lv_event_cb_t cb, void *user)
{
    lv_obj_t *sw = lv_switch_create(row);
    lv_obj_set_size(sw, 68, 38);
    lv_obj_align(sw, LV_ALIGN_RIGHT_MID, -16, 0);
    lv_obj_set_style_bg_color(sw, COL_PANEL2, LV_PART_MAIN);
    lv_obj_set_style_bg_color(sw, COL_GOOD, LV_PART_INDICATOR | LV_STATE_CHECKED);
    if (on) lv_obj_add_state(sw, LV_STATE_CHECKED);
    lv_obj_add_event_cb(sw, cb, LV_EVENT_VALUE_CHANGED, user);
    return sw;
}

void helper_open_reminders(void)
{
    lv_obj_t *scr = open_tool("Еске салу", COL_CLEAN, 5);
    settings_t *s = &app()->set;
    lv_obj_t *col = ui_list(scr);
    ui_list_section(col, "Қашан айтайын");
    lv_obj_t *r = setting_row(col, ICON_TINT, COL_CLEAN, "Су ішу");
    row_dropdown(r, INTERVAL_OPTS, idx_of_u8(INTERVALS, 6, s->water_min), remind_cb, 0);
    r = setting_row(col, ICON_WALK, COL_CLEAN, "Қозғалу");
    row_dropdown(r, INTERVAL_OPTS, idx_of_u8(INTERVALS, 6, s->stand_min), remind_cb, 1);
    r = setting_row(col, ICON_MOON, COL_AI, "Ұйқы, 22:30");
    row_switch(r, s->bedtime_on, bed_cb, NULL);
    ui_list_section(col, "Күндік мақсат");
    r = setting_row(col, ICON_WALK, COL_ENERGY, "Қадам");
    int gi = 2;
    for (int i = 0; i < 6; i++)
        if (GOALS[i] == s->step_goal) gi = i;
    row_dropdown(r, GOAL_OPTS, gi, remind_cb, 2);
    r = setting_row(col, ICON_TINT, COL_CLEAN, "Су, стақан");
    row_dropdown(r, CUPS_OPTS, idx_of_u8(CUPS, 5, s->water_goal), remind_cb, 3);
    lv_obj_t *h = ui_label(col, &font_edith_s, COL_MUTED, "Эдит күндіз еске салады,\nтүнде мазаламайды.");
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
            ui_ring_progress(T.ring, 0);
            face_react(T.face, PET_FACE_LOVE, 4000);
            lv_label_set_text(T.big, line_pick(L_BREATH_DONE, hal_rand()));
            lv_label_set_text(T.sub, "");
            lv_obj_remove_flag(T.btn, LV_OBJ_FLAG_HIDDEN);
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
    ui_ring_closeness(T.ring, (int)(amount * 1000));   /* the light rises with the breath */
    int left = (int)((BREATH_MS[T.step] - T.phase_ms + 999) / 1000);
    lv_label_set_text_fmt(T.sub, "%d с, %d/4 рет", left, T.cycles + 1);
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
    ui_glow(scr, COL_ENERGY, 45, true);
    T.ring = ui_ring(scr, COL_ENERGY);
    T.face = tool_face(scr, 230, -26);
    T.big = ui_label(scr, &font_edith_m, COL_TEXT, "Менімен бірге дем ал");
    lv_obj_align(T.big, LV_ALIGN_BOTTOM_MID, 0, -118);
    T.sub = ui_label(scr, &font_edith_s, COL_MUTED, "4 рет, 1 минут");
    lv_obj_align(T.sub, LV_ALIGN_BOTTOM_MID, 0, -86);
    T.btn = ui_pill_btn(scr, 176, 56, COL_ENERGY, ICON_PLAY "  Бастау", breath_start_cb, NULL);
    lv_obj_align(T.btn, LV_ALIGN_BOTTOM_MID, 0, -30);
}

/* ===================================== LEARNING THE VOICE ========================================= */
/* Two uses: try whether she hears «Эдит», and say it a few times so that she knows this very voice. */
static void learn_text(void)
{
    const bool own = hal_name_own();
    ui_set_text(T.big, T.step ? "«Эдит» деп айт" : "«Эдит» деп көр");
    ui_set_text(T.sub, T.step ? "Кәдімгі дауысыңмен,\nарасында сәл кідір" : own ? "Дауысыңды білемін" : "Дауысыңды әлі білмеймін");
    ui_set_text(T.pause_lbl, own ? "Қайта үйрету" : "Үйрету");
    lv_obj_set_flag(T.btn, LV_OBJ_FLAG_HIDDEN, T.step);
    lv_obj_set_flag(T.controls, LV_OBJ_FLAG_HIDDEN, !T.step);
}

static void learn_tick(lv_timer_t *t)
{
    (void)t;
    if (T.kind != 9) return;
    T.phase_ms += 100;
    if (T.phase_ms < 3 * 60 * 1000) ui_activity();
    if (T.step) {
        const int n = hal_name_learned();
        if (n == T.cycles) return;
        T.cycles = n;
        for (int i = 0; i < KWS_LESSONS; i++) lv_obj_set_style_bg_color(T.dots[i], i < n ? COL_GOOD : COL_PANEL2, 0);
        face_react(T.face, PET_FACE_HAPPY, 900);
        ui_sfx(SFX_POKE);
        if (n < KWS_LESSONS) return;
        T.step = 0;
        hal_name_learn(false);
        learn_text();
        ui_set_text(T.sub, "Есте қалды! Енді айтып көр");
        face_react(T.face, PET_FACE_LOVE, 2500);
        ui_sfx(SFX_HAPPY);
    } else if (hal_name_heard()) {
        ui_set_text(T.sub, "Естідім!");
        T.pick = 20;
        face_react(T.face, PET_FACE_HAPPY, 2000);
        face_burst(T.face, FX_HEART, 4);
        ui_sfx(SFX_WAKE);
    } else if (T.pick > 0 && --T.pick == 0) {
        learn_text();
    }
}

static void learn_start_cb(lv_event_t *e)
{
    (void)e;
    T.step = 1;
    T.cycles = 0;
    T.phase_ms = 0;
    for (int i = 0; i < KWS_LESSONS; i++) lv_obj_set_style_bg_color(T.dots[i], COL_PANEL2, 0);
    hal_name_learn(true);
    learn_text();
}

void helper_open_learn(void)
{
    lv_obj_t *scr = open_tool("Дауысым", COL_AI, 9);
    ui_glow(scr, COL_AI, 40, true);
    T.ring = ui_ring(scr, COL_AI);
    ui_ring_wave(T.ring, hal_mic_level);         /* the marks move with the voice: the microphone works */
    T.face = tool_face(scr, 190, -46);
    T.big = ui_label(scr, &font_edith_l, COL_TEXT, "");
    lv_obj_align(T.big, LV_ALIGN_CENTER, 0, 62);
    T.sub = ui_label(scr, &font_edith_s, COL_MUTED, "");
    lv_obj_set_style_text_align(T.sub, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(T.sub, LV_ALIGN_TOP_MID, 0, 318);
    T.controls = lv_obj_create(scr);
    lv_obj_remove_style_all(T.controls);
    lv_obj_set_size(T.controls, KWS_LESSONS * 34, 22);
    lv_obj_align(T.controls, LV_ALIGN_BOTTOM_MID, 0, -58);
    lv_obj_remove_flag(T.controls, LV_OBJ_FLAG_CLICKABLE);
    for (int i = 0; i < KWS_LESSONS; i++) {
        T.dots[i] = lv_obj_create(T.controls);
        lv_obj_remove_style_all(T.dots[i]);
        lv_obj_set_size(T.dots[i], 20, 20);
        lv_obj_set_pos(T.dots[i], 7 + i * 34, 1);
        lv_obj_set_style_radius(T.dots[i], LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_opa(T.dots[i], LV_OPA_COVER, 0);
        lv_obj_remove_flag(T.dots[i], LV_OBJ_FLAG_CLICKABLE);
    }
    T.btn = ui_pill_btn(scr, 212, 58, COL_AI, "", learn_start_cb, NULL);
    lv_obj_align(T.btn, LV_ALIGN_BOTTOM_MID, 0, -36);
    T.pause_lbl = lv_obj_get_child(T.btn, 0);
    app()->learning = true;
    learn_text();
    T.anim = lv_timer_create(learn_tick, 100, NULL);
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
    else if (what == 4) app()->set.dock_clock = on;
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
    else if (what == 2) app()->set.name_level = (uint8_t)sel;
    else app()->set.utc_offset_min = TZ[sel];
    app_settings_changed();
}

static lv_obj_t *slider_row(lv_obj_t *col, const char *icon, lv_color_t c, const char *title, int min, int val, intptr_t what)
{
    lv_obj_t *r = setting_row(col, icon, c, title);
    lv_obj_set_height(r, 104);
    lv_obj_align(lv_obj_get_child(r, 0), LV_ALIGN_TOP_LEFT, 8, 8);
    lv_obj_align(lv_obj_get_child(r, 1), LV_ALIGN_TOP_LEFT, 74, 16);
    lv_obj_t *s = lv_slider_create(r);
    lv_obj_set_size(s, 250, 18);
    lv_obj_align(s, LV_ALIGN_BOTTOM_LEFT, 74, -18);
    lv_slider_set_range(s, min, 100);
    lv_slider_set_value(s, val, LV_ANIM_OFF);
    lv_obj_set_style_bg_color(s, COL_PANEL2, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(s, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_bg_color(s, c, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(s, c, LV_PART_KNOB);
    lv_obj_set_ext_click_area(s, 16);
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
    lv_obj_set_style_text_font(mb, &font_edith_s, 0);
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
    ui_list_row(col, icon, c, title, ICON_RIGHT, cb, NULL);
}

/* ---- the style ---- */
static void style_cb(lv_event_t *e)
{
    const ui_theme_t t = (ui_theme_t)(intptr_t)lv_event_get_user_data(e);
    settings_t *s = &app()->set;
    if (s->theme == t) {
        ui_close_sub_screen();
        return;
    }
    s->theme = (uint8_t)t;
    app_settings_changed();
    ui_restyle(t);
}

/* Both styles side by side, each as the face of a small clock. */
void helper_open_style(void)
{
    lv_obj_t *scr = open_tool("Стиль", COL_ACCENT, 8);
    for (int i = 0; i < UI_THEME_COUNT; i++) {
        const bool on = app()->set.theme == i;
        const int32_t x = i ? 98 : -98;
        lv_obj_t *b = lv_button_create(scr);
        lv_obj_remove_style_all(b);
        lv_obj_set_size(b, 178, 178);
        lv_obj_set_style_radius(b, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(b, i ? lv_color_hex(0x081026) : lv_color_black(), 0);
        lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(b, on ? 5 : 2, 0);
        lv_obj_set_style_border_color(b, on ? COL_ACCENT : COL_PANEL2, 0);
        lv_obj_align(b, LV_ALIGN_CENTER, x, -10);
        lv_obj_add_event_cb(b, style_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        lv_obj_align(ui_label(b, &font_edith_m, COL_TEXT, "10:09"), LV_ALIGN_TOP_MID, 0, 22);
        if (i) {
            lv_obj_t *w = ui_planet(b, 92, 10, lv_color_hex(0x7FE7FF), 7, 52);
            if (w) lv_obj_align(w, LV_ALIGN_CENTER, 0, 22);
        }
        for (int k = -1; k <= 1; k += 2) {
            lv_obj_t *eye = lv_obj_create(b);
            lv_obj_remove_style_all(eye);
            lv_obj_set_size(eye, 18, 26);
            lv_obj_set_style_radius(eye, 8, 0);
            lv_obj_set_style_bg_color(eye, lv_color_hex(0x7FE7FF), 0);
            lv_obj_set_style_bg_opa(eye, LV_OPA_COVER, 0);
            lv_obj_remove_flag(eye, LV_OBJ_FLAG_CLICKABLE);
            lv_obj_align(eye, LV_ALIGN_CENTER, k * 17, 22);
        }
        lv_obj_align(ui_label(scr, &font_edith_m, on ? COL_ACCENT : COL_TEXT, ui_theme_name((ui_theme_t)i)), LV_ALIGN_CENTER, x, 104);
    }
    lv_obj_align(ui_label(scr, &font_edith_s, COL_MUTED, "Бірін түртіп таңда"), LV_ALIGN_CENTER, 0, 150);
}

static void style_row_cb(lv_event_t *e)
{
    (void)e;
    helper_open_style();
}

static void learn_row_cb(lv_event_t *e)
{
    (void)e;
    helper_open_learn();
}

static void tips_row_cb(lv_event_t *e)
{
    (void)e;
    ui_go_home();
    ui_tips_open();
}

void helper_open_settings(void)
{
    lv_obj_t *scr = open_tool("Баптау", COL_TEXT, 7);
    settings_t *s = &app()->set;
    lv_obj_t *col = ui_list(scr);

    ui_list_section(col, "Экран");
    char style[32];
    snprintf(style, sizeof(style), "%s  " ICON_RIGHT, ui_theme_name((ui_theme_t)s->theme));
    ui_list_row(col, ICON_MAGIC, COL_LOVE, "Стиль", style, style_row_cb, NULL);
    slider_row(col, ICON_SUN, COL_FUN, "Жарықтық", 10, s->brightness, 0);
    lv_obj_t *r = setting_row(col, ICON_EYE, COL_ACCENT, "Сөнуі");
    int si = 1;
    for (int i = 0; i < 5; i++)
        if (SCREEN_OFF[i] == s->screen_off_s) si = i;
    row_dropdown(r, SCREEN_OFF_OPTS, si, set_dd_cb, 0);
    r = setting_row(col, ICON_CLOCK, COL_ACCENT, "Түнгі сағат");
    row_switch(r, s->dock_clock, set_switch_cb, (void *)4);

    ui_list_section(col, "Дыбыс");
    slider_row(col, ICON_VOLUME, COL_ENERGY, "Қаттылығы", 0, s->volume, 1);
    r = setting_row(col, ICON_MUSIC, COL_ENERGY, "Дыбыс");
    row_switch(r, s->sound, set_switch_cb, (void *)0);
    r = setting_row(col, ICON_MOON, COL_AI, "Түнде үнсіз");
    row_switch(r, s->quiet_night, set_switch_cb, (void *)1);

    ui_list_section(col, "Эдит");
    r = setting_row(col, ICON_MIC, COL_AI, "«Эдит» тыңдау");
    row_switch(r, s->wake_word, set_switch_cb, (void *)3);
    r = setting_row(col, ICON_BELL, COL_AI, "Сезімталдық");
    row_dropdown(r, "Төмен\nОрташа\nЖоғары", s->name_level, set_dd_cb, 2);
    ui_list_row(col, ICON_VOLUME, COL_AI, "Дауысым", hal_name_own() ? ICON_OK : ICON_RIGHT, learn_row_cb, NULL);
    r = setting_row(col, ICON_BRAIN, COL_AI, "AI көмекші");
    row_switch(r, s->ai_on, set_switch_cb, (void *)2);
    r = setting_row(col, ICON_HOME, COL_FOOD, "Белдеу");
    int ti = 1;
    for (int i = 0; i < 4; i++)
        if (TZ[i] == s->utc_offset_min) ti = i;
    row_dropdown(r, TZ_OPTS, ti, set_dd_cb, 1);
    action_row(col, ICON_ID_CARD, COL_ACCENT, "Визитка", card_row_cb);
    action_row(col, ICON_QUESTION, COL_CLEAN, "Қалай қолданам", tips_row_cb);

    ui_list_section(col, "Телефон");
    action_row(col, ICON_BLUETOOTH, COL_ENERGY, "Телефон қосу", pair_row_cb);
    action_row(col, ICON_TRASH, COL_BAD, "Ұмыту", forget_row_cb);

    ui_list_section(col, "Құрылғы");
    action_row(col, ICON_REFRESH, COL_ENERGY, "Қайта қосу", restart_row_cb);
    action_row(col, ICON_POWER, COL_BAD, "Сөндіру", power_row_cb);

    const char *net = "Wi-Fi жоқ";
    switch (hal_net_state()) {
    case HAL_NET_CONNECTING: net = "Қосылуда..."; break;
    case HAL_NET_ONLINE: net = "Wi-Fi бар, AI сервер жоқ"; break;
    case HAL_NET_AI_READY: net = "AI дайын"; break;
    default: break;
    }
    lv_obj_t *info = ui_label(col, &font_edith_s, COL_MUTED, "");
    lv_obj_set_width(info, 300);
    lv_label_set_long_mode(info, LV_LABEL_LONG_MODE_WRAP);
    char crash[260] = "";
    if (hal_crash_count())
        snprintf(crash, sizeof(crash), "\nКенет қайта қосылу: %u рет%s%s", (unsigned)hal_crash_count(),
                 hal_crash_info()[0] ? "\n" : "", hal_crash_info());
    hal_health_t hh;
    hal_health(&hh);
    lv_label_set_text_fmt(info,
                          "%s %s\n%s\nНұсқа %s\n%d кадр/с, ең ұзақ кідіріс %u мс\nЖады %u КБ (ең азы %u, бөлігі %u, стек %u)\nҚате: тач %u, экран %u%s",
                          ICON_WIFI, net, hal_net_ip(), hal_version(), ui_fps(), (unsigned)hh.ui_stall_ms,
                          (unsigned)hh.ram_kb, (unsigned)hh.ram_min_kb, (unsigned)hh.ram_block_kb, (unsigned)hh.stack_left,
                          (unsigned)hh.touch_errors, (unsigned)hh.screen_errors, crash);
    lv_obj_set_style_text_align(info, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_margin_top(info, 14, 0);
}

/* Once a second while the screen is on. */
void helper_tick(void)
{
    if (T.kind == 1) timer_update();
    if (T.kind == 2) pomo_update();
}
