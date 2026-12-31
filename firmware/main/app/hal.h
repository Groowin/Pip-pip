// SPDX-License-Identifier: MIT
// What the app (UI + pet logic) needs from the board. The device implements it in hw/hal_device.c,
// the PC simulator in sim/hal_sim.c. Every function here is called from the LVGL task only and must
// not block for long.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <time.h>

#include "devcmd.h"
#include "gb_proto.h"
#include "kws.h"
#include "profile.h"
#include "sfx.h"
#include "wake_gate.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ---- time ---- */
int64_t  hal_clock(void);                       /* epoch seconds (UTC) */
uint32_t hal_millis(void);                    /* monotonic ms */
bool     hal_time_valid(void);                /* RTC or SNTP has a real date */
void     hal_local_time(struct tm *out);      /* owner's local time (timezone from settings) */
void     hal_set_utc_offset_min(int minutes); /* from settings */
/* Seconds the clock was stepped by since the last call (SNTP correcting a guessed time), else 0. */
int64_t  hal_take_time_jump(void);

/* ---- sound ---- */
void hal_sfx(sfx_id_t id);                    /* fire and forget, mixes over nothing (one at a time) */
void hal_set_volume(int percent);             /* 0..100 */
bool hal_audio_busy(void);                    /* sfx or voice still playing */

/* ---- display / power ---- */
void hal_set_brightness(int percent);         /* 0..100, 0 = panel off */
int  hal_battery_percent(void);               /* -1 when unknown / no battery */
bool hal_charging(void);
bool hal_usb_power(void);

/* ---- motion ---- */
void hal_tilt(float *x, float *y);            /* -1..1 for tilt games */
void hal_reps_enable(bool on);                /* count repetitions of an exercise (core/reps.h) */
uint32_t hal_reps_count(void);                /* only grows: compare with an earlier value */

/* ---- storage (small blobs in NVS) ---- */
/* save copies the blob and returns; it is written in the background, and before a restart or power off */
bool hal_store_load(const char *key, void *buf, size_t len);
bool hal_store_save(const char *key, const void *buf, size_t len);
void hal_store_erase(const char *key);

/* ---- network / AI helper ---- */
typedef enum {
    HAL_NET_OFF = 0,         /* no Wi-Fi configured */
    HAL_NET_CONNECTING,
    HAL_NET_ONLINE,          /* Wi-Fi up, bridge not checked yet or unreachable */
    HAL_NET_AI_READY,        /* bridge answered /health */
} hal_net_state_t;

hal_net_state_t hal_net_state(void);
const char     *hal_net_ip(void);

/* Push-to-talk: start recording from the microphones; stop sends the clip with the pet's state
 * (JSON) to the bridge. The reply arrives later through hal_ai_poll(). */
/* pre: the clip begins with the last second before now (the question came in one breath with the name). */
bool hal_ai_listen_start(bool pre);
void hal_ai_listen_stop(const char *state_json);
void hal_ai_listen_cancel(void);              /* nothing was said */
vad_state_t hal_rec_speech(void);             /* of the running recording: is the owner talking, done, silent? */
float hal_mic_level(void);                    /* 0..1 recent loudness, for the listening animation */
/* Waiting for the name, only while enabled (see wake_gate). hal_name_heard() tells once that it was said. */
void hal_wake_enable(bool on, kws_level_t level);
bool hal_name_heard(void);
/* Learning the owner's voice: say the name a few times. The detector runs, nothing else hears it. */
void hal_name_learn(bool on);
int  hal_name_learned(void);                  /* how many times it was heard since; KWS_LESSONS = done and saved */
bool hal_name_own(void);                      /* it knows the owner's voice */
void hal_name_forget(void);
float hal_name_sure(void);                    /* 0..1: how much the last sound was like the name (highest of 1 s) */

/* Ask the bridge to react to an event (morning, shake, steps goal). Non-blocking. */
bool hal_ai_event(const char *event, const char *state_json);

typedef enum {
    HAL_AI_NONE = 0,
    HAL_AI_THINKING,     /* request in flight */
    HAL_AI_REPLY,        /* text + face + optional action; audio is playing (or none) */
    HAL_AI_ERROR,
} hal_ai_kind_t;

/* UTF-8 bytes incl. NUL: the bridge caps the line at 400 bytes and heard at 300 (brain.py
 * MAX_LINE_BYTES / MAX_HEARD_BYTES); Kazakh letters take 2 bytes each. */
