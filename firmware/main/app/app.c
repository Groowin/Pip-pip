// SPDX-License-Identifier: MIT
#include "bigvar.h"
#include "app.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hal.h"
#include "lines.h"
#include "rules.h"
#include "ui.h"

#define SAVE_EVERY_S   30
#define AI_EVENT_GAP_S 20
#define PHONE_STATUS_S (5 * 60)    /* battery report to the phone */
#define PHONE_STEPS_S  (10 * 60)   /* step report to the phone */
#define NAV_STALE_S    (10 * 60)   /* the map has been silent for this long: the route is over */
#define FIND_BEEP_MS   2000

static app_t s_app;
static uint32_t s_poke_count;
static uint32_t s_poke_window_ms;
static int64_t  s_last_ai_event;
static int64_t  s_last_steps_at;
static bool     s_ai_talking;

app_t *app(void) { return &s_app; }

/* ---- time --------------------------------------------------------------------------------------- */
int32_t app_local_day(void) { return (int32_t)((hal_clock() + s_app.set.utc_offset_min * 60) / 86400); }

int app_local_minutes(void)
{
    struct tm tm;
    hal_local_time(&tm);
    return tm.tm_hour * 60 + tm.tm_min;
}

static int local_hour(void)
{
    if (!hal_time_valid()) return -1;
    return app_local_minutes() / 60;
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

/* ---- reactions ----------------------------------------------------------------------------------- */
static void alert_need(uint32_t fresh)
{
    /* At night with the pet asleep we stay quiet: needs wait for the morning. */
    if (s_app.pet.asleep) return;
    line_id_t l;
    if (fresh & PET_NEED_MEDICINE) l = L_NEED_MED;
    else if (fresh & PET_NEED_FOOD) l = L_NEED_FOOD;
    else if (fresh & PET_NEED_CLEAN) l = L_NEED_CLEAN;
    else if (fresh & PET_NEED_SLEEP) l = L_NEED_SLEEP;
    else if (fresh & PET_NEED_FUN) l = L_NEED_FUN;
    else if (fresh & PET_NEED_LOVE) l = L_NEED_LOVE;
    else return;
    ui_wake_screen();
    ui_sfx(SFX_ALERT);
    if (ui_sub_active()) {   /* busy with a tool or a game: it stays open */
        ui_toast(line_pick(l, hal_rand()));
        return;
    }
    ui_go_home();
    say(l);
}

static void celebrate(line_id_t l, sfx_id_t sfx, const char *ai_event)
{
    ui_wake_screen();
    ui_go_home();
    ui_react(PET_FACE_HAPPY, 3000, sfx);
    ui_burst(FX_SPARKLE, 10);
    say(l);
    app_ai_event(ai_event);
    s_app.dirty = true;
}

/* Something happened to the egg: it leaves a clue about who will hatch (see pet_egg_leaning). */
static void egg_mark(pet_mark_t m)
{
    static const line_id_t CLUE[PET_MARK_COUNT] = { L_EGG_ROCK, L_EGG_DARK, L_EGG_TAP, L_EGG_SHAKE };
    const pet_species_t before = pet_egg_leaning(&s_app.pet);
    pet_egg_mark(&s_app.pet, m);
    const pet_species_t now = pet_egg_leaning(&s_app.pet);
    face_wobble(ui_face(), 500);
    ui_sfx(SFX_POKE);
    if (now != before) {
        ui_burst(FX_SPARKLE, 6);   /* the spots on the shell just changed colour */
        say(CLUE[m]);
    } else if (hal_rand() % 3 == 0) {
        say(CLUE[m]);
    }
    s_app.dirty = true;
    ui_refresh();
}

/* ---- actions --------------------------------------------------------------------------------------- */
pet_result_t app_feed(pet_food_t food)
{
    pet_result_t r = pet_feed(&s_app.pet, food, hal_clock());
    switch (r) {
    case PET_OK:
        ui_react(PET_FACE_EATING, 2400, SFX_EAT);
        ui_burst(FX_CRUMB, 6);
        say(food == PET_FOOD_MEAL ? L_FEED_OK : food == PET_FOOD_SNACK ? L_SNACK_OK : L_FRUIT_OK);
        break;
    case PET_REFUSED_FULL:
        ui_react(PET_FACE_ANGRY, 1200, SFX_ANGRY);
        say(L_FULL);
        break;
    case PET_REFUSED_ASLEEP: say(L_ASLEEP); break;
    case PET_NO_COINS:
        ui_sfx(SFX_ERROR);
        say(L_NO_COINS);
        break;
    case PET_REFUSED_EGG: say(L_EGG); break;
    default: break;
    }
    s_app.dirty = true;
    ui_refresh();
    return r;
}

pet_result_t app_clean(void)
{
    pet_result_t r = pet_clean(&s_app.pet, hal_clock());
    if (r == PET_OK) {
        ui_react(PET_FACE_HAPPY, 2200, SFX_CLEAN);
        ui_burst(FX_BUBBLE, 10);
        say(L_CLEAN_OK);
    } else if (r == PET_NOTHING_TO_DO) {
        say(L_ALREADY_CLEAN);
    } else if (r == PET_REFUSED_EGG) {
        say(L_EGG);
    }
    s_app.dirty = true;
    ui_refresh();
    return r;
}

pet_result_t app_medicine(void)
{
    pet_result_t r = pet_medicine(&s_app.pet, hal_clock());
    if (r == PET_OK) {
        ui_react(PET_FACE_HAPPY, 2000, SFX_MEDICINE);
        ui_burst(FX_SPARKLE, 6);
        say(L_MED_OK);
    } else if (r == PET_REFUSED_NOT_SICK) {
        say(L_NOT_SICK);
    } else if (r == PET_REFUSED_EGG) {
        say(L_EGG);
    }
    s_app.dirty = true;
    ui_refresh();
    return r;
}

pet_result_t app_toggle_sleep(void)
{
    pet_result_t r;
    if (s_app.pet.asleep) {
        r = pet_wake(&s_app.pet, hal_clock());
        if (r == PET_OK) {
            ui_react(PET_FACE_SURPRISED, 1200, SFX_WAKE);
            say(L_WAKE_OK);
        }
    } else {
        r = pet_sleep(&s_app.pet, hal_clock());
        if (r == PET_OK) {
            ui_sfx(SFX_SLEEP);
            say(L_SLEEP_OK);
        } else if (r == PET_REFUSED_EGG) {
            say(L_EGG);
        }
    }
    s_app.dirty = true;
    ui_refresh();
    return r;
}

void app_cuddle(void)
{
    if (pet_is_egg(&s_app.pet)) {
        ui_sfx(SFX_POKE);
        face_wobble(ui_face(), 600);
        say(L_EGG_INTRO);
        return;
    }
    if (s_app.pet.asleep) {
        ui_burst(FX_HEART, 2);
        return;
    }
    pet_result_t r = pet_cuddle(&s_app.pet, hal_clock());
    ui_burst(FX_HEART, r == PET_OK ? 6 : 2);
    if (r == PET_OK) {
        ui_react(PET_FACE_LOVE, 2600, SFX_LOVE);
        say(L_CUDDLE);
        s_app.dirty = true;
        ui_refresh();
    }
}

void app_poke(int32_t x, int32_t y)
{
    face_poke(ui_face(), x, y);
    if (pet_is_egg(&s_app.pet)) {
        egg_mark(PET_MARK_TAP);
        return;
    }
    if (s_app.pet.asleep) {
        ui_sfx(SFX_TAP);
        say(L_ASLEEP);
        return;
    }
    uint32_t ms = hal_millis();
    if (ms - s_poke_window_ms > 8000) {
        s_poke_window_ms = ms;
        s_poke_count = 0;
    }
    s_poke_count++;
    if (s_poke_count >= 6) {
        ui_react(PET_FACE_ANGRY, 1800, SFX_ANGRY);
        ui_say("Жетер енді! Қытығым келеді!", 2200);
        s_poke_count = 0;
        s_poke_window_ms = ms;
        return;
    }
    bool giggle = (hal_rand() % 3) == 0;
    ui_react(giggle ? PET_FACE_HAPPY : PET_FACE_SURPRISED, 900, giggle ? SFX_GIGGLE : SFX_POKE);
    if (s_poke_count == 1 || giggle) say(L_POKE);
}

void app_game_over(int score, bool won)
{
    pet_result_t r = pet_play_result(&s_app.pet, hal_clock(), score, won);
    if (r == PET_OK) s_app.today.games++;
    s_app.dirty = true;
    ui_refresh();
    say(won ? L_WIN : L_LOSE);
    ui_react(won ? PET_FACE_HAPPY : PET_FACE_SAD, 2500, SFX_NONE);
}

/* ---- motion ---------------------------------------------------------------------------------------- */
void app_motion(motion_event_t ev)
{
    if (ev == MOTION_NONE) return;
    if (s_app.alarm_ringing && (ev == MOTION_SHAKE || ev == MOTION_TAP || ev == MOTION_PICKUP)) {
        app_alarm_dismiss();
        return;
    }
    if (ui_reps_open()) return;   /* an exercise, not a cuddle or a shake */
    bool egg = pet_is_egg(&s_app.pet);
    switch (ev) {
    case MOTION_SHAKE:
        ui_wake_screen();
        if (egg) {
            egg_mark(PET_MARK_SHAKE);
            break;
        }
        pet_rough_handling(&s_app.pet, hal_clock());
        face_wobble(ui_face(), 1500);
        ui_react(PET_FACE_DIZZY, 2800, SFX_DIZZY);
        ui_burst(FX_STAR, 6);
        say(L_SHAKE);
        app_ai_event("shake");
        s_app.dirty = true;
        break;
    case MOTION_PICKUP:
        ui_wake_screen();
        if (egg) egg_mark(PET_MARK_ROCK);
        if (egg || s_app.pet.asleep) break;
        ui_react(PET_FACE_SURPRISED, 1500, SFX_SURPRISE);
        say(L_PICKUP);
        break;
    case MOTION_PUTDOWN:
        if (egg || s_app.pet.asleep) break;
        ui_react(PET_FACE_HAPPY, 1200, SFX_NONE);
        if (hal_rand() % 2) say(L_PUTDOWN);
        break;
    case MOTION_FLIP:
        ui_wake_screen();
        if (egg) egg_mark(PET_MARK_DARK);
        if (egg) break;
        ui_react(PET_FACE_SURPRISED, 3000, SFX_SURPRISE);
        say(L_FLIP);
        break;
    case MOTION_UNFLIP:
        if (!egg && !s_app.pet.asleep) ui_react(PET_FACE_HAPPY, 1000, SFX_NONE);
        break;
    case MOTION_TAP:
        /* knock on the case wakes the screen */
        if (!ui_screen_on()) {
            ui_wake_screen();
        } else if (egg) {
            egg_mark(PET_MARK_TAP);
        } else if (!s_app.pet.asleep) {
            ui_react(PET_FACE_SURPRISED, 900, SFX_POKE);
            say(L_TAP);
        }
        break;
    default: break;
    }
    ui_refresh();
}

void app_steps(uint32_t steps)
{
    if (!steps) return;
    uint32_t before = s_app.today.steps;
    s_app.today.steps += steps;
    s_last_steps_at = hal_clock();
    pet_add_steps(&s_app.pet, steps);
    uint32_t goal = s_app.set.step_goal ? s_app.set.step_goal : 6000;
    if (before < goal && s_app.today.steps >= goal) {
        s_app.pet.coins += 10;
        celebrate(L_STEPS, SFX_WIN, "steps_goal");
    } else if (before / 1000 != s_app.today.steps / 1000 && ui_screen_on()) {
        say(L_STEPS);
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
    ui_react(PET_FACE_HAPPY, 2000, SFX_WAKE);
    say(L_MORNING);
}

/* ---- AI ------------------------------------------------------------------------------------------- */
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

/* ---- offline voice commands ("Edith, ...") ------------------------------------------------------- */
static void voice_reply(pet_face_t face, const char *text)
{
    ui_react(face, 1500, SFX_NONE);   /* no sound: the microphone stays open for the next phrase */
    ui_say(text, 0);
}

static bool phone_ready(void)
{
    if (hal_phone_state() == HAL_PHONE_CONNECTED) return true;
    voice_reply(PET_FACE_SAD, "Телефон қосылмаған");
    return false;
}

static void voice_volume(int step)
{
    if (hal_phone_state() == HAL_PHONE_CONNECTED && s_app.phone.playing) {
        app_phone_music(step > 0 ? "volumeup" : "volumedown");
        voice_reply(PET_FACE_HAPPY, step > 0 ? "Қаттырақ" : "Ақырынырақ");
        return;
    }
    int v = (int)s_app.set.volume + step;
    s_app.set.volume = (uint8_t)(v < 0 ? 0 : v > 100 ? 100 : v);
    s_app.set.sound = s_app.set.volume > 0;
    hal_set_volume(s_app.set.sound ? s_app.set.volume : 0);
    s_app.dirty = true;
    char t[40];
    snprintf(t, sizeof(t), "Дыбыс: %u%%", (unsigned)s_app.set.volume);
    voice_reply(PET_FACE_HAPPY, t);
}

static void voice_run(vcmd_t c)
{
    if (c == VC_NONE) return;
    ui_wake_screen();
    char t[64];
    const uint32_t secs = vcmd_timer_seconds(c);
    if (secs) {
        app_timer_start(secs);
        snprintf(t, sizeof(t), "Таймер: %u минут", (unsigned)(secs / 60));
        voice_reply(PET_FACE_HAPPY, t);
        return;
    }
    switch (c) {
    case VC_WAKE:
        ui_go_home();
        ui_react(PET_FACE_SURPRISED, 800, SFX_NONE);
        ui_say("Иә? Тыңдап тұрмын", VLISTEN_ARM_MS);
        break;
    case VC_ASK:
        ui_go_home();
        listen_begin(true);   /* says so itself when the AI is not reachable */
        break;
    case VC_TIME: {
        struct tm tm;
        hal_local_time(&tm);
        snprintf(t, sizeof(t), "Сағат %02d:%02d", tm.tm_hour, tm.tm_min);
        voice_reply(PET_FACE_HAPPY, t);
        break;
    }
    case VC_TIMER_STOP:
        app_timer_stop();
        voice_reply(PET_FACE_IDLE, "Таймер тоқтады");
        break;
    case VC_POMODORO:
        app_pomo_start();
        voice_reply(PET_FACE_HAPPY, "Помодоро: 25 минут жұмыс");
        break;
    case VC_MUSIC_PLAY:
        if (phone_ready()) { app_phone_music("play"); voice_reply(PET_FACE_HAPPY, "Музыка"); }
        break;
    case VC_MUSIC_PAUSE:
        if (phone_ready()) { app_phone_music("pause"); voice_reply(PET_FACE_IDLE, "Кідірттім"); }
        break;
    case VC_MUSIC_NEXT:
        if (phone_ready()) { app_phone_music("next"); voice_reply(PET_FACE_HAPPY, "Келесі ән"); }
        break;
    case VC_MUSIC_PREV:
        if (phone_ready()) { app_phone_music("previous"); voice_reply(PET_FACE_HAPPY, "Алдыңғы ән"); }
        break;
    case VC_VOLUME_UP: voice_volume(+10); break;
    case VC_VOLUME_DOWN: voice_volume(-10); break;
    case VC_FIND_PHONE:
        if (phone_ready()) app_phone_ring();
        break;
    case VC_BREATHE:
        helper_open_breath();
        break;
    case VC_GAME:
        helper_open_games();
        break;
    case VC_SLEEP:
        ui_screen_off();
        break;
    case VC_HOW_ARE_YOU: {
        uint32_t needs = pet_needs(&s_app.pet);
        if (needs) {
            alert_need(needs);
            if (s_app.pet.asleep) voice_reply(PET_FACE_SLEEPY, "Ұйқым келеді...");
        } else {
            voice_reply(PET_FACE_HAPPY, "Керемет! Ал сен қалайсың?");
        }
        break;
    }
    case VC_LOVE:
        ui_go_home();
        app_cuddle();
        break;
    default:
        break;
    }
}

/* Runs every fast tick: switches the voice engine with wake_gate(), runs what was heard and ends
 * hands-free listening. */
static void wake_tick(bool audio_busy)
{
    const uint32_t now = hal_millis();
    const bool ready = app_ai_ready();
    if (hal_name_heard() && !s_app.listening && !s_app.voice.armed)
        voice_run(vlisten_heard(&s_app.voice, vcmd_id(0, false), now, ready));
    const int id = hal_voice_heard();
    if (id >= 0 && !s_app.listening) voice_run(vlisten_heard(&s_app.voice, id, now, ready));
    vlisten_expired(&s_app.voice, now);   /* the bubble times out by itself */
    const wake_inputs_t in = {
        .enabled = s_app.set.wake_word && !s_app.phone.call_active && !s_app.alarm_ringing,
        .screen_on = ui_screen_on(),
        .audio_busy = audio_busy,
        .recording = s_app.listening || s_app.thinking,
        .touching = ui_touching(),
        .charging = hal_charging(),
        .battery = hal_battery_percent(),
    };
    const bool on = wake_gate(&in);
    /* with the AI everything goes to it; the offline phrases take a lot of work, so only without it */
    const bool commands = !ready;
    if (on != s_app.wake_on || commands != s_app.wake_cmds || s_app.set.name_level != s_app.wake_level) {
        s_app.wake_on = on;
        s_app.wake_cmds = commands;
        s_app.wake_level = s_app.set.name_level;
        hal_wake_enable(on, commands, (kws_level_t)s_app.set.name_level);
    }
    hal_phone_voice_allow(s_app.set.sound && !quiet_now() && !s_app.alarm_ringing && !s_app.phone.call_active);
    if (!on && !audio_busy) vlisten_cancel(&s_app.voice);   /* a short sound only pauses it */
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
    struct tm tm;
    hal_local_time(&tm);
    uint32_t needs = pet_needs(p);
    char name[2 * sizeof(p->name)], owner[2 * sizeof(s_app.set.owner)];   /* typed by the owner: escape */
    json_escape(name, sizeof(name), p->name);
    json_escape(owner, sizeof(owner), s_app.set.owner);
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
                     "{\"name\":\"%s\",\"owner\":\"%s\",\"species\":\"%s\",\"legend\":%s,\"stage\":\"%s\",\"form\":\"%s\",\"age_days\":%u,"
                     "\"level\":%u,\"fullness\":%d,\"fun\":%d,\"energy\":%d,\"hygiene\":%d,\"health\":%d,"
                     "\"bond\":%d,\"asleep\":%s,\"sick\":%s,\"poop\":%u,\"coins\":%u,\"steps_today\":%u,"
                     "\"needs\":%u,\"face\":\"%s\",\"time\":\"%02d:%02d\",\"weekday\":%d,"
                     "\"timer_left\":%d,\"alarm\":\"%s%02d:%02d\"%s,\"lang\":\"kk\"}",
                     name, owner, pet_species_id((pet_species_t)p->species), p->legend ? "true" : "false",
                     pet_title_kk(p), pet_form_name_kk((pet_form_t)p->form),
                     (unsigned)pet_age_days(p, hal_clock()), (unsigned)pet_level(p), pet_percent(p->fullness),
                     pet_percent(p->fun), pet_percent(p->energy), pet_percent(p->hygiene), pet_percent(p->health),
                     pet_percent(p->bond), p->asleep ? "true" : "false", p->sick ? "true" : "false", p->poop,
                     (unsigned)p->coins, (unsigned)s_app.today.steps, (unsigned)needs, pet_face_name(pet_face(p)),
                     tm.tm_hour, tm.tm_min, tm.tm_wday, app_timer_left(), s_app.set.alarm_on ? "" : "off ",
                     s_app.set.alarm_h, s_app.set.alarm_m, weather);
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
    char json[840];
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
    say(L_THINKING);
}

void app_ai_event(const char *event)
{
    if (!bridge_ai() || s_app.listening || s_app.thinking) return;
    int64_t now = hal_clock();
    if (now - s_last_ai_event < AI_EVENT_GAP_S && strcmp(event, "hatch") != 0 &&
        strcmp(event, "evolve") != 0 && strcmp(event, "legend") != 0)
        return;
    s_last_ai_event = now;
    char json[840];
    app_state_json(json, sizeof(json));
    hal_ai_event(event, json);
}

static void apply_action(const char *a)
{
    if (!a || !a[0]) return;
    int v1 = 0, v2 = 0;
    if (sscanf(a, "timer:%d", &v1) == 1 && v1 > 0) {
        app_timer_start((uint32_t)v1);
    } else if (sscanf(a, "alarm:%d:%d", &v1, &v2) == 2 && v1 >= 0 && v1 < 24 && v2 >= 0 && v2 < 60) {
        s_app.set.alarm_on = true;
        s_app.set.alarm_h = (uint8_t)v1;
        s_app.set.alarm_m = (uint8_t)v2;
        s_app.set.alarm_days = 0x7F;
        app_settings_changed();
    } else if (sscanf(a, "remind:water:%d", &v1) == 1 && v1 >= 0 && v1 <= 240) {
        s_app.set.water_min = (uint8_t)v1;
        app_settings_changed();
    } else if (sscanf(a, "remind:stand:%d", &v1) == 1 && v1 >= 0 && v1 <= 240) {
        s_app.set.stand_min = (uint8_t)v1;
        app_settings_changed();
    } else if (strcmp(a, "pomodoro") == 0) {
        app_pomo_start();
    } else if (strcmp(a, "feed") == 0) {
        pet_feed(&s_app.pet, PET_FOOD_MEAL, hal_clock());
    } else if (strcmp(a, "clean") == 0) {
        pet_clean(&s_app.pet, hal_clock());
    } else if (strcmp(a, "sleep") == 0) {
        pet_sleep(&s_app.pet, hal_clock());
    } else if (strcmp(a, "medicine") == 0) {
        pet_medicine(&s_app.pet, hal_clock());
    }
    s_app.dirty = true;
    ui_refresh();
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
        thinking_end();
        ui_wake_screen();
        pet_face_t f = PET_FACE_HAPPY;
        pet_face_from_name(m->face, &f);
        size_t len = strlen(m->text);
        uint32_t ms = (uint32_t)(2500 + len * 45);
        if (ms > 12000) ms = 12000;
        ui_react(f, ms, SFX_NONE);
        if (len > LONG_ANSWER) ui_read(m->heard, m->text);
        else if (len) ui_say(m->text, ms);
        s_ai_talking = true;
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
            s_app.pet.coins += 2;
            s_app.pet.xp += 3;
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
    if (s_app.greeted_day != day && tm.tm_hour >= 6 && tm.tm_hour < 11 && ui_screen_on() &&
        !pet_is_egg(&s_app.pet) && !s_app.pet.asleep) {
        s_app.greeted_day = day;
        ui_react(PET_FACE_HAPPY, 2000, SFX_HAPPY);
        morning_brief();
        app_ai_event("morning");
    }
    if (s_app.prof.bday_m && s_app.bday_said_day != day && tm.tm_hour >= 8 && tm.tm_hour < 22 &&
        profile_birthday(&s_app.prof, tm.tm_mon + 1, tm.tm_mday) && hal_time_valid()) {
        s_app.bday_said_day = day;
        char hb[96];
        snprintf(hb, sizeof(hb), "Туған күніңмен, %s! Мен сенің досыңмын!", s_app.prof.owner[0] ? s_app.prof.owner : "досым");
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
static bool phone_send(const char *line) { return hal_phone_send(line); }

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
    case GB_SAY: s_ai_talking = e->on; break;
    case GB_AI: {
        if (s_app.listening) break;
        if (e->asks) {   /* she speaks first: not into a call, an alarm or work */
            if (s_app.thinking || ph->call_active || s_app.alarm_ringing || s_app.pomo == POMO_WORK || quiet_now()) break;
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
    uint32_t fresh = pet_tick(&s_app.pet, now, local_hour());
    if (s_app.alarm_ringing && alarm_timed_out(s_app.alarm_started, now)) alarm_stop();   /* nobody answered */

    uint8_t stage = s_app.pet.stage;
    if (stage != s_app.last_stage) {
        if (s_app.last_stage == PET_STAGE_EGG) {
            celebrate(L_HATCH, SFX_HATCH, "hatch");
            char hi[64];
            snprintf(hi, sizeof(hi), "Сәлем! Мен — %s!", s_app.pet.name);
            ui_say(hi, 4000);
        } else if (stage > s_app.last_stage) {
            celebrate(L_EVOLVE, SFX_EVOLVE, "evolve");
            /* grown up: tell the owner how to unlock the legendary form */
            if (stage == PET_STAGE_ADULT && !s_app.pet.legend)
                ui_say(pet_legend_hint_kk((pet_species_t)s_app.pet.species), 7000);
        }
        s_app.last_stage = stage;
        app_save_now();
    }
    if (s_app.pet.legend && !s_app.last_legend) {
        s_app.last_legend = true;
        celebrate(L_LEGEND, SFX_EVOLVE, "legend");
        ui_burst(FX_STAR, 12);
        char msg[80];
        snprintf(msg, sizeof(msg), "Мен енді %s!", pet_legend_name_kk((pet_species_t)s_app.pet.species));
        ui_say(msg, 5000);
        app_save_now();
    }
    if (fresh) alert_need(fresh);

    check_helpers(now);
    check_clock_events(now);
    if (s_app.restart_at && now >= s_app.restart_at) app_restart();

    if (((s_app.dirty || s_app.cal_dirty) && now - s_app.last_save >= SAVE_EVERY_S) || now - s_app.last_save >= 300) app_save_now();
    /* stats drift every minute, the egg cracks, the pet hatches or grows: keep the pages current */
    if (ui_screen_on()) ui_refresh();
    ui_tick_1s();
}

/* Clock stepped (first network time after booting with a guessed clock): shift every deadline so
 * the pet does not think hours passed and timers keep their remaining time. */
static void apply_time_jump(int64_t d)
{
    pet_time_shift(&s_app.pet, d);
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
    ui_set_talking(s_ai_talking && busy);
    if (s_app.listening) face_set_mic_level(ui_face(), hal_mic_level());
    wake_tick(busy);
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
            pet_init(&s_app.pet, now, hal_rand());
    }
    if (pet_rename_default(&s_app.pet)) s_app.dirty = true;   /* an old default name (1.0-1.2) -> Эдит */
    if (!hal_store_load("day", &s_app.today, sizeof(s_app.today))) memset(&s_app.today, 0, sizeof(s_app.today));
    if (!hal_store_load("cal", &s_app.cal, sizeof(s_app.cal)) || !cal_valid(&s_app.cal)) cal_init(&s_app.cal);
    if (!hal_store_load("prof", &s_app.prof, sizeof(s_app.prof)) || !profile_valid(&s_app.prof))
        profile_init(&s_app.prof);
    if (s_app.prof.owner[0]) snprintf(s_app.set.owner, sizeof(s_app.set.owner), "%s", s_app.prof.owner);
    sw_reset(&s_app.sw);

    /* Catch up on the time the device was off before the UI shows anything. */
    pet_tick(&s_app.pet, now, local_hour());
    s_app.last_stage = s_app.pet.stage;
    s_app.last_legend = s_app.pet.legend;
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

    if (pet_is_egg(&s_app.pet)) say(L_EGG_INTRO);
    else {
        ui_react(PET_FACE_HAPPY, 1800, SFX_HAPPY);
        say(L_HELLO);
    }
    const char *why = hal_reset_reason();
    if (why[0]) {   /* crashed, froze or lost power: say so, the reason is in Settings too */
        char msg[96];
        snprintf(msg, sizeof(msg), "Кенет қайта қосылдым: %s", why);
        ui_toast(msg);
    }
    if (!s_app.set.tips_seen) ui_tips_open();
    ui_refresh();
}
