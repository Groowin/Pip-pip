// SPDX-License-Identifier: MIT
#include "bigvar.h"
#include "app.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "devcmd.h"
#include "hal.h"
#include "lines.h"
#include "navmap.h"
#include "rules.h"
#include "ui.h"

#define SAVE_EVERY_S   30
#define AI_EVENT_GAP_S 20
#define PHONE_STATUS_S (5 * 60)    /* battery report to the phone */
#define PHONE_STEPS_S  (10 * 60)   /* step report to the phone */
#define NAV_STALE_S    (10 * 60)   /* the map has been silent for this long: the route is over */
#define FIND_BEEP_MS   2000

static app_t s_app;
static int64_t  s_last_ai_event;
static int64_t  s_last_steps_at;
static bool     s_ai_talking;
static uint32_t s_song_ms;             /* the song was last heard */

app_t *app(void) { return &s_app; }

/* ---- time --------------------------------------------------------------------------------------- */
int32_t app_local_day(void) { return (int32_t)((hal_clock() + s_app.set.utc_offset_min * 60) / 86400); }

int app_local_minutes(void)
{
    struct tm tm;
    hal_local_time(&tm);
    return tm.tm_hour * 60 + tm.tm_min;
}

static void morning_brief(void);
static void say(line_id_t id) { ui_say(line_pick(id, hal_rand()), 0); }

/* ---- persistence --------------------------------------------------------------------------------- */
static void settings_default(settings_t *s)
{
    memset(s, 0, sizeof(*s));
    s->version = SETTINGS_VERSION;
    s->volume = 70;
    s->brightness = 80;
    s->screen_off_s = 30;
    s->sound = true;
    s->utc_offset_min = 5 * 60;
    s->alarm_h = 7;
    s->alarm_m = 0;
    s->alarm_days = 0x1F;          /* Mon-Fri */
    s->water_min = 90;
    s->stand_min = 60;
    s->bedtime_on = true;
    s->bed_h = 22;
    s->bed_m = 30;
    s->quiet_night = true;
    s->ai_on = true;
    s->step_goal = 6000;
    s->wake_word = true;
    s->dock_clock = true;
    s->water_goal = 8;
    s->name_level = KWS_NORMAL;
}

/* Saves only ever grew at the end, so an old one is a prefix. Version 3 was 48 bytes: 47 used, one
 * of padding, where dock_clock is now. */
#define SETTINGS_V2_SIZE offsetof(settings_t, wake_word)
#define SETTINGS_V3_USED offsetof(settings_t, dock_clock)
#define SETTINGS_V3_SIZE 48
#define SETTINGS_V4_USED offsetof(settings_t, theme)
#define SETTINGS_V4_SIZE 50
_Static_assert(SETTINGS_V2_SIZE == 46 && SETTINGS_V3_USED == 47 && SETTINGS_V4_USED == 50, "settings_t: append new fields only");

bool app_settings_upgrade(const void *blob, size_t len, settings_t *out)
{
    uint16_t v;
    memcpy(&v, blob, sizeof(v));
    size_t used;
    if (v == SETTINGS_VERSION && len == sizeof(*out)) used = len;
    else if (v == 4 && len == SETTINGS_V4_SIZE) used = SETTINGS_V4_USED;
    else if (v == 3 && len == SETTINGS_V3_SIZE) used = SETTINGS_V3_USED;
    else if (v == 2 && len == SETTINGS_V2_SIZE) used = SETTINGS_V2_SIZE;
    else return false;
    settings_default(out);
    memcpy(out, blob, used);
    out->version = SETTINGS_VERSION;
    out->owner[sizeof(out->owner) - 1] = 0;
    if (!out->water_goal || out->water_goal > 20) out->water_goal = 8;
    return true;
}

static void settings_load(settings_t *s)
{
    static uint8_t blob[sizeof(settings_t)];
    static const size_t len[] = { sizeof(settings_t), SETTINGS_V4_SIZE, SETTINGS_V3_SIZE, SETTINGS_V2_SIZE };
    for (size_t i = 0; i < sizeof(len) / sizeof(len[0]); i++)
        if (hal_store_load("set", blob, len[i]) && app_settings_upgrade(blob, len[i], s)) return;
    settings_default(s);
}

void app_water_add(void)
{
    s_app.today.water++;
    s_app.dirty = true;
    if (s_app.set.water_min) s_app.next_water = hal_clock() + s_app.set.water_min * 60;
    char b[48];
    if (s_app.today.water == s_app.set.water_goal) {
        snprintf(b, sizeof(b), "Су мақсаты орындалды!");
        ui_sfx(SFX_WIN);
    } else {
        snprintf(b, sizeof(b), "Су: %u / %u стақан", s_app.today.water, s_app.set.water_goal);
        ui_sfx(SFX_POKE);
    }
    ui_toast(b);
    ui_refresh();
}

void app_save_now(void)
{
    hal_store_save("pet", &s_app.pet, sizeof(s_app.pet));
    hal_store_save("set", &s_app.set, sizeof(s_app.set));
    hal_store_save("day", &s_app.today, sizeof(s_app.today));
    if (s_app.cal_dirty) {
        hal_store_save("cal", &s_app.cal, sizeof(s_app.cal));
        s_app.cal_dirty = false;
    }
    s_app.dirty = false;
    s_app.last_save = hal_clock();
}

void app_mark_dirty(void) { s_app.dirty = true; }

void app_settings_changed(void)
{
    hal_set_utc_offset_min(s_app.set.utc_offset_min);
    hal_set_volume(s_app.set.sound ? s_app.set.volume : 0);
    if (ui_screen_on()) hal_set_brightness(s_app.set.brightness);
    int64_t now = hal_clock();
    s_app.next_water = s_app.set.water_min ? now + s_app.set.water_min * 60 : 0;
    s_app.next_stand = s_app.set.stand_min ? now + s_app.set.stand_min * 60 : 0;
    s_app.dirty = true;
    ui_refresh();
}

/* ---- motion ---------------------------------------------------------------------------------------- */
void app_motion(motion_event_t ev)
{
    if (ev == MOTION_NONE) return;
    if (s_app.alarm_ringing && (ev == MOTION_SHAKE || ev == MOTION_TAP || ev == MOTION_PICKUP)) {
        app_alarm_dismiss();
        return;
    }
    if (ui_reps_open()) return;   /* an exercise, not a shake */
    switch (ev) {
    case MOTION_SHAKE:
        ui_wake_screen();
        face_wobble(ui_face(), 1500);
        ui_react(PET_FACE_DIZZY, 2800, SFX_DIZZY);
        ui_burst(FX_STAR, 6);
        say(L_SHAKE);
        app_ai_event("shake");
        break;
    case MOTION_FLIP:
        ui_wake_screen();
        ui_react(PET_FACE_SURPRISED, 3000, SFX_SURPRISE);
        say(L_FLIP);
        break;
    case MOTION_PICKUP:   /* in the hand, or a knock on the case: show the screen */
    case MOTION_TAP:
        ui_wake_screen();
        break;
    default: break;
    }
}