#define HAL_AI_TEXT_MAX  1200   /* the Edith app sends longer answers than the bridge */
#define HAL_AI_HEARD_MAX 320

typedef struct {
    hal_ai_kind_t kind;
    char face[16];       /* pet_face_name() value */
    char text[HAL_AI_TEXT_MAX];    /* what Bota says (shown as subtitle) */
    char heard[HAL_AI_HEARD_MAX];  /* what the bridge understood the owner said */
    char action[DEVCMD_LEN];       /* see core/devcmd.h */
} hal_ai_msg_t;

/* Returns true and fills msg when there is a new message for the UI. */
bool hal_ai_poll(hal_ai_msg_t *msg);

/* ---- phone: Gadgetbridge (Bangle.js protocol) over BLE ---- */
typedef enum {
    HAL_PHONE_OFF = 0,       /* no phone paired and pairing closed: not advertising */
    HAL_PHONE_WAITING,       /* a bonded phone may connect */
    HAL_PHONE_PAIRING,       /* «Телефон қосу» is open: a new phone may pair */
    HAL_PHONE_CONNECTED,     /* a bonded, encrypted phone is connected */
} hal_phone_state_t;

hal_phone_state_t hal_phone_state(void);
bool hal_phone_works(void);                   /* false: Bluetooth did not start, so no phone can find us */
void hal_phone_pairing(bool open);            /* «Телефон қосу» screen open/closed */
bool hal_phone_send(const char *line);        /* queued, chunked by MTU-3; false when not connected */
bool hal_phone_poll(gb_event_t *out);         /* next parsed event from the phone */
/* The owner's question for the Edith app: starts recording and streams it to the phone while it is spoken.
 * stop sends our state (JSON) after the last of it. The answer comes as a GB_AI event. */
bool hal_phone_voice_start(bool pre);         /* pre: see hal_ai_listen_start() */
void hal_phone_voice_stop(const char *state_json);
void hal_phone_voice_cancel(void);
/* May the Edith app's voice sound here now, and the music the owner asked for (at night, too)? */
void hal_phone_voice_allow(bool voice, bool music);
void hal_voice_stop(void);                    /* silence at once: an alarm, a call */
void hal_phone_forget(void);                  /* delete bonds (and drop the connection) */
void hal_set_time(int64_t epoch);             /* time from the phone: clock + RTC; reported as a jump */

/* ---- power / health ---- */
/* The PMU cuts the power (state is saved first by the caller); the PWR key turns Edith on again. */
void hal_power_off(void);
/* Why the last boot happened when it was not a normal power-on or restart: a short Kazakh reason
 * ("" otherwise). Stays the same until the next boot. */
const char *hal_reset_reason(void);
/* The last saved crash (panic text, task) and how many unexpected resets happened; "" / 0 if none. */
const char *hal_crash_info(void);
uint32_t    hal_crash_count(void);
/* Which screen is open (a fixed title, never the owner's data): saved with a crash. */
void        hal_breadcrumb(const char *where);
typedef struct {
    uint32_t ui_stall_ms;    /* the longest the screen stood still since boot */
    uint32_t ram_kb, ram_min_kb;   /* internal RAM free now / at the worst moment */
    uint32_t touch_errors;   /* failed touch reads (recovered by themselves) */
    uint32_t screen_errors;  /* pictures that did not reach the panel (it is restarted then) */
    uint32_t ram_block_kb;   /* the largest free piece of internal DMA RAM */
    uint32_t stack_left;     /* bytes of the UI task's stack that were never used */
} hal_health_t;
void        hal_health(hal_health_t *out);

/* ---- USB serial: the web page writes the profile and Wi-Fi (profile.h protocol) ---- */
bool hal_serial_poll(char *line, size_t n);   /* next complete line from the computer */
void hal_serial_write(const char *line);      /* one line back (a newline is added) */

/* ---- Wi-Fi / AI bridge settings (from the web page, else from secrets.h) ---- */
void hal_net_get(netcfg_t *out);
bool hal_net_save(const netcfg_t *cfg);       /* takes effect after hal_restart() */

/* ---- misc ---- */
uint32_t hal_rand(void);
void     hal_restart(void);
const char *hal_version(void);

#ifdef __cplusplus
}
#endif
