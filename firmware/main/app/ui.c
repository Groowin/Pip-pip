// SPDX-License-Identifier: MIT
#include "ui.h"
#include "ui_ring.h"
#include "ui_slide.h"

#include <stdio.h>
#include <string.h>

#include "app.h"
#include "hal.h"
#include "icons.h"

static lv_obj_t *s_main;          /* the main screen: the pages lie on each other, one of them is visible */
static lv_obj_t *s_pages[PAGE_COUNT];
static ui_page_t s_page = PAGE_HOME, s_page_next;
static lv_obj_t *s_dots[PAGE_COUNT];
static lv_obj_t *s_bubble;
static lv_obj_t *s_bubble_lbl;
static lv_timer_t *s_bubble_timer;
static lv_obj_t *s_alarm;
static lv_obj_t *s_toast;
static lv_timer_t *s_toast_timer;  /* deletes s_toast; owned together with it */
static lv_obj_t *s_sub;           /* current sub screen, NULL if none */
static lv_obj_t *s_closed;        /* closed sub screens not deleted yet, linked by their user data */
static lv_timer_t *s_screens_timer;
static ui_from_t s_sub_from;      /* where it came in from: it leaves the same way */
static bool s_jump;               /* the next change of screens is a cut */
static bool s_screen_on = true;
static uint32_t s_last_activity;
static lv_obj_t *g_face;
static lv_obj_t *s_dot_row;
static lv_obj_t *s_glow;          /* behind the pages */
static uint32_t s_glow_color = UINT32_MAX;

lv_obj_t *ui_face(void) { return g_face; }
void ui_set_face(lv_obj_t *f) { g_face = f; }

/* ---- small helpers ------------------------------------------------------------------------------ */
lv_obj_t *ui_label(lv_obj_t *parent, const lv_font_t *font, lv_color_t color, const char *text)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, color, 0);
    lv_label_set_text(l, text ? text : "");
    return l;
}

lv_obj_t *ui_page_root(lv_obj_t *parent)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_size(o, UI_W, UI_H);
    lv_obj_center(o);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    return o;
}

static void press_fx_cb(lv_event_t *e)
{
    lv_event_code_t c = lv_event_get_code(e);
    if (c == LV_EVENT_CLICKED) ui_sfx(SFX_TAP);
}

void ui_set_text(lv_obj_t *l, const char *text)
{
    if (l && strcmp(lv_label_get_text(l), text) != 0) lv_label_set_text(l, text);
}

lv_color_t ui_tint(lv_color_t c) { return lv_color_mix(c, COL_BG, 58); }

/* Pressed state is a colour change only: scaling a button renders it to a layer first, and that
 * stuttered on the device. */
