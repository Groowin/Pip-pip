// SPDX-License-Identifier: MIT
// The swipe pages: Stats | Home | Care | Play (Helper is in ui_helper.c).
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "app.h"
#include "hal.h"
#include "icons.h"
#include "ui.h"

void ui_set_face(lv_obj_t *f);

static const char *const WEEKDAY_KK[7] = { "Жексенбі", "Дүйсенбі", "Сейсенбі", "Сәрсенбі", "Бейсенбі", "Жұма", "Сенбі" };
static const char *const MONTH_KK[12] = { "қаңтар", "ақпан", "наурыз", "сәуір", "мамыр", "маусым",
                                          "шілде", "тамыз", "қыркүйек", "қазан", "қараша", "желтоқсан" };

static void place_polar(lv_obj_t *o, float deg, float r)
{
    float a = deg * 3.14159265f / 180.0f;
    lv_obj_align(o, LV_ALIGN_CENTER, (int32_t)lroundf(cosf(a) * r), (int32_t)lroundf(sinf(a) * r));
}

/* ===================================== HOME ======================================================= */
typedef struct {
    lv_obj_t *root, *clock, *date, *chip, *face, *mic, *mic_icon, *spinner, *moon;
    lv_obj_t *arc[4], *arc_icon[4];
    lv_obj_t *badge_med, *badge_love;
} home_t;
static home_t H;

static void face_event_cb(lv_event_t *e)
{
    lv_event_code_t c = lv_event_get_code(e);
    lv_point_t p = { 0, 0 };
    lv_indev_t *in = lv_indev_active();
    if (in) lv_indev_get_point(in, &p);
    if (c == LV_EVENT_SHORT_CLICKED) app_poke(p.x, p.y);
    else if (c == LV_EVENT_DOUBLE_CLICKED) app_listen_hands_free();
    else if (c == LV_EVENT_LONG_PRESSED || c == LV_EVENT_LONG_PRESSED_REPEAT) app_cuddle();
    else if (c == LV_EVENT_PRESSING) face_look_at(H.face, p.x, p.y);
}

static void mic_event_cb(lv_event_t *e)
{
    lv_event_code_t c = lv_event_get_code(e);
    if (c == LV_EVENT_PRESSED) app_listen_start();
    else if (c == LV_EVENT_RELEASED || c == LV_EVENT_PRESS_LOST) app_listen_stop();
}

