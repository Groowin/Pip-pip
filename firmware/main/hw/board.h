// SPDX-License-Identifier: MIT
// Device-only drivers for the Waveshare ESP32-S3-Touch-AMOLED-1.75C. The app never includes this:
// it talks to the board through app/hal.h, implemented in hal_device.c.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <time.h>

#include "kws.h"
#include "wake_gate.h"
#include "driver/i2c_master.h"
#include "esp_err.h"
#include "motion.h"
#include "sfx.h"

/* ---- small I2C register helpers (shared bus from the BSP) ---- */
esp_err_t i2c_reg_add(uint8_t addr, i2c_master_dev_handle_t *out);
esp_err_t i2c_reg_read(i2c_master_dev_handle_t dev, uint8_t reg, uint8_t *buf, size_t len);
esp_err_t i2c_reg_write(i2c_master_dev_handle_t dev, uint8_t reg, uint8_t val);
bool      i2c_probe(uint8_t addr);

/* ---- QMI8658 accelerometer + gyroscope ---- */
esp_err_t imu_init(void);
bool      imu_read(motion_sample_t *out); /* g and deg/s, t_ms filled by the caller */

/* ---- AXP2101 power management ---- */
esp_err_t pmu_init(void);
void      pmu_poll(void);              /* refresh cached battery state (call ~1 Hz) */
int       pmu_battery_percent(void);   /* -1 when no battery */
bool      pmu_charging(void);
bool      pmu_vbus(void);
/* Returns 1 for a short press of the PWR key, 2 for a long press, 0 for none (clears the IRQ). */
int       pmu_take_key(void);
void      pmu_power_off(void);

/* ---- PCF85063 real-time clock (UTC) ---- */
esp_err_t extrtc_init(void);
bool      extrtc_get(time_t *out);        /* false when the oscillator stopped / never set */
void      extrtc_set(time_t t);

/* ---- audio: ES8311 speaker + ES7210 microphones, 16 kHz ---- */
#define AUDIO_RATE 16000
esp_err_t audio_init(void);
void      audio_set_volume(int percent);
void      audio_play_sfx(sfx_id_t id);
/* Voice stream from the network: begin, push PCM (mono s16le, AUDIO_RATE), end. push blocks while
 * the buffer is full (back-pressure for the HTTP reader). */
void      audio_voice_begin(void);
size_t    audio_voice_push(const uint8_t *pcm, size_t len, uint32_t timeout_ms);
void      audio_voice_end(void);
void      audio_voice_abort(void);
bool      audio_busy(void);
/* Recording into a PSRAM buffer (max AUDIO_REC_MAX_S seconds). */
#define AUDIO_REC_MAX_S 14
/* pre: begin with the last second or so that was already heard while waiting for the name, so that a question
 * spoken in one breath with it is whole. */
bool      audio_rec_start(bool pre);
/* Is the owner talking, done, or did nobody talk? For a recording that no finger ends. */
vad_state_t audio_rec_speech(void);
/* Stops recording and returns the clip (mono s16le). The buffer stays valid until the next start. */
const int16_t *audio_rec_stop(size_t *samples);
/* The same clip without waiting: how much of it is there so far, and an end that returns at once (the last
 * 20 ms may still come in). */
const int16_t *audio_rec_peek(size_t *samples);
void      audio_rec_halt(void);
float     audio_mic_level(void);
/* Listens for the name while on (and idle), and with commands also for the offline phrases; it keeps listening
 * after a hit. */
void      audio_wake_enable(bool on, kws_level_t level);
void      audio_name_learn(bool on);  /* the next KWS_LESSONS times it is said are how the owner says it */
int       audio_name_learned(void);
bool      audio_name_own(void);
void      audio_name_forget(void);
float     audio_name_sure(void);
bool      audio_name_heard(void);    /* the name was heard: once */

/* ---- Wi-Fi, time sync and the AI bridge ---- */
void      net_init(void);
int       net_state(void);              /* hal_net_state_t */
const char *net_ip(void);
bool      net_talk(const int16_t *pcm, size_t samples, const char *state_json);
bool      net_event(const char *event, const char *state_json);
bool      net_busy(void);                /* a request is queued or in flight */
bool      net_streaming(void);           /* busy, but only playing the voice reply */
/* Sets the system clock and the RTC (time from the phone); reports a step like SNTP does. */
void      net_set_time(int64_t epoch);

/* ---- glue (hal_device.c) ---- */
/* Thread-safe: post a reply for hal_ai_poll(). */
void      board_post_ai(int kind, const char *face, const char *text, const char *heard, const char *action);
/* Called from the SNTP callback when the system clock was stepped. */
void      board_time_stepped(int64_t delta);

/* Writes a blob to flash right now (blocks; not from the LVGL task in normal use). */
bool      board_store_now(const char *key, const void *buf, size_t len);

/* screen.c: static DMA draw buffers and panel recovery (right after bsp_display_start). */
struct _lv_display_t;
void      screen_init(struct _lv_display_t *disp);
uint32_t  screen_errors(void);

/* touch.c: reads the touch chip in its own task from now on (after bsp_display_start). */
esp_err_t touch_take_over(void);
uint32_t  touch_errors(void);

/* sys.c: reset reason and crash log, the USB line reader for the web page */
void      health_init(void);   /* after nvs_flash_init */
/* LVGL task, once the UI is up: from now on a screen that stops for 10 s restarts the board. */
void      health_watch_ui(void);
