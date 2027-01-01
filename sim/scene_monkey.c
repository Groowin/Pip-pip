// SPDX-License-Identifier: MIT
// Hours of random use: touches, swipes, phone traffic, AI replies, voice, motion and clock steps in any
// order. Build with ASan/UBSan (and LV_OS_PTHREAD, like the device's draw threads); a pass that hangs
// is stopped by an alarm and prints what came before it. Usage: bota_sim <out> monkey <seed> <steps>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "map_arrow.h"
#include "tile.h"
#include "app.h"
#include "hal_sim.h"
#include "ui.h"
#include "lvgl.h"
#include "motion.h"

void sim_frames(uint32_t ms, uint32_t frame_ms);
void sim_press(int32_t x, int32_t y, bool down);
extern uint32_t g_sim_flush_ms;

static uint32_t s_r;
static uint32_t rnd(uint32_t n)
{
    s_r ^= s_r << 13;
    s_r ^= s_r >> 17;
    s_r ^= s_r << 5;
    return s_r % n;
}

static char s_log[16][160];
static unsigned s_logn;
#define NOTE(...) snprintf(s_log[s_logn++ % 16], sizeof(s_log[0]), __VA_ARGS__)

static void on_stop(int sig)
{
    signal(SIGABRT, SIG_DFL);
    fprintf(stderr, "monkey: %s, last steps:\n", sig == SIGALRM ? "HANG" : "ABORT");
    for (unsigned i = s_logn > 16 ? s_logn - 16 : 0; i < s_logn; i++) fprintf(stderr, "  %s\n", s_log[i % 16]);
    abort();   /* the debugger or ASan shows where */
}

/* The longest single round of the UI task, in CPU time: the device is about 20 times slower. */
static double s_worst;
static uint32_t s_slow;   /* up to so many ms between two rounds */
static void run(uint32_t ms)
{
    struct timespec a, b;
    alarm(30);
    for (uint32_t t = 0, frame; t < ms; t += frame) {
        frame = s_slow ? 5 + rnd(s_slow) : 5;
        clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &a);
        sim_frames(frame, frame);
        clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &b);
        const double c = (double)(b.tv_sec - a.tv_sec) * 1e3 + (double)(b.tv_nsec - a.tv_nsec) / 1e6;
        if (c > s_worst) {
            s_worst = c;
            printf("longest round: %.1f ms, after: %s\n", c, s_log[(s_logn - 1) % 16]);
        }
    }
    alarm(0);
}

static void text(char *out, size_t n)
{
    static const char *const W[] = { "\\u04d8\\u043a\\u0435\\u043c", "SMS", " ", "https://a.kz/xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx",
                                     "\\n", "\\ud83d\\ude00", "\\u0430\\u0431\\u0432", "12:30", "", "\\u200b", "%s%n" };
    out[0] = 0;
    for (uint32_t k = rnd(3) ? rnd(6) : rnd(60); k; k--) {
        const char *w = W[rnd(sizeof(W) / sizeof(W[0]))];
        if (strlen(out) + strlen(w) + 1 < n) strcat(out, w);
    }
}

