// SPDX-License-Identifier: MIT
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "hal.h"

void sim_advance(uint32_t ms);
void sim_advance_wall(int64_t s);
void sim_set_now(int64_t epoch);
void sim_set_battery(int pct, bool charging);
void sim_set_net(hal_net_state_t st);
void sim_set_audio_busy(bool on);
void sim_set_mic_level(float level);
bool sim_wake_enabled(void);   /* what the app last passed to hal_wake_enable() */
bool sim_say_name(void);       /* «Эдит»: heard by the name detector while it is on */
bool sim_rec_pre(void);        /* the last recording began with what was heard before it */
bool sim_voice_allowed(void);
bool sim_music_allowed(void);
int  sim_voice_stops(void);
void sim_set_tilt(float x, float y);
void sim_add_reps(uint32_t n);      /* repetitions the sensor saw; ignored while counting is off */
bool sim_reps_enabled(void);
void sim_push_ai(const char *face, const char *text, const char *heard, const char *action);
int sim_brightness(void);
bool sim_take_alarm_heard(void);  /* an audible alarm sound was played since the last call */

/* phone: scripted Gadgetbridge lines and connection state */
void sim_phone_set_state(hal_phone_state_t st);
bool sim_phone_push(const char *gb_line);     /* parsed like the device does; false if ignored */
const char *sim_phone_last_sent(void);        /* last line the app sent ("" if none) */
void sim_phone_set_dead(bool dead);   /* Bluetooth did not start */
bool sim_phone_pairing_open(void);
const char *sim_phone_log(void);              /* every line sent since the last clear */
void sim_phone_log_clear(void);

/* power / health */
bool sim_powered_off(void);
void sim_set_reset(const char *reason, const char *crash, uint32_t count);

/* USB serial (the web page) */
bool sim_serial_send(const char *line);       /* a line from the computer */
const char *sim_serial_out(void);             /* what Edith wrote back since the last clear */
void sim_serial_out_clear(void);
const netcfg_t *sim_netcfg(void);

/* LVGL's heap (mem_sim.c) */
size_t sim_heap_peak(void);
size_t sim_heap_used(void);
size_t sim_heap_refused(void);        /* how often there was no room */
void sim_heap_limit(size_t bytes);    /* 0 = as much as wanted */
