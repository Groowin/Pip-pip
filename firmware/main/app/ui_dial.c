// SPDX-License-Identifier: MIT
// Every tool on a dial: the icons sit on the rim, the middle says in words what the chosen one does and
// what it is doing now. Slide a finger along the rim to choose, tap the middle to open.
#include <stdio.h>
#include <string.h>

#include "app.h"
#include "hal.h"
#include "icons.h"
#include "ui.h"
#include "ui_ring.h"

typedef struct {
    const char *icon, *name, *hint;
    uint32_t color;
    void (*open)(void);
} tool_t;

static void ring_phone(void) { app_phone_ring(); }

/* Neighbours belong together: time, day, body, road and phone, fun, the rest. */
static const tool_t TOOLS[] = {
    { ICON_HOURGLASS, "Таймер", "Уақыт біткенде айтамын", 0xFFA447, helper_open_timer },
    { ICON_STOPWATCH, "Секундомер", "Айналымдарымен", 0x5EB0FF, helper_open_stopwatch },
    { ICON_BELL, "Оятқыш", "Өшірулі", 0xFFD54A, helper_open_alarm },
    { ICON_CALENDAR, "Күнтізбе", "Ай және істерің", 0x3DDCB4, helper_open_calendar },
    { ICON_TINT, "Еске салу", "Су, қозғалыс, ұйқы", 0x3DDCB4, helper_open_reminders },
    { ICON_BRAIN, "Фокус", "25 минут, хабарсыз", 0xFF7286, helper_open_pomodoro },
    { ICON_WIND, "Тыныс алу", "1 минут тынығу", 0x5EB0FF, helper_open_breath },
    { ICON_DUMBBELL, "Жаттығу", "Қайталауды санаймын", 0xFF8A4C, helper_open_reps },
    { ICON_RULER, "Деңгей", "Түзу ме, неше градус?", 0x43DB7D, helper_open_level },
    { ICON_LIGHTBULB, "Шам", "Экран ақ болып жанады", 0xFFD15C, helper_open_torch },
    { ICON_ROUTE, "Жол", "Картадан бұрылыстар", 0x5EB0FF, helper_open_nav },
    { ICON_MUSIC, "Музыка", "Телефондағы әнді басқар", 0xFF8CC0, phone_open_music },
    { ICON_PHONE, "Телефонды табу", "Телефон шырылдайды", 0xA597FF, ring_phone },
    { ICON_GAMEPAD, "Ойындар", "Бірге ойнайық", 0xFFD15C, helper_open_games },
    { ICON_DICE, "Жеребе", "Тиын не сүйек", 0xFFD54A, helper_open_toss },
    { ICON_QUESTION, "Сиқырлы жауап", "Сұрақ қой", 0xA597FF, helper_open_magic },
    { ICON_MIC, "Дауыс", "Не айтуға болады", 0xA597FF, helper_open_voice_help },
    { ICON_ID_CARD, "Визитка", "Атың мен QR код", 0xFFB454, helper_open_card },
    { ICON_SETTINGS, "Баптау", "Дыбыс, жарық, Wi-Fi", 0xA4ADBB, helper_open_settings },
};
#define COUNT ((int)(sizeof(TOOLS) / sizeof(TOOLS[0])))

#define R_ICON  191      /* centres of the icons */
#define D_ICON  50
#define D_BIG   70       /* the chosen one: 62 px between neighbours leaves room for it */
#define R_TOUCH 154      /* the rim begins here; the middle is a button and a place to swipe */

static struct {
    lv_obj_t *scr, *item[COUNT], *spot, *icon, *name, *hint;
    lv_obj_t *world;     /* the detailed style: the chosen tool as a large planet */
    lv_timer_t *paint;
    bool was_chosen;     /* the finger came down on the chosen icon and has not left it */
} D;
static int s_sel;        /* stays where it was: the same tool is often opened again */

static void deleted_cb(lv_event_t *e)
{
    if (lv_event_get_target(e) != D.scr) return;
    if (D.paint) lv_timer_delete(D.paint);
    memset(&D, 0, sizeof(D));
}

static void now_text(int i, char *b, size_t n)
{
    const settings_t *s = &app()->set;
    void (*const open)(void) = TOOLS[i].open;
    int left = -1;
    const char *tail = "қалды";
    if (open == helper_open_timer) left = app_timer_left();
    else if (open == helper_open_pomodoro) left = app_pomo_left();
    else if (open == helper_open_stopwatch && app()->sw.running) {
        left = (int)(sw_elapsed(&app()->sw, hal_millis()) / 1000);
        tail = "жүріп жатыр";
    }
    if (left >= 3600) snprintf(b, n, "%d:%02d:%02d %s", left / 3600, left / 60 % 60, left % 60, tail);
    else if (left >= 0) snprintf(b, n, "%02d:%02d %s", left / 60, left % 60, tail);
    else if (open == helper_open_alarm && s->alarm_on) snprintf(b, n, "%02d:%02d", s->alarm_h, s->alarm_m);
    else snprintf(b, n, "%s", TOOLS[i].hint);
}