static void phone(void)
{
    static const char *const NAV[] = { "left", "right", "uturn_left", "roundabout_left", "finish", "offroute", "zzz" };
    static const char *const ACT[] = { "", "timer:5", "pomodoro;open:pomodoro", "open:timer;volume:20", "alarm:07:30", "theme:1;bad:1" };
    static char l[2600], a[700], b[700];
    text(a, sizeof(a));
    text(b, sizeof(b));
    const uint32_t id = rnd(40);
    switch (rnd(15)) {
    case 0: case 1: case 2:
        snprintf(l, sizeof(l), "GB({\"t\":\"notify\",\"id\":%u,\"src\":\"T\",\"title\":\"%s\",\"body\":\"%s\"})", id, a, b); break;
    case 3: snprintf(l, sizeof(l), "GB({\"t\":\"notify-\",\"id\":%u})", id); break;
    case 4: snprintf(l, sizeof(l), "GB({\"t\":\"call\",\"cmd\":\"%s\",\"name\":\"%s\",\"number\":\"1\"})", rnd(2) ? "incoming" : "end", a); break;
    case 5: snprintf(l, sizeof(l), "GB({\"t\":\"musicinfo\",\"artist\":\"%s\",\"track\":\"%s\",\"dur\":201})", a, b); break;
    case 6: snprintf(l, sizeof(l), "GB({\"t\":\"musicstate\",\"state\":\"%s\"})", rnd(2) ? "play" : "pause"); break;
    case 7: snprintf(l, sizeof(l), "GB({\"t\":\"weather\",\"temp\":%u,\"hi\":272,\"lo\":265,\"hum\":80,\"code\":%u,\"txt\":\"%s\",\"loc\":\"%s\"})",
                     220 + rnd(100), rnd(900), a, b); break;
    case 8: snprintf(l, sizeof(l), "GB({t:\"calendar\",id:%u,type:0,timestamp:%lld,durationInSeconds:%u,title:\"%s\",allDay:%s})", id,
                     (long long)hal_clock() - 90000 + rnd(400000), rnd(200000), a, rnd(4) ? "false" : "true"); break;
    case 9: snprintf(l, sizeof(l), "GB({t:\"calendar-\",id:%u})", id); break;
    case 10: snprintf(l, sizeof(l), "GB({\"t\":\"find\",\"n\":%s})", rnd(2) ? "true" : "false"); break;
    case 11: snprintf(l, sizeof(l), "GB({\"t\":\"edith\",\"ai\":%s})", rnd(4) ? "true" : "false"); break;
    case 12: case 13:
        snprintf(l, sizeof(l), "GB({\"t\":\"ai\",\"ok\":%s,\"face\":\"happy\",\"line\":\"%s\",\"heard\":\"%s\",\"action\":\"%s\"})",
                 rnd(4) ? "true" : "false", a, b, ACT[rnd(6)]); break;
    default:
        if (!rnd(3)) snprintf(l, sizeof(l), "GB({\"t\":\"nav\",\"instr\":\"%s\",\"distance\":\"%u m\",\"action\":\"continue\",\"icon\":\"%s\"})", a, rnd(900), MAP_ARROW);
        else if (!rnd(4)) snprintf(l, sizeof(l), "GB({\"t\":\"path\",\"icon\":\"%s\",\"instr\":\"%s\",\"distance\":\"4 km\",\"eta\":\"9 min\"})", rnd(2) ? "AP8A3EDcQJaAloBA/0D/AA==" : "AAAAAA==", a);
        else if (!rnd(4)) {                                     /* on the way, with its streets */
            NOTE("town%s", "");
            sim_phone_push("GB({\"t\":\"nav\",\"instr\":\"A\",\"distance\":\"90 m\",\"action\":\"left\",\"along\":9})");
            sim_phone_push(tile_town(1 + (int)rnd(2)));
            sim_phone_push("GB({\"t\":\"pos\",\"id\":1,\"x\":9,\"y\":-9,\"dir\":9,\"kmh\":60})");
            return;
        }
        else if (!rnd(2)) snprintf(l, sizeof(l), "GB({\"t\":\"pos\",\"id\":%u,\"x\":%d,\"y\":%d,\"dir\":%d,\"kmh\":%d,\"limit\":%u,\"low\":%u,\"over\":%s})",
                                   1 + rnd(2), (int)rnd(900) - 450, (int)rnd(900) - 450, (int)rnd(400) - 20, (int)rnd(180) - 5, rnd(3) * 30, rnd(3) * 9, rnd(3) ? "false" : "true");
        else if (!rnd(5)) snprintf(l, sizeof(l), "GB({\"t\":\"say\",\"n\":%s,\"music\":true})", rnd(3) ? "true" : "false");
        else if (rnd(4)) snprintf(l, sizeof(l), "GB({\"t\":\"nav\",\"instr\":\"%s\",\"distance\":\"%u m\",\"action\":\"%s\",\"eta\":\"08:39\",\"along\":%u})", a, rnd(900), NAV[rnd(7)], rnd(1100));
        else snprintf(l, sizeof(l), "GB({\"t\":\"nav\"})");
    }
    NOTE("phone %.140s", l);
    sim_phone_push(l);
}

static void swipe(void)
{
    const int32_t x0 = (int32_t)rnd(466), y0 = (int32_t)rnd(466);
    int32_t x1 = (int32_t)rnd(466), y1 = (int32_t)rnd(466);
    if (rnd(2)) y1 = y0;
    else if (rnd(2)) x1 = x0;
    const int n = 2 + (int)rnd(12);
    NOTE("swipe %d,%d -> %d,%d in %d", (int)x0, (int)y0, (int)x1, (int)y1, n);
    for (int i = 0; i <= n; i++) {
        sim_press(x0 + (x1 - x0) * i / n, y0 + (y1 - y0) * i / n, true);
        run(5 + rnd(25));
    }
    sim_press(x1, y1, false);
    run(rnd(500));
}

