// SPDX-License-Identifier: MIT
// Small everyday tools: torch, level, coin and dice, the list of things to say, and the first-run hints.
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "app.h"
#include "hal.h"
#include "icons.h"
#include "ui.h"

/* One of these screens is open at a time; cleared when its own screen is deleted. */
static struct {
    lv_obj_t *scr, *a, *b;
    lv_timer_t *tick;
    int n;
    bool torch;
} X;

static void deleted_cb(lv_event_t *e)
{
    if (lv_event_get_target(e) != X.scr) return;   /* a newer tool owns X already */
    if (X.tick) lv_timer_delete(X.tick);
    if (X.torch && ui_screen_on()) hal_set_brightness(app()->set.brightness);
    memset(&X, 0, sizeof(X));
}

static lv_obj_t *open_x(const char *title, lv_color_t col)
{
    lv_obj_t *scr = ui_sub_screen(title, col);
    if (X.tick) lv_timer_delete(X.tick);
    if (X.torch) hal_set_brightness(app()->set.brightness);
    memset(&X, 0, sizeof(X));
    X.scr = scr;
    lv_obj_add_event_cb(scr, deleted_cb, LV_EVENT_DELETE, NULL);
    return scr;
}

/* ---- torch ------------------------------------------------------------------------------------------ */
static void close_cb(lv_event_t *e)
{
    (void)e;
    ui_close_sub_screen();
}

static void torch_tick(lv_timer_t *t)
{
    (void)t;
    if (++X.n <= 5 * 60) ui_activity();   /* stays lit for 5 minutes, then the usual screen timeout */
}

