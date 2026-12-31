// SPDX-License-Identifier: MIT
// The swipe pages: today | home | notifications (ui_phone.c). One thing per screen: home is the time, Edith and
// the one line that matters.
#include <stdio.h>
#include <string.h>

#include "app.h"
#include "hal.h"
#include "icons.h"
#include "now.h"
#include "ui.h"
#include "ui_ring.h"

void ui_set_face(lv_obj_t *f);

static const char *const WEEKDAY_KK[7] = { "Жексенбі", "Дүйсенбі", "Сейсенбі", "Сәрсенбі", "Бейсенбі", "Жұма", "Сенбі" };
static const char *const MONTH_KK[12] = { "қаңтар", "ақпан", "наурыз", "сәуір", "мамыр", "маусым",
                                          "шілде", "тамыз", "қыркүйек", "қазан", "қараша", "желтоқсан" };

static void set_hidden(lv_obj_t *o, bool hide)
{
    if (hide != lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) {
        if (hide) lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN);
    }
}

/* ===================================== HOME ======================================================= */
#define FACE_Y 46
static struct {
    lv_obj_t *root, *clock, *date, *battery, *face, *mic, *ring;
    lv_obj_t *orb, *deep;      /* the glass world her eyes are in, and its dark inside; only in the detailed style */
    uint32_t orb_color;
    lv_obj_t *now, *now_icon, *now_text;
    now_kind_t kind;
    bool now_hidden, listening, thinking;
} H;

static void face_event_cb(lv_event_t *e)
{
    lv_event_code_t c = lv_event_get_code(e);
    lv_point_t p = { 0, 0 };
    lv_indev_t *in = lv_indev_active();
    if (in) lv_indev_get_point(in, &p);
    if (c == LV_EVENT_SHORT_CLICKED) app_face_tap(p.x, p.y);
    else if (c == LV_EVENT_PRESSING) face_look_at(H.face, p.x, p.y);
}

/* A tap: talk, and it ends by itself. Held: it listens as long as the finger stays. A finger that moves on pulls
 * the next page in instead, so nothing starts at the first touch. */
#define HOLD_MS 220
static void mic_event_cb(lv_event_t *e)
{
    static uint32_t since;
    static bool held;
    const lv_event_code_t c = lv_event_get_code(e);
    if (c == LV_EVENT_PRESSED) {
        since = lv_tick_get();
        held = false;
    } else if (c == LV_EVENT_PRESSING) {
        if (held || app()->listening || lv_tick_elaps(since) < HOLD_MS) return;
        app_listen_start();
        held = app()->listening;
    } else if (held) {
        app_listen_stop();
        held = false;
    } else if (c == LV_EVENT_RELEASED) {
        if (app()->listening) {
            app_listen_stop();
        } else {
            app_listen_start();
            app_listen_let_go();
        }
    }
}

/* The line opens the screen it is about. */
static void now_cb(lv_event_t *e)
{
    (void)e;
    switch (H.kind) {
    case NOW_NAV: helper_open_nav(); break;
    case NOW_TIMER: helper_open_timer(); break;
    case NOW_FOCUS: helper_open_pomodoro(); break;
    case NOW_STOPWATCH: helper_open_stopwatch(); break;
    case NOW_EVENT: helper_open_calendar(); break;
    case NOW_BATTERY: ui_open_quick(); break;
    case NOW_UNREAD: ui_go_page(PAGE_PHONE, true); break;
    case NOW_WEATHER:
    case NOW_STEPS: ui_go_page(PAGE_TODAY, true); break;
    }
}

