// SPDX-License-Identifier: MIT
// App state and logic shared by all screens: who Edith is, settings, helper timers, reminders and the
// AI helper. Every app_* function runs in the LVGL task (on the device: with the display lock held).
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "calendar.h"
#include "gb_proto.h"
#include "motion.h"
#include "notif.h"
#include "pet.h"
#include "profile.h"
#include "stopwatch.h"
#include "wake_gate.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SETTINGS_VERSION 5   /* 3 added wake_word, 4 the fields after it, 5 those from theme on; older saves are converted on load */

typedef struct {
    uint16_t version;
    uint8_t  volume;          /* 0..100 */
    uint8_t  brightness;      /* 10..100 */
    uint8_t  screen_off_s;    /* 0 = never */
    bool     sound;
    int16_t  utc_offset_min;  /* Kazakhstan: +300 */
    bool     alarm_on;
    uint8_t  alarm_h, alarm_m;
    uint8_t  alarm_days;      /* bit 0 = Monday .. bit 6 = Sunday */
    uint8_t  water_min;       /* reminder interval, 0 = off */
    uint8_t  stand_min;       /* 0 = off */
    bool     bedtime_on;
    uint8_t  bed_h, bed_m;
    bool     quiet_night;     /* no chirps 22:00-07:00 (the alarm still rings) */
    bool     ai_on;
    uint16_t step_goal;
    char     owner[24];
    bool     wake_word;       /* listen for "Edith" */
    bool     dock_clock;      /* on the charger: a dim clock instead of a dark screen */
    uint8_t  water_goal;      /* glasses a day */
    bool     tips_seen;       /* the first-run hints were read */
    uint8_t  theme;           /* ui_theme_t */
    uint8_t  name_level;      /* kws_level_t: how easily «Эдит» is heard */
} settings_t;

typedef struct {
    int32_t  day;             /* local day number */
    uint32_t steps;
    uint16_t pomodoros;
    uint16_t water;           /* glasses logged today */
    uint16_t unused;          /* games, up to 2.3 */
} daily_t;

enum { AFTER_DARK = 1, AFTER_RESTART, AFTER_POWER_OFF, AFTER_THEME };
typedef enum { POMO_IDLE = 0, POMO_WORK, POMO_BREAK } pomo_phase_t;

/* Everything the phone told us. RAM only: notification text is never saved or sent anywhere. */
typedef struct {
    notif_store_t *notifs;    /* last NOTIF_MAX, heap (PSRAM on the device) */
    uint32_t notif_ver;       /* bumped on every change, so lists rebuild only when needed */
    uint8_t  state;           /* hal_phone_state_t seen last */
    /* weather from Gadgetbridge */
    bool     weather_ok;
    int64_t  weather_at;
    char     place[48], sky[64];
    int32_t  temp_c, hi_c, lo_c;
    /* music */
    char     track[96], artist[64];
    bool     playing;
    bool     singing;         /* a song from the Edith app sounds here */
    /* the route the phone is following (street names: shown only, like notifications) */
    bool     nav_on;
    gb_nav_t nav_action;
    char     nav_street[96], nav_dist[32], nav_eta[16];
    uint8_t  nav_icon[GB_ICON_BYTES];   /* the map's own arrow, when it sent one */
    bool     nav_pic;
    int64_t  nav_at;          /* last word from the map */
    /* the whole way, when the Edith app worked it out itself */
    uint8_t  path[GB_PATH_MAX][2];
    uint8_t  path_n;          /* 0 = none */
    uint16_t path_ver;        /* grows with each new path */
    int16_t  path_along;      /* 0..1000 of it is behind */
    char     path_to[96], path_len[32], path_time[32];
    /* the streets around the owner, and where the owner is on them (core/navmap.h). Never kept. */
    uint8_t *map;
    uint16_t map_len;         /* 0 = none */
    uint16_t map_ver;
    int64_t  map_trip, pos_trip;
    bool     pos_on;
    uint32_t pos_ms;          /* told at, hal_millis() */
    float    pos_x, pos_y;
    int16_t  pos_dir, kmh, limit, low;
    bool     over;            /* too fast */
    /* call */
    bool     call_active;
    char     caller[96], number[64];
    /* "find my device" from the phone */
    bool     finding;
    uint32_t find_beep_ms;
    /* periodic reports */
    int64_t  next_status, next_steps;
    uint32_t steps_sent;
    bool     charging;
    bool     ai;              /* the Edith app is there and can answer questions */
} phone_t;

