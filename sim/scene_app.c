// SPDX-License-Identifier: MIT
// Drives the real app through its screens and saves a screenshot of each.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app.h"
#include "hal_sim.h"
#include "map_arrow.h"
#include "tile.h"
#include "ui.h"

void sim_run(uint32_t ms);
void sim_touch(int32_t x, int32_t y, uint32_t hold_ms);
void sim_swipe(int32_t x0, int32_t y0, int32_t x1, int32_t y1);
void sim_shot(const char *name);

static void wall(int64_t s)
{
    /* advance the wall clock in 30 s steps so the app's 1 s timer sees a sane progression */
    while (s > 0) {
        int64_t d = s > 30 ? 30 : s;
        sim_advance_wall(d);
        sim_run(1000);
        s -= d;
    }
}

void scene_app(void)
{
    sim_set_now(1765929600 + 4 * 3600 + 40 * 60);   /* 2025-12-17 09:40 local (UTC+5) */
    app_init();
    if (getenv("EDITH_THEME")) {    /* every screen in another style */
        app()->set.theme = (uint8_t)atoi(getenv("EDITH_THEME"));
        ui_restyle((ui_theme_t)app()->set.theme);
    }
    sim_run(800);
    sim_shot("app_00_tips");
    ui_tips_close();
    sim_run(3000);
    app()->today.steps = 4230;
    ui_refresh();
    sim_run(1200);
    sim_shot("app_01_home");
    ui_go_page(PAGE_TODAY, false);
    sim_run(400);
    sim_shot("app_10_today_empty");

    helper_open_timer();
    sim_run(400);
    sim_shot("app_11_timer_pick");
    app_timer_start(300);
    sim_advance_wall(75);
    sim_run(1200);
    sim_shot("app_12_timer_run");
    ui_close_sub_screen();
    sim_run(400);

    app_timer_stop();
    helper_open_pomodoro();
    app_pomo_start();
    sim_advance_wall(9 * 60 + 12);
    sim_run(1200);
    sim_shot("app_13_pomodoro");
    ui_close_sub_screen();
    sim_run(400);

    helper_open_alarm();
    sim_run(400);
    sim_shot("app_14_alarm");
    ui_close_sub_screen();
    sim_run(400);

    helper_open_reminders();
    sim_run(400);
    sim_shot("app_15_reminders");
    ui_close_sub_screen();
    sim_run(400);

    helper_open_breath();
    sim_run(400);
    sim_touch(233, 410, 60);
    sim_run(3500);
    sim_shot("app_16_breath");
    ui_close_sub_screen();
    sim_run(400);

    helper_open_settings();
    sim_run(400);
    sim_shot("app_18_settings");
    ui_close_sub_screen();
    sim_run(400);

    helper_open_learn();
    sim_run(600);
    sim_shot("app_19_learn_try");
    sim_touch(233, 400, 60);
    sim_run(300);
    sim_say_name();
    sim_run(200);
    sim_say_name();
    sim_run(400);
    sim_shot("app_20_learn");
    sim_say_name();
    sim_run(200);
    sim_say_name();
    sim_run(600);
    sim_shot("app_21_learn_done");
    ui_close_sub_screen();
    sim_run(400);

    /* AI conversation */
    ui_go_home();
    app_listen_start();
    sim_run(600);
    sim_shot("app_22_listening");
    app_listen_stop();
    sim_run(700);
    sim_shot("app_23_thinking");
    sim_run(3200);
    sim_shot("app_23a_thinking_book");
    sim_run(5800);
    sim_shot("app_23b_thinking_lens");
    sim_push_ai("happy", "Бүгін Алматыда +3°, күн ашық! Таймерді 10 минутқа қойдым.", "ауа райы қандай",
                "timer:600");
    sim_run(700);
    sim_shot("app_24_ai_reply");
    sim_run(8000);

    /* alarm */
    app()->set.alarm_on = true;
    app()->set.alarm_days = 0x7F;
    struct tm tm;
    hal_local_time(&tm);
    app()->set.alarm_h = (uint8_t)tm.tm_hour;
    app()->set.alarm_m = (uint8_t)((tm.tm_min + 1) % 60);
    if (tm.tm_min == 59) app()->set.alarm_h = (uint8_t)((tm.tm_hour + 1) % 24);
    wall(70);
    sim_run(500);
    sim_shot("app_25_alarm_ring");
    app_motion(MOTION_SHAKE);
    sim_run(800);

    /* another character */
    app()->pet.species = PET_SP_FOX;
    ui_go_home();
    ui_refresh();
    sim_run(3000);
    sim_shot("app_28_fox_home");

    /* phone (Gadgetbridge): notification card, list, call, music, pairing */
    app()->pet.species = PET_SP_CAMEL;
    app_pomo_stop();   /* work keeps messages in the list */
    ui_refresh();
    sim_phone_set_state(HAL_PHONE_CONNECTED);
    sim_run(5500);   /* "connected" toast goes away */
    ui_go_home();
    sim_phone_push("GB({\"t\":\"notify\",\"id\":5,\"src\":\"WhatsApp\",\"title\":\"\\u04d8\\u043a\\u0435\\u043c\","
                   "\"body\":\"\\u041d\\u0430\\u043d \\u0430\\u043b\\u044b\\u043f \\u043a\\u0435\\u043b\"})");
    sim_run(300);
    sim_phone_push("GB({\"t\":\"notify\",\"id\":7,\"src\":\"Telegram\",\"title\":\"\\u0410\\u0439\\u0433\\u0435\\u0440\\u0456\\u043c\","
                   "\"body\":\"\\u0421\\u04d9\\u043b\\u0435\\u043c! \\u041a\\u0435\\u0448\\u043a\\u0435 \\u043a\\u0438\\u043d\\u043e"
                   " \\u043a\\u04e9\\u0440\\u0435\\u043c\\u0456\\u0437 \\u0431\\u0435? 19:00-\\u0434\\u0435 \\u043a\\u0435\\u0437\\u0434\\u0435\\u0441\\u0435\\u0439\\u0456\\u043a.\"})");
    sim_run(1800);
    sim_shot("app_30_notification");
    sim_run(8000);
    ui_go_page(PAGE_PHONE, false);
    sim_run(600);
    sim_shot("app_31_phone_list");
    sim_phone_push("GB({\"t\":\"notify\",\"id\":9,\"src\":\"WhatsApp\",\"title\":\"\\u0410\\u043d\\u0430\\u043c \\u2764\\ufe0f\","
                   "\"body\":\"\\u0422\\u0443\\u0493\\u0430\\u043d \\u043a\\u04af\\u043d\\u0456\\u04a3\\u043c\\u0435\\u043d! \\ud83c\\udf82\\ud83c\\udf89\\ud83d\\ude02\\ud83d\\ude0d "
                   "\\u041a\\u0435\\u0448\\u043a\\u0435 \\u043a\\u0435\\u043b \\ud83d\\ude4f\\ud83c\\udffb \\ud83c\\uddf0\\ud83c\\uddff \\u2600\\ufe0f \\ud83d\\udc4d\\ud83c\\udffd \\ud83e\\udd70 \\ud83d\\udd25\"})");
    sim_run(1500);
    sim_shot("app_31a_emoji");
    sim_run(5000);
    sim_touch(233, 180, 60);
    sim_run(900);
    sim_shot("app_31b_emoji_open");
    ui_close_sub_screen();
    sim_run(500);

    sim_phone_push("GB({\"t\":\"call\",\"cmd\":\"incoming\",\"name\":\"\\u0410\\u043d\\u0430\\u043c\",\"number\":\"+7 701 123 45 67\"})");
    sim_run(600);
    sim_shot("app_32_call");
    sim_phone_set_state(HAL_PHONE_WAITING);   /* phone drops while ringing: the call screen must go */
    sim_run(400);
    if (ui_phone_call_visible() || app_phone_call_active()) printf("FAIL: call overlay stayed after disconnect\n");

    sim_phone_set_state(HAL_PHONE_CONNECTED);
    sim_run(5500);
    sim_phone_push("GB({\"t\":\"musicinfo\",\"artist\":\"Ninety One\",\"track\":\"Kaida\",\"dur\":201})");
    sim_phone_push("GB({\"t\":\"musicstate\",\"state\":\"play\",\"position\":40})");
    sim_run(300);
    phone_open_music();
    sim_run(700);
    sim_shot("app_33_music");
    ui_close_sub_screen();
    sim_run(400);
    sim_phone_set_state(HAL_PHONE_WAITING);
    sim_run(300);
    phone_open_pairing();
    sim_run(700);
    sim_run(6000);   /* the toast about the lost link goes away */
    sim_shot("app_34_pairing");
    ui_close_sub_screen();
    sim_run(400);

    /* hands-free: a tap on the face (the same path as «Эдит») */
    ui_go_home();
    sim_run(400);
    lv_obj_send_event(ui_face(), LV_EVENT_SHORT_CLICKED, NULL);
    sim_run(600);
    if (!app()->listening) printf("FAIL: tap did not start listening\n");
    sim_shot("app_35_tap_listening");
    app_listen_stop();
    sim_push_ai("happy", "Тыңдап тұрмын!", "", "");
    sim_run(600);

    /* 1.5.0: quick panel, every tool, stopwatch, calendar, owner card */
    sim_phone_set_state(HAL_PHONE_CONNECTED);
    sim_run(300);
    sim_phone_push("GB({\"t\":\"weather\",\"temp\":270.15,\"hi\":272,\"lo\":265,\"hum\":80,\"code\":600,"
                   "\"txt\":\"\\u049b\\u0430\\u0440\",\"loc\":\"\\u0410\\u043b\\u043c\\u0430\\u0442\\u044b\"})");
    char ev[320];
    snprintf(ev, sizeof(ev),
             "GB({t:\"calendar\",id:11,type:0,timestamp:%lld,durationInSeconds:3600,"
             "title:\"\\u041c\\u0430\\u0442\\u0435\\u043c\\u0430\\u0442\\u0438\\u043a\\u0430\",allDay:false})",
             (long long)(hal_clock() + 3 * 3600));
    sim_phone_push(ev);
    snprintf(ev, sizeof(ev),
             "GB({t:\"calendar\",id:12,type:0,timestamp:%lld,durationInSeconds:86400,"
             "title:\"\\u0410\\u043d\\u0430\\u043c\\u043d\\u044b\\u04a3 \\u0442\\u0443\\u0493\\u0430\\u043d \\u043a\\u04af\\u043d\\u0456\",allDay:true})",
             (long long)((hal_clock() / 86400 + 3) * 86400));
    sim_phone_push(ev);
    sim_run(800);
    ui_go_home();
    sim_run(5500);
    ui_open_quick();
    sim_run(600);
    sim_shot("app_36_quick_panel");
    ui_close_sub_screen();
    sim_run(400);
    ui_open_apps();
    sim_run(600);
    sim_shot("app_37_all_tools");
    ui_close_sub_screen();
    sim_run(400);
    helper_open_stopwatch();
    sim_run(400);
    sim_touch(233 + 88, 190 + 30, 60);
    sim_run(2300);
    sim_touch(233 - 88, 190 + 30, 60);
    sim_run(1700);
    sim_touch(233 - 88, 190 + 30, 60);
    sim_run(900);
    sim_shot("app_38_stopwatch");
    ui_close_sub_screen();
    sim_run(400);
    helper_open_calendar();
    sim_run(500);
    sim_shot("app_39_calendar");
    ui_close_sub_screen();
    sim_run(400);
    helper_open_card();
    sim_run(400);
    sim_shot("app_40_card_empty");
    ui_close_sub_screen();
    sim_run(400);
    sim_serial_send("EDITH {\"owner\":\"\\u0410\\u043b\\u043c\\u0430\\u0441\",\"phone\":\"+7 701 123 45 67\","
                    "\"link\":\"https://t.me/almas\",\"bday\":\"05-14\"}");
    sim_run(400);
    helper_open_card();
    sim_run(400);
    sim_shot("app_41_card");
    ui_close_sub_screen();
    sim_run(400);

    /* 2.0.0: today with a day's data, home with the next event, torch, level, coin, voice, dock clock */
    ui_go_home();
    app()->today.water = 5;
    app()->today.pomodoros = 3;
    notif_clear(app()->phone.notifs);
    app_timer_stop();
    app_pomo_stop();
    app()->sw.running = false;
    sim_run(7000);
    sim_shot("app_42_home_event");
    ui_go_page(PAGE_TODAY, false);
    sim_run(400);
    sim_shot("app_43_today");
    helper_open_torch();
    sim_run(400);
    sim_shot("app_44_torch");
    helper_open_level();
    sim_set_tilt(0.12f, -0.08f);
    sim_run(500);
    sim_shot("app_45_level");
    helper_open_toss();
    sim_run(400);
    sim_touch(233 + 80, 233 + 112, 60);
    sim_run(900);
    sim_shot("app_46_toss");
    helper_open_voice_help();
    sim_run(400);
    sim_shot("app_47_voice");
    helper_open_style();
    sim_run(500);
    sim_shot("app_68_style");
    helper_open_reminders();
    sim_run(400);
    ui_close_sub_screen();
    sim_run(400);
    sim_set_battery(64, true);
    ui_idle();
    sim_run(1200);
    sim_shot("app_48_dock");

    /* 2.1.0: the dial, the timer set on the rim, angle, repetitions, the way */
    sim_set_battery(76, false);
    ui_wake_screen();
    sim_run(6000);
    ui_open_apps();
    sim_run(400);
    sim_swipe(233 + 100, 233 - 160, 233 + 170, 233 + 80);
    sim_shot("app_49_dial_body");
    sim_touch(233 - 60, 233 + 181, 60);
    sim_shot("app_50_dial_phone");
    ui_close_sub_screen();
    sim_run(400);
    helper_open_timer();
    sim_run(400);
    sim_swipe(233 + 150, 233 - 120, 233 + 190, 233 + 40);
    sim_shot("app_51_timer_rim");
    helper_open_level();
    sim_set_tilt(0.52f, 0.80f);
    sim_run(1200);
    sim_shot("app_52_angle");
    sim_touch(233, 233 + 138, 60);
    sim_touch(233, 233 + 138, 60);
    sim_set_tilt(0.5f, 0.866f);
    sim_run(1200);
    sim_shot("app_53_angle_exact");
    helper_open_reps();
    sim_run(400);
    sim_add_reps(8);
    sim_run(300);
    sim_shot("app_54_reps");
    sim_add_reps(4);
    sim_run(300);
    sim_shot("app_55_reps_done");
    ui_close_sub_screen();
    sim_run(400);
    helper_open_nav();
    sim_run(400);
    sim_shot("app_56_nav_none");
    ui_close_sub_screen();
    sim_run(400);
    static const struct { const char *action, *dist, *shot; } WAY[] = {
        { "right", "650 m", "app_57_nav_right" },          { "left_slight", "1,2 km", "app_58_nav_slight" },
        { "roundabout_left", "80 m", "app_59_nav_round" }, { "uturn_left", "40 m", "app_60_nav_uturn" },
        { "continue", "3.4 km", "app_61_nav_on" },         { "finish", "20 m", "app_62_nav_finish" },
        { "left_sharp", "200 m", "app_63_nav_sharp" },     { "roundabout_straight", "90 m", "app_64_nav_round_s" },
    };
    for (size_t i = 0; i < sizeof(WAY) / sizeof(WAY[0]); i++) {
        char l[300];
        /* Abai dangyly */
        snprintf(l, sizeof(l), "GB({\"t\":\"nav\",\"instr\":\"\\u0410\\u0431\\u0430\\u0439 \\u0434\\u0430\\u04a3\\u0493\\u044b"
                 "\\u043b\\u044b\",\"distance\":\"%s\",\"action\":\"%s\",\"eta\":\"08:39\"})", WAY[i].dist, WAY[i].action);
        sim_phone_push(l);
        sim_run(500);
        if (i == 0) {
            sim_phone_push("GB({\"t\":\"nav\",\"instr\":\"\\u0410\\u0431\\u0430\\u0439 \\u0434\\u0430\\u04a3\\u0493\\u044b"
                           "\\u043b\\u044b\",\"distance\":\"250 m\",\"action\":\"right\",\"eta\":\"08:39\"})");
            sim_run(500);
        }
        sim_shot(WAY[i].shot);
    }
    /* the map's own arrow, from the phone app */
    sim_phone_push("GB({\"t\":\"nav\",\"instr\":\"\\u0410\\u0431\\u0430\\u0439 \\u0434\\u0430\\u04a3\\u0493\\u044b"
                   "\\u043b\\u044b\",\"distance\":\"150 m\",\"action\":\"continue\",\"eta\":\"08:39\",\"icon\":\"" MAP_ARROW "\"})");
    sim_run(500);
    sim_shot("app_67_nav_map");
    /* the whole way, worked out by the phone app: "Мега, 4,6 км, 13 мин" */
    sim_phone_push("GB({\"t\":\"path\",\"icon\":\"AP8M4SjaMbRClmaMcXGMZ7Bgx0TgOfYi/wA=\",\"instr\":\"\\u041c\\u0435\\u0433\\u0430\",\"distance\":\"4,6 "
                   "\\u043a\\u043c\",\"eta\":\"13 \\u043c\\u0438\\u043d\"})");
    sim_run(500);
    sim_shot("app_68_nav_way");
    sim_phone_push("GB({\"t\":\"nav\",\"instr\":\"\\u0410\\u0431\\u0430\\u0439\",\"distance\":\"150 \\u043c\",\"action\":\"left\",\"eta\":\"08:39\",\"along\":430})");
    sim_touch(233, 200, 60);
    sim_run(200);
    sim_touch(233, 200, 60);
    sim_run(400);
    sim_shot("app_69_nav_way_half");
    /* the live map: streets around, the way ahead is up */
    sim_phone_push(tile_town(1));
    sim_phone_push("GB({\"t\":\"nav\",\"instr\":\"\\u0410\\u0431\\u0430\\u0439 \\u0434\\u0430\\u04a3\\u0493\\u044b\\u043b\\u044b\",\"distance\":\"150 \\u043c\",\"action\":\"right\",\"eta\":\"08:39\",\"along\":430})");
    sim_phone_push("GB({\"t\":\"pos\",\"id\":1,\"x\":11,\"y\":-10,\"dir\":2,\"kmh\":54,\"limit\":60})");
    sim_touch(233, 200, 60);
    sim_run(900);
    sim_shot("app_70_nav_live");
    sim_phone_push("GB({\"t\":\"pos\",\"id\":1,\"x\":16,\"y\":110,\"dir\":30,\"kmh\":78,\"limit\":60,\"over\":true,\"low\":9})");
    sim_run(900);
    sim_shot("app_71_nav_fast");
    sim_phone_push("GB({\"t\":\"nav\",\"instr\":\"\\u0410\\u0431\\u0430\\u0439 \\u0434\\u0430\\u04a3\\u0493\\u044b\\u043b\\u044b\",\"distance\":\"1,2 \\u043a\\u043c\",\"action\":\"left_slight\",\"eta\":\"08:39\",\"along\":600})");
    sim_phone_push("GB({\"t\":\"pos\",\"id\":1,\"x\":151,\"y\":300,\"dir\":6,\"kmh\":112})");
    for (int i = 0; i < 40; i++) {
        if (i % 10 == 0) sim_phone_push("GB({\"t\":\"pos\",\"id\":1,\"x\":151,\"y\":300,\"dir\":6,\"kmh\":112})");
        sim_run(100);
    }
    sim_shot("app_72_nav_motorway");
    sim_phone_push("GB({\"t\":\"nav\",\"instr\":\"\\u041c\\u0435\\u0433\\u0430\",\"distance\":\"40 \\u043c\",\"action\":\"finish\",\"along\":970})");
    sim_phone_push("GB({\"t\":\"pos\",\"id\":1,\"x\":290,\"y\":397,\"dir\":92,\"kmh\":4})");
    sim_run(8000);
    sim_shot("app_73_nav_there");
    ui_go_home();
    sim_run(1200);
    sim_shot("app_65_home_nav");
    sim_phone_push("GB({\"t\":\"nav\"})");
    app_timer_start(600);
    sim_advance_wall(200);
    sim_run(1200);
    sim_shot("app_66_home_timer");
}