void page_home_create(lv_obj_t *page)
{
    memset(&H, 0, sizeof(H));
    H.root = ui_page_root(page);

    H.ring = ui_ring(H.root, COL_ACCENT);
    H.date = ui_label(H.root, &font_edith_s, COL_MUTED, "");
    lv_obj_align(H.date, LV_ALIGN_TOP_MID, 0, 38);
    H.clock = ui_label(H.root, &font_edith_clock, COL_TEXT, "--:--");
    lv_obj_align(H.clock, LV_ALIGN_TOP_MID, 0, 68);
    H.battery = ui_label(H.root, &font_edith_s, COL_MUTED, "");
    lv_obj_set_style_text_align(H.battery, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(H.battery, LV_ALIGN_LEFT_MID, 38, 0);

    if (ui_space()) {
        H.deep = lv_obj_create(H.root);
        lv_obj_remove_style_all(H.deep);
        lv_obj_set_size(H.deep, 234, 234);
        lv_obj_set_style_radius(H.deep, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(H.deep, lv_color_hex(UI_CORE), 0);
        lv_obj_set_style_bg_opa(H.deep, LV_OPA_COVER, 0);
        lv_obj_remove_flag(H.deep, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_align(H.deep, LV_ALIGN_CENTER, 0, FACE_Y);
    }
    H.face = face_create(H.root, H.deep ? 214 : 250);
    if (H.deep) {
        face_set_bg(H.face, lv_color_hex(UI_CORE));
        H.orb_color = 0x7FE7FF;
        H.orb = ui_planet(H.root, 238, 20, lv_color_hex(H.orb_color), 7, -64);
        if (H.orb) lv_obj_align(H.orb, LV_ALIGN_CENTER, 0, FACE_Y);
    }
    lv_obj_align(H.face, LV_ALIGN_CENTER, 0, FACE_Y);
    lv_obj_add_event_cb(H.face, face_event_cb, LV_EVENT_SHORT_CLICKED, NULL);
    lv_obj_add_event_cb(H.face, face_event_cb, LV_EVENT_PRESSING, NULL);
    lv_obj_remove_flag(H.face, LV_OBJ_FLAG_GESTURE_BUBBLE);
    lv_obj_add_event_cb(H.face, ui_vgesture_cb, LV_EVENT_GESTURE, NULL);   /* a quick flick still opens the panels */
    ui_set_face(H.face);

    H.now = lv_button_create(H.root);
    lv_obj_remove_style_all(H.now);
    lv_obj_set_size(H.now, LV_SIZE_CONTENT, 54);
    lv_obj_set_style_radius(H.now, 27, 0);
    ui_edge(H.now);
    lv_obj_set_style_bg_color(H.now, COL_PANEL, 0);
    lv_obj_set_style_bg_color(H.now, COL_PANEL2, LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(H.now, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_hor(H.now, 16, 0);
    lv_obj_set_style_pad_column(H.now, 10, 0);
    lv_obj_set_flex_flow(H.now, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(H.now, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_align(H.now, LV_ALIGN_BOTTOM_MID, 0, -46);
    H.now_icon = ui_label(H.now, &font_edith_m, COL_ENERGY, "");
    H.now_text = ui_label(H.now, &font_edith_m, COL_TEXT, "");
    lv_label_set_long_mode(H.now_text, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_style_max_width(H.now_text, 236, 0);
    lv_obj_set_height(H.now_text, lv_font_get_line_height(&font_edith_m));
    lv_obj_add_event_cb(H.now, now_cb, LV_EVENT_CLICKED, NULL);

    /* only there while the AI can answer */
    H.mic = ui_round_btn(H.root, 60, COL_AI, ICON_MIC, NULL, NULL, NULL);
    lv_obj_align(H.mic, LV_ALIGN_RIGHT_MID, -32, 0);
    lv_obj_add_event_cb(H.mic, mic_event_cb, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(H.mic, mic_event_cb, LV_EVENT_PRESSING, NULL);
    lv_obj_add_event_cb(H.mic, mic_event_cb, LV_EVENT_RELEASED, NULL);
    lv_obj_add_event_cb(H.mic, mic_event_cb, LV_EVENT_PRESS_LOST, NULL);
}

static void ring_state(void)
{
    ui_dots_show(!H.listening);                 /* the voice begins where the dots are */
    ui_ring_color(H.ring, H.listening || H.thinking ? COL_AI : face_tint(H.face));
    if (H.listening) ui_ring_wave(H.ring, hal_mic_level);
    else if (H.thinking) ui_ring_spin(H.ring);
    else page_home_tick();
}

void page_home_set_listening(bool on)
{
    if (H.ring && on != H.listening) {
        H.listening = on;
        ring_state();
    }
    if (H.mic) lv_obj_set_style_bg_color(H.mic, on ? COL_BAD : ui_tint(COL_AI), 0);
    if (H.mic) lv_obj_set_style_text_color(lv_obj_get_child(lv_obj_get_child(H.mic, 0), 0), on ? COL_TEXT : COL_AI, 0);
}

void page_home_set_thinking(bool on)
{
    if (!H.ring || on == H.thinking) return;
    H.thinking = on;
    set_hidden(H.now, H.now_hidden || H.thinking);   /* the book needs the room */
    ring_state();
}

void page_home_bubble(int32_t height)
{
    if (!H.root) return;
    H.now_hidden = height > 0;
    set_hidden(H.now, H.now_hidden || H.thinking);
    /* one line fits under the eyes; for more, they move up, over the clock at most */
    const int32_t up = LV_CLAMP(0, height - 54, 90);
    lv_obj_align(H.face, LV_ALIGN_CENTER, 0, FACE_Y - up);
    if (H.deep) lv_obj_align(H.deep, LV_ALIGN_CENTER, 0, FACE_Y - up);
    if (H.orb) lv_obj_align(H.orb, LV_ALIGN_CENTER, 0, FACE_Y - up);
    set_hidden(H.clock, up > (H.deep ? 8 : 40));
}

static void now_refresh(void)
{
    static const struct {
        const char *icon;
        uint32_t color;
    } LOOK[] = {
        [NOW_STEPS] = { ICON_WALK, 0x5EB0FF },      [NOW_WEATHER] = { ICON_CLOUD, 0x5EB0FF },
        [NOW_EVENT] = { ICON_CALENDAR, 0x3DDCB4 },  [NOW_UNREAD] = { ICON_BELL, 0xA597FF },
        [NOW_BATTERY] = { ICON_BATTERY_1, 0xFF5563 },
        [NOW_FOCUS] = { ICON_BRAIN, 0xFF7286 },     [NOW_TIMER] = { ICON_HOURGLASS, 0xFFA447 },
        [NOW_STOPWATCH] = { ICON_STOPWATCH, 0x5EB0FF },
        [NOW_NAV] = { ICON_ROUTE, 0x5EB0FF },
    };
    const phone_t *ph = &app()->phone;
    const int64_t now = hal_clock();
    now_in_t in = {
        .timer_left = app_timer_left(),
        .timer_paused = app()->timer_paused_left != 0,
        .focus_left = app_pomo_left(),
        .focus_break = app()->pomo == POMO_BREAK,
        .stopwatch_s = app()->sw.running ? (int)(sw_elapsed(&app()->sw, hal_millis()) / 1000) : -1,
        .battery = hal_battery_percent(),
        .charging = hal_charging(),
        .event_in_min = -1,
        .unread = notif_unread(ph->notifs),
        .weather_ok = ph->weather_ok && now - ph->weather_at < 6 * 3600,
        .temp_c = (int)ph->temp_c,
        .sky = ph->sky,
        .steps = app()->today.steps,
        .step_goal = app()->set.step_goal,
    };
    const cal_event_t *ev = ui_next_event(now);
    if (ev && cal_event_day(ev, app()->set.utc_offset_min) == app_local_day()) {
        const time_t lt = (time_t)(ev->ts + app()->set.utc_offset_min * 60);
        struct tm tm;
        gmtime_r(&lt, &tm);
        in.event_in_min = ev->ts > now ? (int)((ev->ts - now + 59) / 60) : 0;
        in.event_h = tm.tm_hour;
        in.event_m = tm.tm_min;
        in.event_all_day = ev->all_day;
        in.event_title = ev->title;
    }
    char road[140];
    if (ph->nav_on) {
        snprintf(road, sizeof(road), "%s%s%s", ph->nav_dist, ph->nav_dist[0] && ph->nav_street[0] ? ", " : "",
                 ph->nav_street);
        in.nav_text = road[0] ? road : "Жол";
    }
    char text[96];
    H.kind = now_pick(&in, text, sizeof(text));
    if (strcmp(lv_label_get_text(H.now_icon), LOOK[H.kind].icon) != 0) {
        lv_label_set_text(H.now_icon, LOOK[H.kind].icon);
        lv_obj_set_style_text_color(H.now_icon, lv_color_hex(LOOK[H.kind].color), 0);
    }
    /* the width comes from the text itself: the label would shorten it to the width it had before */
    static char shown[sizeof(text)];
    if (strcmp(shown, text) != 0) {
        snprintf(shown, sizeof(shown), "%s", text);
        lv_point_t size;
        lv_text_get_size(&size, text, &font_edith_m, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        lv_obj_set_width(H.now_text, LV_MIN(size.x + 2, 236));
        lv_label_set_text(H.now_text, text);
    }
}

/* The rim shows one thing: Edith listening or thinking, else what is running, else the minute. */
static void home_ring(int minute)
{
    if (H.listening || H.thinking) return;
    const int left = app_timer_left(), focus = app_pomo_left();
    if (left >= 0) {
        const uint32_t total = app()->timer_total_s ? app()->timer_total_s : 1;
        ui_ring_color(H.ring, COL_FOOD);
        ui_ring_progress(H.ring, (int)((uint32_t)left * 1000 / total));
    } else if (focus >= 0) {
        const bool rest = app()->pomo == POMO_BREAK;
        ui_ring_color(H.ring, rest ? COL_GOOD : COL_HEALTH);
        ui_ring_progress(H.ring, focus * 1000 / (rest ? 5 * 60 : 25 * 60));
    } else {
        ui_ring_color(H.ring, face_tint(H.face));
        ui_ring_mark(H.ring, minute);
    }
}

void page_home_tick(void)
{
    if (!H.root) return;
    struct tm tm;
    hal_local_time(&tm);
    char b[96];
    snprintf(b, sizeof(b), "%02d:%02d", tm.tm_hour, tm.tm_min);
    ui_set_text(H.clock, b);
    static const char *const WD[7] = { "жс", "дс", "сс", "ср", "бс", "жм", "сб" };
    const int bat = hal_battery_percent();
    snprintf(b, sizeof(b), "%s, %d %s", WD[tm.tm_wday], tm.tm_mday, MONTH_KK[tm.tm_mon]);
    ui_set_text(H.date, b);
    if (bat < 0) b[0] = 0;
    else snprintf(b, sizeof(b), "%s%d%%", hal_charging() ? ICON_CHARGE "\n" : "", bat);
    ui_set_text(H.battery, b);
    now_refresh();
    home_ring(tm.tm_min);
}

void page_home_refresh(void)
{
    if (!H.root) return;
    set_hidden(H.now, H.now_hidden || H.thinking);
    const face_look_t look = { .species = app()->pet.species };
    face_set_look(H.face, &look);
    const lv_color_t tint = face_tint(H.face);
    ui_home_light(tint);
    if (H.orb) {
        const uint32_t c = lv_color_to_u32(tint) & 0xFFFFFF;
        if (c != H.orb_color) ui_planet_paint(H.orb, tint, 7);
        H.orb_color = c;
    }

    set_hidden(H.mic, !app_ai_ready());
    page_home_tick();
}

/* ===================================== TODAY ====================================================== */
enum { G_STEPS = 0, G_WATER, G_FOCUS, G_COUNT };
#define FOCUS_GOAL 4

static struct {
    lv_obj_t *root, *title, *ev_when, *ev_title, *weather;
    lv_obj_t *arc[G_COUNT], *val[G_COUNT];
} D;

static void today_cb(lv_event_t *e)
{
    switch ((intptr_t)lv_event_get_user_data(e)) {
    case G_STEPS: helper_open_reminders(); break;    /* the step goal is set there */
    case G_WATER: app_water_add(); break;
    case G_FOCUS: helper_open_pomodoro(); break;
    default: helper_open_calendar(); break;
    }
}

void page_today_create(lv_obj_t *page)
{
    memset(&D, 0, sizeof(D));
    D.root = ui_page_root(page);
    D.title = ui_label(D.root, &font_edith_m, COL_TEXT, "");
    lv_obj_align(D.title, LV_ALIGN_TOP_MID, 0, 36);

    lv_obj_t *c = lv_button_create(D.root);
    lv_obj_remove_style_all(c);
    lv_obj_set_size(c, 356, 92);
    lv_obj_set_style_radius(c, 36, 0);
    lv_obj_set_style_bg_color(c, COL_PANEL, 0);
    ui_edge(c);
    lv_obj_set_style_bg_color(c, COL_PANEL2, LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(c, LV_OPA_COVER, 0);
    lv_obj_align(c, LV_ALIGN_TOP_MID, 0, 84);
    lv_obj_add_event_cb(c, today_cb, LV_EVENT_CLICKED, (void *)(intptr_t)G_COUNT);
    lv_obj_align(ui_label(c, &font_edith_l, COL_CLEAN, ICON_CALENDAR), LV_ALIGN_LEFT_MID, 26, 0);
    D.ev_when = ui_label(c, &font_edith_s, COL_MUTED, "");
    lv_obj_align(D.ev_when, LV_ALIGN_TOP_LEFT, 78, 14);
    D.ev_title = ui_label(c, &font_edith_m, COL_TEXT, "");
    lv_label_set_long_mode(D.ev_title, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_size(D.ev_title, 250, lv_font_get_line_height(&font_edith_m));
    lv_obj_align(D.ev_title, LV_ALIGN_TOP_LEFT, 78, 44);

    D.weather = ui_label(D.root, &font_edith_s, COL_MUTED, "");
    lv_label_set_long_mode(D.weather, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_size(D.weather, 380, lv_font_get_line_height(&font_edith_s));
    lv_obj_set_style_text_align(D.weather, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(D.weather, LV_ALIGN_TOP_MID, 0, 194);

    static const char *const IC[G_COUNT] = { ICON_WALK, ICON_TINT, ICON_BRAIN };
    static const char *const CAP[G_COUNT] = { "Қадам", "Су", "Фокус" };
    const lv_color_t col[G_COUNT] = { COL_ENERGY, COL_CLEAN, COL_HEALTH };
    for (int i = 0; i < G_COUNT; i++) {
        lv_obj_t *a = lv_arc_create(D.root);
        lv_obj_set_size(a, 118, 118);
        lv_obj_align(a, LV_ALIGN_TOP_MID, (i - 1) * 126, 240);
        lv_arc_set_rotation(a, 135);
        lv_arc_set_bg_angles(a, 0, 270);
        lv_arc_set_range(a, 0, 100);
        lv_obj_remove_style(a, NULL, LV_PART_KNOB);
        lv_obj_set_style_arc_width(a, 9, LV_PART_MAIN);
        lv_obj_set_style_arc_width(a, 9, LV_PART_INDICATOR);
        lv_obj_set_style_arc_color(a, COL_PANEL2, LV_PART_MAIN);
        lv_obj_set_style_arc_color(a, col[i], LV_PART_INDICATOR);
        lv_obj_remove_flag(a, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_align(ui_label(a, &font_edith_m, col[i], IC[i]), LV_ALIGN_CENTER, 0, -20);
        D.val[i] = ui_label(a, &font_edith_s, COL_TEXT, "");
        lv_obj_align(D.val[i], LV_ALIGN_CENTER, 0, 14);
        D.arc[i] = a;
        lv_obj_align(ui_label(D.root, &font_edith_s, COL_MUTED, CAP[i]), LV_ALIGN_TOP_MID, (i - 1) * 126, 354);
        /* the arc is not a slider: a plain button lies over it */
        lv_obj_t *b = lv_button_create(D.root);
        lv_obj_remove_style_all(b);
        lv_obj_set_size(b, 118, 144);
        lv_obj_align(b, LV_ALIGN_TOP_MID, (i - 1) * 126, 240);
        lv_obj_set_style_radius(b, 40, 0);
        lv_obj_set_style_bg_color(b, col[i], LV_STATE_PRESSED);
        lv_obj_set_style_bg_opa(b, LV_OPA_20, LV_STATE_PRESSED);
        lv_obj_add_event_cb(b, today_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);
    }
}

static void gauge(int i, uint32_t v, uint32_t goal, const char *text)
{
    lv_arc_set_value(D.arc[i], now_percent(v, goal));
    ui_set_text(D.val[i], text);
}

void page_today_refresh(void)
{
    if (!D.root) return;
    const settings_t *s = &app()->set;
    const daily_t *t = &app()->today;
    const phone_t *ph = &app()->phone;
    const int64_t now = hal_clock();
    struct tm tm;
    hal_local_time(&tm);
    char b[160];
    snprintf(b, sizeof(b), "%s, %d", WEEKDAY_KK[tm.tm_wday], tm.tm_mday);
    ui_set_text(D.title, b);

    const cal_event_t *ev = ui_next_event(now);
    const int32_t day = ev ? cal_event_day(ev, s->utc_offset_min) : 0;
    if (ev && day <= app_local_day() + 1) {
        const char *d = day == app_local_day() + 1 ? "Ертең" : "Бүгін";
        const time_t lt = (time_t)(ev->ts + s->utc_offset_min * 60);
        struct tm et;
        gmtime_r(&lt, &et);
        if (ev->all_day) snprintf(b, sizeof(b), "%s, күні бойы", d);
        else snprintf(b, sizeof(b), "%s, %02d:%02d", d, et.tm_hour, et.tm_min);
        ui_set_text(D.ev_when, b);
        ui_set_text(D.ev_title, ev->title[0] ? ev->title : "Іс");
    } else {
        ui_set_text(D.ev_when, "Күнтізбе");
        ui_set_text(D.ev_title, "Бүгін іс жоқ");
    }
    if (ph->weather_ok && now - ph->weather_at < 6 * 3600)
        snprintf(b, sizeof(b), ICON_CLOUD "  %s %s%d°, %s", ph->place, ph->temp_c > 0 ? "+" : "", (int)ph->temp_c, ph->sky);
    else
        snprintf(b, sizeof(b), "%s", hal_phone_state() == HAL_PHONE_CONNECTED ? "Ауа райы күтілуде" : "Ауа райы: телефонды қос");
    ui_set_text(D.weather, b);

    now_fmt_count(b, sizeof(b), t->steps);
    gauge(G_STEPS, t->steps, s->step_goal ? s->step_goal : 6000, b);
    snprintf(b, sizeof(b), "%u / %u", t->water, s->water_goal);
    gauge(G_WATER, t->water, s->water_goal, b);
    snprintf(b, sizeof(b), "%u / %u", t->pomodoros, FOCUS_GOAL);
    gauge(G_FOCUS, t->pomodoros, FOCUS_GOAL, b);
}