typedef struct {
    pet_t      pet;
    settings_t set;
    daily_t    today;

    /* helper timers (epoch seconds; 0 = not running) */
    int64_t    timer_end;
    uint32_t   timer_total_s;
    uint32_t   timer_paused_left;   /* > 0 while paused */
    pomo_phase_t pomo;
    int64_t    pomo_end;

    /* reminders */
    int64_t    next_water;
    int64_t    next_stand;
    int32_t    bedtime_said_day;
    int32_t    alarm_fired_minute;  /* minute-of-epoch of the last alarm, to fire once */
    bool       alarm_ringing;
    int64_t    alarm_started;       /* when it began ringing, to stop it after ALARM_MAX_RING_S */
    int32_t    greeted_day;

    /* AI */
    bool       listening;
    bool       thinking;
    bool       asked_phone;         /* the question went to the phone, not to the bridge */
    uint32_t   answer_by_ms;        /* no answer by then: say so (0 = not waiting for the phone) */
    bool       hands_free;          /* started by "Edith" or a tap: ends on its own */
    bool       more, more_voice;    /* she asked something: listen when she has finished (speaking) */
    uint32_t   more_ms;             /* ... at this time */
    bool       wake_on;             /* what hal_wake_enable() was last told */
    uint8_t    wake_level;
    bool       learning;            /* «Дауысымды үйрет» is open: the name is a lesson, not a call */
    uint8_t    after_answer;        /* AFTER_...: to do when she has said her answer (0 = nothing) */
    uint32_t   after_ms;

    bool       dirty;
    int64_t    last_save;

    phone_t    phone;
    cal_store_t cal;                /* the phone's calendar (Gadgetbridge), kept on the device */
    bool       cal_dirty;
    profile_t  prof;                /* the owner: name, phone, link, birthday (from the web page) */
    int32_t    bday_said_day;
    stopwatch_t sw;
    int64_t    restart_at;          /* new Wi-Fi saved: restart then (0 = no) */
} app_t;

app_t *app(void);

void app_init(void);                 /* loads saved state, starts timers, builds the UI */
void app_save_now(void);
void app_mark_dirty(void);
void app_settings_changed(void);
/* A save of any known version -> the current settings; false if it is none of them. */
bool app_settings_upgrade(const void *blob, size_t len, settings_t *out);
void app_water_add(void);            /* one glass */

/* Inputs from the hardware layer. */
void app_motion(motion_event_t ev);
void app_steps(uint32_t steps);
void app_power_key(void);

/* Helper tools. */
void app_timer_start(uint32_t seconds);
void app_timer_pause(void);
void app_timer_stop(void);
int  app_timer_left(void);           /* seconds, -1 when not running */
void app_pomo_start(void);
void app_pomo_stop(void);
int  app_pomo_left(void);
void app_alarm_dismiss(void);

/* AI helper. */
bool app_ai_ready(void);             /* someone can answer: the Edith app on the phone, or the bridge */
/* A tap on her face: talk to her, or the question is complete. */
void app_face_tap(int32_t x, int32_t y);
void app_listen_start(void);
void app_listen_stop(void);          /* the question is complete: send it */
/* Listening that stops by itself after a pause (the name, a tap on the microphone or two on the face). */
void app_listen_hands_free(void);
/* The finger left the microphone at once: go on listening without it. */
void app_listen_let_go(void);
void app_ai_event(const char *event);

/* Phone (Gadgetbridge). */
void app_phone_event(const gb_event_t *e);
bool app_phone_call_active(void);
void app_phone_call_answer(bool accept);
void app_phone_music(const char *cmd);   /* "play", "pause", "next", "previous", "volumeup", "volumedown" */
void app_phone_ring(void);               /* «Телефонымды тап»: make the phone ring */
void app_phone_dismiss(int64_t id);      /* swipe away: dismiss on the phone too */
void app_phone_clear(void);
void app_phone_find_stop(void);          /* the owner found Edith */

/* Power: say goodbye, save everything, then the PMU cuts the power. */
void app_power_off(void);
void app_restart(void);

/* What the AI may know about the device, as JSON (never contains notification or calendar text). */
size_t app_state_json(char *buf, size_t len);

/* Local time helpers. */
int32_t app_local_day(void);
int     app_local_minutes(void);     /* minutes since local midnight */

#ifdef __cplusplus
}
#endif