static void item_look(int i, bool on)
{
    const lv_color_t c = lv_color_hex(TOOLS[i].color);
    const int32_t d = on ? D_BIG : D_ICON;
    const int16_t a = (int16_t)(i * 360 / COUNT);
    lv_obj_set_size(D.item[i], d, d);
    lv_obj_align(D.item[i], LV_ALIGN_CENTER, lv_trigo_sin(a) * R_ICON / 32768, -lv_trigo_cos(a) * R_ICON / 32768);
    const bool planet = lv_obj_get_child_count(D.item[i]) > 1;
    lv_obj_set_style_bg_color(D.item[i], on ? c : ui_tint(c), 0);
    lv_obj_t *l = lv_obj_get_child(D.item[i], -1);
    if (planet) lv_obj_set_flag(lv_obj_get_child(D.item[i], 0), LV_OBJ_FLAG_HIDDEN, on);
    lv_obj_set_style_text_color(l, on ? COL_INK : planet ? COL_TEXT : c, 0);
    lv_obj_set_style_text_font(l, on ? &font_edith_l : &font_edith_m, 0);
    if (on) lv_obj_move_foreground(D.item[i]);
}

static void world_cb(lv_timer_t *t)
{
    (void)t;
    ui_planet_paint(D.world, lv_color_hex(TOOLS[s_sel].color), (uint32_t)s_sel * 5 + 2);
    lv_timer_pause(D.paint);
}

static void middle(void)
{
    char b[48];
    const lv_color_t c = lv_color_hex(TOOLS[s_sel].color);
    if (D.world) {               /* a new planet takes a moment: not for each one the finger passes */
        lv_timer_reset(D.paint);
        lv_timer_resume(D.paint);
    }
    if (D.spot) ui_spot_color(D.spot, c);
    lv_label_set_text(D.icon, TOOLS[s_sel].icon);
    lv_obj_set_style_text_color(D.icon, D.world ? COL_TEXT : c, 0);
    lv_label_set_text(D.name, TOOLS[s_sel].name);
    now_text(s_sel, b, sizeof(b));
    ui_set_text(D.hint, b);
}

/* No animation: it follows the finger, and only two icons and the middle are drawn again. */
static void choose(int i)
{
    if (i == s_sel) return;
    item_look(s_sel, false);
    s_sel = i;
    item_look(s_sel, true);
    middle();
}

static void open_chosen(void)
{
    ui_sfx(SFX_TAP);
    TOOLS[s_sel].open();
}

static void touch_cb(ring_touch_t what, float deg)
{
    if (!D.scr) return;
    const int i = (int)(deg * COUNT / 360.0f + 0.5f) % COUNT;
    if (what == RING_PRESS) D.was_chosen = i == s_sel;
    else if (i != s_sel) D.was_chosen = false;
    if (what == RING_RELEASE && D.was_chosen) open_chosen();
    else choose(i);
}

static void middle_cb(lv_event_t *e)
{
    (void)e;
    open_chosen();
}

static void close_cb(lv_event_t *e)
{
    (void)e;
    ui_close_sub_screen();
}

void ui_dial_tick(void)
{
    if (!D.scr) return;
    char b[48];
    now_text(s_sel, b, sizeof(b));
    ui_set_text(D.hint, b);
}

void ui_open_apps(void)
{
    lv_obj_t *scr = ui_sub_screen_from("", COL_TEXT, UI_FROM_BOTTOM);
    if (D.paint) lv_timer_delete(D.paint);   /* the last menu may still be sliding away */
    memset(&D, 0, sizeof(D));
    D.scr = scr;
    lv_obj_add_event_cb(scr, deleted_cb, LV_EVENT_DELETE, NULL);
    ui_ring_on_touch(ui_ring(scr, COL_TEXT), R_TOUCH, touch_cb);

    lv_obj_t *m = lv_obj_create(scr);
    lv_obj_remove_style_all(m);
    lv_obj_set_size(m, 290, 290);
    lv_obj_center(m);
    lv_obj_set_style_radius(m, LV_RADIUS_CIRCLE, 0);
    lv_obj_remove_flag(m, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(m, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(m, middle_cb, LV_EVENT_SHORT_CLICKED, NULL);
    if (ui_space()) D.world = ui_planet(m, 124, 10, lv_color_hex(TOOLS[s_sel].color), (uint32_t)s_sel * 5 + 2, 30);
    if (D.world) D.paint = lv_timer_create(world_cb, 70, NULL);
    if (D.world) lv_obj_align(D.world, LV_ALIGN_CENTER, 0, -70);
    else {
        D.spot = ui_spot(m, COL_TEXT);
        lv_obj_align(D.spot, LV_ALIGN_CENTER, 0, -44);
    }
    D.icon = ui_label(m, &font_edith_icon, COL_TEXT, "");
    lv_obj_align(D.icon, LV_ALIGN_CENTER, 0, D.world ? -70 : -66);
    D.name = ui_label(m, &font_edith_l, COL_TEXT, "");
    lv_obj_align(D.name, LV_ALIGN_CENTER, 0, 10);
    D.hint = ui_label(m, &font_edith_s, COL_MUTED, "");
    lv_obj_align(D.hint, LV_ALIGN_CENTER, 0, 46);
    lv_obj_t *x = ui_round_btn(scr, 52, COL_MUTED, ICON_DOWN, NULL, close_cb, NULL);
    lv_obj_align(x, LV_ALIGN_CENTER, 0, 108);

    for (int i = 0; i < COUNT; i++) {
        lv_obj_t *o = D.item[i] = lv_obj_create(scr);
        lv_obj_remove_style_all(o);
        lv_obj_set_style_radius(o, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
        lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
        if (ui_space()) {
            lv_obj_t *w = ui_planet_kept(o, i, D_ICON, lv_color_hex(TOOLS[i].color), (uint32_t)i * 5 + 2, 20);
            if (w) lv_obj_center(w);
        }
        lv_obj_center(ui_label(o, &font_edith_m, COL_TEXT, TOOLS[i].icon));
        item_look(i, i == s_sel);
    }
    lv_obj_move_foreground(D.item[s_sel]);
    middle();
}