lv_obj_t *ui_round_btn(lv_obj_t *parent, int32_t size, lv_color_t color, const char *icon, const char *caption,
                       lv_event_cb_t cb, void *user)
{
    lv_obj_t *b = lv_button_create(parent);
    lv_obj_remove_style_all(b);
    lv_obj_set_size(b, size, size);
    lv_obj_set_style_radius(b, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(b, ui_tint(color), 0);
    lv_obj_set_style_bg_color(b, lv_color_mix(color, COL_BG, 130), LV_STATE_PRESSED);
    lv_obj_remove_flag(b, LV_OBJ_FLAG_SCROLL_ON_FOCUS);

    lv_obj_t *col = lv_obj_create(b);
    lv_obj_remove_style_all(col);
    lv_obj_set_size(col, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_center(col);
    lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(col, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_remove_flag(col, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(col, LV_OBJ_FLAG_EVENT_BUBBLE);

    if (icon) {
        lv_obj_t *i = ui_label(col, size >= 80 ? &font_edith_l : &font_edith_m, color, icon);
        lv_obj_remove_flag(i, LV_OBJ_FLAG_CLICKABLE);
    }
    if (caption) {
        lv_obj_t *t = ui_label(col, &font_edith_s, COL_TEXT, caption);
        lv_obj_set_style_text_align(t, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_remove_flag(t, LV_OBJ_FLAG_CLICKABLE);
    }
    lv_obj_add_event_cb(b, press_fx_cb, LV_EVENT_CLICKED, NULL);
    if (cb) lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, user);
    return b;
}

lv_obj_t *ui_pill_btn(lv_obj_t *parent, int32_t w, int32_t h, lv_color_t color, const char *text, lv_event_cb_t cb,
                      void *user)
{
    lv_obj_t *b = lv_button_create(parent);
    lv_obj_remove_style_all(b);
    lv_obj_set_size(b, w, h);
    lv_obj_set_style_radius(b, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(b, color, 0);
    lv_obj_set_style_bg_color(b, lv_color_lighten(color, 60), LV_STATE_PRESSED);
    lv_obj_set_style_bg_color(b, COL_PANEL2, LV_STATE_DISABLED);
    lv_obj_remove_flag(b, LV_OBJ_FLAG_SCROLL_ON_FOCUS);
    lv_obj_t *l = ui_label(b, &font_edith_m, lv_color_luminance(color) > 90 ? COL_INK : COL_TEXT, text);
    lv_obj_center(l);
    lv_obj_add_event_cb(b, press_fx_cb, LV_EVENT_CLICKED, NULL);
    if (cb) lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, user);
    return b;
}

/* ---- lists ---------------------------------------------------------------------------------------- */
#define LIST_TOP 78

lv_obj_t *ui_list(lv_obj_t *scr)
{
    lv_obj_t *col = lv_obj_create(scr);
    lv_obj_remove_style_all(col);
    lv_obj_set_size(col, 352, UI_H - LIST_TOP);
    lv_obj_align(col, LV_ALIGN_TOP_MID, 0, LIST_TOP);
    lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(col, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(col, 8, 0);
    lv_obj_set_style_pad_bottom(col, 120, 0);   /* the last row can be scrolled out of the narrow bottom */
    lv_obj_set_scrollbar_mode(col, LV_SCROLLBAR_MODE_OFF);
    lv_obj_set_scroll_dir(col, LV_DIR_VER);
    return col;
}

lv_obj_t *ui_list_row(lv_obj_t *list, const char *icon, lv_color_t color, const char *title, const char *value,
                      lv_event_cb_t cb, void *user)
{
    lv_obj_t *r = lv_obj_create(list);
    lv_obj_remove_style_all(r);
    lv_obj_set_size(r, 350, 68);
    lv_obj_set_style_bg_color(r, COL_PANEL, 0);
    lv_obj_set_style_bg_opa(r, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(r, 34, 0);
    ui_edge(r);
    lv_obj_remove_flag(r, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_t *c = lv_obj_create(r);
    lv_obj_remove_style_all(c);
    lv_obj_set_size(c, 52, 52);
    lv_obj_set_style_radius(c, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(c, ui_tint(color), 0);
    lv_obj_set_style_bg_opa(c, LV_OPA_COVER, 0);
    lv_obj_remove_flag(c, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_align(c, LV_ALIGN_LEFT_MID, 8, 0);
    lv_obj_center(ui_label(c, &font_edith_m, color, icon));
    lv_obj_t *t = ui_label(r, &font_edith_m, COL_TEXT, title);
    lv_obj_align(t, LV_ALIGN_LEFT_MID, 74, 0);
    lv_obj_t *v = ui_label(r, &font_edith_s, COL_MUTED, value ? value : "");
    lv_obj_align(v, LV_ALIGN_RIGHT_MID, -22, 0);
    if (cb) {
        lv_obj_add_flag(r, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_bg_color(r, COL_PANEL2, LV_STATE_PRESSED);
        lv_obj_add_event_cb(r, press_fx_cb, LV_EVENT_CLICKED, NULL);
        lv_obj_add_event_cb(r, cb, LV_EVENT_CLICKED, user);
    } else {
        lv_obj_remove_flag(r, LV_OBJ_FLAG_CLICKABLE);
    }
    return r;
}

void ui_row_set_value(lv_obj_t *row, const char *value) { ui_set_text(lv_obj_get_child(row, 2), value); }

lv_obj_t *ui_list_section(lv_obj_t *list, const char *title)
{
    lv_obj_t *l = ui_label(list, &font_edith_s, COL_MUTED, title);
    lv_obj_set_width(l, 300);
    lv_obj_set_style_margin_top(l, lv_obj_get_index(l) ? 14 : 0, 0);
    return l;
}

void ui_sfx(sfx_id_t sfx)
{
    if (sfx == SFX_NONE || !app()->set.sound) return;
    if (app()->set.quiet_night) {
        int m = app_local_minutes();
        if ((m >= 22 * 60 || m < 7 * 60) && sfx != SFX_ALARM && sfx != SFX_TAP) return;
    }
    hal_sfx(sfx);
}

/* ---- screen power ------------------------------------------------------------------------------- */
bool ui_screen_on(void) { return s_screen_on; }

void ui_activity(void) { s_last_activity = hal_millis(); }

bool ui_touching(void) { return lv_display_get_inactive_time(NULL) < 700; }

/* The night clock: on the charger the screen shows a dim time instead of going dark. No names, no
 * events: anyone in the room can see it. It moves a little every minute so no pixel wears out. */
#define DOCK_BRIGHTNESS 6
static lv_obj_t *s_dock, *s_dock_clock, *s_dock_sub;
static int s_dock_min = -1;
static bool s_want_dark;          /* "good night" or the power key: stay dark even on the charger */

bool ui_docked(void) { return s_dock != NULL; }

static void dock_update(void)
{
    struct tm tm;
    hal_local_time(&tm);
    const int m = tm.tm_hour * 60 + tm.tm_min;
    if (!s_dock || m == s_dock_min) return;
    s_dock_min = m;
    lv_label_set_text_fmt(s_dock_clock, "%02d:%02d", tm.tm_hour, tm.tm_min);
    const settings_t *s = &app()->set;
    char al[32] = "";
    if (s->alarm_on) snprintf(al, sizeof(al), "  " ICON_BELL " %02d:%02d", s->alarm_h, s->alarm_m);
    lv_label_set_text_fmt(s_dock_sub, ICON_CHARGE " %d%%%s", hal_battery_percent() < 0 ? 0 : hal_battery_percent(), al);
    lv_obj_align(s_dock_clock, LV_ALIGN_CENTER, (m * 7) % 41 - 20, (m * 5) % 61 - 50);
    lv_obj_align_to(s_dock_sub, s_dock_clock, LV_ALIGN_OUT_BOTTOM_MID, 0, 8);
}

static void dock_show(bool on)
{
    if (!on) {
        if (s_dock) lv_obj_delete(s_dock);
        s_dock = NULL;
        return;
    }
    if (s_dock) return;
    s_dock = lv_obj_create(lv_layer_sys());
    lv_obj_remove_style_all(s_dock);
    lv_obj_set_size(s_dock, UI_W, UI_H);
    lv_obj_set_style_bg_color(s_dock, lv_color_black(), 0);   /* unlit in every style */
    lv_obj_set_style_bg_opa(s_dock, LV_OPA_COVER, 0);
    lv_obj_add_flag(s_dock, LV_OBJ_FLAG_CLICKABLE);
    s_dock_clock = ui_label(s_dock, &font_edith_clock, COL_ACCENT, "");
    s_dock_sub = ui_label(s_dock, &font_edith_s, COL_MUTED, "");
    s_dock_min = -1;
    dock_update();
}

void ui_wake_screen(void)
{
    ui_activity();
    if (s_screen_on) return;
    s_screen_on = true;
    s_want_dark = false;
    dock_show(false);
    if (g_face) face_set_paused(g_face, false);
    hal_set_brightness(app()->set.brightness);
}

void ui_screen_off(void)
{
    s_want_dark = true;
    dock_show(false);
    if (s_screen_on && g_face) face_set_paused(g_face, true);
    s_screen_on = false;
    hal_set_brightness(0);
}

void ui_idle(void)
{
    if (!app()->set.dock_clock || !hal_charging()) {
        ui_screen_off();
        s_want_dark = false;   /* put on the charger later: the clock comes up */
        return;
    }
    if (s_screen_on && g_face) face_set_paused(g_face, true);
    s_screen_on = false;
    dock_show(true);
    hal_set_brightness(DOCK_BRIGHTNESS);
}

static void drag_watch(lv_indev_t *in, lv_obj_t *on);
static void indev_cb(lv_event_t *e)
{
    lv_indev_t *in = lv_event_get_target(e);
    if (!s_screen_on) {
        ui_wake_screen();
        lv_indev_wait_release(in);       /* the waking touch does nothing else */
        return;
    }
    ui_activity();
    drag_watch(in, lv_event_get_param(e));
}

/* ---- bubble / toast ----------------------------------------------------------------------------- */
static void bubble_hide_cb(lv_timer_t *t)
{
    (void)t;
    lv_obj_add_flag(s_bubble, LV_OBJ_FLAG_HIDDEN);
    page_home_bubble(0);
    s_bubble_timer = NULL;
}

static bool home_visible(void) { return s_sub == NULL && s_page == PAGE_HOME; }

static void bubble_hide(void)
{
    lv_obj_add_flag(s_bubble, LV_OBJ_FLAG_HIDDEN);
    page_home_bubble(0);
    if (s_bubble_timer) lv_timer_delete(s_bubble_timer);
    s_bubble_timer = NULL;
}

/* Gone too soon? A tap keeps the words on a page of their own. */
static void bubble_cb(lv_event_t *e)
{
    (void)e;
    ui_read("", lv_label_get_text(s_bubble_lbl));
    bubble_hide();
}

static char s_said[160];

const char *ui_said(void) { return s_said; }

void ui_say(const char *text, uint32_t ms)
{
    if (!text || !text[0]) return;
    snprintf(s_said, sizeof(s_said), "%s", text);
    if (!home_visible()) {
        ui_toast(text);
        return;
    }
    if (ms == 0) {
        size_t n = strlen(text);
        ms = (uint32_t)(1800 + n * 40);
        if (ms > 7000) ms = 7000;
    }
    lv_label_set_text(s_bubble_lbl, text);
    lv_obj_remove_flag(s_bubble, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(s_bubble);
    lv_obj_update_layout(s_bubble);
    page_home_bubble(lv_obj_get_height(s_bubble));
    if (s_bubble_timer) lv_timer_delete(s_bubble_timer);
    s_bubble_timer = lv_timer_create(bubble_hide_cb, ms, NULL);
    lv_timer_set_repeat_count(s_bubble_timer, 1);
}

static void toast_del_cb(lv_timer_t *t)
{
    (void)t;
    s_toast_timer = NULL;   /* one-shot: LVGL frees the timer after this call */
    if (s_toast) lv_obj_delete(s_toast);
    s_toast = NULL;
}

void ui_toast(const char *text)
{
    /* replace the toast and its timer together, so an old timer never deletes a freed toast */
    if (s_toast_timer) lv_timer_delete(s_toast_timer);
    s_toast_timer = NULL;
    if (s_toast) lv_obj_delete(s_toast);
    s_toast = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(s_toast);
    lv_obj_set_size(s_toast, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_style_bg_opa(s_toast, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(s_toast, COL_PANEL2, 0);
    lv_obj_set_style_radius(s_toast, 22, 0);
    lv_obj_set_style_pad_hor(s_toast, 18, 0);
    lv_obj_set_style_pad_ver(s_toast, 8, 0);
    lv_obj_set_style_max_width(s_toast, 320, 0);
    lv_obj_remove_flag(s_toast, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_t *l = ui_label(s_toast, &font_edith_s, COL_TEXT, text);
    lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_style_max_width(l, 284, 0);
    lv_obj_set_width(l, LV_SIZE_CONTENT);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(l);
    lv_obj_set_style_min_height(s_toast, 54, 0);   /* covers the line under Edith, not half of it */
    lv_obj_align(s_toast, LV_ALIGN_BOTTOM_MID, 0, -46);
    uint32_t ms = (uint32_t)(1600 + strlen(text) * 35);
    s_toast_timer = lv_timer_create(toast_del_cb, ms > 5000 ? 5000 : ms, NULL);
    lv_timer_set_repeat_count(s_toast_timer, 1);
}

/* ---- reactions ---------------------------------------------------------------------------------- */
void ui_react(pet_face_t face, uint32_t ms, sfx_id_t sfx)
{
    if (g_face) face_react(g_face, face, ms);
    ui_sfx(sfx);
}

void ui_burst(face_fx_t fx, int count)
{
    if (g_face) face_burst(g_face, fx, count);
}

void ui_set_talking(bool on)
{
    if (g_face) face_set_talking(g_face, on);
}

/* listening/thinking visuals live on the home page */
void page_home_set_listening(bool on);
void page_home_set_thinking(bool on);

void ui_home_light(lv_color_t color)
{
    const uint32_t c = lv_color_to_u32(color);
    if (c == s_glow_color || !s_glow) return;
    s_glow_color = c;
    ui_glow_set(s_glow, color, 45);
}

void ui_set_listening(bool on)
{
    if (g_face) face_set_listening(g_face, on);
    page_home_set_listening(on);
}

void ui_set_thinking(bool on)
{
    if (on) bubble_hide();       /* her face says it: she looks it up */
    if (g_face) face_set_mode(g_face, on ? FACE_THINKING : FACE_PLAIN);
    page_home_set_thinking(on);
}

/* ---- alarm overlay ------------------------------------------------------------------------------ */
static void alarm_dismiss_cb(lv_event_t *e)
{
    (void)e;
    app_alarm_dismiss();
}

void ui_alarm_overlay(bool show, const char *title, const char *subtitle)
{
    if (!show) {
        if (s_alarm) lv_obj_delete(s_alarm);
        s_alarm = NULL;
        return;
    }
    if (s_alarm) return;
    ui_go_home();
    s_alarm = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(s_alarm);
    lv_obj_set_size(s_alarm, UI_W, UI_H);
    lv_obj_set_style_bg_color(s_alarm, COL_BG, 0);
    lv_obj_set_style_bg_opa(s_alarm, LV_OPA_COVER, 0);
    lv_obj_add_flag(s_alarm, LV_OBJ_FLAG_CLICKABLE);
    ui_glow(s_alarm, COL_COIN, 90, true);
    ui_ring_spin(ui_ring(s_alarm, COL_COIN));

    struct tm tm;
    hal_local_time(&tm);
    char buf[8];
    snprintf(buf, sizeof(buf), "%02d:%02d", tm.tm_hour, tm.tm_min);
    lv_obj_t *icon = ui_label(s_alarm, &font_edith_l, COL_COIN, ICON_BELL);
    lv_obj_align(icon, LV_ALIGN_TOP_MID, 0, 56);
    lv_obj_t *clock = ui_label(s_alarm, &font_edith_xl, COL_TEXT, buf);
    lv_obj_align(clock, LV_ALIGN_TOP_MID, 0, 100);
    lv_obj_t *t = ui_label(s_alarm, &font_edith_l, COL_ACCENT, title);
    lv_obj_align(t, LV_ALIGN_TOP_MID, 0, 190);
    lv_obj_t *s = ui_label(s_alarm, &font_edith_m, COL_TEXT, subtitle);
    lv_obj_set_width(s, 320);
    lv_obj_set_style_text_align(s, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(s, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_align(s, LV_ALIGN_TOP_MID, 0, 238);
    lv_obj_t *b = ui_pill_btn(s_alarm, 220, 64, COL_ACCENT, ICON_OK "  Тұрдым!", alarm_dismiss_cb, NULL);
    lv_obj_align(b, LV_ALIGN_BOTTOM_MID, 0, -70);
    lv_obj_t *h = ui_label(s_alarm, &font_edith_s, COL_MUTED, "немесе шайқа");
    lv_obj_align(h, LV_ALIGN_BOTTOM_MID, 0, -40);
}

/* ---- pages -------------------------------------------------------------------------------------- */
static void update_dots(void)
{
    for (int i = 0; i < PAGE_COUNT; i++) {
        const bool on = i == (int)s_page;
        lv_obj_set_size(s_dots[i], on ? 20 : 8, 8);
        lv_obj_set_style_bg_color(s_dots[i], on ? COL_TEXT : lv_color_lighten(lv_color_hex(ui_pal->track), 40), 0);
    }
}

static void page_show(ui_page_t page)
{
    if (page != PAGE_HOME) bubble_hide();
    s_page = page;
    for (int i = 0; i < PAGE_COUNT; i++) lv_obj_set_flag(s_pages[i], LV_OBJ_FLAG_HIDDEN, i != (int)page);
    update_dots();
    ui_refresh();
}

/* The picture of another page, with the light behind it; nothing on the screen changes. */
static bool page_take(ui_page_t page)
{
    lv_display_t *d = lv_obj_get_display(s_main);
    const bool dots = !lv_obj_has_flag(s_dot_row, LV_OBJ_FLAG_HIDDEN);
    lv_display_enable_invalidation(d, false);
    lv_obj_add_flag(s_pages[s_page], LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(s_dot_row, LV_OBJ_FLAG_HIDDEN);
    lv_obj_remove_flag(s_pages[page], LV_OBJ_FLAG_HIDDEN);
    const bool ok = slide_take(s_main);
    lv_obj_add_flag(s_pages[page], LV_OBJ_FLAG_HIDDEN);
    lv_obj_remove_flag(s_pages[s_page], LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_flag(s_dot_row, LV_OBJ_FLAG_HIDDEN, !dots);
    lv_obj_update_layout(s_main);
    lv_display_enable_invalidation(d, true);
    return ok;
}

static void face_still(bool on)
{
    if (g_face) face_set_paused(g_face, on || !s_screen_on);
}

static void page_arrived(void)
{
    face_still(false);
    page_show(s_page_next);
}

static void page_stays(void) { face_still(false); }

static void page_put(int32_t away)
{
    slide_put(s_main, s_page_next > s_page ? SLIDE_RIGHT : SLIDE_LEFT, away);
    lv_obj_move_foreground(s_dot_row);
}

void ui_go_page(ui_page_t page, bool anim)
{
    if (page >= PAGE_COUNT) return;
    slide_finish();
    if (page == s_page) return;
    s_page_next = page;
    if (!anim || s_sub || !s_screen_on || !page_take(page)) {
        page_show(page);
        return;
    }
    face_still(true);
    page_put(UI_W);
    slide_run(true, 280, page_arrived);
}

/* A finger that moves sideways pulls the next page in; the page follows it and, let go, settles. LVGL's own
 * scrolling would draw both pages again for every step. */
#define DRAG_MS    8
#define DRAG_START 14
static struct {
    lv_indev_t *in;
    lv_timer_t *timer;
    lv_point_t from;
    int32_t dx;
    uint32_t at;
    float speed;                  /* px per ms */
    bool on;
} P;

static void drag_stop(void)
{
    P.on = false;
    lv_timer_pause(P.timer);
}

static void drag_cb(lv_timer_t *t)
{
    (void)t;
    lv_point_t p;
    lv_indev_get_point(P.in, &p);
    const bool down = lv_indev_get_state(P.in) == LV_INDEV_STATE_PRESSED;
    const int32_t dx = p.x - P.from.x, dy = p.y - P.from.y;
    if (!P.on) {
        if (!down || s_sub || slide_busy() || !s_screen_on || lv_indev_get_scroll_obj(P.in) || LV_ABS(dy) > 30) {
            drag_stop();
            return;
        }
        if (LV_ABS(dx) < DRAG_START || LV_ABS(dx) * 4 < LV_ABS(dy) * 5) return;
        const int next = (int)s_page + (dx < 0 ? 1 : -1);
        if (next < 0 || next >= PAGE_COUNT || !page_take((ui_page_t)next)) {
            drag_stop();
            return;
        }
        bubble_hide();
        lv_indev_wait_release(P.in);          /* no click and no gesture any more */
        s_page_next = (ui_page_t)next;
        P.on = true;
        P.dx = dx;
        P.at = lv_tick_get();
        P.speed = 0;
        face_still(true);
        page_put(UI_W - LV_ABS(dx));
        return;
    }
    if (!slide_busy()) {                      /* something else has changed the screen meanwhile */
        drag_stop();
        return;
    }
    const int32_t in = s_page_next > s_page ? -dx : dx;      /* how far it has been pulled in */
    if (down) {
        const uint32_t ms = lv_tick_elaps(P.at);
        if (ms >= 16) {
            const float v = (float)(dx - P.dx) / (float)ms;
            P.speed += (v - P.speed) * 0.5f;
            P.dx = dx;
            P.at = lv_tick_get();
        }
        page_put(UI_W - LV_CLAMP(0, in, UI_W));
        ui_activity();
        return;
    }
    const float v = s_page_next > s_page ? -P.speed : P.speed;
    const bool go = v > 0.25f || (in > UI_W / 3 && v > -0.25f);
    drag_stop();
    const int32_t rest = go ? UI_W - in : in;
    slide_run(go, (uint32_t)(130 + 170 * LV_CLAMP(0, rest, UI_W) / UI_W), go ? page_arrived : page_stays);
}

/* The start of every touch: may it become a drag? Not on what a finger holds or moves itself. */
static void drag_watch(lv_indev_t *in, lv_obj_t *on)
{
    if (s_sub || slide_busy() || lv_screen_active() != s_main) return;
    if (on != s_bubble && lv_obj_get_screen(on) != s_main) return;
    for (lv_obj_t *o = on; o && o != s_main && o != s_bubble; o = lv_obj_get_parent(o))
        if (!lv_obj_has_flag(o, LV_OBJ_FLAG_SCROLL_CHAIN_HOR)) return;
    P.in = in;
    P.on = false;
    lv_indev_get_point(in, &P.from);
    lv_timer_resume(P.timer);
}

void ui_dots_show(bool on)
{
    if (s_dot_row) lv_obj_set_flag(s_dot_row, LV_OBJ_FLAG_HIDDEN, !on);
}

void ui_go_home(void)
{
    if (s_sub) ui_close_sub_screen();
    ui_go_page(PAGE_HOME, false);
}

/* ---- sub screens -------------------------------------------------------------------------------- */
static slide_side_t side_of(ui_from_t from)
{
    return from == UI_FROM_TOP ? SLIDE_TOP : from == UI_FROM_BOTTOM ? SLIDE_BOTTOM : SLIDE_RIGHT;
}

static void show_wanted(void)
{
    lv_obj_t *want = s_sub ? s_sub : s_main;
    if (lv_screen_active() != want) lv_screen_load(want);
    face_still(false);
    if (s_closed) lv_timer_resume(s_screens_timer);
}

/* Runs right after a screen was opened or closed, when it has got everything that belongs on it: draws it once
 * and moves the picture. A closed screen is deleted here, never inside an event of its own button. */
static void screens_cb(lv_timer_t *t)
{
    lv_timer_pause(t);
    slide_finish();
    lv_obj_t *want = s_sub ? s_sub : s_main, *old = lv_screen_active();
    if (old != want) {
        const bool move = s_screen_on && !s_jump;
        if (move && s_sub && slide_take(want)) {
            face_still(true);
            slide_put(old, side_of(s_sub_from), UI_W);
            slide_run(true, 260, show_wanted);
        } else if (move && !s_sub && slide_take(old)) {
            lv_screen_load(want);
            face_still(true);
            slide_put(want, side_of(s_sub_from), 0);
            slide_run(false, 260, show_wanted);
        } else {
            lv_screen_load(want);
        }
    }
    s_jump = false;

    lv_obj_t *keep = NULL;
    for (lv_obj_t *o = s_closed, *next; o; o = next) {
        next = lv_obj_get_user_data(o);
        if (o == lv_screen_active()) {     /* another screen is just moving over it: later */
            lv_obj_set_user_data(o, keep);
            keep = o;
        } else {
            lv_obj_delete(o);
        }
    }
    s_closed = keep;
}

static void close_later(lv_obj_t *scr)
{
    lv_obj_set_user_data(scr, s_closed);
    s_closed = scr;
    lv_timer_resume(s_screens_timer);
}

static void back_cb(lv_event_t *e)
{
    (void)e;
    ui_close_sub_screen();
}

static void sub_gesture_cb(lv_event_t *e)
{
    (void)e;
    lv_dir_t d = lv_indev_get_gesture_dir(lv_indev_active());
    /* back the way it came: right for tools, up for the quick panel, down for the app list */
    if (d == LV_DIR_RIGHT || (s_sub_from == UI_FROM_TOP && d == LV_DIR_TOP) ||
        (s_sub_from == UI_FROM_BOTTOM && d == LV_DIR_BOTTOM)) {
        lv_indev_wait_release(lv_indev_active());
        ui_close_sub_screen();
    }
}

lv_obj_t *ui_sub_screen_from(const char *title, lv_color_t accent, ui_from_t from)
{
    if (s_sub) close_later(s_sub);
    lv_obj_t *scr = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(scr, COL_BG, 0);
    ui_sky_behind(scr);
    lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(scr, sub_gesture_cb, LV_EVENT_GESTURE, NULL);

    if (title && title[0]) {
        /* the whole title is the back button: easy to hit, and always in the same place */
        lv_obj_t *h = lv_button_create(scr);
        lv_obj_remove_style_all(h);
        lv_obj_set_size(h, LV_SIZE_CONTENT, 48);
        lv_obj_set_style_radius(h, 24, 0);
        lv_obj_set_style_pad_hor(h, 18, 0);
        lv_obj_set_style_bg_color(h, COL_PANEL2, LV_STATE_PRESSED);
        lv_obj_set_style_bg_color(h, COL_BG, 0);
        lv_obj_set_style_bg_opa(h, ui_space() ? LV_OPA_TRANSP : LV_OPA_COVER, 0);
        lv_obj_set_style_bg_opa(h, LV_OPA_COVER, LV_STATE_PRESSED);
        lv_obj_set_ext_click_area(h, 14);
        lv_obj_t *t = ui_label(h, &font_edith_m, accent, "");
        lv_label_set_text_fmt(t, ICON_LEFT "  %s", title);
        lv_label_set_long_mode(t, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_style_max_width(t, 236, 0);
        lv_obj_set_height(t, lv_font_get_line_height(&font_edith_m));
        lv_obj_align(t, LV_ALIGN_LEFT_MID, 0, 0);
        lv_obj_align(h, LV_ALIGN_TOP_MID, 0, 22);
        lv_obj_add_event_cb(h, press_fx_cb, LV_EVENT_CLICKED, NULL);
        lv_obj_add_event_cb(h, back_cb, LV_EVENT_CLICKED, NULL);
    }
    if (from == UI_FROM_TOP) {
        lv_obj_t *back = ui_round_btn(scr, 52, COL_MUTED, ICON_UP, NULL, back_cb, NULL);
        lv_obj_align(back, LV_ALIGN_BOTTOM_MID, 0, -8);
    }
    hal_breadcrumb(title && title[0] ? title : "quick");

    s_sub = scr;
    s_sub_from = from;
    bubble_hide();
    lv_timer_resume(s_screens_timer);
    return scr;
}

lv_obj_t *ui_sub_screen(const char *title, lv_color_t accent) { return ui_sub_screen_from(title, accent, UI_FROM_RIGHT); }

void ui_close_sub_screen(void)
{
    if (!s_sub) return;
    lv_obj_t *old = s_sub;
    s_sub = NULL;
    hal_breadcrumb("home");
    close_later(old);
    ui_refresh();
}

lv_obj_t *ui_sub_active(void) { return s_sub; }

/* Swipe down on the main pages: quick panel; swipe up: every tool. */
void ui_vgesture_cb(lv_event_t *e)
{
    (void)e;
    if (s_sub || slide_busy() || lv_screen_active() != s_main) return;
    lv_dir_t d = lv_indev_get_gesture_dir(lv_indev_active());
    if (d != LV_DIR_BOTTOM && d != LV_DIR_TOP) return;
    lv_indev_wait_release(lv_indev_active());   /* no click on whatever was under the finger */
    if (d == LV_DIR_BOTTOM) ui_open_quick();
    else ui_open_apps();
}

/* ---- refresh -------------------------------------------------------------------------------------- */
void ui_refresh(void)
{
    page_home_refresh();
    page_today_refresh();
    page_phone_refresh();
}

void ui_tick_1s(void)
{
    uint8_t off = app()->set.screen_off_s;
    bool busy = app()->alarm_ringing || app()->listening || app()->thinking || (hal_audio_busy() && !app()->phone.singing) ||
                app()->phone.call_active || app()->phone.finding || (app()->phone.nav_on && ui_nav_open());
    if (off && s_screen_on && !busy && hal_millis() - s_last_activity > (uint32_t)off * 1000u) ui_idle();
    if (s_screen_on) {
        page_home_tick();
        helper_tick();
        ui_dial_tick();
        return;
    }
    const bool dock = app()->set.dock_clock && hal_charging() && !s_want_dark;
    if (dock != ui_docked()) ui_idle();   /* put on or taken off the charger */
    dock_update();
}

/* ---- frame rate ------------------------------------------------------------------------------------ */
/* Frames rendered per second during the last second in which something moved (>= 5 frames), so the
 * value still means "how smooth is the face" when read from a still settings screen. */
static uint32_t s_frames, s_fps_t0;
static int s_fps;

static void render_ready_cb(lv_event_t *e)
{
    (void)e;
    s_frames++;
    uint32_t now = lv_tick_get();
    uint32_t el = now - s_fps_t0;
    if (el >= 1000) {
        if (s_frames >= 5) s_fps = (int)(s_frames * 1000 / el);
        s_frames = 0;
        s_fps_t0 = now;
    }
}

int ui_fps(void) { return s_fps; }

/* ---- init ----------------------------------------------------------------------------------------- */
/* The pages, the light behind them and the dots, in the current style. */
static void build_main(void)
{
    s_glow_color = UINT32_MAX;
    s_main = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(s_main, COL_BG, 0);
    lv_obj_remove_flag(s_main, LV_OBJ_FLAG_SCROLLABLE);

    s_glow = ui_glow(s_main, COL_ACCENT, 0, true);
    for (int i = 0; i < PAGE_COUNT; i++) {
        s_pages[i] = lv_obj_create(s_main);
        lv_obj_remove_style_all(s_pages[i]);
        lv_obj_set_size(s_pages[i], UI_W, UI_H);
        lv_obj_remove_flag(s_pages[i], LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_flag(s_pages[i], LV_OBJ_FLAG_HIDDEN, i != PAGE_HOME);
    }
    s_page = PAGE_HOME;
    page_home_create(s_pages[PAGE_HOME]);
    page_today_create(s_pages[PAGE_TODAY]);
    page_phone_create(s_pages[PAGE_PHONE]);
    /* a gesture goes to the first parent without GESTURE_BUBBLE: from the pages, that is the screen */
    lv_obj_add_event_cb(s_main, ui_vgesture_cb, LV_EVENT_GESTURE, NULL);

    /* page dots */
    lv_obj_t *dots = lv_obj_create(s_main);
    lv_obj_remove_style_all(dots);
    lv_obj_set_size(dots, 120, 12);
    lv_obj_align(dots, LV_ALIGN_BOTTOM_MID, 0, -25);
    s_dot_row = dots;
    lv_obj_set_flex_flow(dots, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(dots, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(dots, 6, 0);
    lv_obj_remove_flag(dots, LV_OBJ_FLAG_CLICKABLE);
    for (int i = 0; i < PAGE_COUNT; i++) {
        s_dots[i] = lv_obj_create(dots);
        lv_obj_remove_style_all(s_dots[i]);
        lv_obj_set_style_radius(s_dots[i], 4, 0);
        lv_obj_set_style_bg_opa(s_dots[i], LV_OPA_COVER, 0);
    }
    update_dots();
}

void ui_restyle(ui_theme_t t)
{
    lv_obj_t *old = s_main;
    slide_finish();
    bubble_hide();
    ui_theme_set(t);
    build_main();
    page_home_set_listening(app()->listening);
    page_home_set_thinking(app()->thinking);
    ui_refresh();
    if (s_sub) {
        ui_close_sub_screen();      /* slides away and shows the new home */
    } else {
        s_jump = true;
    }
    close_later(old);
}

void ui_init(void)
{
    lv_display_t *disp = lv_display_get_default();
    s_fps_t0 = lv_tick_get();
    lv_display_add_event_cb(disp, render_ready_cb, LV_EVENT_RENDER_READY, NULL);
    lv_theme_t *th = lv_theme_default_init(disp, COL_ACCENT, COL_AI, true, &font_edith_m);
    lv_display_set_theme(disp, th);
    ui_theme_set((ui_theme_t)app()->set.theme);
    build_main();

    /* speech bubble (top layer so it shows on every page) */
    s_bubble = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(s_bubble);
    lv_obj_set_size(s_bubble, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_style_max_width(s_bubble, 326, 0);
    lv_obj_set_style_bg_color(s_bubble, COL_TEXT, 0);
    lv_obj_set_style_bg_opa(s_bubble, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(s_bubble, 24, 0);
    lv_obj_set_style_pad_hor(s_bubble, 18, 0);
    lv_obj_set_style_pad_ver(s_bubble, 10, 0);
    lv_obj_add_flag(s_bubble, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(s_bubble, bubble_cb, LV_EVENT_SHORT_CLICKED, NULL);
    s_bubble_lbl = ui_label(s_bubble, &font_edith_m, COL_INK, "");
    lv_label_set_long_mode(s_bubble_lbl, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_style_max_width(s_bubble_lbl, 290, 0);
    lv_obj_set_width(s_bubble_lbl, LV_SIZE_CONTENT);
    lv_obj_set_style_text_align(s_bubble_lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(s_bubble, LV_ALIGN_BOTTOM_MID, 0, -62);
    lv_obj_add_flag(s_bubble, LV_OBJ_FLAG_HIDDEN);

    lv_indev_t *in = lv_indev_get_next(NULL);
    while (in) {
        if (lv_indev_get_type(in) == LV_INDEV_TYPE_POINTER) lv_indev_add_event_cb(in, indev_cb, LV_EVENT_PRESSED, NULL);
        in = lv_indev_get_next(in);
    }

    lv_screen_load(s_main);
    s_screens_timer = lv_timer_create(screens_cb, 1, NULL);
    lv_timer_pause(s_screens_timer);
    P.timer = lv_timer_create(drag_cb, DRAG_MS, NULL);
    lv_timer_pause(P.timer);
    ui_activity();
}