void app_steps(uint32_t steps)
{
    if (!steps) return;
    uint32_t before = s_app.today.steps;
    s_app.today.steps += steps;
    s_last_steps_at = hal_clock();
    uint32_t goal = s_app.set.step_goal ? s_app.set.step_goal : 6000;
    if (before < goal && s_app.today.steps >= goal) {
        ui_wake_screen();
        ui_go_home();
        ui_react(PET_FACE_HAPPY, 3000, SFX_WIN);
        ui_burst(FX_SPARKLE, 10);
        say(L_STEPS);
        app_ai_event("steps_goal");
    }
    s_app.dirty = true;
}

void app_power_key(void)
{
    if (s_app.alarm_ringing) {
        app_alarm_dismiss();
        return;
    }
    if (ui_screen_on()) {
        /* short press with the screen on: back home and screen off */
        ui_go_home();
        ui_screen_off();
    } else {
        ui_wake_screen();
    }
}

/* ---- helper tools -------------------------------------------------------------------------------- */
void app_timer_start(uint32_t seconds)
{
    if (seconds == 0) return;
    s_app.timer_total_s = seconds;
    s_app.timer_end = hal_clock() + seconds;
    s_app.timer_paused_left = 0;
}

void app_timer_pause(void)
{
    if (s_app.timer_paused_left) {
        s_app.timer_end = hal_clock() + s_app.timer_paused_left;
        s_app.timer_paused_left = 0;
    } else if (s_app.timer_end) {
        int64_t left = s_app.timer_end - hal_clock();
        s_app.timer_paused_left = left > 0 ? (uint32_t)left : 1;
        s_app.timer_end = 0;
    }
}

void app_timer_stop(void)
{
    s_app.timer_end = 0;
    s_app.timer_paused_left = 0;
    s_app.timer_total_s = 0;
}

int app_timer_left(void)
{
    if (s_app.timer_paused_left) return (int)s_app.timer_paused_left;
    if (!s_app.timer_end) return -1;
    int64_t left = s_app.timer_end - hal_clock();
    return left > 0 ? (int)left : 0;
}

#define POMO_WORK_S  (25 * 60)
#define POMO_BREAK_S (5 * 60)

void app_pomo_start(void)
{
    s_app.pomo = POMO_WORK;
    s_app.pomo_end = hal_clock() + POMO_WORK_S;
}

void app_pomo_stop(void)
{
    s_app.pomo = POMO_IDLE;
    s_app.pomo_end = 0;
}

int app_pomo_left(void)
{
    if (s_app.pomo == POMO_IDLE) return -1;
    int64_t left = s_app.pomo_end - hal_clock();
    return left > 0 ? (int)left : 0;
}

static void alarm_stop(void)
{
    s_app.alarm_ringing = false;
    s_app.alarm_started = 0;
    hal_set_volume(s_app.set.sound ? s_app.set.volume : 0);
    ui_alarm_overlay(false, NULL, NULL);
}

void app_alarm_dismiss(void)
{
    if (!s_app.alarm_ringing) return;
    alarm_stop();
    ui_react(PET_FACE_HAPPY, 2000, SFX_HAPPY);
    say(L_MORNING);
}

/* ---- AI ------------------------------------------------------------------------------------------- */
#define STATE_JSON        900
#define PHONE_ANSWER_MS   25000
static bool phone_ai(void) { return s_app.set.ai_on && s_app.phone.ai && hal_phone_state() == HAL_PHONE_CONNECTED; }
static bool bridge_ai(void) { return s_app.set.ai_on && hal_net_state() == HAL_NET_AI_READY; }
bool app_ai_ready(void) { return phone_ai() || bridge_ai(); }

static bool quiet_now(void)
{
    if (!s_app.set.quiet_night) return false;
    int m = app_local_minutes();
    return m >= 22 * 60 || m < 7 * 60;
}

static void listen_begin(bool pre);
static void listen_cancel(void);

/* Runs every fast tick: switches the detector of the name with wake_gate(), and ends hands-free listening. */
static void wake_tick(bool audio_busy)
{
    const uint32_t now = hal_millis();
    if (!s_app.learning && hal_name_heard() && !s_app.listening) {
        ui_wake_screen();
        ui_go_home();
        listen_begin(true);   /* says so itself when nobody can answer */
    }
    const wake_inputs_t in = {
        .enabled = (s_app.set.wake_word || s_app.learning) && !s_app.phone.call_active && !s_app.alarm_ringing,
        .screen_on = ui_screen_on(),
        .audio_busy = audio_busy,
        .recording = s_app.listening || s_app.thinking,
        .touching = !s_app.learning && ui_touching(),
        .charging = hal_charging(),
        .battery = hal_battery_percent(),
    };
    const bool on = wake_gate(&in);
    if (on != s_app.wake_on || s_app.set.name_level != s_app.wake_level) {
        s_app.wake_on = on;
        s_app.wake_level = s_app.set.name_level;
        hal_wake_enable(on, (kws_level_t)s_app.set.name_level);
    }
    const bool aloud = s_app.set.sound && !s_app.alarm_ringing && !s_app.phone.call_active;
    hal_phone_voice_allow(aloud && !quiet_now(), aloud);
    if (s_app.listening && s_app.hands_free) {
        const vad_state_t v = hal_rec_speech();
        if (v == VAD_DONE) app_listen_stop();
        else if (v == VAD_NOTHING) listen_cancel();
    }
    if (s_app.more) {
        if (audio_busy && s_app.more_voice) s_app.more_ms = now + 300;   /* she is still speaking */
        else if ((int32_t)(now - s_app.more_ms) >= 0) {
            s_app.more = false;
            listen_begin(false);
        }
    }
}

size_t app_state_json(char *buf, size_t len)
{
    const pet_t *p = &s_app.pet;
    const settings_t *s = &s_app.set;
    struct tm tm;
    hal_local_time(&tm);
    char name[2 * sizeof(p->name)], owner[2 * sizeof(s->owner)];   /* typed by the owner: escape */
    json_escape(name, sizeof(name), p->name);
    json_escape(owner, sizeof(owner), s->owner);
    /* the phone's weather, when fresh (place and sky come from the phone: escape) */
    char weather[200] = "";
    const phone_t *ph = &s_app.phone;
    if (ph->weather_ok && hal_clock() - ph->weather_at < 6 * 3600) {
        char w[128], we[160];
        snprintf(w, sizeof(w), "%s %+d°C %s", ph->place, (int)ph->temp_c, ph->sky);
        json_escape(we, sizeof(we), w);
        snprintf(weather, sizeof(weather), ",\"weather\":\"%s\"", we);
    }
    if (!len) return 0;
    int n = snprintf(buf, len,
                     "{\"name\":\"%s\",\"owner\":\"%s\",\"species\":\"%s\",\"lang\":\"kk\",\"time\":\"%02d:%02d\",\"weekday\":%d,"
                     "\"battery\":%d,\"charging\":%s,\"steps_today\":%u,\"step_goal\":%u,\"water\":%u,\"water_goal\":%u,"
                     "\"timer_left\":%d,\"pomodoro_left\":%d,\"stopwatch\":%d,\"alarm\":\"%s%02d:%02d\",\"bedtime\":\"%s%02d:%02d\","
                     "\"remind_water\":%u,\"remind_stand\":%u,\"volume\":%u,\"brightness\":%u,\"quiet_night\":%s,"
                     "\"theme\":%u,\"music\":%s,\"route\":%s%s}",
                     name, owner, pet_species_id((pet_species_t)p->species), tm.tm_hour, tm.tm_min, tm.tm_wday,
                     hal_battery_percent(), hal_charging() ? "true" : "false", (unsigned)s_app.today.steps, s->step_goal,
                     s_app.today.water, s->water_goal, app_timer_left(), app_pomo_left(),
                     s_app.sw.running ? (int)(sw_elapsed(&s_app.sw, hal_millis()) / 1000) : -1,
                     s->alarm_on ? "" : "off ", s->alarm_h, s->alarm_m, s->bedtime_on ? "" : "off ", s->bed_h, s->bed_m,
                     s->water_min, s->stand_min, s->sound ? s->volume : 0, s->brightness, s->quiet_night ? "true" : "false",
                     s->theme, ph->playing ? "true" : "false", ph->nav_on ? "true" : "false", weather);
    if (n < 0) return 0;
    return (size_t)n < len ? (size_t)n : len - 1;   /* truncated: report what is in buf */
}

