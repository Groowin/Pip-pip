// SPDX-License-Identifier: MIT
// Screens, theme and shared widgets. Everything runs in the LVGL task.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "calendar.h"
#include "face.h"
#include "lvgl.h"
#include "notif.h"
#include "sfx.h"
#include "ui_theme.h"

#ifdef __cplusplus
extern "C" {
#endif

LV_FONT_DECLARE(font_edith_s)
LV_FONT_DECLARE(font_edith_m)
LV_FONT_DECLARE(font_edith_l)
LV_FONT_DECLARE(font_edith_xl)
LV_FONT_DECLARE(font_edith_clock)
LV_FONT_DECLARE(font_edith_icon)   /* 64 px, the icons of the dial only */

#define UI_W 466
#define UI_H 466

/* Palette: surfaces come from the chosen style (ui_theme.h), and there is one hue per subject. Colour
 * always means the subject (amber = Edith, blue = time and steps, ...), never decoration. */
#define COL_BG        lv_color_hex(ui_pal->bg)
#define COL_PANEL     lv_color_hex(ui_pal->panel)
#define COL_PANEL2    lv_color_hex(ui_pal->panel2)
#define COL_TEXT      lv_color_hex(0xF6F8FB)
#define COL_MUTED     lv_color_hex(ui_pal->muted)
#define COL_INK       lv_color_hex(0x0C0E12)   /* text on a bright button */
#define COL_ACCENT    lv_color_hex(0xFFB454)
#define COL_FOOD      lv_color_hex(0xFFA447)
#define COL_FUN       lv_color_hex(0xFFD15C)
#define COL_ENERGY    lv_color_hex(0x5EB0FF)
#define COL_CLEAN     lv_color_hex(0x3DDCB4)
#define COL_HEALTH    lv_color_hex(0xFF7286)
#define COL_LOVE      lv_color_hex(0xFF8CC0)
#define COL_COIN      lv_color_hex(0xFFD54A)
#define COL_GOOD      lv_color_hex(0x43DB7D)
#define COL_BAD       lv_color_hex(0xFF5563)
#define COL_AI        lv_color_hex(0xA597FF)

/* Four pages, left to right; home is the second one, where Edith starts. */
typedef enum { PAGE_PET = 0, PAGE_HOME, PAGE_TODAY, PAGE_PHONE, PAGE_COUNT } ui_page_t;

void ui_init(void);
void ui_restyle(ui_theme_t t);                   /* another style: builds the main screen again */
void ui_refresh(void);                           /* pet/settings changed: update all visible values */
void ui_tick_1s(void);                           /* clock, timers */

/* Bota speaks: subtitle bubble on the home page for ms (0 = default by length). */
void ui_say(const char *text, uint32_t ms);
const char *ui_said(void);                       /* the last text given to ui_say() ("" before any) */
void ui_read(const char *heard, const char *text);   /* a long answer: a page to scroll */
void ui_react(pet_face_t face, uint32_t ms, sfx_id_t sfx);
void ui_burst(face_fx_t fx, int count);
void ui_sfx(sfx_id_t sfx);                       /* respects mute and quiet hours */

void ui_wake_screen(void);
int ui_fps(void);           /* frames per second of the last busy second (0 until measured) */
void ui_idle(void);         /* nobody touches it: the night clock on the charger, else screen off */
bool ui_docked(void);       /* the dim night clock is showing */
void ui_screen_off(void);   /* dim to black and pause the face; the next touch or key wakes it */
void ui_activity(void);                          /* resets the screen-off countdown */
bool ui_screen_on(void);
bool ui_touching(void);    /* a finger is on the screen, or was in the last 0.7 s (a swipe settling) */
void ui_go_page(ui_page_t page, bool anim);
void ui_go_home(void);
void ui_dots_show(bool on);

void ui_alarm_overlay(bool show, const char *title, const char *subtitle);
void ui_set_listening(bool on);
void ui_set_thinking(bool on);
void ui_set_talking(bool on);
lv_obj_t *ui_face(void);
void ui_home_light(lv_color_t color);             /* glow on the rim of the home page: Edith's colour */

/* Shared widget helpers for the pages. */
lv_obj_t *ui_page_root(lv_obj_t *parent);                       /* full round page container */
lv_obj_t *ui_label(lv_obj_t *parent, const lv_font_t *font, lv_color_t color, const char *text);
void ui_set_text(lv_obj_t *label, const char *text);            /* redraws only when it changed */
lv_color_t ui_tint(lv_color_t c);                               /* dark version of a hue: icon chips, tiles */
/* Vertical list under a sub screen's header, and its rows: icon, name and a value on the right. */
lv_obj_t *ui_list(lv_obj_t *scr);
lv_obj_t *ui_list_row(lv_obj_t *list, const char *icon, lv_color_t color, const char *title, const char *value,
                      lv_event_cb_t cb, void *user);
void      ui_row_set_value(lv_obj_t *row, const char *value);
lv_obj_t *ui_list_section(lv_obj_t *list, const char *title);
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

/* Pages (ui_pages.c / ui_phone.c). */
void page_pet_create(lv_obj_t *tile);
void page_pet_refresh(void);
void page_home_create(lv_obj_t *tile);
void page_home_refresh(void);
void page_home_tick(void);
void page_home_bubble(int32_t height);           /* speech bubble shown (0 = gone): Edith makes room */
void page_today_create(lv_obj_t *tile);
void page_today_refresh(void);
void helper_tick(void);                          /* open timer / pomodoro screen, once a second */

void helper_open_care(void);
void helper_open_games(void);
void helper_open_timer(void);
void helper_open_pomodoro(void);
void helper_open_alarm(void);
void helper_open_reminders(void);
void helper_open_breath(void);
void helper_open_magic(void);
void helper_open_settings(void);
void helper_open_style(void);

/* ui_dial.c: every tool on a dial. */
void ui_open_apps(void);
void ui_dial_tick(void);                         /* once a second: the running tool's time */

/* ui_move.c: tools that feel how Edith is held. */
void helper_open_level(void);                    /* lying: a level; standing: the angle */
void helper_open_reps(void);
bool ui_reps_open(void);                         /* the movement is an exercise, not a cuddle or a shake */

/* ui_nav.c: the next turn, from the phone's map. */
void helper_open_nav(void);
bool ui_nav_open(void);
void ui_nav_changed(void);

/* ui_extra.c: torch, coin and dice, what to say, first-run hints. */
void helper_open_torch(void);
void helper_open_toss(void);
void helper_open_voice_help(void);
void ui_tips_open(void);
void ui_tips_close(void);

/* ui_tools.c: quick panel, stopwatch, calendar, owner card, power. */
void ui_open_quick(void);
void helper_open_stopwatch(void);
void helper_open_calendar(void);
void helper_open_card(void);
void ui_power_off_ask(void);
void ui_restart_ask(void);
lv_obj_t *ui_app_qr(lv_obj_t *parent, int32_t size);       /* where to get Gadgetbridge */
const cal_event_t *ui_next_event(int64_t now);                      /* not ended yet, NULL if none */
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
