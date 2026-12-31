// SPDX-License-Identifier: MIT
// hal.h for the PC simulator: a controllable clock, an in-memory store and scripted AI replies.
#include "hal_sim.h"

#include <stdio.h>
#include <string.h>

static int64_t  s_now = 1765965600;   /* 2025-12-17 10:00 UTC */
static uint32_t s_ms = 0;
static int      s_utc_off_min = 5 * 60;
static uint32_t s_rng = 12345;
static int      s_battery = 76;
static bool     s_charging = false;
static hal_net_state_t s_net = HAL_NET_AI_READY;
static hal_ai_msg_t s_pending;
static bool     s_has_pending = false;
static float    s_tilt_x, s_tilt_y;

typedef struct {
    char key[16];
    unsigned char data[4096];
    size_t len;
} slot_t;
#define STORE_SLOTS 12
static slot_t s_store[STORE_SLOTS];

void sim_advance(uint32_t ms)
{
    s_ms += ms;
    s_now += 0;   /* wall clock advances by sim_set_now / sim_advance_wall */
}
void sim_advance_wall(int64_t s) { s_now += s; }
void sim_set_now(int64_t epoch) { s_now = epoch; }
void sim_set_battery(int pct, bool charging) { s_battery = pct; s_charging = charging; }
void sim_set_net(hal_net_state_t st) { s_net = st; }
static uint32_t s_reps;
static bool s_reps_on;
void sim_add_reps(uint32_t n) { if (s_reps_on) s_reps += n; }
bool sim_reps_enabled(void) { return s_reps_on; }
void hal_reps_enable(bool on) { s_reps_on = on; }
uint32_t hal_reps_count(void) { return s_reps; }
void sim_set_tilt(float x, float y) { s_tilt_x = x; s_tilt_y = y; }
void sim_push_ai(const char *face, const char *text, const char *heard, const char *action)
{
    memset(&s_pending, 0, sizeof(s_pending));
    s_pending.kind = HAL_AI_REPLY;
    snprintf(s_pending.face, sizeof(s_pending.face), "%s", face);
    snprintf(s_pending.text, sizeof(s_pending.text), "%s", text);
    snprintf(s_pending.heard, sizeof(s_pending.heard), "%s", heard ? heard : "");
    snprintf(s_pending.action, sizeof(s_pending.action), "%s", action ? action : "");
    s_has_pending = true;
}

int64_t hal_clock(void) { return s_now; }
uint32_t hal_millis(void) { return s_ms; }
bool hal_time_valid(void) { return true; }
void hal_local_time(struct tm *out)
{
    time_t t = (time_t)(s_now + s_utc_off_min * 60);
    gmtime_r(&t, out);
}
void hal_set_utc_offset_min(int minutes) { s_utc_off_min = minutes; }

static int s_volume = 70, s_brightness = 80;
static bool s_alarm_heard;
/* like audio.c: a sound at volume 0 is silent */
void hal_sfx(sfx_id_t id)
{
    if (id == SFX_ALARM && s_volume > 0) s_alarm_heard = true;
}
void hal_set_volume(int percent) { s_volume = percent; }
int sim_brightness(void) { return s_brightness; }
bool sim_take_alarm_heard(void)
{
    bool h = s_alarm_heard;
    s_alarm_heard = false;
    return h;
}
static bool s_audio_busy, s_wake_on;
static float s_mic = 0.5f;
bool hal_audio_busy(void) { return s_audio_busy; }
void sim_set_audio_busy(bool on) { s_audio_busy = on; }
/* The same judge of speech as on the device, fed with the scripted loudness as the time goes. */
static vad_t s_vad;
static uint32_t s_vad_ms;
static bool s_rec_pre;
static void rec_begin(bool pre)
{
    vad_start(&s_vad, 0);
    s_vad_ms = s_ms;
    s_rec_pre = pre;
}
vad_state_t hal_rec_speech(void)
{
    for (; s_ms - s_vad_ms >= VAD_FRAME_MS; s_vad_ms += VAD_FRAME_MS)
        vad_frame(&s_vad, 60 + s_mic * 4000 * (s_vad_ms % 240 < 180 ? 1 : 0.2f));
    return s_vad.state;
}
bool sim_rec_pre(void) { return s_rec_pre; }
static bool s_name, s_learn, s_own;
static int s_learned;
void sim_set_mic_level(float level)
{
    hal_rec_speech();
    s_mic = level;
}
void hal_wake_enable(bool on, kws_level_t level)
{
    (void)level;
    s_wake_on = on;
}
bool sim_say_name(void)
{
    if (s_wake_on && s_learn && s_learned < KWS_LESSONS) {
        s_own |= ++s_learned == KWS_LESSONS;
        return true;
    }
    s_name = s_wake_on;
    return s_name;
}
bool hal_name_heard(void)
{
    const bool h = s_name;
    s_name = false;
    return h;
}
bool sim_wake_enabled(void) { return s_wake_on; }
void hal_name_learn(bool on)
{
    s_learn = on;
    if (on) s_learned = 0;
}
int hal_name_learned(void) { return s_learned; }
bool hal_name_own(void) { return s_own; }
void hal_name_forget(void) { s_own = false; }
float hal_name_sure(void) { return 0.4f; }

