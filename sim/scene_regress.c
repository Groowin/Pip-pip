// SPDX-License-Identifier: MIT
// Regression checks for UI bugs that only show up with LVGL running. Build the simulator with
// -fsanitize=address,undefined and run: bota_sim OUT regress (exit code = number of failures).
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "app.h"
#include "hal_sim.h"
#include "ui.h"

void sim_run(uint32_t ms);
void sim_touch(int32_t x, int32_t y, uint32_t hold_ms);
void sim_swipe(int32_t x0, int32_t y0, int32_t x1, int32_t y1);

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

/* the 96 px star button of the reflex game */
static lv_obj_t *find_star(lv_obj_t *scr)
{
    for (uint32_t i = 0; i < lv_obj_get_child_count(scr); i++) {
        lv_obj_t *c = lv_obj_get_child(scr, (int32_t)i);
        if (lv_obj_get_width(c) == 96 && lv_obj_get_height(c) == 96) return c;
    }
    return NULL;
}

/* Leave one game and open another at once: the old screen's delayed delete must not wipe it. */
static void quick_game_switch(void)
{
    app()->pet.energy = 1000;
    game_catch_open();
    sim_run(400);
    ui_close_sub_screen();
    game_reflex_open();
    sim_run(300);    /* screen-load animation done; the old screen is deleted at 260 ms */
    lv_obj_t *star = find_star(lv_screen_active());
    CHECK(star != NULL);
    bool shown = false;   /* the star must appear within 2.5 s (it hides again after 1.2 s) */
    for (int i = 0; i < 160 && star && !shown; i++) {
        sim_run(20);
        shown = !lv_obj_has_flag(star, LV_OBJ_FLAG_HIDDEN);
    }
    CHECK(shown);
    ui_close_sub_screen();
    sim_run(400);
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
    char buf[640];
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
    int64_t t = hal_now() + 3600;
    char line[96];
    snprintf(line, sizeof(line), "\x10setTime(%lld);E.setTimeZone(6);", (long long)t);
    CHECK(sim_phone_push(line));
    sim_run(300);
    CHECK(hal_now() >= t && hal_now() < t + 5);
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
    sim_set_net(HAL_NET_OFF);           /* offline commands need no network */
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
    ui_go_page(PAGE_STATS, false);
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
    CHECK(sim_voice_say("hey edith"));  /* the name alone with the AI reachable: talk to it */
    sim_run(100);
    CHECK(app()->listening);
    CHECK(!sim_wake_enabled());          /* no wake word while recording */
    sim_run(1000);                       /* talking */
    CHECK(app()->listening);
    sim_set_mic_level(0.0f);
    sim_run(700);
    CHECK(app()->listening);             /* a short pause does not end it */
    sim_run(400);
    CHECK(!app()->listening);            /* 900 ms of quiet after speech */
    sim_push_ai("happy", "Жақсы", "", "");   /* the reply ends "thinking" */
    sim_run(200);
}

static bool said(const char *part) { return strstr(ui_said(), part) != NULL; }

/* "Edith" works with no network: alone it waits for a command, or in one breath with it. */
static void voice_offline_commands(void)
{
    ui_go_home();
    sim_set_net(HAL_NET_OFF);
    sim_set_mic_level(0.0f);
    app_timer_stop();
    sim_run(200);
    CHECK(sim_wake_enabled());

    /* a bare command out of nowhere (a TV, a chat) does nothing */
    CHECK(sim_voice_say("set a timer for five minutes"));
    sim_run(100);
    CHECK(app_timer_left() == -1);

    /* in one breath */
    CHECK(sim_voice_say("edith set a timer for five minutes"));
    sim_run(100);
    CHECK(app_timer_left() >= 299 && app_timer_left() <= 300);
    CHECK(said("5 минут"));

    /* the name alone, then the command */
    CHECK(sim_voice_say("edith"));
    sim_run(100);
    CHECK(!app()->listening);           /* no AI: it waits for a command instead */
    CHECK(said("Иә"));
    CHECK(sim_voice_say("what time is it"));
    sim_run(100);
    CHECK(said("Сағат"));

    /* too late: the wait is over */
    CHECK(sim_voice_say("edit"));       /* how «Эдит» sounds */
    sim_run(6500);
    CHECK(sim_voice_say("stop the timer"));
    sim_run(100);
    CHECK(app_timer_left() > 0);
    CHECK(sim_voice_say("edith stop the timer"));
    sim_run(100);
    CHECK(app_timer_left() == -1);

    /* in Kazakh and Russian, written the way the English model hears them */
    CHECK(sim_voice_say("edit sagat neshe"));          /* «Эдит, сағат неше» */
    sim_run(100);
    CHECK(said("Сағат"));
    CHECK(sim_voice_say("edit taymer na pyat minut"));  /* «Эдит, таймер на пять минут» */
    sim_run(100);
    CHECK(app_timer_left() >= 299 && app_timer_left() <= 300);
    CHECK(sim_voice_say("edeet"));                      /* «Эди́т», then a bare Kazakh command */
    sim_run(100);
    CHECK(sim_voice_say("taymerdi toktat"));
    sim_run(100);
    CHECK(app_timer_left() == -1);

    /* not a phrase / not listening */
    CHECK(!sim_voice_say("edith make me a sandwich"));
    app()->set.wake_word = false;
    sim_run(200);
    CHECK(!sim_voice_say("edith set a timer for one minute"));
    sim_run(100);
    CHECK(app_timer_left() == -1);
    app()->set.wake_word = true;
    sim_run(200);

    /* the AI needs the network */
    CHECK(sim_voice_say("edith i have a question"));
    sim_run(100);
    CHECK(!app()->listening);

    /* the phone, through Gadgetbridge */
    sim_phone_set_state(HAL_PHONE_CONNECTED);
    sim_run(300);                       /* let the hello lines go first */
    CHECK(sim_voice_say("edith play music"));
    sim_run(100);
    CHECK(strstr(sim_phone_last_sent(), "\"play\"") != NULL);
    CHECK(sim_voice_say("edith find my phone"));
    sim_run(100);
    CHECK(strstr(sim_phone_last_sent(), "findPhone") != NULL);
    sim_phone_set_state(HAL_PHONE_OFF);

    /* pomodoro, then good night turns the screen off */
    CHECK(sim_voice_say("edith start pomodoro"));
    sim_run(100);
    CHECK(app_pomo_left() > 0);
    app_pomo_stop();
    CHECK(sim_voice_say("edith good night"));
    sim_run(300);
    CHECK(!ui_screen_on());
    app_power_key();
    sim_run(300);
    CHECK(ui_screen_on());
    sim_set_net(HAL_NET_AI_READY);
    sim_set_mic_level(0.5f);
    sim_run(200);
}