int scene_monkey(uint32_t seed, uint32_t steps)
{
    static const char *const FACE[] = { "happy", "sad", "love", "zzz", "" };
    static const char *const ACT[] = { "", "timer:5;open:timer", "alarm:07:30", "pomodoro", "screen:off", "open:messages", "remind:water:60", "theme:0" };
    static const char *const LINE = "Сәлем! Мен сенің көмекшіңмін, бүгін ауа райы жақсы, серуендеп қайт.";
    s_r = seed * 2654435761u + 1;
    signal(SIGALRM, on_stop);
    signal(SIGABRT, on_stop);
    if (seed % 3 == 0) sim_set_now(40);   /* a board that lost its clock */
    g_sim_flush_ms = seed % 2 ? 0 : 6;    /* a slow screen: time passes while drawing */
    s_slow = seed % 3 == 0 ? 0 : seed % 3 == 1 ? 80 : 400;
    app_init();
    if (getenv("EDITH_THEME")) {   /* the same in another style */
        app()->set.theme = (uint8_t)atoi(getenv("EDITH_THEME"));
        ui_restyle((ui_theme_t)app()->set.theme);
    }
    run(1500);
    sim_phone_set_state(HAL_PHONE_CONNECTED);
    for (uint32_t i = 0; i < steps; i++) {
        switch (rnd(20)) {
        case 0: case 1: case 2: case 3: case 4: case 5: case 6: {
            const int32_t x = (int32_t)rnd(466), y = (int32_t)rnd(466);
            const uint32_t hold = rnd(6) ? 40 + rnd(60) : 600 + rnd(1200);
            NOTE("tap %d,%d for %u", (int)x, (int)y, (unsigned)hold);
            sim_press(x, y, true);
            run(hold);
            sim_press(x, y, false);
            run(rnd(300));
            break;
        }
        case 7: case 8: case 9: case 10: swipe(); break;
        case 11: case 12: case 13: phone(); run(rnd(300)); break;
        case 14: {
            const uint32_t m = rnd(MOTION_TAP + 1);
            NOTE("motion %u", (unsigned)m);
            app_motion((motion_event_t)m);
            app_steps(rnd(50));
            sim_add_reps(1);
            sim_set_tilt((float)rnd(200) / 100 - 1, (float)rnd(200) / 100 - 1);
            break;
        }
        case 15:
            NOTE("name");
            if (!rnd(4)) helper_open_learn();
            run(rnd(300));
            for (uint32_t k = 1 + rnd(5); k; k--) {
                sim_say_name();
                run(rnd(500));
            }
            break;
        case 16:
            NOTE("ai");
            sim_set_audio_busy(rnd(2));
            if (rnd(2)) app_listen_start();
            run(rnd(400));
            if (rnd(2)) app_listen_stop();
            sim_push_ai(FACE[rnd(5)], rnd(2) ? LINE : "ok", "сұрақ", ACT[rnd(8)]);
            break;
        case 17: {
            const int64_t s = rnd(5) ? rnd(120) : rnd(3) ? rnd(90000) : 1000000;
            NOTE("clock +%lld", (long long)s);
            for (int64_t k = s > 3600 ? s / 1000 : 1, d = 0; d < s; d += k) {
                sim_advance_wall(k);
                if (d % (k * 50) == 0) run(60);
            }
            break;
        }
        case 18:
            NOTE("link/power/net");
            sim_phone_set_state(rnd(3) ? HAL_PHONE_CONNECTED : HAL_PHONE_WAITING);
            sim_set_battery((int)rnd(102) - 1, rnd(2));
            sim_set_net((hal_net_state_t)rnd(HAL_NET_AI_READY + 1));
            if (!rnd(4)) app_power_key();
            break;
        default: NOTE("wait"); run(500 + rnd(3000)); sim_advance_wall(2); break;
        }
        run(10 + rnd(80));
    }
    printf("monkey %u: %u steps done\n", (unsigned)seed, (unsigned)steps);
    return 0;
}
