// SPDX-License-Identifier: MIT
// Screens, theme and shared widgets. Everything runs in the LVGL task.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "face.h"
#include "lvgl.h"
#include "notif.h"
#include "sfx.h"

#ifdef __cplusplus
extern "C" {
#endif

LV_FONT_DECLARE(font_bota_18)
LV_FONT_DECLARE(font_bota_24)
LV_FONT_DECLARE(font_bota_32)
LV_FONT_DECLARE(font_bota_72)

#define UI_W 466
#define UI_H 466

/* Palette */
#define COL_BG        lv_color_hex(0x000000)
#define COL_PANEL     lv_color_hex(0x17141F)
#define COL_PANEL2    lv_color_hex(0x221D2E)
#define COL_TEXT      lv_color_hex(0xF4EFFA)
#define COL_MUTED     lv_color_hex(0x9A90AE)
#define COL_ACCENT    lv_color_hex(0xFFB65C)
#define COL_FOOD      lv_color_hex(0xFF9F43)
#define COL_FUN       lv_color_hex(0xFECA57)
#define COL_ENERGY    lv_color_hex(0x54A0FF)
#define COL_CLEAN     lv_color_hex(0x1DD1A1)
#define COL_HEALTH    lv_color_hex(0xFF6B81)
#define COL_LOVE      lv_color_hex(0xFF7EB6)
#define COL_COIN      lv_color_hex(0xFFD54A)
#define COL_GOOD      lv_color_hex(0x2ED573)
#define COL_BAD       lv_color_hex(0xFF4757)
#define COL_AI        lv_color_hex(0x8C7CFF)

typedef enum { PAGE_STATS = 0, PAGE_HOME, PAGE_CARE, PAGE_PLAY, PAGE_HELPER, PAGE_PHONE, PAGE_COUNT } ui_page_t;

void ui_init(void);
void ui_refresh(void);                           /* pet/settings changed: update all visible values */
void ui_tick_1s(void);                           /* clock, timers */

/* Bota speaks: subtitle bubble on the home page for ms (0 = default by length). */
void ui_say(const char *text, uint32_t ms);
const char *ui_said(void);                       /* the last text given to ui_say() ("" before any) */
void ui_react(pet_face_t face, uint32_t ms, sfx_id_t sfx);
void ui_burst(face_fx_t fx, int count);
void ui_sfx(sfx_id_t sfx);                       /* respects mute and quiet hours */

void ui_wake_screen(void);
int ui_fps(void);           /* frames per second of the last busy second (0 until measured) */
void ui_screen_off(void);   /* dim to black and pause the face; the next touch or key wakes it */
void ui_activity(void);                          /* resets the screen-off countdown */
bool ui_screen_on(void);
bool ui_touching(void);    /* a finger is on the screen, or was in the last 0.7 s (a swipe settling) */
void ui_go_page(ui_page_t page, bool anim);
void ui_go_home(void);

void ui_alarm_overlay(bool show, const char *title, const char *subtitle);
void ui_set_listening(bool on);
void ui_set_thinking(bool on);
void ui_set_talking(bool on);
lv_obj_t *ui_face(void);

/* Shared widget helpers for the pages. */
lv_obj_t *ui_page_root(lv_obj_t *parent);                       /* full round page container */
lv_obj_t *ui_label(lv_obj_t *parent, const lv_font_t *font, lv_color_t color, const char *text);
lv_obj_t *ui_round_btn(lv_obj_t *parent, int32_t size, lv_color_t color, const char *icon,
                       const char *caption, lv_event_cb_t cb, void *user);
lv_obj_t *ui_pill_btn(lv_obj_t *parent, int32_t w, int32_t h, lv_color_t color, const char *text,
                      lv_event_cb_t cb, void *user);
typedef enum { UI_FROM_RIGHT = 0, UI_FROM_TOP, UI_FROM_BOTTOM } ui_from_t;
lv_obj_t *ui_sub_screen(const char *title, lv_color_t accent); /* new screen with back button */
lv_obj_t *ui_sub_screen_from(const char *title, lv_color_t accent, ui_from_t from);
lv_obj_t *ui_sub_active(void);                                  /* the open sub screen or NULL */
void      ui_vgesture_cb(lv_event_t *e);   /* swipe down: quick panel, up: all tools (main pages only) */
void      ui_close_sub_screen(void);
void      ui_toast(const char *text);

/* Pages (ui_pages.c / ui_helper.c / games). */
void page_stats_create(lv_obj_t *tile);
void page_stats_refresh(void);
void page_home_create(lv_obj_t *tile);
void page_home_refresh(void);
void page_home_tick(void);
void page_care_create(lv_obj_t *tile);
void page_care_refresh(void);
void page_play_create(lv_obj_t *tile);
void page_play_refresh(void);
void page_helper_create(lv_obj_t *tile);
void page_helper_tick(void);

void helper_open_timer(void);
void helper_open_pomodoro(void);
void helper_open_alarm(void);
void helper_open_reminders(void);
void helper_open_breath(void);
void helper_open_magic(void);
void helper_open_settings(void);

/* ui_tools.c: quick panel, all tools, stopwatch, calendar, owner card, power. */
void ui_open_quick(void);
void ui_open_apps(void);
void helper_open_stopwatch(void);
void helper_open_calendar(void);
void helper_open_card(void);
void ui_power_off_ask(void);
void ui_restart_ask(void);
lv_obj_t *ui_gadgetbridge_qr(lv_obj_t *parent, int32_t size);       /* where to get Gadgetbridge */
void ui_calendar_changed(void);                  /* the phone sent or removed an event */
lv_obj_t *ui_qr(lv_obj_t *parent, int32_t size, const char *text);   /* QR code on a white tile */

/* Phone (ui_phone.c). */
void page_phone_create(lv_obj_t *tile);
void page_phone_refresh(void);
void ui_phone_changed(void);                     /* phone state, list or music changed */
void ui_phone_notify(const notif_t *n);          /* new notification card */
void ui_phone_notify_gone(int64_t id);           /* removed on the phone: hide its card */
void ui_phone_call(bool show);                   /* incoming call overlay (from app()->phone) */
void ui_phone_find(bool on);                     /* "find my device": tap anywhere to stop */
bool ui_phone_call_visible(void);
void phone_open_music(void);
void phone_open_pairing(void);

void game_catch_open(void);
void game_simon_open(void);
void game_reflex_open(void);

#ifdef __cplusplus
}
#endif