static void thinking_end(void)
{
    s_app.thinking = false;
    s_app.answer_by_ms = 0;
    ui_set_thinking(false);
}

static void ai_failed(const char *why)
{
    thinking_end();
    ui_sfx(SFX_ERROR);
    if (why && why[0]) ui_say(why, 5000);
    else say(L_AI_ERROR);
}

/* free: no finger holds the button. pre: the question may have begun in one breath with the name, and a beep
 * would talk into it. */
static void listen_open(bool free, bool pre)
{
    if (s_app.listening) return;
    s_app.more = false;
    ui_wake_screen();
    if (!app_ai_ready()) {
        ui_sfx(SFX_ERROR);
        say(L_OFFLINE);
        return;
    }
    if (s_app.thinking && s_app.asked_phone) thinking_end();   /* asked again before the answer came */
    s_app.asked_phone = phone_ai();
    if (!(s_app.asked_phone ? hal_phone_voice_start(pre) : hal_ai_listen_start(pre))) {
        ui_sfx(SFX_ERROR);
        say(L_AI_ERROR);
        return;
    }
    s_app.listening = true;
    s_app.hands_free = free;
    ui_set_listening(true);
    if (!pre) ui_sfx(SFX_LISTEN_START);
    say(L_LISTENING);
}

static void listen_begin(bool pre) { listen_open(true, pre); }
void app_listen_start(void) { listen_open(false, false); }
void app_listen_hands_free(void) { listen_open(true, false); }

void app_listen_let_go(void)
{
    if (s_app.listening) s_app.hands_free = true;
}

void app_face_tap(int32_t x, int32_t y)
{
    face_poke(ui_face(), x, y);
    if (s_app.listening) app_listen_stop();
    else if (s_app.thinking) return;
    else if (app_ai_ready()) app_listen_hands_free();
    else ui_react(PET_FACE_HAPPY, 900, SFX_POKE);
}

/* Nobody spoke. */
static void listen_cancel(void)
{
    if (!s_app.listening) return;
    s_app.listening = false;
    s_app.hands_free = false;
    ui_set_listening(false);
    if (s_app.asked_phone) hal_phone_voice_cancel();
    else hal_ai_listen_cancel();
    ui_say("Ештеңе естілмеді", 2000);
}

void app_listen_stop(void)
{
    if (!s_app.listening) return;
    s_app.listening = false;
    s_app.hands_free = false;
    ui_set_listening(false);
    ui_sfx(SFX_LISTEN_STOP);
    char json[STATE_JSON];
    app_state_json(json, sizeof(json));
    if (s_app.asked_phone) {
        hal_phone_voice_stop(json);
        s_app.answer_by_ms = hal_millis() + PHONE_ANSWER_MS;
        if (!s_app.answer_by_ms) s_app.answer_by_ms = 1;
    } else {
        hal_ai_listen_stop(json);
    }
    s_app.thinking = true;
    ui_set_thinking(true);
}

void app_ai_event(const char *event)
{
    if (!bridge_ai() || s_app.listening || s_app.thinking) return;
    int64_t now = hal_clock();
    if (now - s_last_ai_event < AI_EVENT_GAP_S) return;
    s_last_ai_event = now;
    char json[STATE_JSON];
    app_state_json(json, sizeof(json));
    hal_ai_event(event, json);
}

static void set_volume(int v)
{
    s_app.set.volume = (uint8_t)LV_CLAMP(0, v, 100);
    s_app.set.sound = s_app.set.volume > 0;
}

static void open_page(devpage_t p)
{
    static void (*const PAGE[DP_COUNT])(void) = {
        [DP_TOOLS] = ui_open_apps, [DP_QUICK] = ui_open_quick, [DP_TIMER] = helper_open_timer, [DP_STOPWATCH] = helper_open_stopwatch,
        [DP_ALARM] = helper_open_alarm, [DP_CALENDAR] = helper_open_calendar, [DP_REMINDERS] = helper_open_reminders,
        [DP_POMODORO] = helper_open_pomodoro, [DP_BREATH] = helper_open_breath, [DP_REPS] = helper_open_reps,
        [DP_LEVEL] = helper_open_level, [DP_LIGHT] = helper_open_torch, [DP_ROUTE] = helper_open_nav, [DP_MUSIC] = phone_open_music,
        [DP_TOSS] = helper_open_toss, [DP_CARD] = helper_open_card, [DP_SETTINGS] = helper_open_settings,
        [DP_STYLE] = helper_open_style, [DP_VOICE] = helper_open_voice_help, [DP_PAIR] = phone_open_pairing,
    };
    if (PAGE[p]) {
        PAGE[p]();
        return;
    }
    ui_go_home();
    if (p == DP_TODAY) ui_go_page(PAGE_TODAY, false);
    else if (p == DP_MESSAGES) ui_go_page(PAGE_PHONE, false);
}