void hal_set_brightness(int percent) { s_brightness = percent; }
int hal_battery_percent(void) { return s_battery; }
bool hal_charging(void) { return s_charging; }
bool hal_usb_power(void) { return s_charging; }

void hal_tilt(float *x, float *y)
{
    *x = s_tilt_x;
    *y = s_tilt_y;
}

bool hal_store_load(const char *key, void *buf, size_t len)
{
    for (int i = 0; i < STORE_SLOTS; i++) {
        if (strcmp(s_store[i].key, key) == 0 && s_store[i].len == len) {
            memcpy(buf, s_store[i].data, len);
            return true;
        }
    }
    return false;
}

bool hal_store_save(const char *key, const void *buf, size_t len)
{
    if (len > sizeof(s_store[0].data)) return false;
    for (int i = 0; i < STORE_SLOTS; i++) {
        if (s_store[i].key[0] == 0 || strcmp(s_store[i].key, key) == 0) {
            snprintf(s_store[i].key, sizeof(s_store[i].key), "%s", key);
            memcpy(s_store[i].data, buf, len);
            s_store[i].len = len;
            return true;
        }
    }
    return false;
}

void hal_store_erase(const char *key)
{
    for (int i = 0; i < STORE_SLOTS; i++) {
        if (strcmp(s_store[i].key, key) == 0) memset(&s_store[i], 0, sizeof(s_store[i]));
    }
}

hal_net_state_t hal_net_state(void) { return s_net; }
const char *hal_net_ip(void) { return "192.168.1.42"; }
bool hal_ai_listen_start(bool pre)
{
    rec_begin(pre);
    return s_net == HAL_NET_AI_READY;
}
void hal_ai_listen_cancel(void) {}
void hal_ai_listen_stop(const char *state_json) { (void)state_json; }
float hal_mic_level(void) { return s_mic; }
bool hal_ai_event(const char *event, const char *state_json)
{
    (void)event;
    (void)state_json;
    return s_net == HAL_NET_AI_READY;
}

bool hal_ai_poll(hal_ai_msg_t *msg)
{
    if (!s_has_pending) return false;
    *msg = s_pending;
    s_has_pending = false;
    return true;
}

uint32_t hal_rand(void)
{
    s_rng ^= s_rng << 13;
    s_rng ^= s_rng >> 17;
    s_rng ^= s_rng << 5;
    return s_rng;
}

void hal_restart(void) { printf("[sim] restart requested\n"); }
const char *hal_version(void) { return "1.0.0-sim"; }
int64_t hal_take_time_jump(void) { return 0; }

/* ---- phone ---- */
static hal_phone_state_t s_phone = HAL_PHONE_OFF;
static bool s_pairing;
static gb_event_t s_phone_q[8];
static int s_phone_n;
static char s_phone_sent[256];

static bool s_phone_dead;
void sim_phone_set_dead(bool dead) { s_phone_dead = dead; }
bool hal_phone_works(void) { return !s_phone_dead; }
void sim_phone_set_state(hal_phone_state_t st) { s_phone = st; }
bool sim_phone_pairing_open(void) { return s_pairing; }
const char *sim_phone_last_sent(void) { return s_phone_sent; }

bool sim_phone_push(const char *gb_line)
{
    if (s_phone_n >= 8) return false;
    if (!gb_parse_line(gb_line, &s_phone_q[s_phone_n])) return false;
    s_phone_n++;
    return true;
}

hal_phone_state_t hal_phone_state(void) { return s_phone; }
void hal_phone_pairing(bool open)
{
    s_pairing = open;
    if (open && s_phone != HAL_PHONE_CONNECTED) s_phone = HAL_PHONE_PAIRING;
    if (!open && s_phone == HAL_PHONE_PAIRING) s_phone = HAL_PHONE_WAITING;
}

static char s_phone_log[4096];