static lv_obj_t *make_ring_arc(lv_obj_t *parent, float a0, float a1, lv_color_t col)
{
    lv_obj_t *a = lv_arc_create(parent);
    lv_obj_set_size(a, 446, 446);
    lv_obj_center(a);
    lv_arc_set_bg_angles(a, (lv_value_precise_t)a0, (lv_value_precise_t)a1);
    lv_arc_set_range(a, 0, 100);
    lv_arc_set_value(a, 50);
    lv_obj_remove_style(a, NULL, LV_PART_KNOB);
    lv_obj_remove_flag(a, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_arc_width(a, 12, LV_PART_MAIN);
    lv_obj_set_style_arc_width(a, 12, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(a, lv_color_mix(col, COL_BG, 50), LV_PART_MAIN);
    lv_obj_set_style_arc_color(a, col, LV_PART_INDICATOR);
    lv_obj_set_style_arc_rounded(a, true, LV_PART_MAIN);
    lv_obj_set_style_arc_rounded(a, true, LV_PART_INDICATOR);
    return a;
}

void page_home_create(lv_obj_t *tile)
{
    H.root = ui_page_root(tile);
    lv_obj_set_style_bg_opa(H.root, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(H.root, COL_BG, 0);

    static const float A0[4] = { 202, 292, 22, 112 };
    static const char *const IC[4] = { ICON_FOOD, ICON_SMILE, ICON_BOLT, ICON_SHOWER };
    lv_color_t cols[4] = { COL_FOOD, COL_FUN, COL_ENERGY, COL_CLEAN };
    for (int i = 0; i < 4; i++) {
        H.arc[i] = make_ring_arc(H.root, A0[i], A0[i] + 46, cols[i]);
        /* bottom arcs fill towards the bottom centre, top arcs towards the top centre: mirror the left ones */
        if (i == 0 || i == 3) lv_arc_set_mode(H.arc[i], LV_ARC_MODE_REVERSE);
        H.arc_icon[i] = ui_label(H.root, &font_bota_18, cols[i], IC[i]);
        place_polar(H.arc_icon[i], (i == 0 || i == 3) ? A0[i] + 52 : A0[i] - 6, 212);
    }

    H.clock = ui_label(H.root, &font_bota_32, COL_TEXT, "--:--");
    lv_obj_align(H.clock, LV_ALIGN_TOP_MID, 0, 26);
    H.date = ui_label(H.root, &font_bota_18, COL_MUTED, "");
    lv_obj_align(H.date, LV_ALIGN_TOP_MID, 0, 66);
    H.chip = ui_label(H.root, &font_bota_18, COL_ACCENT, "");
    lv_obj_align(H.chip, LV_ALIGN_TOP_MID, 0, 66);
    lv_obj_add_flag(H.chip, LV_OBJ_FLAG_HIDDEN);

    H.moon = ui_label(H.root, &font_bota_32, lv_color_hex(0xFFF2B3), ICON_MOON);
    lv_obj_align(H.moon, LV_ALIGN_TOP_LEFT, 110, 96);
    lv_obj_add_flag(H.moon, LV_OBJ_FLAG_HIDDEN);

    H.face = face_create(H.root, 300);
    lv_obj_align(H.face, LV_ALIGN_CENTER, 0, 10);
    lv_obj_add_event_cb(H.face, face_event_cb, LV_EVENT_SHORT_CLICKED, NULL);
    lv_obj_add_event_cb(H.face, face_event_cb, LV_EVENT_DOUBLE_CLICKED, NULL);
    lv_obj_add_event_cb(H.face, face_event_cb, LV_EVENT_LONG_PRESSED, NULL);
    lv_obj_add_event_cb(H.face, face_event_cb, LV_EVENT_LONG_PRESSED_REPEAT, NULL);
    lv_obj_add_event_cb(H.face, face_event_cb, LV_EVENT_PRESSING, NULL);
    lv_obj_remove_flag(H.face, LV_OBJ_FLAG_GESTURE_BUBBLE);
    lv_obj_add_event_cb(H.face, ui_vgesture_cb, LV_EVENT_GESTURE, NULL);   /* a quick flick still opens the panels */
    ui_set_face(H.face);

    /* left gap between the rings: urgent badges */
    H.badge_med = ui_label(H.root, &font_bota_24, COL_HEALTH, ICON_MEDKIT);
    lv_obj_align(H.badge_med, LV_ALIGN_LEFT_MID, 20, -20);
    H.badge_love = ui_label(H.root, &font_bota_24, COL_LOVE, ICON_HEART);
    lv_obj_align(H.badge_love, LV_ALIGN_LEFT_MID, 22, 20);

    H.spinner = lv_spinner_create(H.root);
    lv_obj_set_size(H.spinner, 70, 70);
    lv_obj_align(H.spinner, LV_ALIGN_RIGHT_MID, -5, 0);
    lv_obj_set_style_arc_color(H.spinner, COL_AI, LV_PART_INDICATOR);
    lv_obj_set_style_arc_width(H.spinner, 5, LV_PART_INDICATOR);
    lv_obj_set_style_arc_width(H.spinner, 5, LV_PART_MAIN);
    lv_obj_set_style_arc_opa(H.spinner, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_add_flag(H.spinner, LV_OBJ_FLAG_HIDDEN);

    H.mic = ui_round_btn(H.root, 56, COL_AI, ICON_MIC, NULL, NULL, NULL);
    /* right gap between the rings: hold to talk */
    lv_obj_align(H.mic, LV_ALIGN_RIGHT_MID, -12, 0);
    lv_obj_set_style_outline_color(H.mic, COL_AI, 0);
    lv_obj_set_style_outline_width(H.mic, 4, 0);
    lv_obj_set_style_outline_opa(H.mic, LV_OPA_20, 0);
    lv_obj_add_event_cb(H.mic, mic_event_cb, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(H.mic, mic_event_cb, LV_EVENT_RELEASED, NULL);
    lv_obj_add_event_cb(H.mic, mic_event_cb, LV_EVENT_PRESS_LOST, NULL);
    lv_obj_remove_flag(H.mic, LV_OBJ_FLAG_GESTURE_BUBBLE);
    lv_obj_remove_flag(H.mic, LV_OBJ_FLAG_SCROLL_CHAIN);
}

void page_home_set_listening(bool on)
{
    if (!H.mic) return;
    lv_obj_set_style_bg_color(H.mic, on ? COL_BAD : COL_PANEL2, 0);
    lv_obj_set_style_outline_opa(H.mic, on ? LV_OPA_70 : LV_OPA_20, 0);
    lv_obj_set_style_outline_width(H.mic, on ? 8 : 4, 0);
}

void page_home_set_thinking(bool on)
{
    if (!H.spinner) return;
    if (on) lv_obj_remove_flag(H.spinner, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(H.spinner, LV_OBJ_FLAG_HIDDEN);
}

static void fmt_mmss(char *buf, size_t n, int s)
{
    if (s >= 3600) snprintf(buf, n, "%d:%02d:%02d", s / 3600, (s / 60) % 60, s % 60);
    else snprintf(buf, n, "%02d:%02d", s / 60, s % 60);
}

void page_home_tick(void)
{
    if (!H.root) return;
    struct tm tm;
    hal_local_time(&tm);
    lv_label_set_text_fmt(H.clock, "%02d:%02d", tm.tm_hour, tm.tm_min);

    int bat = hal_battery_percent();
    const char *bi = bat < 0 ? "" : bat > 80 ? ICON_BATTERY_FULL : bat > 55 ? ICON_BATTERY_3 : bat > 30 ? ICON_BATTERY_2
                                         : bat > 10 ? ICON_BATTERY_1 : ICON_BATTERY_EMPTY;
    if (bat >= 0)
        lv_label_set_text_fmt(H.date, "%s, %d %s  %s%s", WEEKDAY_KK[tm.tm_wday], tm.tm_mday, MONTH_KK[tm.tm_mon],
                              hal_charging() ? ICON_CHARGE : bi, hal_net_state() == HAL_NET_AI_READY ? "  " ICON_WIFI : "");
    else
        lv_label_set_text_fmt(H.date, "%s, %d %s", WEEKDAY_KK[tm.tm_wday], tm.tm_mday, MONTH_KK[tm.tm_mon]);

    char chip[48] = "";
    int tl = app_timer_left();
    int pl = app_pomo_left();
    if (tl >= 0) {
        char t[16];
        fmt_mmss(t, sizeof(t), tl);
        snprintf(chip, sizeof(chip), "%s %s%s", ICON_HOURGLASS, t, app()->timer_paused_left ? "  " ICON_PAUSE : "");
    } else if (pl >= 0) {
        char t[16];
        fmt_mmss(t, sizeof(t), pl);
        snprintf(chip, sizeof(chip), "%s %s %s", app()->pomo == POMO_WORK ? ICON_BRAIN : ICON_LEAF, t,
                 app()->pomo == POMO_WORK ? "жұмыс" : "демалыс");
    }
    if (chip[0]) {
        lv_label_set_text(H.chip, chip);
        lv_obj_remove_flag(H.chip, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(H.date, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(H.chip, LV_OBJ_FLAG_HIDDEN);
        lv_obj_remove_flag(H.date, LV_OBJ_FLAG_HIDDEN);
    }
}

void page_home_refresh(void)
{
    if (!H.root) return;
    const pet_t *p = &app()->pet;
    const int16_t vals[4] = { p->fullness, p->fun, p->energy, p->hygiene };
    bool egg = pet_is_egg(p);
    for (int i = 0; i < 4; i++) {
        lv_arc_set_value(H.arc[i], pet_percent(vals[i]));
        bool low = !egg && vals[i] < 300;
        lv_obj_set_style_text_color(H.arc_icon[i], low ? COL_BAD : lv_obj_get_style_arc_color(H.arc[i], LV_PART_INDICATOR), 0);
        if (egg) lv_obj_add_flag(H.arc[i], LV_OBJ_FLAG_HIDDEN);
        else lv_obj_remove_flag(H.arc[i], LV_OBJ_FLAG_HIDDEN);
        if (egg) lv_obj_add_flag(H.arc_icon[i], LV_OBJ_FLAG_HIDDEN);
        else lv_obj_remove_flag(H.arc_icon[i], LV_OBJ_FLAG_HIDDEN);
    }
    uint32_t needs = pet_needs(p);
    if (needs & PET_NEED_MEDICINE) lv_obj_remove_flag(H.badge_med, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(H.badge_med, LV_OBJ_FLAG_HIDDEN);
    if (needs & PET_NEED_LOVE) lv_obj_remove_flag(H.badge_love, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(H.badge_love, LV_OBJ_FLAG_HIDDEN);

    bool night = p->asleep && p->lights_off;
    lv_obj_set_style_bg_color(H.root, night ? lv_color_hex(0x070B1E) : COL_BG, 0);
    if (night) lv_obj_remove_flag(H.moon, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(H.moon, LV_OBJ_FLAG_HIDDEN);

    face_look_t look;
    face_look_from_pet(&look, p, hal_clock());
    look.lights_off = night;
    face_set_look(H.face, &look);

    bool ai = app()->set.ai_on && hal_net_state() == HAL_NET_AI_READY;
    lv_obj_set_style_border_color(H.mic, ai ? COL_AI : COL_MUTED, 0);
    lv_obj_set_style_text_color(lv_obj_get_child(lv_obj_get_child(H.mic, 0), 0), ai ? COL_AI : COL_MUTED, 0);
    page_home_tick();
}

/* ===================================== STATS ====================================================== */
typedef struct {
    lv_obj_t *root, *name, *stage, *lvl_arc, *lvl, *xp;
    lv_obj_t *val[6], *bar[6];
} stats_t;
static stats_t S;

static lv_obj_t *stat_cell(lv_obj_t *parent, const char *icon, lv_color_t col, const char *title, int idx, bool bar)
{
    lv_obj_t *c = lv_obj_create(parent);
    lv_obj_remove_style_all(c);
    lv_obj_set_size(c, 150, 52);
    lv_obj_set_style_bg_color(c, COL_PANEL, 0);
    lv_obj_set_style_bg_opa(c, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(c, 18, 0);
    lv_obj_remove_flag(c, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_t *i = ui_label(c, &font_bota_24, col, icon);
    lv_obj_align(i, LV_ALIGN_LEFT_MID, 12, 0);
    lv_obj_t *t = ui_label(c, &font_bota_18, COL_MUTED, title);
    lv_obj_align(t, LV_ALIGN_TOP_LEFT, 48, 4);
    S.val[idx] = ui_label(c, &font_bota_18, COL_TEXT, "");
    lv_obj_align(S.val[idx], LV_ALIGN_BOTTOM_LEFT, 48, -5);
    if (bar) {
        S.bar[idx] = lv_bar_create(c);
        /* short bar on the right so it never runs into "100%" or a 5-digit step count */
        lv_obj_set_size(S.bar[idx], 34, 8);
        lv_obj_align(S.bar[idx], LV_ALIGN_BOTTOM_RIGHT, -10, -12);
        lv_obj_set_style_bg_color(S.bar[idx], COL_PANEL2, LV_PART_MAIN);
        lv_obj_set_style_bg_color(S.bar[idx], col, LV_PART_INDICATOR);
        lv_bar_set_range(S.bar[idx], 0, 100);
    }
    return c;
}

void page_stats_create(lv_obj_t *tile)
{
    S.root = ui_page_root(tile);
    S.name = ui_label(S.root, &font_bota_32, COL_ACCENT, "Эдит");
    lv_obj_align(S.name, LV_ALIGN_TOP_MID, 0, 30);
    S.stage = ui_label(S.root, &font_bota_18, COL_MUTED, "");
    lv_obj_align(S.stage, LV_ALIGN_TOP_MID, 0, 72);

    S.lvl_arc = lv_arc_create(S.root);
    lv_obj_set_size(S.lvl_arc, 104, 104);
    lv_obj_align(S.lvl_arc, LV_ALIGN_TOP_MID, 0, 94);
    lv_arc_set_rotation(S.lvl_arc, 135);
    lv_arc_set_bg_angles(S.lvl_arc, 0, 270);
    lv_obj_remove_style(S.lvl_arc, NULL, LV_PART_KNOB);
    lv_obj_remove_flag(S.lvl_arc, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_arc_width(S.lvl_arc, 10, LV_PART_MAIN);
    lv_obj_set_style_arc_width(S.lvl_arc, 10, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(S.lvl_arc, COL_PANEL2, LV_PART_MAIN);
    lv_obj_set_style_arc_color(S.lvl_arc, COL_COIN, LV_PART_INDICATOR);
    S.lvl = ui_label(S.root, &font_bota_32, COL_TEXT, "1");
    lv_obj_align_to(S.lvl, S.lvl_arc, LV_ALIGN_CENTER, 0, -6);
    S.xp = ui_label(S.root, &font_bota_18, COL_MUTED, "деңгей");
    lv_obj_align_to(S.xp, S.lvl_arc, LV_ALIGN_CENTER, 0, 24);

    lv_obj_t *grid = lv_obj_create(S.root);
    lv_obj_remove_style_all(grid);
    lv_obj_set_size(grid, 316, LV_SIZE_CONTENT);
    lv_obj_align(grid, LV_ALIGN_TOP_MID, 0, 204);
    lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_flex_align(grid, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(grid, 8, 0);
    lv_obj_set_style_pad_column(grid, 10, 0);
    lv_obj_remove_flag(grid, LV_OBJ_FLAG_SCROLLABLE);
    stat_cell(grid, ICON_HEART, COL_HEALTH, "Денсаулық", 0, true);
    stat_cell(grid, ICON_SMILE, COL_LOVE, "Достық", 1, true);
    stat_cell(grid, ICON_GIFT, COL_ACCENT, "Жасы", 2, false);
    stat_cell(grid, ICON_BOLT, COL_ENERGY, "Қуат", 5, true);
    stat_cell(grid, ICON_COINS, COL_COIN, "Тиын", 3, false);
    stat_cell(grid, ICON_WALK, COL_CLEAN, "Қадам", 4, true);
}

void page_stats_refresh(void)
{
    if (!S.root) return;
    const pet_t *p = &app()->pet;
    lv_label_set_text(S.name, p->name);
    if (pet_is_egg(p)) lv_label_set_text(S.stage, "Қорап · жақында қосылады");
    else if (p->legend) lv_label_set_text_fmt(S.stage, ICON_STAR " %s " ICON_STAR, pet_title_kk(p));
    else if (p->form) lv_label_set_text_fmt(S.stage, "%s · %s", pet_title_kk(p), pet_form_name_kk((pet_form_t)p->form));
    else lv_label_set_text(S.stage, pet_title_kk(p));

    uint32_t lvl = pet_level(p);
    uint32_t lo = 25u * (lvl - 1) * lvl / 2, hi = 25u * lvl * (lvl + 1) / 2;
    lv_arc_set_range(S.lvl_arc, 0, (int32_t)(hi - lo));
    lv_arc_set_value(S.lvl_arc, (int32_t)(p->xp - lo));
    lv_label_set_text_fmt(S.lvl, "%u", (unsigned)lvl);

    lv_label_set_text_fmt(S.val[0], "%d%%", pet_percent(p->health));
    lv_bar_set_value(S.bar[0], pet_percent(p->health), LV_ANIM_OFF);
    lv_label_set_text_fmt(S.val[1], "%d%%", pet_percent(p->bond));
    lv_bar_set_value(S.bar[1], pet_percent(p->bond), LV_ANIM_OFF);
    uint32_t days = pet_age_days(p, hal_clock());
    lv_label_set_text_fmt(S.val[2], "%u күн", (unsigned)days);
    lv_label_set_text_fmt(S.val[5], "%d%%", pet_percent(p->energy));
    lv_bar_set_value(S.bar[5], pet_percent(p->energy), LV_ANIM_OFF);
    lv_label_set_text_fmt(S.val[3], "%u  %s %u", (unsigned)p->coins, ICON_TROPHY, (unsigned)p->games_won);
    uint32_t goal = app()->set.step_goal ? app()->set.step_goal : 6000;
    lv_label_set_text_fmt(S.val[4], "%u", (unsigned)app()->today.steps);
    lv_bar_set_value(S.bar[4], (int32_t)(app()->today.steps * 100 / goal > 100 ? 100 : app()->today.steps * 100 / goal), LV_ANIM_OFF);
}

/* ===================================== CARE ======================================================= */
typedef struct {
    lv_obj_t *root, *coins, *sleep_btn, *sleep_cap, *sleep_icon;
} care_t;
static care_t C;

static void care_cb(lv_event_t *e)
{
    intptr_t what = (intptr_t)lv_event_get_user_data(e);
    ui_go_page(PAGE_HOME, true);   /* watch Edith charge, get cleaned, sleep ... */
    switch (what) {
    case 0: app_feed(PET_FOOD_MEAL); break;
    case 1: app_feed(PET_FOOD_SNACK); break;
    case 2: app_feed(PET_FOOD_FRUIT); break;
    case 3: app_clean(); break;
    case 4: app_medicine(); break;
    case 5: app_toggle_sleep(); break;
    default: break;
    }
}

void page_care_create(lv_obj_t *tile)
{
    C.root = ui_page_root(tile);
    lv_obj_t *t = ui_label(C.root, &font_bota_24, COL_ACCENT, "Күтім");
    lv_obj_align(t, LV_ALIGN_CENTER, 0, -18);
    C.coins = ui_label(C.root, &font_bota_18, COL_COIN, "");
    lv_obj_align(C.coins, LV_ALIGN_CENTER, 0, 14);

    /* a robot friend's care: power, a gift, oil, a wipe, a software update and sleep mode */
    static const char *const icons[6] = { ICON_BOLT, ICON_GIFT, ICON_TINT, ICON_BROOM, ICON_SYNC, ICON_BED };
    static const char *const caps[6] = { "Қуат", "Сыйлық", "Майлау", "Тазалау", "Жаңарту", "Ұйқы" };
    lv_color_t cols[6] = { COL_FOOD, COL_FUN, COL_GOOD, COL_CLEAN, COL_HEALTH, COL_ENERGY };
    for (int i = 0; i < 6; i++) {
        lv_obj_t *b = ui_round_btn(C.root, 104, cols[i], icons[i], caps[i], care_cb, (void *)(intptr_t)i);
        place_polar(b, -90.0f + 60.0f * i, 146);
        if (i == 5) {
            C.sleep_btn = b;
            lv_obj_t *col = lv_obj_get_child(b, 0);
            C.sleep_icon = lv_obj_get_child(col, 0);
            C.sleep_cap = lv_obj_get_child(col, 1);
        }
    }
}

void page_care_refresh(void)
{
    if (!C.root) return;
    const pet_t *p = &app()->pet;
    lv_label_set_text_fmt(C.coins, "%s %u   (майлау = 3)", ICON_COINS, (unsigned)p->coins);
    lv_label_set_text(C.sleep_cap, p->asleep ? "Ояту" : "Ұйқы");
    lv_label_set_text(C.sleep_icon, p->asleep ? ICON_SUN : ICON_BED);
}

/* ===================================== PLAY ======================================================= */
typedef struct {
    lv_obj_t *root, *hint;
} play_t;
static play_t P;

static void play_cb(lv_event_t *e)
{
    intptr_t g = (intptr_t)lv_event_get_user_data(e);
    pet_result_t r = pet_can_play(&app()->pet);
    if (r == PET_REFUSED_TIRED) {
        ui_toast("Эдит шаршады — әуелі ұйықтасын");
        return;
    }
    if (r == PET_REFUSED_ASLEEP) {
        ui_toast("Эдит ұйықтап жатыр");
        return;
    }
    if (r == PET_REFUSED_EGG) {
        ui_toast("Әуелі қораптан шықсын");
        return;
    }
    if (g == 0) game_catch_open();
    else if (g == 1) game_simon_open();
    else game_reflex_open();
}

static lv_obj_t *game_card(lv_obj_t *parent, const char *icon, lv_color_t col, const char *title, const char *sub, int idx)
{
    lv_obj_t *b = lv_button_create(parent);
    lv_obj_remove_style_all(b);
    lv_obj_set_size(b, 320, 76);
    lv_obj_set_style_radius(b, 38, 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(b, COL_PANEL, 0);
    lv_obj_set_style_bg_color(b, COL_PANEL2, LV_STATE_PRESSED);
    lv_obj_set_style_border_width(b, 2, 0);
    lv_obj_set_style_border_color(b, col, 0);
    lv_obj_set_style_border_opa(b, LV_OPA_60, 0);
    lv_obj_t *i = ui_label(b, &font_bota_32, col, icon);
    lv_obj_align(i, LV_ALIGN_LEFT_MID, 24, 0);
    lv_obj_t *t = ui_label(b, &font_bota_24, COL_TEXT, title);
    lv_obj_align(t, LV_ALIGN_TOP_LEFT, 80, 10);
    lv_obj_t *s = ui_label(b, &font_bota_18, COL_MUTED, sub);
    lv_obj_align(s, LV_ALIGN_BOTTOM_LEFT, 80, -10);
    lv_obj_add_event_cb(b, play_cb, LV_EVENT_CLICKED, (void *)(intptr_t)idx);
    return b;
}

void page_play_create(lv_obj_t *tile)
{
    P.root = ui_page_root(tile);
    lv_obj_t *t = ui_label(P.root, &font_bota_24, COL_ACCENT, "Ойындар");
    lv_obj_align(t, LV_ALIGN_TOP_MID, 0, 40);
    lv_obj_t *col = lv_obj_create(P.root);
    lv_obj_remove_style_all(col);
    lv_obj_set_size(col, 330, LV_SIZE_CONTENT);
    lv_obj_align(col, LV_ALIGN_CENTER, 0, 4);
    lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(col, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(col, 12, 0);
    lv_obj_remove_flag(col, LV_OBJ_FLAG_SCROLLABLE);
    game_card(col, ICON_APPLE, COL_GOOD, "Алма аулау", "Еңкейтіп ойна", 0);
    game_card(col, ICON_BRAIN, COL_AI, "Есте сақта", "Түстер ретін қайтала", 1);
    game_card(col, ICON_BOLT, COL_FUN, "Жылдам саусақ", "Жұлдызды ұста!", 2);
    P.hint = ui_label(P.root, &font_bota_18, COL_MUTED, "");
    lv_obj_align(P.hint, LV_ALIGN_BOTTOM_MID, 0, -44);
}

void page_play_refresh(void)
{
    if (!P.root) return;
    const pet_t *p = &app()->pet;
    lv_label_set_text_fmt(P.hint, "%s %d%%   %s %u", ICON_BOLT, pet_percent(p->energy), ICON_COINS, (unsigned)p->coins);
}