/* One command of the AI. true: the settings changed. */
static bool run_command(const devcmd_t *c)
{
    settings_t *s = &s_app.set;
    switch (c->id) {
    case DC_TIMER: app_timer_start((uint32_t)c->a); return false;
    case DC_TIMER_PAUSE: app_timer_pause(); return false;
    case DC_TIMER_STOP: app_timer_stop(); return false;
    case DC_STOPWATCH:
        if (c->a < 0) sw_reset(&s_app.sw);
        else if (c->a) sw_start(&s_app.sw, hal_millis());
        else sw_stop(&s_app.sw, hal_millis());
        return false;
    case DC_POMODORO:
        if (c->a) app_pomo_start();
        else app_pomo_stop();
        return false;
    case DC_WATER: app_water_add(); return false;
    case DC_SCREEN_OFF: s_app.after_answer = AFTER_DARK; return false;
    case DC_LIGHT:
        if (c->a) helper_open_torch();
        else ui_go_home();
        return false;
    case DC_OPEN: open_page((devpage_t)c->a); return false;
    case DC_FIND_PHONE: app_phone_ring(); return false;
    case DC_CLEAR: app_phone_clear(); return false;
    case DC_RESTART: s_app.after_answer = AFTER_RESTART; return false;
    case DC_POWER_OFF: s_app.after_answer = AFTER_POWER_OFF; return false;
    case DC_THEME:
        if (s->theme != c->a) s_app.after_answer = AFTER_THEME;
        return false;
    case DC_ALARM:
        s->alarm_on = true;
        s->alarm_h = (uint8_t)c->a;
        s->alarm_m = (uint8_t)c->b;
        s->alarm_days = (uint8_t)c->c;
        break;
    case DC_ALARM_ON: s->alarm_on = c->a; break;
    case DC_WATER_EVERY: s->water_min = (uint8_t)c->a; break;
    case DC_STAND_EVERY: s->stand_min = (uint8_t)c->a; break;
    case DC_BEDTIME:
        s->bedtime_on = true;
        s->bed_h = (uint8_t)c->a;
        s->bed_m = (uint8_t)c->b;
        break;
    case DC_BEDTIME_ON: s->bedtime_on = c->a; break;
    case DC_VOLUME: set_volume(c->a); break;
    case DC_VOLUME_BY: set_volume((s->sound ? s->volume : 0) + c->a); break;
    case DC_BRIGHTNESS: s->brightness = (uint8_t)c->a; break;
    case DC_BRIGHTNESS_BY: s->brightness = (uint8_t)LV_CLAMP(10, s->brightness + c->a, 100); break;
    case DC_SOUND: s->sound = c->a; break;
    case DC_QUIET: s->quiet_night = c->a; break;
    case DC_LISTEN: s->wake_word = c->a; break;
    case DC_CLOCK: s->dock_clock = c->a; break;
    case DC_SCREEN_AFTER: s->screen_off_s = (uint8_t)c->a; break;
    case DC_GOAL: s->step_goal = (uint16_t)c->a; break;
    default: return false;
    }
    return true;
}

static void apply_action(const char *a)
{
    devcmd_t c;
    bool changed = false;
    while (devcmd_next(&a, &c)) changed |= run_command(&c);
    if (changed) app_settings_changed();
    s_app.dirty = true;
    ui_refresh();
}

/* What would cut her off happens when she has said her answer. */
static void after_answer(uint32_t now, bool speaking)
{
    if (!s_app.after_answer) return;
    if (speaking) s_app.after_ms = now + 400;
    if ((int32_t)(now - s_app.after_ms) < 0) return;
    const uint8_t what = s_app.after_answer;
    s_app.after_answer = 0;
    if (what == AFTER_DARK) {
        ui_go_home();
        ui_screen_off();
    } else if (what == AFTER_RESTART) {
        app_restart();
    } else if (what == AFTER_POWER_OFF) {
        app_power_off();
    } else {
        s_app.set.theme = !s_app.set.theme;
        app_settings_changed();
        ui_restyle((ui_theme_t)s_app.set.theme);
    }
}

#define LONG_ANSWER 330   /* bytes: more does not fit into the bubble */

static void handle_ai(const hal_ai_msg_t *m)
{
    switch (m->kind) {
    case HAL_AI_THINKING:
        s_app.thinking = true;
        ui_set_thinking(true);
        break;
    case HAL_AI_REPLY: {
        const bool asked = s_app.thinking;
        thinking_end();
        ui_wake_screen();
        pet_face_t f = PET_FACE_HAPPY;
        pet_face_from_name(m->face, &f);
        size_t len = strlen(m->text);
        uint32_t ms = (uint32_t)(2500 + len * 45);
        if (ms > 12000) ms = 12000;
        if (asked) ui_go_home();      /* the answer is on her face; a page she opens comes after it */
        ui_react(f, ms, SFX_NONE);
        if (len > LONG_ANSWER) ui_read(m->heard, m->text);
        else if (len) ui_say(m->text, ms);
        s_ai_talking = true;
        s_app.after_answer = 0;
        s_app.after_ms = hal_millis() + LV_MIN(ms, 3000);
        apply_action(m->action);
        break;
    }
    case HAL_AI_ERROR: ai_failed(m->text); break;
    default: break;
    }
}

/* ---- timers ---------------------------------------------------------------------------------------- */
/* "Starts in 10 minutes" for the phone's events (titles stay on the device). */
#define CAL_LEAD_S 600
static void check_calendar(int64_t now)
{
    static int64_t next_prune;
    if (now >= next_prune) {
        next_prune = now + 3600;
        if (cal_prune(&s_app.cal, now)) {
            s_app.cal_dirty = true;
            ui_calendar_changed();
        }
    }
    const cal_event_t *e = cal_due(&s_app.cal, now, CAL_LEAD_S);
    if (!e) return;
    s_app.cal_dirty = true;
    const int mins = (int)((e->ts - now + 59) / 60);
    char buf[CAL_TITLE + 48];
    snprintf(buf, sizeof(buf), "%d минуттан кейін: %s", mins < 1 ? 1 : mins, e->title[0] ? e->title : "іс");
    ui_wake_screen();
    ui_go_home();
    ui_react(PET_FACE_SURPRISED, 2500, SFX_REMINDER);
    ui_say(buf, 6000);
}

static void check_helpers(int64_t now)
{
    check_calendar(now);
    if (s_app.timer_end && now >= s_app.timer_end) {
        s_app.timer_end = 0;
        s_app.timer_total_s = 0;
        ui_wake_screen();
        ui_go_home();
        ui_react(PET_FACE_SURPRISED, 2500, SFX_TIMER_DONE);
        ui_burst(FX_NOTE, 6);
        say(L_TIMER_DONE);
    }
    if (s_app.pomo != POMO_IDLE && now >= s_app.pomo_end) {
        ui_wake_screen();
        if (s_app.pomo == POMO_WORK) {
            s_app.today.pomodoros++;
            s_app.pomo = POMO_BREAK;
            s_app.pomo_end = now + POMO_BREAK_S;
            ui_react(PET_FACE_HAPPY, 3000, SFX_WIN);
            ui_burst(FX_STAR, 8);
            say(L_POMO_WORK_DONE);
        } else {
            s_app.pomo = POMO_IDLE;
            s_app.pomo_end = 0;
            ui_react(PET_FACE_HAPPY, 2000, SFX_REMINDER);
            say(L_POMO_BREAK_DONE);
        }
        s_app.dirty = true;
    }
}

static bool phone_send(const char *line) { return hal_phone_send(line); }

/* An alarm or a call: a song that plays here gives way at once, and the phone stops sending it. */
static void song_stop(void)
{
    if (!s_app.phone.singing) return;
    s_app.phone.singing = false;
    hal_voice_stop();
    char l[64];
    if (gb_fmt_music(l, sizeof(l), "pause")) phone_send(l);
}