void helper_open_torch(void)
{
    lv_obj_t *scr = open_x("", COL_TEXT);
    X.torch = true;
    lv_obj_set_style_bg_color(scr, lv_color_white(), 0);
    lv_obj_add_flag(scr, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(scr, close_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *l = ui_label(scr, &font_edith_m, lv_color_hex(0x8A8F98), "Өшіру үшін бас");
    lv_obj_align(l, LV_ALIGN_BOTTOM_MID, 0, -60);
    hal_set_brightness(100);
    X.tick = lv_timer_create(torch_tick, 1000, NULL);
}

/* ---- level ------------------------------------------------------------------------------------------ */
#define LEVEL_R 130

static void level_tick(lv_timer_t *t)
{
    (void)t;
    float x, y;
    hal_tilt(&x, &y);
    float len = sqrtf(x * x + y * y);
    if (len > 1) len = 1;
    const float deg = asinf(len) * 57.29578f;
    /* 30 degrees reaches the rim, so small angles are easy to see */
    const float k = len > 0.001f ? fminf(deg / 30.0f, 1.0f) * LEVEL_R / len : 0;
    lv_obj_align(X.a, LV_ALIGN_CENTER, (int32_t)(x * k), (int32_t)(y * k) + 20);
    const bool flat = deg < 1.0f;
    lv_obj_set_style_bg_color(X.a, flat ? COL_GOOD : COL_ENERGY, 0);
    char b[24];
    if (flat) snprintf(b, sizeof(b), "Түзу");
    else snprintf(b, sizeof(b), "%d°", (int)(deg + 0.5f));
    ui_set_text(X.b, b);
    if (++X.n < 60 * 25) ui_activity();   /* a minute without the screen going off */
}

static void ring(lv_obj_t *scr, int32_t d)
{
    lv_obj_t *r = lv_obj_create(scr);
    lv_obj_remove_style_all(r);
    lv_obj_set_size(r, d, d);
    lv_obj_set_style_radius(r, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_width(r, 3, 0);
    lv_obj_set_style_border_color(r, COL_PANEL2, 0);
    lv_obj_remove_flag(r, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_align(r, LV_ALIGN_CENTER, 0, 20);
}

void helper_open_level(void)
{
    lv_obj_t *scr = open_x("Деңгей", COL_ENERGY);
    ring(scr, 2 * LEVEL_R + 60);
    ring(scr, 76);
    X.a = lv_obj_create(scr);
    lv_obj_remove_style_all(X.a);
    lv_obj_set_size(X.a, 60, 60);
    lv_obj_set_style_radius(X.a, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(X.a, LV_OPA_COVER, 0);
    lv_obj_remove_flag(X.a, LV_OBJ_FLAG_CLICKABLE);
    X.b = ui_label(scr, &font_edith_l, COL_TEXT, "");
    lv_obj_align(X.b, LV_ALIGN_BOTTOM_MID, 0, -8);
    level_tick(NULL);
    X.tick = lv_timer_create(level_tick, 40, NULL);
}

/* ---- coin and dice ----------------------------------------------------------------------------------- */
static void toss_done(lv_timer_t *t)
{
    (void)t;
    if (++X.n < 8) {   /* a short roll before the answer */
        lv_label_set_text_fmt(X.a, "%d", (int)(hal_rand() % 6) + 1);
        return;
    }
    lv_timer_delete(X.tick);
    X.tick = NULL;
    lv_label_set_text_fmt(X.a, "%d", (int)(hal_rand() % 6) + 1);
    ui_sfx(SFX_POKE);
}

static void dice_cb(lv_event_t *e)
{
    (void)e;
    if (X.tick) return;
    lv_obj_set_style_text_font(X.a, &font_edith_clock, 0);
    ui_set_text(X.b, "Сүйек");
    X.n = 0;
    X.tick = lv_timer_create(toss_done, 60, NULL);
}

static void coin_cb(lv_event_t *e)
{
    (void)e;
    if (X.tick) return;
    lv_obj_set_style_text_font(X.a, &font_edith_l, 0);
    lv_label_set_text(X.a, hal_rand() & 1 ? "Елтаңба" : "Сан жағы");
    ui_set_text(X.b, "Тиын");
    ui_sfx(SFX_POKE);
}

void helper_open_toss(void)
{
    lv_obj_t *scr = open_x("Жеребе", COL_COIN);
    lv_obj_t *box = lv_obj_create(scr);
    lv_obj_remove_style_all(box);
    lv_obj_set_size(box, 300, 150);
    lv_obj_align(box, LV_ALIGN_CENTER, 0, -40);
    lv_obj_remove_flag(box, LV_OBJ_FLAG_CLICKABLE);
    X.a = ui_label(box, &font_edith_l, COL_TEXT, "Қайсысын лақтырамыз?");
    lv_obj_set_style_text_font(X.a, &font_edith_m, 0);
    lv_obj_center(X.a);
    X.b = ui_label(scr, &font_edith_s, COL_MUTED, "");
    lv_obj_align(X.b, LV_ALIGN_CENTER, 0, 44);
    lv_obj_align(ui_pill_btn(scr, 164, 64, COL_COIN, ICON_COINS "  Тиын", coin_cb, NULL), LV_ALIGN_CENTER, -88, 112);
    lv_obj_align(ui_pill_btn(scr, 164, 64, COL_ENERGY, ICON_DICE "  Сүйек", dice_cb, NULL), LV_ALIGN_CENTER, 88, 112);
}

/* ---- what to say -------------------------------------------------------------------------------------- */
void helper_open_voice_help(void)
{
    lv_obj_t *l = ui_list(open_x("Дауыс", COL_AI));
    lv_obj_t *h = ui_label(l, &font_edith_s, COL_MUTED,
                           app()->set.wake_word ? "Алдымен «Эдит» де, сосын:" : "Баптаудан «Эдит» тыңдауды қос");
    lv_obj_set_width(h, 300);
    lv_label_set_long_mode(h, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_style_text_align(h, LV_TEXT_ALIGN_CENTER, 0);
    static const struct {
        const char *icon, *say;
        uint32_t color;
    } SAY[] = {   /* phrases from core/voice_cmd.c */
        { ICON_CLOCK, "Сағат неше?", 0x5EB0FF },
        { ICON_HOURGLASS, "Бес минутқа таймер", 0xFFA447 },
        { ICON_STOP, "Таймерді тоқтат", 0xFFA447 },
        { ICON_MUSIC, "Музыка қос", 0xFF8CC0 },
        { ICON_NEXT, "Келесі ән", 0xFF8CC0 },
        { ICON_VOLUME, "Қаттырақ", 0xFF8CC0 },
        { ICON_PHONE, "Телефонымды тап", 0xA597FF },
        { ICON_WIND, "Тыныс алайық", 0x5EB0FF },
        { ICON_GAMEPAD, "Ойнайық", 0xFFD15C },
        { ICON_SMILE, "Қалайсың?", 0x43DB7D },
        { ICON_MOON, "Қайырлы түн", 0xA597FF },
    };
    for (size_t i = 0; i < sizeof(SAY) / sizeof(SAY[0]); i++)
        ui_list_row(l, SAY[i].icon, lv_color_hex(SAY[i].color), SAY[i].say, "", NULL, NULL);
    lv_obj_t *f = ui_label(l, &font_edith_s, COL_MUTED, "Интернетсіз істейді.\nОрысша, ағылшынша да түсінеді.");
    lv_obj_set_style_text_align(f, LV_TEXT_ALIGN_CENTER, 0);
}

/* ---- first run: where a swipe leads --------------------------------------------------------------------- */
static lv_obj_t *s_tips;

void ui_tips_close(void)
{
    if (!s_tips) return;
    lv_obj_delete_async(s_tips);   /* may be called from its own button */
    s_tips = NULL;
    app()->set.tips_seen = true;
    app_mark_dirty();
}

static void tips_cb(lv_event_t *e)
{
    (void)e;
    ui_tips_close();
}

static void tip(lv_obj_t *o, const char *icon, const char *text, lv_align_t al, int32_t x, int32_t y, lv_color_t c)
{
    lv_obj_t *l = ui_label(o, &font_edith_s, c, "");
    lv_label_set_text_fmt(l, "%s\n%s", icon, text);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(l, al, x, y);
}

void ui_tips_open(void)
{
    if (s_tips) return;
    lv_obj_t *o = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(o);
    lv_obj_set_size(o, UI_W, UI_H);
    lv_obj_set_style_bg_color(o, COL_BG, 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_add_flag(o, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_GESTURE_BUBBLE);
    tip(o, ICON_UP, "Жылдам баптау", LV_ALIGN_TOP_MID, 0, 26, COL_ENERGY);
    tip(o, ICON_LEFT, "Эдит", LV_ALIGN_LEFT_MID, 30, -6, COL_ACCENT);
    tip(o, ICON_RIGHT, "Бүгін", LV_ALIGN_RIGHT_MID, -28, -6, COL_CLEAN);
    lv_obj_t *b = ui_label(o, &font_edith_s, COL_AI, "Құралдар\n" ICON_DOWN);
    lv_obj_set_style_text_align(b, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(b, LV_ALIGN_BOTTOM_MID, 0, -26);
    lv_obj_t *m = ui_label(o, &font_edith_m, COL_TEXT, "Экранды\nсырғытып көр");
    lv_obj_set_style_text_align(m, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(m, LV_ALIGN_CENTER, 0, -50);
    lv_obj_align(ui_pill_btn(o, 190, 64, COL_ACCENT, "Түсінікті", tips_cb, NULL), LV_ALIGN_CENTER, 0, 44);
    s_tips = o;
}