static void double_tap_listens(void)
{
    sim_set_mic_level(0.0f);
    lv_obj_send_event(ui_face(), LV_EVENT_DOUBLE_CLICKED, NULL);
    sim_run(100);
    CHECK(app()->listening);
    sim_run(8100);                       /* nobody talks: stops at 8 s */
    CHECK(!app()->listening);
    sim_push_ai("happy", "Жақсы", "", "");   /* the reply ends "thinking" */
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
    if (lv_obj_check_type(o, &lv_label_class) && strstr(lv_label_get_text(o), text)) return true;
    for (uint32_t i = 0; i < lv_obj_get_child_count(o); i++)
        if (tree_has_text(lv_obj_get_child(o, (int32_t)i), text)) return true;
    return false;
}

/* Edith is a helper friend, not a baby: robot care words, no food, nappies or weight. */
static void care_is_for_a_robot(void)
{
    lv_obj_t *scr = lv_screen_active();
    static const char *const want[] = { "Қуат", "Сыйлық", "Майлау", "Тазалау", "Жаңарту", "Ұйқы" };
    static const char *const gone[] = { "Тамақ", "Құрт", "Дәрі", "Жуу", "Салмағы", " кг" };
    for (size_t i = 0; i < sizeof(want) / sizeof(want[0]); i++) CHECK(tree_has_text(scr, want[i]));
    for (size_t i = 0; i < sizeof(gone) / sizeof(gone[0]); i++) CHECK(!tree_has_text(scr, gone[i]));
}

static int s_renders;
static void count_render(lv_event_t *e) { (void)e; s_renders++; }

/* A calm face must not repaint every frame: that keeps the CPU at 100 % and the UI lags. */
static void idle_face_is_cheap(void)
{
    ui_go_home();
    app()->pet.fullness = app()->pet.fun = app()->pet.energy = 900;
    sim_run(3000);
    lv_display_t *d = lv_display_get_default();
    lv_display_add_event_cb(d, count_render, LV_EVENT_RENDER_READY, NULL);
    s_renders = 0;
    sim_run(4000);
    lv_display_remove_event_cb_with_user_data(d, count_render, NULL);
    printf("idle home: %d frames in 4 s\n", s_renders);
    CHECK(s_renders <= 4 * 20);   /* at most ~20 repaints per second on average */
}

int scene_regress(void)
{
    sim_set_now(1765929600 + 4 * 3600 + 40 * 60);
    save_v2_settings();
    app_init();
    v2_settings_kept();
    sim_run(800);
    sim_advance_wall(200);   /* hatch so games are allowed */
    sim_run(2000);
    toasts_back_to_back();
    power_key_toggles_screen();
    quick_game_switch();
    alarm_audible_and_stops();
    state_json_escapes();
    call_closes_on_disconnect();
    music_offline();
    pairing_only_on_screen();
    notification_card();
    phone_time();
    wake_word_gate();
    wake_word_hands_free();
    double_tap_listens();
    voice_offline_commands();
    pages_have_no_shadows();
    care_is_for_a_robot();
    idle_face_is_cheap();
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
    sim_advance_wall(200);
    sim_run(2000);
    ui_go_page(PAGE_STATS, false);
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