static void check_clock_events(int64_t now)
{
    struct tm tm;
    hal_local_time(&tm);
    const int mins = tm.tm_hour * 60 + tm.tm_min;
    const int32_t day = app_local_day();
    const int32_t epoch_min = (int32_t)(now / 60);

    /* alarm */
    if (s_app.set.alarm_on && hal_time_valid() && mins == s_app.set.alarm_h * 60 + s_app.set.alarm_m &&
        s_app.alarm_fired_minute != epoch_min) {
        int wd = (tm.tm_wday + 6) % 7;   /* Monday = 0 */
        if (s_app.set.alarm_days & (1u << wd)) {
            s_app.alarm_fired_minute = epoch_min;
            s_app.alarm_ringing = true;
            song_stop();
            s_app.alarm_started = now;
            hal_set_volume(alarm_volume(s_app.set.volume));   /* audible even with sounds off */
            ui_wake_screen();
            ui_alarm_overlay(true, "Оятқыш", line_pick(L_ALARM, hal_rand()));
            hal_sfx(SFX_ALARM);
        }
    }

    bool daytime = tm.tm_hour >= 8 && tm.tm_hour < 21;
    if (s_app.set.water_min && s_app.next_water && now >= s_app.next_water) {
        s_app.next_water = now + s_app.set.water_min * 60;
        if (daytime) {
            ui_wake_screen();
            ui_go_home();
            ui_react(PET_FACE_HAPPY, 2000, SFX_REMINDER);
            ui_burst(FX_BUBBLE, 6);
            say(L_WATER);
        }
    }
    if (s_app.set.stand_min && s_app.next_stand && now >= s_app.next_stand) {
        s_app.next_stand = now + s_app.set.stand_min * 60;
        bool walked_recently = now - s_last_steps_at < 10 * 60;
        if (daytime && tm.tm_hour < 20 && !walked_recently) {
            ui_wake_screen();
            ui_go_home();
            ui_react(PET_FACE_SURPRISED, 1500, SFX_REMINDER);
            say(L_STAND);
        }
    }
    if (s_app.set.bedtime_on && mins == s_app.set.bed_h * 60 + s_app.set.bed_m && s_app.bedtime_said_day != day) {
        s_app.bedtime_said_day = day;
        ui_wake_screen();
        ui_go_home();
        ui_react(PET_FACE_SLEEPY, 3000, SFX_SLEEP);
        say(L_BEDTIME);
    }
    if (s_app.greeted_day != day && tm.tm_hour >= 6 && tm.tm_hour < 11 && ui_screen_on()) {
        s_app.greeted_day = day;
        ui_react(PET_FACE_HAPPY, 2000, SFX_HAPPY);
        morning_brief();
        app_ai_event("morning");
    }
    if (s_app.prof.bday_m && s_app.bday_said_day != day && tm.tm_hour >= 8 && tm.tm_hour < 22 &&
        profile_birthday(&s_app.prof, tm.tm_mon + 1, tm.tm_mday) && hal_time_valid()) {
        s_app.bday_said_day = day;
        char hb[96];
        snprintf(hb, sizeof(hb), "Туған күніңмен, %s!", s_app.prof.owner[0] ? s_app.prof.owner : "досым");
        ui_wake_screen();
        ui_go_home();
        ui_react(PET_FACE_HAPPY, 4000, SFX_EVOLVE);
        ui_burst(FX_STAR, 14);
        ui_say(hb, 7000);
    }
    if (s_app.today.day != day) {
        memset(&s_app.today, 0, sizeof(s_app.today));
        s_app.today.day = day;
        s_app.dirty = true;
    }
}

/* ---- phone ------------------------------------------------------------------------------------- */

/* Copies src into dst, cut on a UTF-8 character boundary when it does not fit. */
static void copy_text(char *dst, size_t cap, const char *src)
{
    size_t n = strlen(src);
    if (n >= cap) {
        n = cap - 1;
        while (n && ((unsigned char)src[n] & 0xC0) == 0x80) n--;
    }
    memcpy(dst, src, n);
    dst[n] = 0;
}

/* Morning hello with the phone's weather and today's first event, when we have them. */
static void morning_brief(void)
{
    const phone_t *ph = &s_app.phone;
    char buf[300];
    int n = 0;
    if (s_app.prof.owner[0]) n = snprintf(buf, sizeof(buf), "%s! ", s_app.prof.owner);
    n += snprintf(buf + n, sizeof(buf) - (size_t)n, "%s", line_pick(L_MORNING, hal_rand()));
    const int64_t now = hal_clock();
    if (ph->weather_ok && now - ph->weather_at < 12 * 3600 && n < (int)sizeof(buf))
        n += snprintf(buf + n, sizeof(buf) - (size_t)n, " %s: %+d°, %s.", ph->place, (int)ph->temp_c, ph->sky);
    const cal_event_t *ev[CAL_MAX];
    const int count = cal_on_day(&s_app.cal, app_local_day(), s_app.set.utc_offset_min, ev, CAL_MAX);
    if (count && n < (int)sizeof(buf)) {
        const cal_event_t *first = ev[0];
        time_t lt = (time_t)(first->ts + s_app.set.utc_offset_min * 60);
        struct tm tm;
        gmtime_r(&lt, &tm);
        if (first->all_day)
            n += snprintf(buf + n, sizeof(buf) - (size_t)n, " Бүгін %d іс: %s.", count, first->title);
        else
            n += snprintf(buf + n, sizeof(buf) - (size_t)n, " Бүгін %d іс: %02d:%02d %s.", count, tm.tm_hour,
                          tm.tm_min, first->title);
    }
    (void)n;
    ui_say(buf, 7000);
}

static void find_start(void)
{
    phone_t *ph = &s_app.phone;
    if (ph->finding) return;
    ph->finding = true;
    ph->find_beep_ms = hal_millis() - FIND_BEEP_MS;   /* beep right away */
    hal_set_volume(alarm_volume(s_app.set.volume));    /* audible even with sounds off */
    ui_wake_screen();
    ui_go_home();
    ui_react(PET_FACE_SURPRISED, 2500, SFX_NONE);
    say(L_FIND);
    ui_phone_find(true);
}

void app_phone_find_stop(void)
{
    phone_t *ph = &s_app.phone;
    if (!ph->finding) return;
    ph->finding = false;
    hal_set_volume(s_app.set.sound ? s_app.set.volume : 0);
    ui_phone_find(false);
    ui_react(PET_FACE_HAPPY, 1500, SFX_HAPPY);
}

/* Our calendar ids, so Gadgetbridge can send the events we miss and delete the stale ones. */
static void cal_send_ids(void)
{
    int64_t ids[CAL_MAX];
    const int n = cal_ids(&s_app.cal, ids, CAL_MAX);
    char l[CAL_MAX * 21 + 64];
    if (gb_fmt_cal_sync(l, sizeof(l), ids, n)) phone_send(l);
}

/* The name typed in the Edith app is the name on the owner's card too. */
static void owner_named(const char *name)
{
    char cut[sizeof(s_app.prof.owner)];
    copy_text(cut, sizeof(cut), name);
    if (!strcmp(cut, s_app.prof.owner)) return;
    copy_text(s_app.prof.owner, sizeof(s_app.prof.owner), cut);
    copy_text(s_app.set.owner, sizeof(s_app.set.owner), name);
    hal_store_save("prof", &s_app.prof, sizeof(s_app.prof));
    s_app.dirty = true;
}

