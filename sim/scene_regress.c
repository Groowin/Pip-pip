// SPDX-License-Identifier: MIT
// Regression checks for UI bugs that only show up with LVGL running. Build the simulator with
// -fsanitize=address,undefined and run: bota_sim OUT regress (exit code = number of failures).
#include <stdio.h>
#include <string.h>

#include "app.h"
#include "hal_sim.h"
#include "ui.h"

void sim_run(uint32_t ms);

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

int scene_regress(void)
{
    sim_set_now(1765929600 + 4 * 3600 + 40 * 60);
    app_init();
    sim_run(800);
    sim_advance_wall(200);   /* hatch so games are allowed */
    sim_run(2000);
    toasts_back_to_back();
    power_key_toggles_screen();
    quick_game_switch();
    alarm_audible_and_stops();
    state_json_escapes();
    printf("regress: %d failures\n", failures);
    return failures;
}
