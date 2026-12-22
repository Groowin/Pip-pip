// SPDX-License-Identifier: MIT
// Quick panel (swipe down), every tool (swipe up), stopwatch, calendar, owner card and power off.
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "app.h"
#include "hal.h"
#include "icons.h"
#include "ui.h"

#define FLASH_URL        "https://groowin.github.io/Pip-pip/flash/"
#define GADGETBRIDGE_URL "https://f-droid.org/packages/nodomain.freeyourgadget.gadgetbridge/"

static const char *const MONTHS[12] = { "қаңтар", "ақпан", "наурыз", "сәуір", "мамыр", "маусым",
                                        "шілде", "тамыз", "қыркүйек", "қазан", "қараша", "желтоқсан" };
static const char *const MONTHS_CAP[12] = { "Қаңтар", "Ақпан", "Наурыз", "Сәуір", "Мамыр", "Маусым",
                                            "Шілде", "Тамыз", "Қыркүйек", "Қазан", "Қараша", "Желтоқсан" };
static const char *const WDAYS[7] = { "Дүйсенбі", "Сейсенбі", "Сәрсенбі", "Бейсенбі", "Жұма", "Сенбі", "Жексенбі" };
static const char *const WD_SHORT[7] = { "Дс", "Сс", "Ср", "Бс", "Жм", "Сб", "Жс" };