static void way_forget(void)
{
    s_app.phone.path_n = 0;
    s_app.phone.map_len = 0;
    s_app.phone.pos_on = false;
}

void app_phone_event(const gb_event_t *e)
{
    phone_t *ph = &s_app.phone;
    switch (e->type) {
    case GB_NOTIFY: {
        const notif_t *n = notif_add(ph->notifs, e, hal_clock());
        ph->notif_ver++;
        if (!n || s_app.pomo == POMO_WORK) break;   /* focus: it waits in the list, calls still ring */
        ui_wake_screen();
        if (!ph->call_active) {
            ui_react(PET_FACE_SURPRISED, 600, SFX_ALERT);
            ui_phone_notify(n);
        }
        break;
    }
    case GB_NOTIFY_DEL:
        if (notif_remove(ph->notifs, e->id)) ph->notif_ver++;
        ui_phone_notify_gone(e->id);
        break;
    case GB_CALL:
        if (e->call == GB_CALL_INCOMING) {
            ph->call_active = true;
            song_stop();
            copy_text(ph->caller, sizeof(ph->caller), e->title);
            copy_text(ph->number, sizeof(ph->number), e->sender);
            ui_wake_screen();
            ui_phone_call(true);
            ui_react(PET_FACE_SURPRISED, 1500, SFX_ALERT);
        } else if (ph->call_active) {
            ph->call_active = false;
            ui_phone_call(false);
        }
        break;
    case GB_MUSIC_INFO:
        copy_text(ph->track, sizeof(ph->track), e->title);
        copy_text(ph->artist, sizeof(ph->artist), e->sender);
        break;
    case GB_MUSIC_STATE: ph->playing = e->playing; break;
    case GB_NAV: {
        const bool began = e->on && !ph->nav_on;
        const bool turn = e->on && (began || e->nav != ph->nav_action || strcmp(e->title, ph->nav_street) != 0);
        ph->nav_on = e->on;
        ph->nav_at = hal_clock();
        ph->nav_action = e->nav;
        copy_text(ph->nav_street, sizeof(ph->nav_street), e->title);
        copy_text(ph->nav_dist, sizeof(ph->nav_dist), e->sender);
        copy_text(ph->nav_eta, sizeof(ph->nav_eta), e->src);
        ph->nav_pic = e->icon_len == GB_ICON_BYTES;
        if (ph->nav_pic) memcpy(ph->nav_icon, e->body, GB_ICON_BYTES);
        if (!e->on) way_forget();
        else if (e->along >= 0) ph->path_along = e->along;
        if (turn) ui_wake_screen();
        if (began && !ph->call_active && !s_app.alarm_ringing) helper_open_nav();
        ui_nav_changed();
        ui_refresh();
        break;
    }
    case GB_WEATHER:
        ph->weather_ok = true;
        ph->weather_at = hal_clock();
        copy_text(ph->place, sizeof(ph->place), e->title);
        copy_text(ph->sky, sizeof(ph->sky), e->body);
        ph->temp_c = e->temp_c;
        ph->hi_c = e->hi_c;
        ph->lo_c = e->lo_c;
        break;
    case GB_FIND:
        if (e->on) find_start();
        else app_phone_find_stop();
        break;
    case GB_CALENDAR:
        if (cal_put(&s_app.cal, e->id, e->ts, e->dur_s, e->all_day, e->title)) s_app.cal_dirty = true;
        ui_calendar_changed();
        break;
    case GB_CALENDAR_DEL:
        if (cal_del(&s_app.cal, e->id)) s_app.cal_dirty = true;
        ui_calendar_changed();
        break;
    case GB_CAL_SYNC: cal_send_ids(); break;
    case GB_APP:
        ph->ai = e->on;
        if (e->title[0]) owner_named(e->title);
        break;
    case GB_SAY:
        if (e->music || !e->on) {
            ph->singing = e->on && s_app.set.sound && s_app.set.volume;
            s_song_ms = hal_millis();
        }
        s_ai_talking = e->on;
        break;
    case GB_PATH:
        ph->path_n = (uint8_t)(e->icon_len / 2);
        memcpy(ph->path, e->body, e->icon_len);
        ph->path_ver++;
        ph->path_along = 0;
        copy_text(ph->path_to, sizeof(ph->path_to), e->title);
        copy_text(ph->path_len, sizeof(ph->path_len), e->sender);
        copy_text(ph->path_time, sizeof(ph->path_time), e->src);
        ph->nav_on = true;
        ph->nav_pic = false;
        ph->nav_at = hal_clock();
        ph->nav_action = GB_NAV_CONTINUE;
        copy_text(ph->nav_street, sizeof(ph->nav_street), e->title);
        copy_text(ph->nav_dist, sizeof(ph->nav_dist), e->sender);
        ph->nav_eta[0] = 0;
        ui_wake_screen();
        if (!ph->call_active && !s_app.alarm_ringing && !ui_nav_open()) helper_open_nav();
        ui_nav_changed();
        ui_refresh();
        break;
    case GB_MAP: {
        if (!ph->nav_on) break;
        static BIGVAR uint8_t tile[NM_BYTES];
        memcpy(tile, e->body, e->icon_len);
        ph->map = tile;
        ph->map_len = e->icon_len;
        ph->map_trip = e->id;
        ph->map_ver++;
        ui_nav_changed();
        break;
    }
    case GB_POS: {
        if (!ph->nav_on) break;
        const bool faster = e->over && !(ph->pos_on && ph->over);
        ph->nav_at = hal_clock();
        ph->pos_on = true;
        ph->pos_ms = hal_millis();
        ph->pos_trip = e->id;
        ph->pos_x = e->x;
        ph->pos_y = e->y;
        ph->pos_dir = e->dir;
        ph->kmh = e->kmh;
        ph->limit = e->limit;
        ph->low = e->low;
        ph->over = e->over;
        if (faster) ui_wake_screen();
        ui_nav_moved();
        break;
    }
    case GB_AI: {
        if (s_app.listening) break;
        if (e->asks) {   /* she speaks first: not into a call, an alarm or work */
            if (s_app.thinking || ph->call_active || s_app.alarm_ringing) break;
            if (!e->sender[0] && (s_app.pomo == POMO_WORK || quiet_now())) break;   /* a command typed on the phone still counts */
        } else if (!s_app.answer_by_ms) {
            break;       /* too late, or not asked */
        }
        static BIGVAR hal_ai_msg_t m;   /* off the stack */
        memset(&m, 0, sizeof(m));
        m.kind = e->on ? HAL_AI_REPLY : HAL_AI_ERROR;
        copy_text(m.face, sizeof(m.face), e->src);
        copy_text(m.text, sizeof(m.text), e->body);
        copy_text(m.heard, sizeof(m.heard), e->title);
        copy_text(m.action, sizeof(m.action), e->sender);
        handle_ai(&m);
        const bool voice = e->spoken && s_app.set.sound && s_app.set.volume && !quiet_now();
        if (e->on && !voice) ui_sfx(SFX_WAKE);   /* a sound says the answer is there */
        if (e->on && e->more) {
            const size_t n = strlen(e->body);
            s_app.more = true;
            s_app.more_voice = voice;
            s_app.more_ms = hal_millis() + (voice ? 5000 : (uint32_t)(n > 160 ? 5000 : 800 + n * 26));
        }
        break;
    }
    case GB_TIME:
        if (gb_should_set_clock(hal_time_valid(), hal_clock(), e->ts)) hal_set_time(e->ts);
        if (e->tz_min != s_app.set.utc_offset_min && e->tz_min >= -12 * 60 && e->tz_min <= 14 * 60) {
            s_app.set.utc_offset_min = (int16_t)e->tz_min;
            app_settings_changed();
        }
        break;
    default: break;
    }
    ui_phone_changed();
}