bool hal_phone_send(const char *line)
{
    if (s_phone != HAL_PHONE_CONNECTED) return false;
    snprintf(s_phone_sent, sizeof(s_phone_sent), "%s", line);
    size_t n = strlen(s_phone_log);
    if (n + strlen(line) + 1 < sizeof(s_phone_log)) strcat(s_phone_log, line);
    return true;
}

const char *sim_phone_log(void) { return s_phone_log; }
void sim_phone_log_clear(void) { s_phone_log[0] = 0; }

bool hal_phone_poll(gb_event_t *out)
{
    if (!s_phone_n) return false;
    *out = s_phone_q[0];
    memmove(&s_phone_q[0], &s_phone_q[1], sizeof(s_phone_q[0]) * (size_t)(s_phone_n - 1));
    s_phone_n--;
    return true;
}

static bool s_phone_voice;
static bool s_voice_allowed;
static bool s_music_allowed;
static int s_voice_stops;
void hal_phone_voice_allow(bool voice, bool music) { s_voice_allowed = voice; s_music_allowed = music; }
void hal_voice_stop(void) { s_voice_stops++; }
int sim_voice_stops(void) { return s_voice_stops; }
bool sim_music_allowed(void) { return s_music_allowed; }
bool sim_voice_allowed(void) { return s_voice_allowed; }

bool hal_phone_voice_start(bool pre)
{
    rec_begin(pre);
    char l[64];
    gb_fmt_voice(l, sizeof(l), "start", 0, NULL);
    s_phone_voice = hal_phone_send(l);
    return s_phone_voice;
}
void hal_phone_voice_stop(const char *state_json)
{
    static char l[1000];
    if (!s_phone_voice) return;
    s_phone_voice = false;
    gb_fmt_voice(l, sizeof(l), "end", 16000, state_json);
    hal_phone_send(l);
}

void hal_phone_voice_cancel(void)
{
    char l[64];
    if (!s_phone_voice) return;
    s_phone_voice = false;
    gb_fmt_voice(l, sizeof(l), "cancel", 0, NULL);
    hal_phone_send(l);
}

void hal_phone_forget(void) { s_phone = s_pairing ? HAL_PHONE_PAIRING : HAL_PHONE_OFF; }
void hal_set_time(int64_t epoch) { s_now = epoch; }

/* ---- power / health ---- */
static bool s_powered_off;
static char s_reset_reason[64];
static char s_crash[96];
static uint32_t s_crash_n;

void hal_power_off(void) { s_powered_off = true; printf("[sim] power off\n"); }
bool sim_powered_off(void) { return s_powered_off; }
const char *hal_reset_reason(void) { return s_reset_reason; }
const char *hal_crash_info(void) { return s_crash; }
uint32_t hal_crash_count(void) { return s_crash_n; }
void hal_breadcrumb(const char *where) { (void)where; }
void hal_health(hal_health_t *out) { *out = (hal_health_t){ .ui_stall_ms = 41, .ram_kb = 118, .ram_min_kb = 96, .ram_block_kb = 40, .stack_left = 11800 }; }
void sim_set_reset(const char *reason, const char *crash, uint32_t count)
{
    snprintf(s_reset_reason, sizeof(s_reset_reason), "%s", reason ? reason : "");
    snprintf(s_crash, sizeof(s_crash), "%s", crash ? crash : "");
    s_crash_n = count;
}

/* ---- USB serial ---- */
static char s_serial_in[8][PROFILE_LINE_MAX];
static int s_serial_in_n;
static char s_serial_out[2048];

bool sim_serial_send(const char *line)
{
    if (s_serial_in_n >= 8) return false;
    snprintf(s_serial_in[s_serial_in_n++], PROFILE_LINE_MAX, "%s", line);
    return true;
}

const char *sim_serial_out(void) { return s_serial_out; }
void sim_serial_out_clear(void) { s_serial_out[0] = 0; }

bool hal_serial_poll(char *line, size_t n)
{
    if (!s_serial_in_n) return false;
    snprintf(line, n, "%s", s_serial_in[0]);
    memmove(&s_serial_in[0], &s_serial_in[1], sizeof(s_serial_in[0]) * (size_t)(s_serial_in_n - 1));
    s_serial_in_n--;
    return true;
}

void hal_serial_write(const char *line)
{
    size_t k = strlen(s_serial_out);
    snprintf(s_serial_out + k, sizeof(s_serial_out) - k, "%s\n", line);
}

/* ---- Wi-Fi settings ---- */
static netcfg_t s_netcfg;

void hal_net_get(netcfg_t *out) { *out = s_netcfg; }
bool hal_net_save(const netcfg_t *cfg)
{
    s_netcfg = *cfg;
    return true;
}
const netcfg_t *sim_netcfg(void) { return &s_netcfg; }