/* ===================================== shared ===================================================== */
lv_obj_t *ui_qr(lv_obj_t *parent, int32_t size, const char *text)
{
    lv_obj_t *tile = lv_obj_create(parent);
    lv_obj_remove_style_all(tile);
    lv_obj_set_size(tile, size + 16, size + 16);
    lv_obj_set_style_bg_color(tile, lv_color_white(), 0);
    lv_obj_set_style_bg_opa(tile, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(tile, 12, 0);
    lv_obj_remove_flag(tile, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(tile, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_t *qr = lv_qrcode_create(tile);
    lv_qrcode_set_size(qr, size);
    lv_qrcode_set_dark_color(qr, lv_color_black());
    lv_qrcode_set_light_color(qr, lv_color_white());
    lv_qrcode_update(qr, text, (uint32_t)strlen(text));
    lv_obj_center(qr);
    return tile;
}

static lv_obj_t *ask(const char *title, const char *text, lv_event_cb_t yes)
{
    lv_obj_t *mb = lv_msgbox_create(NULL);
    lv_obj_set_width(mb, 350);
    lv_obj_set_style_bg_color(mb, COL_PANEL, 0);
    lv_obj_set_style_text_font(mb, &font_edith_s, 0);
    lv_msgbox_add_title(mb, title);
    lv_msgbox_add_text(mb, text);
    lv_obj_t *ok = lv_msgbox_add_footer_button(mb, "Иә");
    lv_obj_add_event_cb(ok, yes, LV_EVENT_CLICKED, mb);
    lv_msgbox_add_close_button(mb);
    return mb;
}

static void power_yes_cb(lv_event_t *e)
{
    lv_msgbox_close(lv_event_get_user_data(e));
    ui_close_sub_screen();
    app_power_off();
}

void ui_power_off_ask(void)
{
    ask("Эдитті сөндіру?", "Қайта қосу: PWR батырмасын бас.\nUSB қосулы болса, қуаттанып тұра береді.", power_yes_cb);
}

static void restart_yes_cb(lv_event_t *e)
{
    lv_msgbox_close(lv_event_get_user_data(e));
    app_restart();
}

void ui_restart_ask(void) { ask("Қайта қосу?", "Эдит бәрін сақтап, қайта жүктеледі.", restart_yes_cb); }

/* The next event that has not ended yet (NULL if none). */
const cal_event_t *ui_next_event(int64_t now)
{
    const cal_store_t *c = &app()->cal;
    const cal_event_t *best = NULL;
    for (int i = 0; i < c->n; i++) {
        const cal_event_t *e = &c->ev[i];
        if (e->ts + e->dur_s < now) continue;
        if (!best || e->ts < best->ts) best = e;
    }
    return best;
}

static void fmt_event_when(char *buf, size_t n, const cal_event_t *e)
{
    const int off = app()->set.utc_offset_min;
    const int32_t today = app_local_day();
    const int32_t day = cal_event_day(e, off);
    char when[32] = "";
    if (day == today) snprintf(when, sizeof(when), "Бүгін");
    else if (day == today + 1) snprintf(when, sizeof(when), "Ертең");
    else {
        int y, m, d;
        cal_civil_from_days(day, &y, &m, &d);
        snprintf(when, sizeof(when), "%d %s", d, MONTHS[m - 1]);
    }
    if (e->all_day) {
        snprintf(buf, n, "%s", when);
    } else {
        time_t lt = (time_t)(e->ts + off * 60);
        struct tm tm;
        gmtime_r(&lt, &tm);
        snprintf(buf, n, "%s %02d:%02d", when, tm.tm_hour, tm.tm_min);
    }
}

/* ===================================== QUICK PANEL ================================================ */
enum { QT_SOUND = 0, QT_QUIET, QT_VOICE, QT_PHONE, QT_COUNT };

static struct {
    lv_obj_t *scr, *clock, *date, *info, *tg[QT_COUNT];
    lv_timer_t *tick;
} Q;

static void q_deleted_cb(lv_event_t *e)
{
    if (lv_event_get_target(e) != Q.scr) return;
    if (Q.tick) lv_timer_delete(Q.tick);
    memset(&Q, 0, sizeof(Q));
}

static void q_style(lv_obj_t *b, bool on, lv_color_t c)
{
    lv_obj_set_style_bg_color(b, on ? c : COL_PANEL2, 0);
    lv_obj_t *icon = lv_obj_get_child(lv_obj_get_child(b, 0), 0);
    if (icon) lv_obj_set_style_text_color(icon, on ? COL_INK : COL_MUTED, 0);
}

static void q_refresh(void)
{
    if (!Q.scr) return;
    const settings_t *s = &app()->set;
    struct tm tm;
    hal_local_time(&tm);
    lv_label_set_text_fmt(Q.clock, "%02d:%02d", tm.tm_hour, tm.tm_min);
    const int bat = hal_battery_percent();
    char batt[24] = "";
    if (bat >= 0) snprintf(batt, sizeof(batt), "   %s%d%%", hal_charging() ? ICON_CHARGE " " : "", bat);
    lv_label_set_text_fmt(Q.date, "%s, %d %s%s", WDAYS[(tm.tm_wday + 6) % 7], tm.tm_mday, MONTHS[tm.tm_mon % 12], batt);

    q_style(Q.tg[QT_SOUND], s->sound, COL_ENERGY);
    q_style(Q.tg[QT_QUIET], s->quiet_night, COL_AI);
    q_style(Q.tg[QT_VOICE], s->wake_word, COL_ACCENT);
    q_style(Q.tg[QT_PHONE], hal_phone_state() == HAL_PHONE_CONNECTED, COL_CLEAN);

    char info[200] = "";
    int n = 0;
    const phone_t *ph = &app()->phone;
    const int64_t now = hal_clock();
    if (ph->weather_ok && now - ph->weather_at < 6 * 3600)
        n += snprintf(info + n, sizeof(info) - (size_t)n, ICON_CLOUD "  %s %+d°, %s\n", ph->place, (int)ph->temp_c, ph->sky);
    const cal_event_t *e = ui_next_event(now);
    if (e && n < (int)sizeof(info)) {
        char when[48];
        fmt_event_when(when, sizeof(when), e);
        n += snprintf(info + n, sizeof(info) - (size_t)n, ICON_CALENDAR "  %s: %s", when, e->title);
    }
    if (!n) snprintf(info, sizeof(info), "Бүгін іс жоқ");
    lv_label_set_text(Q.info, info);
}

static void q_tick_cb(lv_timer_t *t)
{
    (void)t;
    q_refresh();
}

static void q_toggle_cb(lv_event_t *e)
{
    settings_t *s = &app()->set;
    switch ((intptr_t)lv_event_get_user_data(e)) {
    case QT_SOUND: s->sound = !s->sound; break;
    case QT_QUIET: s->quiet_night = !s->quiet_night; break;
    case QT_VOICE:
        s->wake_word = !s->wake_word;
        ui_toast(s->wake_word ? "«Эдит» деп шақыр" : "Дауыс тыңдау өшті");
        break;
    case QT_PHONE:
        if (hal_phone_state() == HAL_PHONE_CONNECTED) {
            ui_close_sub_screen();
            ui_go_page(PAGE_PHONE, false);
        } else {
            phone_open_pairing();
        }
        return;
    default: return;
    }
    app_settings_changed();
    q_refresh();
}

static void q_bright_cb(lv_event_t *e)
{
    int v = (int)lv_slider_get_value(lv_event_get_target(e));
    app()->set.brightness = (uint8_t)v;
    hal_set_brightness(v);
    app_mark_dirty();
}

static void q_btn_cb(lv_event_t *e)
{
    switch ((intptr_t)lv_event_get_user_data(e)) {
    case 0: helper_open_torch(); break;
    case 1: helper_open_settings(); break;
    default: ui_power_off_ask(); break;
    }
}

void ui_open_quick(void)
{
    lv_obj_t *scr = ui_sub_screen_from("", COL_TEXT, UI_FROM_TOP);
    memset(&Q, 0, sizeof(Q));
    Q.scr = scr;
    lv_obj_add_event_cb(scr, q_deleted_cb, LV_EVENT_DELETE, NULL);

    Q.clock = ui_label(scr, &font_edith_l, COL_TEXT, "");
    lv_obj_align(Q.clock, LV_ALIGN_TOP_MID, 0, 18);
    Q.date = ui_label(scr, &font_edith_s, COL_MUTED, "");
    lv_obj_align(Q.date, LV_ALIGN_TOP_MID, 0, 60);

    static const char *const icons[QT_COUNT] = { ICON_VOLUME, ICON_MOON, ICON_MIC, ICON_BLUETOOTH };
    static const char *const caps[QT_COUNT] = { "Дыбыс", "Түнгі", "«Эдит»", "Телефон" };
    for (int i = 0; i < QT_COUNT; i++) {
        lv_obj_t *b = ui_round_btn(scr, 76, COL_TEXT, icons[i], NULL, q_toggle_cb, (void *)(intptr_t)i);
        lv_obj_align(b, LV_ALIGN_TOP_MID, (i * 2 - 3) * 47, 98);
        Q.tg[i] = b;
        lv_obj_align(ui_label(scr, &font_edith_s, COL_MUTED, caps[i]), LV_ALIGN_TOP_MID, (i * 2 - 3) * 49, 176);
    }

    lv_obj_t *sl = lv_slider_create(scr);   /* a thick bar with the sun on it: no knob to aim at */
    lv_obj_set_size(sl, 340, 46);
    lv_obj_align(sl, LV_ALIGN_TOP_MID, 0, 214);
    lv_slider_set_range(sl, 10, 100);
    lv_slider_set_value(sl, app()->set.brightness, LV_ANIM_OFF);
    lv_obj_set_style_radius(sl, 23, LV_PART_MAIN);
    lv_obj_set_style_radius(sl, 23, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(sl, COL_PANEL2, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(sl, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_bg_color(sl, COL_FUN, LV_PART_INDICATOR);
    lv_obj_set_style_bg_opa(sl, LV_OPA_TRANSP, LV_PART_KNOB);
    lv_obj_add_event_cb(sl, q_bright_cb, LV_EVENT_VALUE_CHANGED, NULL);
    lv_obj_remove_flag(sl, LV_OBJ_FLAG_GESTURE_BUBBLE);
    lv_obj_t *sun = ui_label(sl, &font_edith_m, COL_INK, ICON_SUN);
    lv_obj_align(sun, LV_ALIGN_LEFT_MID, 8, 0);

    Q.info = ui_label(scr, &font_edith_s, COL_TEXT, "");
    lv_obj_set_size(Q.info, 360, 2 * lv_font_get_line_height(&font_edith_s));
    lv_label_set_long_mode(Q.info, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_style_text_align(Q.info, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(Q.info, LV_ALIGN_TOP_MID, 0, 270);

    static const char *const bi[3] = { ICON_LIGHTBULB, ICON_SETTINGS, ICON_POWER };
    const lv_color_t bc[3] = { COL_FUN, COL_TEXT, COL_BAD };
    for (int i = 0; i < 3; i++) {
        lv_obj_t *b = ui_round_btn(scr, 68, bc[i], bi[i], NULL, q_btn_cb, (void *)(intptr_t)i);
        lv_obj_align(b, LV_ALIGN_TOP_MID, (i - 1) * 92, 330);
    }

    q_refresh();
    Q.tick = lv_timer_create(q_tick_cb, 1000, NULL);
}

/* ===================================== ALL TOOLS ================================================== */
/* A list with names, not a wall of icons: what a tool is called says what it does. The value on the
 * right shows what is set or running. */
typedef struct {
    const char *icon, *caption;
    uint32_t color;
    void (*open)(void);
} app_item_t;

static void ring_phone(void) { app_phone_ring(); }

static const app_item_t APPS[] = {
    { ICON_HOURGLASS, "Таймер", 0xFFA447, helper_open_timer },
    { ICON_BELL, "Оятқыш", 0xFFD54A, helper_open_alarm },
    { ICON_STOPWATCH, "Секундомер", 0x5EB0FF, helper_open_stopwatch },
    { ICON_CALENDAR, "Күнтізбе", 0x3DDCB4, helper_open_calendar },
    { ICON_BRAIN, "Фокус", 0xFF7286, helper_open_pomodoro },
    { ICON_TINT, "Еске салу", 0x3DDCB4, helper_open_reminders },
    { ICON_LIGHTBULB, "Шам", 0xFFD15C, helper_open_torch },
    { ICON_MUSIC, "Музыка", 0xFF8CC0, phone_open_music },
    { ICON_PHONE, "Телефонды табу", 0xA597FF, ring_phone },
    { ICON_WIND, "Тыныс алу", 0x5EB0FF, helper_open_breath },
    { ICON_GAMEPAD, "Ойындар", 0xFFD15C, helper_open_games },
    { ICON_DICE, "Жеребе", 0xFFD54A, helper_open_toss },
    { ICON_QUESTION, "Сиқырлы жауап", 0xA597FF, helper_open_magic },
    { ICON_RULER, "Деңгей", 0x5EB0FF, helper_open_level },
    { ICON_ID_CARD, "Визитка", 0xFFB454, helper_open_card },
    { ICON_MIC, "Не айтуға болады", 0xA597FF, helper_open_voice_help },
    { ICON_SETTINGS, "Баптау", 0xA4ADBB, helper_open_settings },
};
#define APP_COUNT ((int)(sizeof(APPS) / sizeof(APPS[0])))

static void app_item_cb(lv_event_t *e)
{
    intptr_t i = (intptr_t)lv_event_get_user_data(e);
    if (i >= 0 && i < APP_COUNT) APPS[i].open();
}

static void app_value(int i, char *b, size_t n)
{
    b[0] = 0;
    const settings_t *s = &app()->set;
    int left = -1;
    if (APPS[i].open == helper_open_timer) left = app_timer_left();
    else if (APPS[i].open == helper_open_pomodoro) left = app_pomo_left();
    else if (APPS[i].open == helper_open_stopwatch && app()->sw.running)
        left = (int)(sw_elapsed(&app()->sw, hal_millis()) / 1000);
    else if (APPS[i].open == helper_open_alarm && s->alarm_on) snprintf(b, n, "%02d:%02d", s->alarm_h, s->alarm_m);
    if (left >= 3600) snprintf(b, n, "%d:%02d:%02d", left / 3600, left / 60 % 60, left % 60);
    else if (left >= 0) snprintf(b, n, "%02d:%02d", left / 60, left % 60);
}

/* Pulling the list down from its top closes it, the way it came. */
static bool s_pull;
static void apps_scroll_cb(lv_event_t *e)
{
    lv_obj_t *l = lv_event_get_target(e);
    if (lv_event_get_code(e) == LV_EVENT_SCROLL) {
        lv_indev_t *in = lv_indev_active();
        if (in && lv_indev_get_state(in) == LV_INDEV_STATE_PRESSED && lv_obj_get_scroll_y(l) < -36) s_pull = true;
    } else if (s_pull) {
        s_pull = false;
        ui_close_sub_screen();
    }
}

void ui_open_apps(void)
{
    lv_obj_t *scr = ui_sub_screen_from("Құралдар", COL_TEXT, UI_FROM_BOTTOM);
    lv_obj_t *l = ui_list(scr);
    s_pull = false;
    lv_obj_add_event_cb(l, apps_scroll_cb, LV_EVENT_SCROLL, NULL);
    lv_obj_add_event_cb(l, apps_scroll_cb, LV_EVENT_SCROLL_THROW_BEGIN, NULL);
    for (int i = 0; i < APP_COUNT; i++) {
        char v[16];
        app_value(i, v, sizeof(v));
        ui_list_row(l, APPS[i].icon, lv_color_hex(APPS[i].color), APPS[i].caption, v, app_item_cb, (void *)(intptr_t)i);
    }
}

/* ===================================== STOPWATCH ================================================== */
static struct {
    lv_obj_t *scr, *big, *cs, *go, *go_lbl, *lap_lbl, *list;
    lv_timer_t *tick;
    int shown_laps;
    int shown_mode;   /* 0 stopped at zero, 1 running, 2 paused */
} S;

static void sw_deleted_cb(lv_event_t *e)
{
    if (lv_event_get_target(e) != S.scr) return;
    if (S.tick) lv_timer_delete(S.tick);
    memset(&S, 0, sizeof(S));
}

static void sw_show(bool force)
{
    if (!S.scr) return;
    stopwatch_t *sw = &app()->sw;
    const uint32_t now = hal_millis();
    char t[20];
    sw_format(sw_elapsed(sw, now), t, sizeof(t));
    char *dot = strchr(t, '.');
    if (dot) {
        lv_label_set_text(S.cs, dot);
        *dot = 0;
    } else {
        lv_label_set_text(S.cs, "");
    }
    lv_label_set_text(S.big, t);

    const int mode = sw->running ? 1 : sw_elapsed(sw, now) ? 2 : 0;
    if (force || mode != S.shown_mode) {
        S.shown_mode = mode;
        lv_label_set_text(S.go_lbl, mode == 1 ? ICON_PAUSE "  Тоқта" : mode == 2 ? ICON_PLAY "  Жалғастыр" : ICON_PLAY "  Бастау");
        lv_obj_set_style_bg_color(S.go, mode == 1 ? COL_ACCENT : COL_GOOD, 0);
        lv_label_set_text(S.lap_lbl, mode == 1 ? ICON_FLAG "  Айналым" : ICON_REFRESH "  Тазала");
    }
    if (force || sw->nlaps != S.shown_laps) {
        S.shown_laps = sw->nlaps;
        lv_obj_clean(S.list);
        for (int i = sw->nlaps - 1; i >= 0; i--) {   /* newest first */
            char tot[20], split[20];
            sw_format(sw->laps[i], tot, sizeof(tot));
            sw_format(sw_lap_split(sw, i), split, sizeof(split));
            lv_obj_t *l = ui_label(S.list, &font_edith_s, i == sw->nlaps - 1 ? COL_TEXT : COL_MUTED, "");
            lv_label_set_text_fmt(l, "%d.   %s   +%s", i + 1, tot, split);
        }
    }
}

static void sw_tick_cb(lv_timer_t *t)
{
    (void)t;
    sw_show(false);
}

static void sw_go_cb(lv_event_t *e)
{
    (void)e;
    stopwatch_t *sw = &app()->sw;
    if (sw->running) sw_stop(sw, hal_millis());
    else sw_start(sw, hal_millis());
    sw_show(true);
}

static void sw_lap_cb(lv_event_t *e)
{
    (void)e;
    stopwatch_t *sw = &app()->sw;
    if (sw->running) {
        if (!sw_lap(sw, hal_millis())) ui_toast("Айналым тізімі толы");
    } else {
        sw_reset(sw);
    }
    sw_show(true);
}

void helper_open_stopwatch(void)
{
    lv_obj_t *scr = ui_sub_screen("Секундомер", COL_ENERGY);
    memset(&S, 0, sizeof(S));
    S.scr = scr;
    lv_obj_add_event_cb(scr, sw_deleted_cb, LV_EVENT_DELETE, NULL);

    lv_obj_t *row = lv_obj_create(scr);
    lv_obj_remove_style_all(row);
    lv_obj_set_size(row, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
    lv_obj_align(row, LV_ALIGN_TOP_MID, 0, 84);
    lv_obj_remove_flag(row, LV_OBJ_FLAG_CLICKABLE);
    S.big = ui_label(row, &font_edith_xl, COL_TEXT, "00:00");
    S.cs = ui_label(row, &font_edith_l, COL_ENERGY, ".00");
    lv_obj_set_style_pad_bottom(S.cs, 10, 0);

    lv_obj_t *lap = ui_pill_btn(scr, 168, 62, COL_PANEL2, "", sw_lap_cb, NULL);
    lv_obj_align(lap, LV_ALIGN_TOP_MID, -88, 190);
    S.lap_lbl = lv_obj_get_child(lap, 0);
    lv_obj_set_style_text_font(S.lap_lbl, &font_edith_s, 0);
    lv_obj_set_style_text_color(S.lap_lbl, COL_TEXT, 0);
    S.go = ui_pill_btn(scr, 168, 62, COL_GOOD, "", sw_go_cb, NULL);
    lv_obj_align(S.go, LV_ALIGN_TOP_MID, 88, 190);
    S.go_lbl = lv_obj_get_child(S.go, 0);
    lv_obj_set_style_text_font(S.go_lbl, &font_edith_s, 0);

    S.list = lv_obj_create(scr);
    lv_obj_remove_style_all(S.list);
    lv_obj_set_size(S.list, 330, 160);
    lv_obj_align(S.list, LV_ALIGN_TOP_MID, 0, 266);
    lv_obj_set_flex_flow(S.list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(S.list, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(S.list, 4, 0);
    lv_obj_set_style_pad_bottom(S.list, 30, 0);
    lv_obj_set_scrollbar_mode(S.list, LV_SCROLLBAR_MODE_OFF);
    lv_obj_set_scroll_dir(S.list, LV_DIR_VER);

    S.shown_laps = -1;
    sw_show(true);
    S.tick = lv_timer_create(sw_tick_cb, 50, NULL);
}

/* ===================================== CALENDAR =================================================== */
#define CELLS 42

static struct {
    lv_obj_t *scr, *month, *cells[CELLS], *list;
    int y, m;
    int32_t first;   /* day number of cell 0 */
    int32_t sel;
} K;

static void cal_deleted_cb(lv_event_t *e)
{
    if (lv_event_get_target(e) != K.scr) return;
    memset(&K, 0, sizeof(K));
}

static void cal_fill_list(void)
{
    const cal_event_t *ev[4];
    const int off = app()->set.utc_offset_min;
    const int n = cal_on_day(&app()->cal, K.sel, off, ev, 4);
    char buf[4 * (CAL_TITLE + 24)];
    int k = 0;
    for (int i = 0; i < n && k < (int)sizeof(buf); i++) {
        if (ev[i]->all_day) {
            k += snprintf(buf + k, sizeof(buf) - (size_t)k, "%sКүні бойы  %s", i ? "\n" : "", ev[i]->title);
        } else {
            time_t lt = (time_t)(ev[i]->ts + off * 60);
            struct tm tm;
            gmtime_r(&lt, &tm);
            k += snprintf(buf + k, sizeof(buf) - (size_t)k, "%s%02d:%02d  %s", i ? "\n" : "", tm.tm_hour, tm.tm_min,
                          ev[i]->title);
        }
    }
    if (n == 0) {
        if (app()->cal.n == 0)
            snprintf(buf, sizeof(buf), "Gadgetbridge-те «Sync calendar» қос");
        else
            snprintf(buf, sizeof(buf), "Бұл күні іс жоқ");
    }
    lv_label_set_text(K.list, buf);
}

static void cal_fill(void)
{
    const int off = app()->set.utc_offset_min;
    lv_label_set_text_fmt(K.month, "%s %d", MONTHS_CAP[K.m - 1], K.y);
    const int32_t first_of_month = cal_days_from_civil(K.y, K.m, 1);
    K.first = first_of_month - cal_weekday(first_of_month);
    const int len = cal_month_len(K.y, K.m);
    const uint32_t mask = cal_month_mask(&app()->cal, K.y, K.m, off);
    const int32_t today = app_local_day();
    for (int i = 0; i < CELLS; i++) {
        lv_obj_t *c = K.cells[i];
        const int32_t day = K.first + i;
        const int dom = (int)(day - first_of_month) + 1;
        const bool in_month = dom >= 1 && dom <= len;
        int y, m, d;
        cal_civil_from_days(day, &y, &m, &d);
        lv_label_set_text_fmt(c, "%d", d);
        const bool has = in_month && (mask & (1u << (dom - 1)));
        lv_color_t text = !in_month ? lv_color_hex(0x4A515E) : has ? COL_CLEAN : COL_TEXT;
        lv_opa_t bg = LV_OPA_TRANSP;
        lv_color_t bgc = COL_PANEL2;
        if (day == today) {
            bg = LV_OPA_COVER;
            bgc = COL_ACCENT;
            text = COL_INK;
        } else if (has) {
            bg = LV_OPA_COVER;
        }
        lv_obj_set_style_bg_opa(c, bg, 0);
        lv_obj_set_style_bg_color(c, bgc, 0);
        lv_obj_set_style_text_color(c, text, 0);
        lv_obj_set_style_border_width(c, day == K.sel ? 2 : 0, 0);
    }
    cal_fill_list();
}

static void cal_month_cb(lv_event_t *e)
{
    const int step = (int)(intptr_t)lv_event_get_user_data(e);
    K.m += step;
    if (K.m < 1) { K.m = 12; K.y--; }
    if (K.m > 12) { K.m = 1; K.y++; }
    K.sel = cal_days_from_civil(K.y, K.m, 1);
    cal_fill();
}

static void cal_cell_cb(lv_event_t *e)
{
    const int i = (int)(intptr_t)lv_event_get_user_data(e);
    if (i < 0 || i >= CELLS) return;
    K.sel = K.first + i;
    cal_fill();
}

void ui_calendar_changed(void)
{
    if (K.scr) cal_fill();
}

void helper_open_calendar(void)
{
    lv_obj_t *scr = ui_sub_screen("Күнтізбе", COL_CLEAN);
    memset(&K, 0, sizeof(K));
    K.scr = scr;
    lv_obj_add_event_cb(scr, cal_deleted_cb, LV_EVENT_DELETE, NULL);
    K.sel = app_local_day();
    int y, m, d;
    cal_civil_from_days(K.sel, &y, &m, &d);
    K.y = y;
    K.m = m;

    K.month = ui_label(scr, &font_edith_s, COL_TEXT, "");
    lv_obj_align(K.month, LV_ALIGN_TOP_MID, 0, 74);
    lv_obj_t *prev = ui_round_btn(scr, 44, COL_MUTED, ICON_LEFT, NULL, cal_month_cb, (void *)(intptr_t)-1);
    lv_obj_align(prev, LV_ALIGN_TOP_MID, -132, 66);
    lv_obj_t *next = ui_round_btn(scr, 44, COL_MUTED, ICON_RIGHT, NULL, cal_month_cb, (void *)(intptr_t)1);
    lv_obj_align(next, LV_ALIGN_TOP_MID, 132, 66);

    for (int i = 0; i < 7; i++) {
        lv_obj_t *w = ui_label(scr, &font_edith_s, i >= 5 ? COL_HEALTH : COL_MUTED, WD_SHORT[i]);
        lv_obj_set_width(w, 40);
        lv_obj_set_style_text_align(w, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_align(w, LV_ALIGN_TOP_MID, (i - 3) * 48, 110);
    }
    for (int i = 0; i < CELLS; i++) {
        lv_obj_t *c = ui_label(scr, &font_edith_s, COL_TEXT, "");
        lv_obj_set_size(c, 42, 34);
        lv_obj_set_style_text_align(c, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_pad_top(c, 3, 0);
        lv_obj_set_style_radius(c, 17, 0);
        lv_obj_set_style_border_color(c, COL_TEXT, 0);
        lv_obj_align(c, LV_ALIGN_TOP_MID, (i % 7 - 3) * 48, 140 + (i / 7) * 36);
        lv_obj_add_flag(c, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(c, cal_cell_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        K.cells[i] = c;
    }
    K.list = ui_label(scr, &font_edith_s, COL_TEXT, "");
    lv_obj_set_size(K.list, 300, 2 * lv_font_get_line_height(&font_edith_s));
    lv_label_set_long_mode(K.list, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_style_text_align(K.list, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(K.list, LV_ALIGN_TOP_MID, 0, 360);
    cal_fill();
}

/* ===================================== OWNER CARD ================================================= */
void helper_open_card(void)
{
    lv_obj_t *scr = ui_sub_screen("Визитка", COL_ACCENT);
    const profile_t *p = &app()->prof;
    if (!p->owner[0] && !p->phone[0] && !p->link[0]) {
        lv_obj_t *t = ui_label(scr, &font_edith_s, COL_TEXT,
                               "Атыңды, телефоныңды және сілтемеңді сайттан жаз (USB арқылы):");
        lv_obj_set_width(t, 300);
        lv_label_set_long_mode(t, LV_LABEL_LONG_MODE_WRAP);
        lv_obj_set_style_text_align(t, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_align(t, LV_ALIGN_TOP_MID, 0, 78);
        lv_obj_t *qr = ui_qr(scr, 150, FLASH_URL);
        lv_obj_align(qr, LV_ALIGN_TOP_MID, 0, 178);
        lv_obj_t *u = ui_label(scr, &font_edith_s, COL_MUTED, "groowin.github.io/Pip-pip/flash");
        lv_obj_align(u, LV_ALIGN_TOP_MID, 0, 352);
        return;
    }
    lv_obj_t *name = ui_label(scr, &font_edith_l, COL_TEXT, p->owner[0] ? p->owner : "Эдиттің иесі");
    lv_obj_align(name, LV_ALIGN_TOP_MID, 0, 74);
    int y = 118;
    if (p->phone[0]) {
        lv_obj_t *ph = ui_label(scr, &font_edith_m, COL_ACCENT, "");
        lv_label_set_text_fmt(ph, ICON_PHONE "  %s", p->phone);
        lv_obj_align(ph, LV_ALIGN_TOP_MID, 0, y);
        y += 36;
    }
    char tel[40];
    const char *code = p->link;
    if (!code[0]) {   /* no link: the QR dials the number */
        size_t k = (size_t)snprintf(tel, sizeof(tel), "tel:");
        for (const char *c = p->phone; *c && k + 1 < sizeof(tel); c++)
            if ((*c >= '0' && *c <= '9') || *c == '+') tel[k++] = *c;
        tel[k] = 0;
        code = tel;
    }
    lv_obj_t *qr = ui_qr(scr, y > 118 ? 140 : 160, code);
    lv_obj_align(qr, LV_ALIGN_TOP_MID, 0, y + 6);
    char foot[96];
    if (p->bday_m)
        snprintf(foot, sizeof(foot), "Мені тапсаң, хабарлас!\nТуған күні: %d %s", p->bday_d, MONTHS[p->bday_m - 1]);
    else
        snprintf(foot, sizeof(foot), "Мені тапсаң, хабарлас!");
    lv_obj_t *f = ui_label(scr, &font_edith_s, COL_MUTED, foot);
    lv_obj_set_style_text_align(f, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(f, LV_ALIGN_TOP_MID, 0, y + 6 + (y > 118 ? 156 : 176) + 4);
}

/* ===================================== PAIRING QR ================================================= */
lv_obj_t *ui_gadgetbridge_qr(lv_obj_t *parent, int32_t size) { return ui_qr(parent, size, GADGETBRIDGE_URL); }