bool app_phone_call_active(void) { return s_app.phone.call_active; }

void app_phone_call_answer(bool accept)
{
    char l[64];
    gb_fmt_call(l, sizeof(l), accept ? "accept" : "reject");
    phone_send(l);
    s_app.phone.call_active = false;
    ui_phone_call(false);
}

void app_phone_music(const char *cmd)
{
    char l[64];
    gb_fmt_music(l, sizeof(l), cmd);
    if (!phone_send(l)) return;
    if (!strcmp(cmd, "play")) s_app.phone.playing = true;
    else if (!strcmp(cmd, "pause")) s_app.phone.playing = false;
    ui_phone_changed();
}

void app_phone_ring(void)
{
    char l[64];
    gb_fmt_find_phone(l, sizeof(l), true);
    if (phone_send(l)) ui_toast("Телефон шырылдап жатыр");
    else ui_toast("Телефон қосылмаған");
}

void app_phone_dismiss(int64_t id)
{
    char l[80];
    gb_fmt_notify(l, sizeof(l), "dismiss", id);
    phone_send(l);
    if (notif_remove(s_app.phone.notifs, id)) s_app.phone.notif_ver++;
    ui_phone_changed();
}

void app_phone_clear(void)
{
    notif_clear(s_app.phone.notifs);
    s_app.phone.notif_ver++;
    ui_phone_changed();
}

static void phone_hello(void)
{
    char l[96];
    gb_fmt_version(l, sizeof(l), hal_version());
    phone_send(l);
    gb_fmt_status(l, sizeof(l), hal_battery_percent(), hal_charging());
    phone_send(l);
    cal_send_ids();   /* Gadgetbridge drops what it deleted and sends what we miss (if calendar sync is on) */
}

/* Connection changes and the periodic battery / step reports. */
static void nav_end(void)
{
    s_app.phone.nav_on = false;
    way_forget();
    ui_nav_changed();
    ui_refresh();
}

static void phone_link(int64_t now)
{
    phone_t *ph = &s_app.phone;
    const hal_phone_state_t st = hal_phone_state();
    /* a map closed without a word leaves an old turn behind */
    if (ph->nav_on && (now - ph->nav_at > NAV_STALE_S || now < ph->nav_at)) nav_end();
    if (st != (hal_phone_state_t)ph->state) {
        if (st == HAL_PHONE_CONNECTED) {
            phone_hello();
            ph->charging = hal_charging();
            ph->next_status = now + PHONE_STATUS_S;
            ph->next_steps = now + PHONE_STEPS_S;
            ph->steps_sent = s_app.today.steps;
            ui_toast(line_pick(L_PHONE_ON, hal_rand()));
        } else if (ph->state == HAL_PHONE_CONNECTED) {
            if (ph->call_active) {
                ph->call_active = false;
                ui_phone_call(false);
            }
            if (ph->nav_on) nav_end();
            ph->ai = false;
            if (s_app.listening && s_app.asked_phone) app_listen_stop();
            if (s_app.answer_by_ms) ai_failed("Телефонмен байланыс үзілді.");
            ui_toast(line_pick(L_PHONE_OFF, hal_rand()));
        }
        ph->state = (uint8_t)st;
        ui_phone_changed();
    }
    if (st != HAL_PHONE_CONNECTED) return;
    char l[96];
    if (now >= ph->next_status || hal_charging() != ph->charging) {
        ph->charging = hal_charging();
        ph->next_status = now + PHONE_STATUS_S;
        gb_fmt_status(l, sizeof(l), hal_battery_percent(), ph->charging);
        phone_send(l);
    }
    if (now >= ph->next_steps) {
        ph->next_steps = now + PHONE_STEPS_S;
        if (gb_steps_report(ph->steps_sent, s_app.today.steps, l, sizeof(l)) && phone_send(l))
            ph->steps_sent = s_app.today.steps;
    }
}

/* ---- the web page: profile and Wi-Fi over USB ------------------------------------------------ */
static void profile_saved(unsigned changed)
{
    if (changed & PL_CHANGED_PROFILE) {
        hal_store_save("prof", &s_app.prof, sizeof(s_app.prof));
        snprintf(s_app.set.owner, sizeof(s_app.set.owner), "%s", s_app.prof.owner);
        s_app.dirty = true;
    }
    ui_wake_screen();
    if (changed & PL_CHANGED_NET) {
        ui_react(PET_FACE_HAPPY, 2500, SFX_HAPPY);
        ui_say("Wi-Fi сақталды. Қайта қосыламын...", 4000);
        s_app.restart_at = hal_clock() + 4;
    } else if (changed & PL_CHANGED_PROFILE) {
        char hi[80];
        if (s_app.prof.owner[0]) snprintf(hi, sizeof(hi), "Сақтадым! Сәлем, %s!", s_app.prof.owner);
        else snprintf(hi, sizeof(hi), "Сақтадым!");
        ui_go_home();
        ui_react(PET_FACE_HAPPY, 2500, SFX_HAPPY);
        ui_burst(FX_HEART, 6);
        ui_say(hi, 4000);
    }
}

static void serial_tick(void)
{
    static char line[PROFILE_LINE_MAX], out[PROFILE_LINE_MAX];   /* off the LVGL task stack */
    static netcfg_t net;                                         /* holds the Wi-Fi password: never logged */
    for (int i = 0; i < 2 && hal_serial_poll(line, sizeof(line)); i++) {
        hal_net_get(&net);
        unsigned changed = 0;
        char err[24];
        switch (profile_line(line, &s_app.prof, &net, &changed, err, sizeof(err))) {
        case PL_QUERY:
            if (profile_reply(&s_app.prof, &net, hal_version(), out, sizeof(out))) hal_serial_write(out);
            break;
        case PL_SAVED:
            if ((changed & PL_CHANGED_NET) && !hal_net_save(&net)) {
                hal_serial_write("EDITH ERR store");
                break;
            }
            hal_serial_write("EDITH OK");
            if (changed) profile_saved(changed);
            break;
        case PL_ERROR:
            snprintf(out, sizeof(out), "EDITH ERR %s", err);
            hal_serial_write(out);
            break;
        default: break;
        }
        memset(&net, 0, sizeof(net));
        memset(line, 0, sizeof(line));   /* the line may carry the password too */
    }
}

