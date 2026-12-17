// SPDX-License-Identifier: MIT
// App state and logic shared by all screens: the pet, settings, helper timers, reminders and the
// AI helper. Every app_* function runs in the LVGL task (on the device: with the display lock held).
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "motion.h"
#include "pet.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SETTINGS_VERSION 2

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
} settings_t;

typedef struct {
    int32_t  day;             /* local day number */
    uint32_t steps;
    uint16_t pomodoros;
    uint16_t water;           /* water reminders confirmed */
    uint16_t games;
} daily_t;

typedef enum { POMO_IDLE = 0, POMO_WORK, POMO_BREAK } pomo_phase_t;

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

    bool       dirty;
    int64_t    last_save;
    uint8_t    last_stage;
    bool       last_legend;
} app_t;

app_t *app(void);

void app_init(void);                 /* loads saved state, starts timers, builds the UI */
void app_save_now(void);
void app_mark_dirty(void);
void app_settings_changed(void);

/* Inputs from the hardware layer. */
void app_motion(motion_event_t ev);
void app_steps(uint32_t steps);
void app_power_key(void);

/* Actions (from buttons or the AI). They show the reaction themselves. */
pet_result_t app_feed(pet_food_t food);
pet_result_t app_clean(void);
pet_result_t app_medicine(void);
pet_result_t app_toggle_sleep(void);
void         app_cuddle(void);
void         app_poke(int32_t x, int32_t y);
void         app_game_over(int score, bool won);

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
void app_listen_start(void);
void app_listen_stop(void);
void app_ai_event(const char *event);

/* JSON snapshot of the pet for the bridge. */
size_t app_state_json(char *buf, size_t len);

/* Local time helpers. */
int32_t app_local_day(void);
int     app_local_minutes(void);     /* minutes since local midnight */

#ifdef __cplusplus
}
#endif
