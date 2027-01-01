// SPDX-License-Identifier: MIT
// Regression checks for UI bugs that only show up with LVGL running. Build the simulator with
// -fsanitize=address,undefined and run: bota_sim OUT regress (exit code = number of failures).
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "app.h"
#include "hal_sim.h"
#include "ui.h"
#include "tile.h"

void sim_run(uint32_t ms);
void sim_touch(int32_t x, int32_t y, uint32_t hold_ms);
void sim_swipe(int32_t x0, int32_t y0, int32_t x1, int32_t y1);
void sim_frames(uint32_t ms, uint32_t frame_ms);
void sim_press(int32_t x, int32_t y, bool down);

static int failures;
#define CHECK(c)                                                       \
    do {                                                               \
        if (!(c)) {                                                    \
            fprintf(stderr, "%s:%d: CHECK(%s)\n", __FILE__, __LINE__, #c); \
            failures++;                                                \
        }                                                              \
    } while (0)

/* Two toasts in a row: the first toast's timer must not delete the freed first toast (ASan). */
static void toasts_back_to_back(void)
{
    ui_toast("бір");
    sim_run(100);
    ui_toast("екі");
    sim_run(6000);
}

/* Power key: off, then on again. */
static void power_key_toggles_screen(void)
{
    app_power_key();
    CHECK(!ui_screen_on());
    CHECK(sim_brightness() == 0);
    app_power_key();
    CHECK(ui_screen_on());
    CHECK(sim_brightness() > 0);
}

/* Alarm with sounds off still rings, and stops by itself after ALARM_MAX_RING_S. */
static void alarm_audible_and_stops(void)
{
    app()->set.sound = false;
    app_settings_changed();
    struct tm tm;
    hal_local_time(&tm);
    app()->set.alarm_on = true;
    app()->set.alarm_days = 0x7F;
    app()->set.alarm_h = (uint8_t)tm.tm_hour;
    app()->set.alarm_m = (uint8_t)((tm.tm_min + 1) % 60);
    if (app()->set.alarm_m == 0) app()->set.alarm_h = (uint8_t)((tm.tm_hour + 1) % 24);
    sim_take_alarm_heard();
    for (int i = 0; i < 90 && !app()->alarm_ringing; i++) {
        sim_advance_wall(1);
        sim_run(1000);
    }
    CHECK(app()->alarm_ringing);
    CHECK(sim_take_alarm_heard());
    for (int i = 0; i < 320 && app()->alarm_ringing; i++) {
        sim_advance_wall(1);
        sim_run(1000);
    }
    CHECK(!app()->alarm_ringing);
    app()->set.sound = true;
    app_settings_changed();
}

/* Names with quotes stay valid JSON; a too-small buffer reports what was written. */
static void state_json_escapes(void)
{
    char saved[sizeof(app()->pet.name)];
    memcpy(saved, app()->pet.name, sizeof(saved));
    snprintf(app()->pet.name, sizeof(app()->pet.name), "A\"B\\");
    char buf[900];
    size_t n = app_state_json(buf, sizeof(buf));
    CHECK(strstr(buf, "\"name\":\"A\\\"B\\\\\"") != NULL);
    CHECK(n == strlen(buf));
    char small[40];
    n = app_state_json(small, sizeof(small));
    CHECK(n < sizeof(small) && n == strlen(small));
    memcpy(app()->pet.name, saved, sizeof(saved));
}

static bool has_text(lv_obj_t *o, const char *t)
{
    if (lv_obj_check_type(o, &lv_label_class) && strstr(lv_label_get_text(o), t)) return true;
    for (uint32_t i = 0; i < lv_obj_get_child_count(o); i++)
        if (has_text(lv_obj_get_child(o, (int32_t)i), t)) return true;
    return false;
}

/* The phone hangs up or drops while the call screen is up: the overlay goes away. */
static void call_closes_on_disconnect(void)
{
    sim_phone_set_state(HAL_PHONE_CONNECTED);
    sim_run(300);
    CHECK(sim_phone_push("GB({\"t\":\"call\",\"cmd\":\"incoming\",\"name\":\"\\u0410\\u043d\\u0430\\u043c\",\"number\":\"+77011234567\"})"));
    sim_run(300);
    CHECK(ui_phone_call_visible() && app_phone_call_active());
    sim_phone_set_state(HAL_PHONE_WAITING);
    sim_run(300);
    CHECK(!ui_phone_call_visible() && !app_phone_call_active());
    CHECK(!has_text(lv_layer_top(), "Қабылдау"));
}

/* Music remote without a phone says so. */
static void music_offline(void)
{
    sim_phone_set_state(HAL_PHONE_WAITING);
    phone_open_music();
    sim_run(400);
    CHECK(has_text(lv_screen_active(), "Телефон қосылмаған"));
    ui_close_sub_screen();
    sim_run(400);
}

/* New phones may pair only while «Телефон қосу» is open. */
static void pairing_only_on_screen(void)
{
    CHECK(!sim_phone_pairing_open());
    phone_open_pairing();
    sim_run(300);
    CHECK(sim_phone_pairing_open());
    ui_close_sub_screen();
    sim_run(600);
    CHECK(!sim_phone_pairing_open());
}

/* A notification card: swipe down dismisses it on the phone; its text never reaches the bridge JSON. */
static void notification_card(void)
{
    sim_phone_set_state(HAL_PHONE_CONNECTED);
    sim_run(300);
    ui_go_home();
    CHECK(sim_phone_push("GB({\"t\":\"notify\",\"id\":99,\"src\":\"SMS\",\"title\":\"\\u0411\\u0430\\u043d\\u043a\",\"body\":\"\\u041a\\u043e\\u0434: \\u0421\\u0415\\u041a\\u0420\\u0415\\u0422-123\"})"));
    sim_run(600);
    CHECK(app()->phone.notifs->count == 1);
    char buf[840];
    app_state_json(buf, sizeof(buf));
    CHECK(strstr(buf, "СЕКРЕТ") == NULL && strstr(buf, "Банк") == NULL);
    CHECK(has_text(lv_layer_top(), "Банк"));
    sim_swipe(233, 330, 233, 460);
    sim_run(400);
    CHECK(strstr(sim_phone_last_sent(), "\"dismiss\"") != NULL);
    CHECK(app()->phone.notifs->count == 0);
    CHECK(!has_text(lv_layer_top(), "Банк"));
}

/* Phone time: set when ours is more than 2 s off, and the zone follows the phone. */
static void phone_time(void)
{
    int64_t t = hal_clock() + 3600;
    char line[96];
    snprintf(line, sizeof(line), "\x10setTime(%lld);E.setTimeZone(6);", (long long)t);
    CHECK(sim_phone_push(line));
    sim_run(300);
    CHECK(hal_clock() >= t && hal_clock() < t + 5);
    CHECK(app()->set.utc_offset_min == 360);
    app()->set.utc_offset_min = 300;
    app_settings_changed();
    sim_phone_set_state(HAL_PHONE_WAITING);
    sim_run(300);
}

/* The 1.1 settings layout (SETTINGS_VERSION 2), as saved by existing devices. */
typedef struct {
    uint16_t version;
    uint8_t volume, brightness, screen_off_s;
    bool sound;
    int16_t utc_offset_min;
    bool alarm_on;
    uint8_t alarm_h, alarm_m, alarm_days, water_min, stand_min;
    bool bedtime_on;
    uint8_t bed_h, bed_m;
    bool quiet_night, ai_on;
    uint16_t step_goal;
    char owner[24];
} settings_v2_t;

static void save_v2_settings(void)
{
    settings_v2_t old;
    memset(&old, 0, sizeof(old));
    old.version = 2;
    old.volume = 33;
    old.brightness = 80;
    old.sound = true;
    old.utc_offset_min = 300;
    old.quiet_night = true;
    old.ai_on = true;
    old.step_goal = 7000;
    strcpy(old.owner, "Ali");
    hal_store_save("set", &old, sizeof(old));
}

static void v2_settings_kept(void)
{
    CHECK(app()->set.version == SETTINGS_VERSION);
    CHECK(app()->set.volume == 33 && app()->set.step_goal == 7000);
    CHECK(strcmp(app()->set.owner, "Ali") == 0);
    CHECK(app()->set.wake_word);   /* new setting: on by default */
}

static void wake_word_gate(void)
{
    sim_set_net(HAL_NET_OFF);           /* so that she can say what is missing */
    sim_set_battery(80, false);
    sim_run(200);
    CHECK(sim_wake_enabled());
    sim_set_net(HAL_NET_AI_READY);
    sim_set_battery(80, false);
    sim_run(200);
    CHECK(sim_wake_enabled());
    sim_set_audio_busy(true);           /* Edith's own voice must not wake it */
    sim_run(200);
    CHECK(!sim_wake_enabled());
    sim_set_audio_busy(false);
    sim_set_battery(15, false);
    sim_run(200);
    CHECK(!sim_wake_enabled());
    sim_set_battery(15, true);
    sim_run(200);
    CHECK(sim_wake_enabled());
    app()->set.wake_word = false;
    sim_run(200);
    CHECK(!sim_wake_enabled());
    app()->set.wake_word = true;
    sim_set_battery(80, false);
    sim_run(200);
    /* a touch or swipe pauses it so the UI gets the CPU, and it comes back by itself */
    ui_go_page(PAGE_TODAY, false);
    sim_run(100);
    sim_touch(233, 440, 200);
    CHECK(!sim_wake_enabled());
    sim_run(1000);
    CHECK(sim_wake_enabled());
    ui_go_home();
    sim_run(200);
}

static void wake_word_hands_free(void)
{
    CHECK(sim_wake_enabled());
    sim_set_mic_level(0.6f);
    CHECK(sim_say_name());               /* the name with the AI reachable: talk to it */
    sim_run(100);
    CHECK(sim_rec_pre());                /* nothing said right after the name is lost */
    CHECK(app()->listening);
    CHECK(!sim_wake_enabled());          /* no wake word while recording */
    sim_run(1000);                       /* talking */
    CHECK(app()->listening);
    sim_set_mic_level(0.0f);
    sim_run(700);
    CHECK(app()->listening);             /* a short pause does not end it */
    sim_run(700);
    CHECK(!app()->listening);            /* 1.2 s of quiet after speech */
    CHECK(app()->thinking);
    sim_push_ai("happy", "Жақсы", "", "");   /* the reply ends "thinking" */
    sim_run(200);
}

static bool sub_has(const char *text);
static bool said(const char *part) { return strstr(ui_said(), part) != NULL; }

/* The name on another screen with nobody to answer: she comes and says why. */
static void name_without_the_phone(void)
{
    sim_set_net(HAL_NET_OFF);
    helper_open_settings();
    sim_run(500);
    CHECK(sim_say_name());
    sim_run(600);
    CHECK(!app()->listening && ui_sub_active() == NULL && said("Телефон байланыспаған"));
    sim_set_net(HAL_NET_AI_READY);
    sim_run(200);
}

/* «Дауысымды үйрет»: the name said there is a lesson, and afterwards a try, never a call. */
static void name_is_learned(void)
{
    helper_open_learn();
    sim_run(500);
    CHECK(sim_wake_enabled() && !hal_name_own());
    CHECK(sim_say_name());
    sim_run(200);
    CHECK(sub_has("Естідім") && !app()->listening);
    sim_run(2500);
    CHECK(sub_has("әлі білмеймін"));
    sim_touch(233, 400, 60);
    CHECK(sub_has("деп айт"));
    for (int i = 0; i < KWS_LESSONS; i++) {
        CHECK(!hal_name_own() && sim_say_name());
        sim_run(300);
    }
    CHECK(hal_name_own() && sub_has("Есте қалды") && ui_sub_active() != NULL);
    ui_close_sub_screen();
    sim_run(500);
    CHECK(!app()->learning);
    hal_name_forget();
}

/* A question, and what the AI wants done with the answer. */
static void ask(const char *line, const char *action)
{
    app_listen_start();
    sim_run(100);
    app_listen_stop();
    sim_push_ai("happy", line, "", action);
    sim_run(700);
}

/* Everything she has can be done by voice. */
static void voice_runs_the_device(void)
{
    ui_go_home();
    sim_run(400);
    app()->set.sound = true;
    ask("Жарайды", "volume:35;brightness:60;goal:9000;remind:water:90;quiet:off");
    CHECK(app()->set.volume == 35 && app()->set.brightness == 60 && sim_brightness() == 60);
    CHECK(app()->set.step_goal == 9000 && app()->set.water_min == 90 && !app()->set.quiet_night);
    ask("Жарайды", "volume:up");
    CHECK(app()->set.volume > 35);
    ask("Міне", "timer:120;open:timer");
    CHECK(app_timer_left() > 115 && sub_has("Таймер"));
    ask("Тоқтаттым", "timer:stop;alarm:6:45:weekdays");
    CHECK(app_timer_left() == -1 && ui_sub_active() == NULL);
    CHECK(app()->set.alarm_on && app()->set.alarm_h == 6 && app()->set.alarm_m == 45);
    ask("Өшірдім", "alarm:off");
    CHECK(!app()->set.alarm_on);
    static const char *const PAGE[] = { "tools", "quick", "stopwatch", "alarm", "calendar", "reminders", "pomodoro", "breath", "reps",
                                        "level", "light", "route", "music", "toss", "card", "settings", "style", "voice", "pair" };
    for (size_t i = 0; i < sizeof(PAGE) / sizeof(PAGE[0]); i++) {
        char a[40];
        snprintf(a, sizeof(a), "open:%s", PAGE[i]);
        ask("Міне", a);
        CHECK(ui_sub_active() != NULL);
    }
    ask("Міне", "open:messages");
    CHECK(ui_sub_active() == NULL);
    /* another style, and a dark screen, after she has finished speaking */
    const uint8_t was = app()->set.theme;
    ask("Ауыстырдым", was ? "theme:0" : "theme:1");
    CHECK(app()->set.theme == was);
    sim_run(4000);
    CHECK(app()->set.theme != was && ui_screen_on());
    ask("Қайтардым", was ? "theme:1" : "theme:0");
    sim_run(4000);
    CHECK(app()->set.theme == was);
    ask("Қайырлы түн", "screen:off");
    CHECK(ui_screen_on());
    sim_run(4000);
    CHECK(!ui_screen_on());
    ui_wake_screen();
    app()->set.quiet_night = true;
    app_settings_changed();
    sim_run(300);
}

static lv_obj_t *mic_button(void)
{
    lv_obj_t *root = lv_obj_get_parent(ui_face());
    for (int32_t i = 0; i < (int32_t)lv_obj_get_child_count(root); i++) {
        lv_obj_t *o = lv_obj_get_child(root, i);
        if (lv_obj_get_width(o) == 60 && lv_obj_get_height(o) == 60) return o;
    }
    return NULL;
}

/* A tap on the microphone is enough; holding it works too, and a second tap ends it. */
static void mic_tap_and_hold(void)
{
    ui_go_home();
    sim_run(300);
    lv_obj_t *m = mic_button();
    CHECK(m != NULL);
    if (!m) return;
    sim_set_mic_level(0.0f);
    lv_area_t a;
    lv_obj_get_coords(m, &a);
    const int32_t x = (a.x1 + a.x2) / 2, y = (a.y1 + a.y2) / 2;
    sim_touch(x, y, 100);
    sim_run(1500);
    CHECK(app()->listening);                 /* it used to send a click, and "I did not hear" came back */
    sim_set_mic_level(0.6f);
    sim_run(1200);
    sim_set_mic_level(0.0f);
    sim_run(1500);
    CHECK(!app()->listening && app()->thinking);
    sim_push_ai("happy", "Жақсы", "", "");
    sim_run(200);
    /* held */
    sim_press(x, y, true);
    sim_run(9000);
    CHECK(app()->listening);                 /* silence does not end it while the finger stays */
    sim_press(x, y, false);
    sim_run(50);
    CHECK(!app()->listening && app()->thinking);
    sim_push_ai("happy", "Жақсы", "", "");
    sim_run(200);
    /* tapped, and tapped again */
    sim_touch(x, y, 60);
    sim_run(1000);
    sim_touch(x, y, 60);
    sim_run(50);
    CHECK(!app()->listening && app()->thinking);
    sim_push_ai("happy", "Жақсы", "", "");
    sim_run(200);
}

/* Edith asks by herself, waits until she has finished speaking, then listens. */
static void edith_asks(void)
{
    ui_go_home();
    sim_phone_set_state(HAL_PHONE_CONNECTED);
    sim_run(300);
    CHECK(sim_phone_push("GB({\"t\":\"edith\",\"ai\":true,\"owner\":\"\\u0410\\u043b\\u043c\\u0430\\u0441\"})"));
    sim_run(100);
    CHECK(!strcmp(app()->prof.owner, "Алмас") && !strcmp(app()->set.owner, "Алмас"));
    sim_set_mic_level(0.0f);
    /* an answer nobody waits for is late; a question of her own is not */
    CHECK(sim_phone_push("GB({\"t\":\"ai\",\"ok\":true,\"face\":\"happy\",\"line\":\"\\u041a\\u0435\\u0448 \\u049b\\u0430\\u043b\\u0434\\u044b\"})"));
    sim_run(100);
    CHECK(!said("Кеш қалды"));
    CHECK(sim_phone_push("GB({\"t\":\"ai\",\"ok\":true,\"face\":\"happy\",\"line\":\"\\u0421\\u0443 \\u0456\\u0448\\u0442\\u0456\\u04a3 \\u0431\\u0435?\",\"asks\":true,\"more\":true,\"voice\":true})"));
    sim_run(100);
    CHECK(said("Су іштің бе?"));
    CHECK(!app()->listening && app()->more);
    sim_set_audio_busy(true);                /* her voice */
    sim_run(6000);
    CHECK(!app()->listening);
    sim_set_audio_busy(false);
    sim_run(600);
    CHECK(app()->listening && app()->hands_free);
    sim_phone_log_clear();
    sim_run(6500);                           /* nobody answers: no harm done */
    CHECK(!app()->listening && !app()->thinking);
    CHECK(strstr(sim_phone_log(), "\"cancel\"") != NULL);
    /* not into work */
    app_pomo_start();
    sim_run(100);
    CHECK(sim_phone_push("GB({\"t\":\"ai\",\"ok\":true,\"line\":\"\\u0428\\u0430\\u0440\\u0448\\u0430\\u0434\\u044b\\u04a3 \\u0431\\u0430?\",\"asks\":true})"));
    sim_run(100);
    CHECK(!said("Шаршадың ба?"));
    app_pomo_stop();
    /* may she speak now? */
    CHECK(sim_voice_allowed());
    app()->set.sound = false;
    sim_run(100);
    CHECK(!sim_voice_allowed());
    app()->set.sound = true;
    app()->prof.owner[0] = app()->set.owner[0] = 0;
    sim_phone_set_state(HAL_PHONE_OFF);
    sim_run(300);
}

static uint32_t text_bytes(lv_obj_t *o)
{
    uint32_t n = lv_obj_check_type(o, &lv_label_class) ? (uint32_t)strlen(lv_label_get_text(o)) : 0;
    for (int32_t i = 0; i < (int32_t)lv_obj_get_child_count(o); i++) n += text_bytes(lv_obj_get_child(o, i));
    return n;
}

/* The whole message is one tap away, however long. */
static void long_message_opens_whole(void)
{
    static char line[8000];
    ui_go_home();
    sim_phone_set_state(HAL_PHONE_CONNECTED);
    sim_run(300);
    int n = snprintf(line, sizeof(line), "GB({\"t\":\"notify\",\"id\":77,\"src\":\"WhatsApp\",\"title\":\"Ана\",\"body\":\"");
    for (int i = 0; i < 900; i++) n += snprintf(line + n, sizeof(line) - (size_t)n, "\\u049b");
    snprintf(line + n, sizeof(line) - (size_t)n, "\"})");
    CHECK(sim_phone_push(line));
    sim_run(400);
    CHECK(strlen(notif_get(app()->phone.notifs, 0)->body) == 1800);
    sim_touch(233, 280, 60);                 /* the card */
    sim_run(500);
    CHECK(ui_sub_active() != NULL);
    if (ui_sub_active()) CHECK(text_bytes(ui_sub_active()) > 1800);
    ui_go_home();
    sim_run(400);
    app_phone_clear();
    /* a long answer opens as a page too */
    lv_obj_send_event(ui_face(), LV_EVENT_SHORT_CLICKED, NULL);
    sim_set_mic_level(0.6f);
    sim_run(100);
    app_listen_stop();
    char big[900];
    memset(big, 'a', sizeof(big) - 1);
    big[sizeof(big) - 1] = 0;
    sim_push_ai("happy", big, "", "");
    sim_run(500);
    CHECK(ui_sub_active() != NULL);
    ui_go_home();
    sim_phone_set_state(HAL_PHONE_OFF);
    sim_run(300);
}

static void face_tap_listens(void)
{
    sim_set_mic_level(0.0f);
    lv_obj_send_event(ui_face(), LV_EVENT_SHORT_CLICKED, NULL);
    sim_run(100);
    CHECK(app()->listening);
    sim_run(3000);
    CHECK(app()->listening);             /* time to think */
    sim_run(3200);                       /* nobody talks: nothing is sent */
    CHECK(!app()->listening && !app()->thinking);
    sim_set_mic_level(0.5f);
    sim_run(200);
}

/* Box shadows are blurred again for every 16-row band on the device: on a swipe they took two
 * thirds of the CPU. The pages use outlines instead. */
static int count_shadows(lv_obj_t *o)
{
    int n = lv_obj_get_style_shadow_width(o, LV_PART_MAIN) > 0 && lv_obj_get_style_shadow_opa(o, LV_PART_MAIN) > 0;
    for (uint32_t i = 0; i < lv_obj_get_child_count(o); i++) n += count_shadows(lv_obj_get_child(o, (int32_t)i));
    return n;
}

static void pages_have_no_shadows(void)
{
    ui_go_home();
    ui_say("сынақ", 500);   /* the speech bubble too */
    sim_run(100);
    CHECK(count_shadows(lv_screen_active()) == 0);
    CHECK(count_shadows(lv_layer_top()) == 0);
    sim_run(600);
}

static bool tree_has_text(lv_obj_t *o, const char *text)
{
    if (lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) return false;
    if (lv_obj_check_type(o, &lv_label_class) && strstr(lv_label_get_text(o), text)) return true;
    for (uint32_t i = 0; i < lv_obj_get_child_count(o); i++)
        if (tree_has_text(lv_obj_get_child(o, (int32_t)i), text)) return true;
    return false;
}

static int s_renders;
static void count_render(lv_event_t *e) { (void)e; s_renders++; }

/* A calm face must not repaint every frame: that keeps the CPU at 100 % and the UI lags. */
static void idle_face_is_cheap(void)
{
    ui_go_home();
    sim_run(3000);
    lv_display_t *d = lv_display_get_default();
    lv_display_add_event_cb(d, count_render, LV_EVENT_RENDER_READY, NULL);
    s_renders = 0;
    sim_run(4000);
    lv_display_remove_event_cb_with_user_data(d, count_render, NULL);
    printf("idle home: %d frames in 4 s\n", s_renders);
    CHECK(s_renders <= 4 * 20);   /* at most ~20 repaints per second on average */
}

/* ---- 1.5.0: panels, stopwatch, calendar, profile, power ------------------------------------------ */
static bool has_class(lv_obj_t *o, const lv_obj_class_t *cls)
{
    if (lv_obj_check_type(o, cls)) return true;
    for (uint32_t i = 0; i < lv_obj_get_child_count(o); i++)
        if (has_class(lv_obj_get_child(o, (int32_t)i), cls)) return true;
    return false;
}

static bool sub_has(const char *text) { return ui_sub_active() && tree_has_text(ui_sub_active(), text); }

/* Swipe down: quick panel; swipe up: every tool. Back the same way. Sideways still changes pages. */
static void vertical_swipes(void)
{
    ui_go_home();
    sim_run(300);
    sim_swipe(233, 70, 233, 400);               /* down from the clock */
    CHECK(sub_has("Түнгі"));
    sim_swipe(233, 400, 233, 70);               /* up: closes it */
    sim_run(300);
    CHECK(ui_sub_active() == NULL);
    sim_swipe(233, 250, 233, 420);              /* down across the face also works */
    CHECK(sub_has("Түнгі"));
    ui_close_sub_screen();
    sim_run(400);
    sim_swipe(233, 420, 233, 80);               /* up: all tools */
    CHECK(sub_has("Таймер"));
    sim_swipe(233, 150, 233, 440);              /* down: closes it */
    sim_run(300);
    CHECK(ui_sub_active() == NULL);
    ui_go_page(PAGE_TODAY, false);
    sim_run(200);
    sim_swipe(233, 100, 233, 400);              /* from another page too */
    CHECK(sub_has("Түнгі"));
    ui_close_sub_screen();
    sim_run(400);
    ui_go_home();
    sim_run(200);
}

static void quick_panel_toggles(void)
{
    ui_open_quick();
    sim_run(400);
    const bool before = app()->set.sound;
    /* the sound toggle: first of four 76 px buttons, top row */
    sim_touch(233 - 3 * 47, 98 + 38, 60);
    CHECK(app()->set.sound != before);
    sim_touch(233 - 3 * 47, 98 + 38, 60);
    CHECK(app()->set.sound == before);
    ui_close_sub_screen();
    sim_run(400);
}

static void stopwatch_runs_and_laps(void)
{
    helper_open_stopwatch();
    sim_run(400);
    CHECK(sub_has("Бастау"));
    sim_touch(233 + 88, 190 + 30, 60);          /* start */
    CHECK(app()->sw.running);
    sim_run(1500);
    sim_touch(233 - 88, 190 + 30, 60);          /* lap */
    CHECK(app()->sw.nlaps == 1);
    CHECK(sub_has("1.   00:01"));
    sim_touch(233 + 88, 190 + 30, 60);          /* stop */
    CHECK(!app()->sw.running);
    const uint32_t t = sw_elapsed(&app()->sw, hal_millis());
    CHECK(t >= 1500 && t < 2500);
    ui_close_sub_screen();                      /* keeps its time while closed */
    sim_run(1000);
    CHECK(sw_elapsed(&app()->sw, hal_millis()) == t);
    helper_open_stopwatch();
    sim_run(400);
    CHECK(sub_has("Жалғастыр"));
    sim_touch(233 - 88, 190 + 30, 60);          /* reset */
    CHECK(sw_elapsed(&app()->sw, hal_millis()) == 0 && app()->sw.nlaps == 0);
    ui_close_sub_screen();
    sim_run(400);
}

static void calendar_sync_and_remind(void)
{
    sim_phone_set_state(HAL_PHONE_CONNECTED);
    sim_phone_log_clear();
    sim_run(300);
    CHECK(strstr(sim_phone_log(), "\"t\":\"force_calendar_sync\",\"ids\":[]") != NULL);   /* asked on connect */
    const int64_t now = hal_clock();
    char line[256];
    snprintf(line, sizeof(line),
             "GB({t:\"calendar\",id:77,type:0,timestamp:%lld,durationInSeconds:1800,title:\"\\u0414\\u04d9\\u0440\\u0456\\u0433\\u0435\\u0440\\u0433\\u0435 \\u0431\\u0430\\u0440\\u0443\","
             "description:\"\",location:\"\",calName:\"\",color:0,allDay:false})",
             (long long)(now + 300));
    CHECK(sim_phone_push(line));
    snprintf(line, sizeof(line),
             "GB({t:\"calendar\",id:78,type:0,timestamp:%lld,durationInSeconds:3600,title:\"Meeting\",allDay:false})",
             (long long)(now + 2 * 86400));
    CHECK(sim_phone_push(line));
    sim_run(1200);
    CHECK(app()->cal.n == 2);
    CHECK(said("минуттан кейін: Дәрігерге бару"));
    sim_phone_log_clear();
    CHECK(sim_phone_push("GB({t:\"force_calendar_sync_start\"})"));
    sim_run(300);
    CHECK(strstr(sim_phone_log(), "force_calendar_sync") && strstr(sim_phone_log(), "77") &&
          strstr(sim_phone_log(), "78"));
    helper_open_calendar();
    sim_run(400);
    CHECK(sub_has("Дәрігерге бару"));
    CHECK(sub_has("Дс") && sub_has("Жс"));
    ui_close_sub_screen();
    sim_run(400);
    CHECK(sim_phone_push("GB({t:\"calendar-\",id:78})"));
    sim_run(300);
    CHECK(app()->cal.n == 1);
    app_save_now();
    static cal_store_t saved;
    CHECK(hal_store_load("cal", &saved, sizeof(saved)) && cal_valid(&saved) && saved.n == 1 && saved.ev[0].id == 77);
    /* titles stay on the device: never in what goes to the phone */
    CHECK(!strstr(sim_phone_log(), "Дәрігер"));
}

static void profile_from_web_page(void)
{
    sim_serial_out_clear();
    CHECK(sim_serial_send("EDITH ?"));
    sim_run(300);
    CHECK(strstr(sim_serial_out(), "EDITH {\"owner\":\"\"") && strstr(sim_serial_out(), "\"pass\":false"));
    sim_serial_out_clear();
    struct tm tm;
    hal_local_time(&tm);
    char l[256];
    snprintf(l, sizeof(l),
             "EDITH {\"owner\":\"Алмас\",\"phone\":\"+7 701 000 00 00\",\"link\":\"https://t.me/almas\","
             "\"bday\":\"%02d-%02d\"}", tm.tm_mon + 1, tm.tm_mday);
    CHECK(sim_serial_send(l));
    sim_run(300);
    CHECK(strstr(sim_serial_out(), "EDITH OK") != NULL);
    CHECK(!strcmp(app()->prof.owner, "Алмас") && !strcmp(app()->set.owner, "Алмас"));
    CHECK(said("Сәлем, Алмас") || said("Туған күніңмен, Алмас"));   /* the second may come at once */
    sim_run(1500);
    CHECK(said("Туған күніңмен, Алмас"));       /* today is the birthday */
    static profile_t saved;
    CHECK(hal_store_load("prof", &saved, sizeof(saved)) && !strcmp(saved.owner, "Алмас"));
    helper_open_card();
    sim_run(400);
    CHECK(sub_has("Алмас") && sub_has("+7 701 000 00 00"));
    CHECK(has_class(ui_sub_active(), &lv_qrcode_class));
    ui_close_sub_screen();
    sim_run(400);
    /* bad input: nothing changes */
    sim_serial_out_clear();
    sim_serial_send("EDITH {\"owner\":\"X\",\"link\":\"javascript:1\"}");
    sim_run(300);
    CHECK(strstr(sim_serial_out(), "EDITH ERR link") && !strcmp(app()->prof.owner, "Алмас"));
    /* Wi-Fi: saved, then Edith restarts; the password never comes back out */
    sim_serial_out_clear();
    sim_serial_send("EDITH {\"ssid\":\"Home\",\"pass\":\"secret-pass-1\"}");
    sim_run(300);
    CHECK(strstr(sim_serial_out(), "EDITH OK") && !strcmp(sim_netcfg()->ssid, "Home"));
    CHECK(app()->restart_at != 0);
    sim_serial_send("EDITH ?");
    sim_run(300);
    CHECK(strstr(sim_serial_out(), "\"pass\":true") && !strstr(sim_serial_out(), "secret-pass-1"));
    sim_advance_wall(5);
    sim_run(1200);
    CHECK(app()->restart_at == 0);               /* restarted (the sim only logs it) */
}

static void pairing_has_qr(void)
{
    phone_open_pairing();
    sim_run(400);
    CHECK(has_class(ui_sub_active(), &lv_qrcode_class));
    const hal_phone_state_t was = hal_phone_state();
    sim_phone_set_state(HAL_PHONE_PAIRING);
    sim_run(1300);
    CHECK(sub_has("Телефонды күтіп тұрмын"));
    sim_phone_set_dead(true);                    /* never "waiting" when no phone can find her */
    sim_run(1300);
    CHECK(sub_has("Bluetooth істемей тұр"));
    sim_phone_set_dead(false);
    sim_phone_set_state(was);
    ui_close_sub_screen();
    sim_run(400);
}

static void unexpected_reset_is_told(void)
{
    CHECK(tree_has_text(lv_layer_top(), "Кенет қайта қосылдым: бағдарлама қатесі"));
    helper_open_settings();
    sim_run(400);
    CHECK(sub_has("Кенет қайта қосылу: 2 рет") && sub_has("Сөндіру") && sub_has("Қайта қосу"));
    ui_close_sub_screen();
    sim_run(400);
    sim_set_reset("", "", 0);
}

static void power_off_saves_and_cuts(void)
{
    snprintf(app()->pet.name, sizeof(app()->pet.name), "Айна");
    app_power_off();
    CHECK(!sim_powered_off());                  /* says goodbye first */
    sim_run(2200);
    CHECK(sim_powered_off());
    static pet_t saved;
    CHECK(hal_store_load("pet", &saved, sizeof(saved)) && !strcmp(saved.name, "Айна"));
}

/* ---- 2.0.0 ------------------------------------------------------------------------------------------ */
static void first_run_hints(void)
{
    CHECK(tree_has_text(lv_layer_top(), "Түсінікті"));
    sim_touch(233, 233 + 44, 60);
    sim_run(200);
    CHECK(!tree_has_text(lv_layer_top(), "Түсінікті") && app()->set.tips_seen);
}

static void settings_upgrade_paths(void)
{
    settings_t s;
    uint8_t v3[48];
    memset(v3, 0xAA, sizeof(v3));                /* the padding byte must not become dock_clock */
    settings_v2_t old = { .version = 3, .volume = 21, .brightness = 55, .step_goal = 9000 };
    strcpy(old.owner, "Ali");
    memcpy(v3, &old, sizeof(old));
    v3[46] = 0;                                  /* wake_word off */
    CHECK(app_settings_upgrade(v3, sizeof(v3), &s));
    CHECK(s.version == SETTINGS_VERSION && s.volume == 21 && s.step_goal == 9000 && !strcmp(s.owner, "Ali"));
    CHECK(!s.wake_word && s.dock_clock && s.water_goal == 8 && !s.tips_seen);
    settings_t same;
    CHECK(app_settings_upgrade(&s, sizeof(s), &same) && !memcmp(&s, &same, sizeof(s)));
    CHECK(!app_settings_upgrade(v3, 20, &s));    /* truncated */
    v3[0] = 9;
    CHECK(!app_settings_upgrade(v3, sizeof(v3), &s));
}

/* The one line on the home screen opens what it is about. */
static void now_line_opens_its_screen(void)
{
    ui_go_home();
    sim_run(6000);                               /* the bubble goes away */
    app_timer_start(300);
    sim_run(1200);
    CHECK(has_text(lv_screen_active(), "05:00") || has_text(lv_screen_active(), "04:5"));
    sim_touch(233, 466 - 46 - 27, 60);
    sim_run(400);
    CHECK(sub_has("Таймер"));
    sim_touch(233, 44, 60);                      /* the title is the back button */
    sim_run(400);
    CHECK(ui_sub_active() == NULL);
    app_timer_stop();
}

static void water_is_logged_by_hand(void)
{
    ui_go_page(PAGE_TODAY, false);
    sim_run(200);
    const uint16_t before = app()->today.water;
    sim_touch(233, 300, 60);
    CHECK(app()->today.water == before + 1);
    ui_go_home();
    sim_run(300);
}

/* On the charger the screen turns into a dim clock; off it, or after "good night", it goes dark. */
static void night_clock(void)
{
    ui_wake_screen();
    sim_set_battery(80, true);
    ui_idle();
    sim_run(1100);
    CHECK(ui_docked() && !ui_screen_on() && sim_brightness() > 0 && sim_brightness() <= 10);
    CHECK(!has_text(lv_layer_sys(), "Дәрігер") && !has_text(lv_layer_sys(), "Алмас"));   /* nothing private */
    sim_set_battery(80, false);
    sim_run(1100);
    CHECK(!ui_docked() && sim_brightness() == 0);
    sim_set_battery(80, true);
    sim_run(1100);
    CHECK(ui_docked());
    sim_touch(233, 233, 60);
    sim_run(300);
    CHECK(ui_screen_on() && !ui_docked());
    ui_screen_off();
    sim_run(2200);
    CHECK(!ui_docked() && sim_brightness() == 0);
    ui_wake_screen();
    sim_set_battery(80, false);
    sim_run(300);
}

/* Every tool opens, survives being replaced at once by the next one, and gives the light back. */
static void tools_open_and_switch(void)
{
    void (*const open[])(void) = { helper_open_torch, helper_open_level, helper_open_toss, helper_open_voice_help,
                                   helper_open_learn, helper_open_reminders, helper_open_alarm, helper_open_settings, helper_open_reps, helper_open_nav,
                                   helper_open_timer, helper_open_pomodoro, helper_open_breath, helper_open_torch };
    const int light = sim_brightness();
    for (size_t i = 0; i < sizeof(open) / sizeof(open[0]); i++) {
        open[i]();
        CHECK(ui_sub_active() != NULL);
        sim_run(i % 2 ? 60 : 500);
    }
    CHECK(sim_brightness() == 100);              /* the torch */
    ui_close_sub_screen();
    sim_run(500);
    CHECK(sim_brightness() == light && ui_sub_active() == NULL);
}

/* The dial: a slide along the rim chooses, a tap on the chosen icon or the middle opens it. */
static void rim(int i, int n, int32_t r, int32_t *x, int32_t *y)
{
    *x = 233 + lv_trigo_sin((int16_t)(i * 360 / n)) * r / 32768;
    *y = 233 - lv_trigo_cos((int16_t)(i * 360 / n)) * r / 32768;
}

static void dial_chooses_and_opens(void)
{
    enum { TOOLS = 17 };
    int32_t x, y, x2, y2;
    ui_open_apps();
    sim_run(400);
    rim(1, TOOLS, 191, &x, &y);
    sim_touch(x, y, 60);
    CHECK(sub_has("Айналымдарымен") && !sub_has("00:00"));      /* chosen, not opened yet */
    sim_touch(x, y, 60);
    sim_run(400);
    CHECK(sub_has("00:00"));                                    /* the second tap opens the stopwatch */
    ui_open_apps();
    sim_run(400);
    CHECK(sub_has("Секундомер"));                               /* it remembers the last tool */
    rim(3, TOOLS, 191, &x, &y);
    rim(5, TOOLS, 191, &x2, &y2);
    sim_swipe(x, y, x2, y2);                                    /* a drag is neither a swipe nor a tap */
    CHECK(sub_has("Фокус") && sub_has("25 минут, хабарсыз"));
    sim_touch(233, 180, 60);
    sim_run(400);
    CHECK(sub_has("25:00"));
    ui_close_sub_screen();
    sim_run(400);
    /* every place on the rim is one of the tools, and all of them open */
    for (int i = 0; i < TOOLS; i++) {
        ui_open_apps();
        sim_run(300);
        rim(i, TOOLS, 191, &x, &y);
        lv_obj_t *dial = ui_sub_active();
        sim_touch(x, y, 60);
        sim_touch(233, 180, 60);
        sim_run(200);
        CHECK(ui_sub_active() != dial || i == 12);              /* 12 = ring the phone: no screen */
        ui_go_home();
        sim_run(300);
    }
}

static void timer_set_on_the_rim(void)
{
    int32_t x, y, x2, y2;
    app_timer_stop();
    helper_open_timer();
    sim_run(400);
    rim(10, 60, 200, &x, &y);
    rim(20, 60, 200, &x2, &y2);
    sim_swipe(x, y, x2, y2);
    /* the finger is sampled every 30 ms, so its last steps may be missed */
    CHECK((sub_has("20:00") || sub_has("19:00") || sub_has("18:00")) && ui_sub_active() != NULL && app_timer_left() == -1);
    sim_touch(233, 233 + 82, 60);
    CHECK(app_timer_left() >= 18 * 60 - 1 && app_timer_left() <= 20 * 60);
    sim_swipe(x, y, x2, y2);                                    /* a running timer is not turned by mistake */
    CHECK(app_timer_left() > 17 * 60);
    app_timer_stop();
    ui_close_sub_screen();
    sim_run(400);
}

static void route_from_the_phone(void)
{
    ui_go_home();
    sim_run(300);
    CHECK(sim_phone_push("GB({\"t\":\"nav\",\"instr\":\"Main St\",\"distance\":\"650 m\",\"action\":\"left\",\"eta\":\"08:39\"})"));
    sim_run(500);
    CHECK(ui_nav_open() && sub_has("650") && sub_has("Main St") && sub_has("08:39"));
    ui_close_sub_screen();                                      /* closed by hand: it stays closed */
    sim_run(400);
    sim_phone_push("GB({\"t\":\"nav\",\"instr\":\"Main St\",\"distance\":\"600 m\",\"action\":\"left\"})");
    sim_run(1300);
    CHECK(!ui_nav_open() && app()->phone.nav_on);
    sim_touch(233, 466 - 46 - 27, 60);                          /* the line at the bottom opens it again */
    sim_run(400);
    CHECK(ui_nav_open() && sub_has("600"));
    sim_phone_push("GB({\"t\":\"nav\"})");
    sim_run(400);
    CHECK(!app()->phone.nav_on && !sub_has("600"));
    ui_close_sub_screen();
    sim_run(400);
    sim_phone_push("GB({\"t\":\"nav\",\"instr\":\"X\",\"distance\":\"5 m\"})");
    sim_run(300);
    sim_advance_wall(11 * 60);                                  /* the map went quiet */
    sim_run(1200);
    CHECK(!app()->phone.nav_on);
    ui_go_home();
    sim_run(400);
}

/* The Edith app works out the way itself: its shape first, then the turns. */
static void way_from_the_app(void)
{
#define WAY_MEGA "GB({\"t\":\"path\",\"icon\":\"AP8A3EDcQJaAloBA/0D/AA==\",\"instr\":\"Mega\",\"distance\":\"4,6 km\",\"eta\":\"13 min\"})"
    ui_go_home();
    sim_run(300);
    CHECK(sim_phone_push(WAY_MEGA));
    sim_run(500);
    CHECK(ui_nav_open() && app()->phone.path_n == 8 && sub_has("Mega") && sub_has("13 min"));
    sim_phone_push("GB({\"t\":\"nav\",\"instr\":\"Main St\",\"distance\":\"650 m\",\"action\":\"left\",\"eta\":\"08:39\",\"along\":10})");
    sim_run(500);
    CHECK(sub_has("Mega") && !sub_has("Main St"));              /* a look at the whole way first */
    sim_run(9500);
    CHECK(sub_has("Main St") && sub_has("650"));                /* then the turn */
    sim_touch(233, 200, 60);
    sim_run(300);
    CHECK(sub_has("Mega"));                                     /* a touch brings the way back, and it stays */
    sim_run(12000);
    CHECK(sub_has("Mega") && app()->phone.path_along == 10);
    sim_touch(233, 200, 60);
    sim_run(300);
    CHECK(sub_has("Main St"));
    ui_close_sub_screen();
    sim_run(400);
    helper_open_nav();                                          /* opened again on the way: the turn */
    sim_run(400);
    CHECK(sub_has("Main St"));
    sim_phone_push("GB({\"t\":\"nav\"})");
    sim_run(400);
    CHECK(!app()->phone.nav_on && !app()->phone.path_n);
    sim_touch(233, 200, 60);
    sim_run(300);
    CHECK(ui_nav_open());
    sim_phone_push("GB({\"t\":\"path\",\"icon\":\"AAAAAA==\",\"instr\":\"Here\"})");   /* both ends in one place */
    sim_run(500);
    CHECK(app()->phone.path_n == 2);
    sim_phone_push("GB({\"t\":\"nav\"})");
    ui_go_home();
    sim_run(400);
}

/* The streets around and where the owner is: the live map takes the place of the turn. */
static void live_map(void)
{
#define HERE(x, y, more) "GB({\"t\":\"pos\",\"id\":1,\"x\":" #x ",\"y\":" #y ",\"dir\":0" more "})"
    ui_go_home();
    sim_run(300);
    CHECK(sim_phone_push(tile_town(1)));                        /* no way: no map */
    sim_phone_push(HERE(0, 0, ""));
    sim_run(200);
    CHECK(!app()->phone.map_len && !app()->phone.pos_on && !ui_nav_open());
    sim_phone_push(WAY_MEGA);
    sim_phone_push("GB({\"t\":\"nav\",\"instr\":\"Main St\",\"distance\":\"650 m\",\"action\":\"left\",\"eta\":\"08:39\",\"along\":10})");
    sim_phone_push(tile_town(1));
    sim_phone_push(HERE(0, 0, ",\"kmh\":57,\"limit\":60"));
    sim_run(500);
    CHECK(sub_has("Mega") && !sub_has("Main St"));              /* the whole way first, as before */
    for (int i = 0; i < 20; i++) {
        sim_phone_push(HERE(0, 5, ",\"kmh\":57,\"limit\":60"));
        sim_run(500);
    }
    CHECK(sub_has("57") && sub_has("60") && sub_has("Main St") && sub_has("650") && !sub_has("Mega"));
    CHECK(!sub_has("Телефон заряды 9%"));
    sim_phone_push(HERE(0, 20, ",\"kmh\":71,\"limit\":60,\"over\":true,\"low\":9"));
    sim_run(300);
    CHECK(sub_has("71") && sub_has("Телефон заряды 9%"));
    CHECK(lv_color_eq(lv_obj_get_style_bg_color(ui_sub_active(), 0), lv_color_hex(0x4A0A14)));
    sim_phone_push(HERE(0, 30, ",\"kmh\":41"));                  /* slower, and no sign on this street */
    sim_run(300);
    CHECK(!sub_has("60") && !sub_has("Телефон заряды 9%"));
    CHECK(lv_color_eq(lv_obj_get_style_bg_color(ui_sub_active(), 0), COL_BG));
    sim_run(7000);
    CHECK(sub_has("-") && !sub_has("41"));                      /* silence: the speed is not known */
    sim_touch(233, 200, 60);
    sim_run(300);
    CHECK(sub_has("Mega"));
    sim_touch(233, 200, 60);
    sim_run(300);
    CHECK(sub_has("Main St") && !sub_has("Mega"));
    /* off the way: another one comes, and the map stays on the screen all the time */
    sim_phone_push("GB({\"t\":\"nav\",\"instr\":\"x\",\"action\":\"offroute\"})");
    sim_run(300);
    CHECK(sub_has("Жаңа жол іздеудемін"));
    sim_phone_push(WAY_MEGA);
    sim_run(300);
    CHECK(sub_has("км/сағ"));
    /* another trip: the old streets have another origin */
    sim_phone_push("GB({\"t\":\"pos\",\"id\":2,\"x\":0,\"y\":0,\"kmh\":5})");
    sim_phone_push("GB({\"t\":\"nav\",\"instr\":\"Other St\",\"distance\":\"80 m\",\"action\":\"right\"})");
    sim_run(300);
    CHECK(sub_has("Other St") && !sub_has("Main St") && sub_has("км/сағ"));
    sim_phone_push(tile_town(2));
    sim_run(300);
    CHECK(sub_has("5") && sub_has("Other St"));
    const size_t held = sim_heap_used();
    for (int i = 0; i < 6; i++) {                               /* opened and closed on the way: nothing is left behind */
        ui_close_sub_screen();
        sim_run(600);
        helper_open_nav();
        sim_run(600);
    }
    CHECK(sim_heap_used() < held + 40 * 1024);
    sim_phone_push("GB({\"t\":\"nav\"})");
    sim_run(400);
    CHECK(!app()->phone.map_len && !app()->phone.pos_on && ui_nav_open() && !sub_has("Other St"));
    ui_go_home();
    sim_run(400);
}

/* A song from the app: it plays at night as well, and gives way to a call. */
static void song_here(void)
{
    const uint8_t vol = app()->set.volume;
    const bool sound = app()->set.sound;
    app()->set.sound = true;
    app()->set.volume = 60;
    ui_go_home();
    sim_run(300);
    CHECK(sim_music_allowed());
    sim_phone_push("GB({\"t\":\"say\",\"n\":true,\"music\":true})");
    sim_run(100);
    CHECK(app()->phone.singing);
    const int stops = sim_voice_stops();
    sim_phone_push("GB({\"t\":\"call\",\"cmd\":\"incoming\",\"name\":\"A\",\"number\":\"1\"})");
    sim_run(200);
    CHECK(!app()->phone.singing && sim_voice_stops() == stops + 1);
    sim_phone_push("GB({\"t\":\"call\",\"cmd\":\"end\"})");
    sim_run(400);
    sim_phone_push("GB({\"t\":\"say\",\"n\":true,\"music\":true})");
    sim_run(4000);                                              /* no sound ever came */
    CHECK(!app()->phone.singing);
    app()->set.sound = sound;
    app()->set.volume = vol;
}

static void focus_keeps_messages_quiet(void)
{
    ui_go_home();
    app_pomo_start();
    ui_screen_off();
    sim_run(200);
    const uint32_t v = app()->phone.notif_ver;
    sim_phone_push("GB({\"t\":\"notify\",\"id\":901,\"src\":\"T\",\"title\":\"A\",\"body\":\"b\"})");
    sim_run(400);
    CHECK(app()->phone.notif_ver != v && !ui_screen_on());      /* in the list, and the screen stays dark */
    sim_phone_push("GB({\"t\":\"call\",\"cmd\":\"incoming\",\"name\":\"A\",\"number\":\"1\"})");
    sim_run(400);
    CHECK(ui_phone_call_visible() && ui_screen_on());
    sim_phone_push("GB({\"t\":\"call\",\"cmd\":\"end\"})");
    sim_run(400);
    app_pomo_stop();
}

static void repetitions_and_angle(void)
{
    helper_open_reps();
    sim_run(400);
    CHECK(sim_reps_enabled() && sub_has("0"));
    app_motion(MOTION_SHAKE);                                   /* a brisk repetition is no reason to be dizzy */
    CHECK(face_current(ui_face()) != PET_FACE_DIZZY);
    sim_add_reps(12);
    sim_run(300);
    CHECK(sub_has("12") && sub_has("Керемет!"));
    sim_touch(233, 233 + 76, 60);
    CHECK(sub_has("2-сет") && sub_has("0"));
    helper_open_level();                                        /* straight to another tool: the counter rests */
    sim_set_tilt(0.5f, 0.866f);
    sim_run(1500);
    CHECK(!sim_reps_enabled() && sub_has("30°"));
    sim_set_tilt(0, 0);
    sim_run(1500);
    CHECK(sub_has("Түзу"));
    ui_close_sub_screen();
    sim_run(400);
}

/* A screen that is closed before its opening animation has run, or while the display is slow. LVGL used to
 * end up without an active screen and stop in an assert; on the device the watchdog then restarted it. */
static void screens_closed_early_or_late(void)
{
    static const ui_from_t FROM[] = { UI_FROM_RIGHT, UI_FROM_TOP, UI_FROM_BOTTOM };
    ui_go_home();
    sim_run(600);
    lv_obj_t *home = lv_screen_active();
    for (int from = 0; from < 3; from++) {
        /* closed after 0..500 ms, at a frame time of 5 to 600 ms */
        for (uint32_t wait = 0; wait <= 500; wait += 20) {
            for (uint32_t frame = 5; frame <= 600; frame = frame * 3 + 40) {
                for (int again = 0; again < 3; again++) {
                    ui_sub_screen_from("бір", COL_TEXT, FROM[from]);
                    if (again) ui_sub_screen_from("екі", COL_TEXT, FROM[from]);
                    if (wait) sim_frames(wait, frame);
                    ui_close_sub_screen();
                    if (again == 2) {   /* and another one opened at once */
                        lv_obj_t *next = ui_sub_screen_from("үш", COL_TEXT, FROM[from]);
                        sim_frames(1500, frame);
                        CHECK(lv_screen_active() == next && lv_obj_get_x(next) == 0 && lv_obj_get_y(next) == 0);
                        ui_close_sub_screen();
                    }
                    sim_frames(1500, frame);
                    if (lv_screen_active() != home || lv_obj_get_x(home) || lv_obj_get_y(home)) {
                        fprintf(stderr, "from %d, closed after %u ms, frame %u ms, again %d: wrong screen %p\n", from,
                                (unsigned)wait, (unsigned)frame, again, (void *)lv_screen_active());
                        failures++;
                        return;
                    }
                }
            }
        }
    }
}

/* Nothing that moved leaves a trace: her eyes when touched, listening and thinking, pages and screens on the way. */
uint32_t sim_stale(void);
static void nothing_is_left_behind(void)
{
    ui_go_home();
    sim_run(3000);
    sim_set_mic_level(0.5f);
    for (int round = 0; round < 6; round++) {
        sim_touch(180 + round * 20, 240 + round * 12, 60);
        for (int i = 0; i < 20; i++) {
            sim_run(35);
            CHECK(sim_stale() == 0);
        }
        app_listen_stop();
        for (int i = 0; i < 12; i++) {
            sim_run(190);
            CHECK(sim_stale() == 0);
        }
        sim_push_ai(round & 1 ? "love" : "dizzy", round & 1 ? "Иә" : "Жарайды, қазір бәрін ретімен айтып берейін, тыңдап тұр.", "", "");
        for (int i = 0; i < 12; i++) {
            sim_run(160);
            CHECK(sim_stale() == 0);
        }
    }
    void (*const open[])(void) = { ui_open_quick, ui_open_apps, helper_open_timer };
    for (int i = 0; i < 3; i++) {
        open[i]();
        for (int k = 0; k < 10; k++) {
            sim_run(37);
            CHECK(sim_stale() == 0);
        }
        ui_close_sub_screen();
        for (int k = 0; k < 10; k++) {
            sim_run(37);
            CHECK(sim_stale() == 0);
        }
    }
    for (int i = 0; i < 4; i++) {
        ui_go_page(i & 1 ? PAGE_HOME : i ? PAGE_PHONE : PAGE_TODAY, true);
        for (int k = 0; k < 11; k++) {
            sim_run(37);
            CHECK(sim_stale() == 0);
        }
    }
}

/* A finger pulls the next page in; let go early it goes back, and nothing under the finger is pressed. */
static void pages_follow_the_finger(void)
{
    ui_go_home();
    sim_run(600);
    lv_obj_t *home = lv_obj_get_parent(lv_obj_get_parent(ui_face()));
    sim_set_mic_level(0);
    for (int back = 0; back < 2; back++) {
        sim_press(330, 280, true);              /* between her eyes and the microphone */
        sim_run(30);
        for (int32_t x = 330; x >= 170; x -= 8) {
            sim_press(x, 282, true);
            sim_run(16);
        }
        CHECK(!lv_obj_has_flag(home, LV_OBJ_FLAG_HIDDEN));
        for (int32_t x = 170; back && x <= 310; x += 8) {
            sim_press(x, 282, true);
            sim_run(16);
        }
        sim_press(back ? 310 : 170, 282, false);
        sim_run(600);
        CHECK(lv_obj_has_flag(home, LV_OBJ_FLAG_HIDDEN) == !back);
        CHECK(!app()->listening);
        ui_go_home();
        sim_run(600);
    }
    /* there is nothing left of the first page */
    ui_go_page(PAGE_TODAY, true);
    sim_run(600);
    sim_swipe(100, 233, 400, 233);
    CHECK(lv_obj_has_flag(home, LV_OBJ_FLAG_HIDDEN) && ui_sub_active() == NULL);
    /* a style and a tool that come while a page moves */
    sim_press(400, 233, true);
    sim_run(30);
    for (int32_t x = 400; x >= 200; x -= 20) {
        sim_press(x, 233, true);
        sim_run(16);
    }
    helper_open_timer();
    sim_run(30);
    ui_restyle((ui_theme_t)!app()->set.theme);
    sim_run(30);
    ui_restyle((ui_theme_t)app()->set.theme);
    sim_press(200, 233, false);
    sim_run(700);
    CHECK(ui_sub_active() == NULL && lv_screen_active() == lv_obj_get_screen(ui_face()));   /* a new style starts at home */
    ui_go_home();
    sim_run(700);
}

/* A question answered by the Edith app on the phone, without any Wi-Fi. */
static void phone_answers(void)
{
    sim_set_net(HAL_NET_OFF);
    app()->set.ai_on = true;
    sim_phone_set_state(HAL_PHONE_WAITING);
    sim_run(300);
    sim_phone_set_state(HAL_PHONE_CONNECTED);
    sim_run(300);
    CHECK(!app_ai_ready());
    app_listen_start();
    CHECK(!app()->listening);

    CHECK(sim_phone_push("GB({\"t\":\"edith\",\"ai\":true})"));
    sim_run(300);
    CHECK(app_ai_ready());
    sim_phone_log_clear();
    app_listen_start();
    CHECK(app()->listening && strstr(sim_phone_log(), "\"n\":\"start\""));
    sim_run(1000);
    app_listen_stop();
    CHECK(app()->thinking && strstr(sim_phone_log(), "\"n\":\"end\"") && strstr(sim_phone_log(), "\"st\":{\"name\""));
    sim_run(500);
    CHECK(sim_phone_push("GB({\"t\":\"ai\",\"face\":\"happy\",\"heard\":\"5 минут\",\"line\":\"Жарайды!\",\"action\":\"timer:300\",\"ok\":true})"));
    sim_run(300);
    CHECK(!app()->thinking && app_timer_left() > 290);
    app()->timer_end = 0;

    /* an answer nobody waits for changes nothing */
    CHECK(sim_phone_push("GB({\"t\":\"ai\",\"line\":\"кеш\",\"action\":\"timer:60\",\"ok\":true})"));
    sim_run(300);
    CHECK(app_timer_left() == -1);

    /* no answer, and a lost link: Edith never waits for ever */
    app_listen_start();
    sim_run(300);
    app_listen_stop();
    sim_run(24000);
    CHECK(app()->thinking);
    sim_run(1500);
    CHECK(!app()->thinking);
    app_listen_start();
    sim_run(300);
    app_listen_stop();
    sim_phone_set_state(HAL_PHONE_WAITING);
    sim_run(300);
    CHECK(!app()->thinking && !app()->listening && !app_ai_ready());
    app_listen_start();
    CHECK(!app()->listening);
    sim_set_net(HAL_NET_AI_READY);
    sim_run(300);
}

/* Another style builds the main screen again while everything goes on. */
static void styles_change_at_once(void)
{
    const uint8_t was = app()->set.theme;
    for (int round = 0; round < 6; round++) {
        helper_open_style();
        sim_run(400);
        const uint8_t next = !app()->set.theme;
        sim_touch(next ? 331 : 135, 223, 60);
        sim_run(round & 1 ? 40 : 700);          /* also touched again while it still slides */
        CHECK(app()->set.theme == next && ui_space() == (next == UI_THEME_SPACE) && ui_sub_active() == NULL);
        ui_open_apps();
        sim_run(round & 1 ? 40 : 400);
        for (int i = 0; i < 5; i++) sim_touch(330 + i * 12, 60 + i * 26, 30);
        sim_run(200);
        ui_go_home();
        sim_run(400);
        ui_say("Сәлем", 300);
        app_listen_start();
        sim_run(200);
        ui_restyle((ui_theme_t)next);            /* and in the middle of a sentence */
        sim_run(200);
        CHECK(app()->listening);
        app_listen_stop();
        sim_run(300);
        sim_run(500);
    }
    static settings_t saved;
    app_save_now();
    CHECK(hal_store_load("set", &saved, sizeof(saved)) && saved.theme == app()->set.theme);
    helper_open_style();
    sim_run(400);
    if (app()->set.theme != was) sim_touch(was ? 331 : 135, 223, 60);
    ui_go_home();
    sim_run(500);
}

int scene_regress(void)
{
    sim_set_now(1765929600 + 4 * 3600 + 40 * 60);
    save_v2_settings();
    sim_set_reset("бағдарлама қатесі", "abort() at audio", 2);
    app_init();
    v2_settings_kept();
    sim_run(800);
    first_run_hints();
    if (getenv("EDITH_THEME")) {   /* all of it in another style */
        app()->set.theme = (uint8_t)atoi(getenv("EDITH_THEME"));
        ui_restyle((ui_theme_t)app()->set.theme);
    }
    unexpected_reset_is_told();
    settings_upgrade_paths();
    sim_run(2000);
    toasts_back_to_back();
    power_key_toggles_screen();
    alarm_audible_and_stops();
    state_json_escapes();
    call_closes_on_disconnect();
    music_offline();
    pairing_only_on_screen();
    notification_card();
    phone_time();
    wake_word_gate();
    wake_word_hands_free();
    if (getenv("EDITH_LATE")) goto late;   /* the emulator of the chip is slow: only the last ones */
    face_tap_listens();
    mic_tap_and_hold();
    edith_asks();
    long_message_opens_whole();
    name_without_the_phone();
    name_is_learned();
    pages_have_no_shadows();
    idle_face_is_cheap();
    vertical_swipes();
    quick_panel_toggles();
    stopwatch_runs_and_laps();
    calendar_sync_and_remind();
    pairing_has_qr();
    profile_from_web_page();
    now_line_opens_its_screen();
    water_is_logged_by_hand();
    night_clock();
    tools_open_and_switch();
late:
    dial_chooses_and_opens();
    timer_set_on_the_rim();
    route_from_the_phone();
    way_from_the_app();
    live_map();
    song_here();
    focus_keeps_messages_quiet();
    repetitions_and_angle();
    phone_answers();
    nothing_is_left_behind();
    pages_follow_the_finger();
    voice_runs_the_device();
    screens_closed_early_or_late();
    styles_change_at_once();
    power_off_saves_and_cuts();
    printf("heap: %zu KB at most, %zu KB now, refused %zu times\n", sim_heap_peak() / 1024, sim_heap_used() / 1024, sim_heap_refused());
    printf("regress: %d failures\n", failures);
    return failures;
}

static int s_frames;
static void count_frame(lv_event_t *e) { (void)e; s_frames++; }

/* CPU time of swiping through every page and back: run it under valgrind --tool=callgrind to see
 * what a swipe costs; the device has roughly 1/20 of this machine's speed. */
void scene_perf(void)
{
    sim_set_now(1765929600 + 9 * 3600);
    app_init();
    sim_run(800);
    ui_tips_close();
    sim_advance_wall(200);
    sim_run(2000);
    ui_go_page(PAGE_TODAY, false);
    sim_run(500);
    lv_display_add_event_cb(lv_display_get_default(), count_frame, LV_EVENT_RENDER_READY, NULL);
    clock_t t0 = clock();
    for (int round = 0; round < 2; round++) {
        for (int i = 0; i < PAGE_COUNT - 1; i++) sim_swipe(400, 233, 60, 233);
        for (int i = 0; i < PAGE_COUNT - 1; i++) sim_swipe(60, 233, 400, 233);
    }
    double ms = (double)(clock() - t0) * 1000.0 / CLOCKS_PER_SEC;
    printf("perf: %d frames, %.1f ms CPU, %.3f ms per frame\n", s_frames, ms, s_frames ? ms / s_frames : 0);
}