/* ---- power ------------------------------------------------------------------------------------- */
static void power_off_cb(lv_timer_t *t)
{
    (void)t;
    hal_power_off();
}

void app_power_off(void)
{
    s_app.cal_dirty = true;
    app_save_now();
    ui_go_home();
    ui_react(PET_FACE_SLEEPY, 2000, SFX_SLEEP);
    ui_say("Сау бол! Қосу үшін PWR батырмасын бас.", 2000);
    lv_timer_t *t = lv_timer_create(power_off_cb, 1800, NULL);
    lv_timer_set_repeat_count(t, 1);
}

void app_restart(void)
{
    s_app.restart_at = 0;
    s_app.cal_dirty = true;
    app_save_now();
    hal_restart();
}

static void tick_1s(lv_timer_t *t)
{
    (void)t;
    const int64_t now = hal_clock();
    if (s_app.alarm_ringing && alarm_timed_out(s_app.alarm_started, now)) alarm_stop();   /* nobody answered */
    check_helpers(now);
    check_clock_events(now);
    if (s_app.restart_at && now >= s_app.restart_at) app_restart();

    if (((s_app.dirty || s_app.cal_dirty) && now - s_app.last_save >= SAVE_EVERY_S) || now - s_app.last_save >= 300) app_save_now();
    if (ui_screen_on()) ui_refresh();
    ui_tick_1s();
}

/* Clock stepped (first network time after booting with a guessed clock): shift every deadline so
 * timers keep their remaining time. */
static void apply_time_jump(int64_t d)
{
    int64_t *ts[] = {&s_app.timer_end, &s_app.pomo_end, &s_app.next_water, &s_app.next_stand,
                     &s_app.last_save, &s_last_ai_event, &s_last_steps_at, &s_app.alarm_started,
                     &s_app.phone.next_status, &s_app.phone.next_steps, &s_app.phone.weather_at,
                     &s_app.restart_at};
    for (size_t i = 0; i < sizeof(ts) / sizeof(ts[0]); i++)
        if (*ts[i]) *ts[i] += d;
    s_app.dirty = true;
}

static void tick_fast(lv_timer_t *t)
{
    (void)t;
    int64_t jump = hal_take_time_jump();
    if (jump) apply_time_jump(jump);
    static BIGVAR hal_ai_msg_t m;   /* ~800 bytes: keep it off the LVGL task stack */
    while (hal_ai_poll(&m)) handle_ai(&m);
    bool busy = hal_audio_busy();
    if (s_ai_talking && !busy) s_ai_talking = false;
    if (s_app.phone.singing) {
        static uint32_t note_ms;
        if (busy) s_song_ms = hal_millis();
        else if (hal_millis() - s_song_ms > 3000) s_app.phone.singing = false;
        if (busy && ui_screen_on() && hal_millis() - note_ms > 2600) {
            note_ms = hal_millis();
            ui_burst(FX_NOTE, 2);
        }
    }
    ui_set_talking(s_ai_talking && busy);
    if (s_app.listening) face_set_mic_level(ui_face(), hal_mic_level());
    wake_tick(busy);
    after_answer(hal_millis(), busy);
    if (s_app.alarm_ringing && !busy) hal_sfx(SFX_ALARM);

    serial_tick();
    static BIGVAR gb_event_t ev;    /* ~800 bytes: off the stack too */
    for (int i = 0; i < 4 && hal_phone_poll(&ev); i++) app_phone_event(&ev);
    phone_link(hal_clock());
    if (s_app.answer_by_ms && (int32_t)(hal_millis() - s_app.answer_by_ms) >= 0) ai_failed("Телефоннан жауап болмады.");
    phone_t *ph = &s_app.phone;
    if (ph->finding) {
        ui_activity();   /* keep the screen on */
        if (!busy && hal_millis() - ph->find_beep_ms >= FIND_BEEP_MS) {
            ph->find_beep_ms = hal_millis();
            hal_sfx(SFX_ALARM);
            face_look_at(ui_face(), (int32_t)(hal_rand() % UI_W), (int32_t)(hal_rand() % UI_H));
        }
    }
}

/* ---- init ----------------------------------------------------------------------------------------- */
void app_init(void)
{
    memset(&s_app, 0, sizeof(s_app));
    static notif_store_t *notifs;   /* ~14 KB: heap, which puts it in PSRAM on the device */
    if (!notifs) notifs = lv_malloc(sizeof(notif_store_t));
    LV_ASSERT_MALLOC(notifs);
    notif_init(notifs);
    s_app.phone.notifs = notifs;
    const int64_t now = hal_clock();
    settings_load(&s_app.set);
    if (!hal_store_load("pet", &s_app.pet, sizeof(s_app.pet)) || !pet_validate(&s_app.pet)) {
        /* A 1.0.0 save is smaller than pet_t: read it into the same buffer and convert it. */
        static pet_t old;
        if (hal_store_load("pet", &old, pet_save_v3_size()) &&
            pet_migrate_v3(&s_app.pet, &old, pet_save_v3_size()))
            s_app.dirty = true;  /* write it back in the new layout */
        else
            pet_init(&s_app.pet);
    }
    if (pet_rename_default(&s_app.pet)) s_app.dirty = true;   /* an old default name (1.0-1.2) -> Эдит */
    if (!hal_store_load("day", &s_app.today, sizeof(s_app.today))) memset(&s_app.today, 0, sizeof(s_app.today));
    if (!hal_store_load("cal", &s_app.cal, sizeof(s_app.cal)) || !cal_valid(&s_app.cal)) cal_init(&s_app.cal);
    if (!hal_store_load("prof", &s_app.prof, sizeof(s_app.prof)) || !profile_valid(&s_app.prof))
        profile_init(&s_app.prof);
    if (s_app.prof.owner[0]) snprintf(s_app.set.owner, sizeof(s_app.set.owner), "%s", s_app.prof.owner);
    sw_reset(&s_app.sw);

    s_app.last_save = now;
    s_last_steps_at = now;

    hal_set_utc_offset_min(s_app.set.utc_offset_min);
    hal_set_volume(s_app.set.sound ? s_app.set.volume : 0);
    hal_set_brightness(s_app.set.brightness);
    s_app.next_water = s_app.set.water_min ? now + s_app.set.water_min * 60 : 0;
    s_app.next_stand = s_app.set.stand_min ? now + s_app.set.stand_min * 60 : 0;
    s_app.bedtime_said_day = -1;
    s_app.bday_said_day = -1;
    s_app.greeted_day = app_local_day();      /* the hello below is enough for today's first boot */

    ui_init();
    lv_timer_create(tick_1s, 1000, NULL);
    lv_timer_create(tick_fast, 100, NULL);

    ui_react(PET_FACE_HAPPY, 1800, SFX_HAPPY);
    say(L_HELLO);
    const char *why = hal_reset_reason();
    if (why[0]) {   /* crashed, froze or lost power: say so, the reason is in Settings too */
        char msg[96];
        snprintf(msg, sizeof(msg), "Кенет қайта қосылдым: %s", why);
        ui_toast(msg);
    }
    if (!s_app.set.tips_seen) ui_tips_open();
    ui_refresh();
}
