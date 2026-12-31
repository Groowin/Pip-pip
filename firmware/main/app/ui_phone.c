// SPDX-License-Identifier: MIT
// Phone screens: the notification card, the «Телефон» page with the last 20 notifications, the
// incoming-call overlay, the music remote, pairing and "find my device". Text from the phone is only
// shown here; it is never saved or sent anywhere.
#include <stdio.h>
#include <string.h>

#include "app.h"
#include "hal.h"
#include "icons.h"
#include "ui.h"
#include "ui_ring.h"

#define CARD_SHOW_MS   8000
#define CARD_CPS       35        /* typing speed, characters per second */
#define CARD_CHARS     190       /* the card shows the start of the text; the list has it all */
#define CARD_Y         (-96)     /* card bottom 96 px above the screen bottom */

/* ---- utf-8 ------------------------------------------------------------------------------------- */
/* Byte length of the first n characters of s. */
static size_t utf8_prefix(const char *s, size_t n)
{
    size_t i = 0;
    while (s[i] && n) {
        i++;
        while (((unsigned char)s[i] & 0xC0) == 0x80) i++;
        n--;
    }
    return i;
}

static size_t utf8_len(const char *s)
{
    size_t n = 0;
    for (; *s; s++)
        if (((unsigned char)*s & 0xC0) != 0x80) n++;
    return n;
}

static void set_text_if(lv_obj_t *l, const char *t)
{
    if (l && strcmp(lv_label_get_text(l), t) != 0) lv_label_set_text(l, t);
}

static const char *state_text(void)
{
    switch (hal_phone_state()) {
    case HAL_PHONE_CONNECTED: return ICON_PHONE "  Қосылған";
    case HAL_PHONE_PAIRING: return "Жұптау ашық...";
    case HAL_PHONE_WAITING: return "Телефон қосылмаған";
    default: return "Телефон қосылмаған";
    }
}

/* ---- notification card --------------------------------------------------------------------------- */
static struct {
    lv_obj_t *card, *body;
    lv_timer_t *timer;
    int64_t id;
    uint32_t t0;
    size_t shown, total;
    char text[CARD_CHARS * 4 + 8];
} C;

static void card_hide(bool from_event)
{
    if (C.timer) lv_timer_delete(C.timer);
    C.timer = NULL;
    if (C.card) {
        if (from_event) lv_obj_delete_async(C.card);
        else lv_obj_delete(C.card);
    }
    C.card = NULL;
    C.body = NULL;
}

static void card_tick(lv_timer_t *t)
{
    (void)t;
    uint32_t el = lv_tick_elaps(C.t0);
    if (el >= CARD_SHOW_MS) {
        card_hide(false);
        return;
    }
    size_t n = (size_t)el * CARD_CPS / 1000;
    if (n > C.total) n = C.total;
    if (n == C.shown) return;
    C.shown = n;
    char buf[sizeof(C.text)];
    size_t b = utf8_prefix(C.text, n);
    memcpy(buf, C.text, b);
    buf[b] = 0;
    lv_label_set_text(C.body, buf);
}

static void open_by_id(int64_t id);

static void card_event(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    const int64_t id = C.id;
    if (code == LV_EVENT_GESTURE) {
        if (lv_indev_get_gesture_dir(lv_indev_active()) != LV_DIR_BOTTOM) return;
        lv_indev_wait_release(lv_indev_active());   /* no click after the swipe */
        card_hide(true);
        app_phone_dismiss(id);
    } else if (code == LV_EVENT_SHORT_CLICKED) {
        card_hide(true);
        open_by_id(id);   /* the whole message, not the list of them */
    }
}

static void card_y_cb(void *o, int32_t v) { lv_obj_set_y(o, v); }

void ui_phone_notify(const notif_t *n)
{
    card_hide(false);
    C.id = n->id;
    size_t b = utf8_prefix(n->body, CARD_CHARS);
    memcpy(C.text, n->body, b);
    C.text[b] = 0;
    if (n->body[b]) snprintf(C.text + b, sizeof(C.text) - b, "…");
    C.total = utf8_len(C.text);
    C.shown = 0;
    C.t0 = lv_tick_get();

    lv_obj_t *c = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(c);
    lv_obj_set_size(c, 384, 200);
    lv_obj_set_style_bg_color(c, COL_PANEL2, 0);
    lv_obj_set_style_bg_opa(c, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(c, 38, 0);
    lv_obj_set_style_pad_hor(c, 22, 0);
    lv_obj_set_style_pad_ver(c, 12, 0);
    lv_obj_set_flex_flow(c, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(c, 2, 0);
    lv_obj_remove_flag(c, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(c, LV_OBJ_FLAG_GESTURE_BUBBLE);
    lv_obj_add_flag(c, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(c, card_event, LV_EVENT_GESTURE, NULL);
    lv_obj_add_event_cb(c, card_event, LV_EVENT_SHORT_CLICKED, NULL);

    char head[64];
    snprintf(head, sizeof(head), ICON_BELL "  %s", n->src[0] ? n->src : "Хабарлама");
    lv_obj_t *app_l = ui_label(c, &font_edith_s, COL_AI, head);
    lv_label_set_long_mode(app_l, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_width(app_l, 336);
    lv_obj_t *title = ui_label(c, &font_edith_m, COL_TEXT, n->title);
    lv_label_set_long_mode(title, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_width(title, 336);
    C.body = ui_label(c, &font_edith_s, COL_MUTED, "");
    lv_label_set_long_mode(C.body, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_size(C.body, 336, 3 * lv_font_get_line_height(&font_edith_s));
    lv_obj_align(c, LV_ALIGN_BOTTOM_MID, 0, CARD_Y);   /* clear of the round edge */
    C.card = c;

    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, c);
    lv_anim_set_exec_cb(&a, card_y_cb);
    lv_anim_set_values(&a, 200, CARD_Y);
    lv_anim_set_duration(&a, 260);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
    lv_anim_start(&a);

    C.timer = lv_timer_create(card_tick, 40, NULL);
}

void ui_phone_notify_gone(int64_t id)
{
    if (C.card && C.id == id) card_hide(false);
}

/* ---- call overlay ---------------------------------------------------------------------------------- */
static lv_obj_t *s_call;

static void call_cb(lv_event_t *e) { app_phone_call_answer(lv_event_get_user_data(e) != NULL); }

bool ui_phone_call_visible(void) { return s_call != NULL; }

void ui_phone_call(bool show)
{
    if (!show) {
        if (s_call) lv_obj_delete_async(s_call);   /* may be called from its own button */
        s_call = NULL;
        return;
    }
    if (s_call) lv_obj_delete_async(s_call);
    card_hide(false);
    const phone_t *ph = &app()->phone;
    lv_obj_t *o = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(o);
    lv_obj_set_size(o, UI_W, UI_H);
    lv_obj_set_style_bg_color(o, COL_BG, 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_add_flag(o, LV_OBJ_FLAG_CLICKABLE);
    ui_glow(o, COL_GOOD, 80, true);
    ui_ring_spin(ui_ring(o, COL_GOOD));

    lv_obj_t *i = ui_label(o, &font_edith_l, COL_GOOD, ICON_PHONE);
    lv_obj_align(i, LV_ALIGN_TOP_MID, 0, 70);
    lv_obj_t *k = ui_label(o, &font_edith_s, COL_MUTED, "Қоңырау");
    lv_obj_align(k, LV_ALIGN_TOP_MID, 0, 116);
    lv_obj_t *name = ui_label(o, &font_edith_l, COL_TEXT, ph->caller[0] ? ph->caller : ph->number);
    lv_obj_set_width(name, 340);
    lv_label_set_long_mode(name, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_style_text_align(name, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(name, LV_ALIGN_TOP_MID, 0, 150);
    if (ph->caller[0] && ph->number[0]) {
        lv_obj_t *num = ui_label(o, &font_edith_m, COL_MUTED, ph->number);
        lv_obj_align(num, LV_ALIGN_TOP_MID, 0, 196);
    }
    lv_obj_t *yes = ui_round_btn(o, 92, COL_GOOD, ICON_PHONE, NULL, call_cb, (void *)1);
    lv_obj_align(yes, LV_ALIGN_CENTER, -84, 92);
    lv_obj_t *no = ui_round_btn(o, 92, COL_BAD, ICON_CLOSE, NULL, call_cb, NULL);
    lv_obj_align(no, LV_ALIGN_CENTER, 84, 92);
    lv_obj_t *ly = ui_label(o, &font_edith_s, COL_GOOD, "Қабылдау");
    lv_obj_align_to(ly, yes, LV_ALIGN_OUT_BOTTOM_MID, 0, 6);
    lv_obj_t *ln = ui_label(o, &font_edith_s, COL_BAD, "Қабылдамау");
    lv_obj_align_to(ln, no, LV_ALIGN_OUT_BOTTOM_MID, 0, 6);
    s_call = o;
}

/* ---- find my device ---------------------------------------------------------------------------------- */
static lv_obj_t *s_find;

static void find_cb(lv_event_t *e)
{
    (void)e;
    app_phone_find_stop();
}

void ui_phone_find(bool on)
{
    if (!on) {
        if (s_find) lv_obj_delete_async(s_find);
        s_find = NULL;
        return;
    }
    if (s_find) return;
    lv_obj_t *o = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(o);
    lv_obj_set_size(o, UI_W, UI_H);
    lv_obj_add_flag(o, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(o, find_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *p = lv_obj_create(o);
    lv_obj_remove_style_all(p);
    lv_obj_set_size(p, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_style_bg_color(p, COL_ACCENT, 0);
    lv_obj_set_style_bg_opa(p, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(p, 22, 0);
    lv_obj_set_style_pad_hor(p, 18, 0);
    lv_obj_set_style_pad_ver(p, 8, 0);
    lv_obj_remove_flag(p, LV_OBJ_FLAG_CLICKABLE);
    ui_label(p, &font_edith_s, COL_INK, ICON_BELL "  Тапсаң, басып тоқтат");
    lv_obj_align(p, LV_ALIGN_BOTTOM_MID, 0, -60);
    s_find = o;
}

/* ---- notification detail ------------------------------------------------------------------------------ */
static int64_t s_detail_id;

static void detail_delete_cb(lv_event_t *e)
{
    (void)e;
    app_phone_dismiss(s_detail_id);
    ui_close_sub_screen();
}

/* A page to scroll: small print, a title, the text. */
static lv_obj_t *reader(lv_obj_t *scr, const char *small, const char *title, const char *text)
{
    lv_obj_t *col = lv_obj_create(scr);
    lv_obj_remove_style_all(col);
    lv_obj_set_size(col, 340, UI_H - 78);
    lv_obj_align(col, LV_ALIGN_TOP_MID, 0, 78);
    lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(col, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(col, 8, 0);
    lv_obj_set_style_pad_bottom(col, 110, 0);
    lv_obj_set_scrollbar_mode(col, LV_SCROLLBAR_MODE_OFF);
    lv_obj_set_scroll_dir(col, LV_DIR_VER);
    const struct { const lv_font_t *f; lv_color_t c; const char *t; } part[] = {
        { &font_edith_s, COL_MUTED, small }, { &font_edith_m, COL_ACCENT, title }, { &font_edith_m, COL_TEXT, text },
    };
    for (int i = 0; i < 3; i++) {
        if (!part[i].t[0]) continue;
        lv_obj_t *l = ui_label(col, part[i].f, part[i].c, part[i].t);
        lv_obj_set_width(l, 330);
        lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_WRAP);
        if (!i) lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    }
    return col;
}

void ui_read(const char *heard, const char *text)
{
    lv_obj_t *scr = ui_sub_screen("Эдит", COL_ACCENT);
    reader(scr, heard, "", text);
}

static void open_detail(const notif_t *n)
{
    s_detail_id = n->id;
    notif_mark_read(app()->phone.notifs, n->id);
    app()->phone.notif_ver++;
    lv_obj_t *scr = ui_sub_screen(n->src[0] ? n->src : "Хабарлама", COL_AI);
    hal_breadcrumb("notif");   /* which app wrote is private: not into the crash text */
    struct tm tm;
    time_t lt = (time_t)(n->at + app()->set.utc_offset_min * 60);
    gmtime_r(&lt, &tm);
    char when[16];
    snprintf(when, sizeof(when), "%02d:%02d", tm.tm_hour, tm.tm_min);
    lv_obj_t *col = reader(scr, when, n->title, n->body);
    ui_pill_btn(col, 200, 50, COL_BAD, ICON_TRASH "  Өшіру", detail_delete_cb, NULL);
}

/* ---- the «Телефон» page ------------------------------------------------------------------------------ */
static struct {
    lv_obj_t *state, *col;
    uint32_t ver;
    bool built, link;
} P;

static void item_cb(lv_event_t *e) { open_by_id(*(const int64_t *)lv_event_get_user_data(e)); }

static void open_by_id(int64_t id)
{
    const notif_store_t *s = app()->phone.notifs;
    for (int i = 0; i < s->count; i++) {
        const notif_t *n = notif_get(s, i);
        if (n && n->id == id) {
            open_detail(n);
            return;
        }
    }
}

static void music_btn_cb(lv_event_t *e) { (void)e; phone_open_music(); }
static void pair_btn_cb(lv_event_t *e) { (void)e; phone_open_pairing(); }
static void ring_btn_cb(lv_event_t *e) { (void)e; app_phone_ring(); }
static void clear_btn_cb(lv_event_t *e) { (void)e; app_phone_clear(); }

static void build_list(void)
{
    const notif_store_t *s = app()->phone.notifs;
    static int64_t ids[NOTIF_MAX];   /* event user data: stable while the list exists */
    lv_obj_clean(P.col);
    if (s->count == 0) {
        lv_obj_t *e = ui_label(P.col, &font_edith_s, COL_MUTED, "Хабарлама жоқ");
        lv_obj_set_style_pad_ver(e, 16, 0);
    }
    for (int i = 0; i < s->count; i++) {
        const notif_t *n = notif_get(s, i);
        ids[i] = n->id;
        lv_obj_t *r = lv_obj_create(P.col);
        lv_obj_remove_style_all(r);
        lv_obj_set_size(r, 356, LV_SIZE_CONTENT);
        lv_obj_set_style_bg_color(r, COL_PANEL, 0);
        lv_obj_set_style_bg_opa(r, LV_OPA_COVER, 0);
        lv_obj_set_style_radius(r, 30, 0);
        ui_edge(r);
        lv_obj_set_style_pad_ver(r, 12, 0);
        lv_obj_set_style_pad_hor(r, 24, 0);
        lv_obj_set_flex_flow(r, LV_FLEX_FLOW_COLUMN);
        lv_obj_remove_flag(r, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_add_flag(r, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(r, item_cb, LV_EVENT_SHORT_CLICKED, &ids[i]);
        lv_obj_t *t = ui_label(r, &font_edith_m, n->unread ? COL_ACCENT : COL_TEXT, n->title);   /* unread: accent */
        lv_label_set_long_mode(t, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_width(t, 308);
        lv_obj_t *b = ui_label(r, &font_edith_s, COL_MUTED, n->body);
        lv_label_set_long_mode(b, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_size(b, 308, lv_font_get_line_height(&font_edith_s));
    }
    if (hal_phone_state() == HAL_PHONE_OFF)
        ui_list_row(P.col, ICON_BLUETOOTH, COL_ENERGY, "Телефон қосу", "", pair_btn_cb, NULL);
    ui_list_row(P.col, ICON_MUSIC, COL_LOVE, "Музыка", "", music_btn_cb, NULL);
    ui_list_row(P.col, ICON_PHONE, COL_AI, "Телефонды табу", "", ring_btn_cb, NULL);
    if (s->count) ui_list_row(P.col, ICON_TRASH, COL_BAD, "Бәрін өшіру", "", clear_btn_cb, NULL);
    P.link = hal_phone_state() != HAL_PHONE_OFF;
    P.ver = app()->phone.notif_ver;
    P.built = true;
}

void page_phone_create(lv_obj_t *tile)
{
    lv_obj_t *root = ui_page_root(tile);
    lv_obj_t *t = ui_label(root, &font_edith_m, COL_AI, "Хабарлама");
    lv_obj_align(t, LV_ALIGN_TOP_MID, 0, 32);
    P.state = ui_label(root, &font_edith_s, COL_MUTED, "");
    lv_obj_align(P.state, LV_ALIGN_TOP_MID, 0, 70);
    P.col = lv_obj_create(root);
    lv_obj_remove_style_all(P.col);
    lv_obj_set_size(P.col, 360, 330);
    lv_obj_align(P.col, LV_ALIGN_TOP_MID, 0, 100);
    lv_obj_set_flex_flow(P.col, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(P.col, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(P.col, 8, 0);
    lv_obj_set_style_pad_bottom(P.col, 80, 0);
    lv_obj_set_scrollbar_mode(P.col, LV_SCROLLBAR_MODE_OFF);
    lv_obj_set_scroll_dir(P.col, LV_DIR_VER);
    P.built = false;
    page_phone_refresh();
}

void page_phone_refresh(void)
{
    if (!P.state) return;
    char st[96];
    int unread = notif_unread(app()->phone.notifs);
    if (unread) snprintf(st, sizeof(st), "%s, %d жаңа", state_text(), unread);
    else snprintf(st, sizeof(st), "%s", state_text());
    set_text_if(P.state, st);
    lv_obj_set_style_text_color(P.state, hal_phone_state() == HAL_PHONE_CONNECTED ? COL_GOOD : COL_MUTED, 0);
    if (!P.built || P.ver != app()->phone.notif_ver || P.link != (hal_phone_state() != HAL_PHONE_OFF)) build_list();
}

/* ---- music remote ---------------------------------------------------------------------------------- */
static struct {
    lv_obj_t *scr, *track, *artist, *state, *play_icon;
} M;

static void music_delete_cb(lv_event_t *e)
{
    if (lv_event_get_target(e) == M.scr) memset(&M, 0, sizeof(M));
}

static void music_cmd_cb(lv_event_t *e)
{
    const char *cmd = lv_event_get_user_data(e);
    if (!strcmp(cmd, "playpause")) cmd = app()->phone.playing ? "pause" : "play";
    app_phone_music(cmd);
}

static void music_refresh(void)
{
    if (!M.scr) return;
    const phone_t *ph = &app()->phone;
    bool on = hal_phone_state() == HAL_PHONE_CONNECTED;
    set_text_if(M.state, on ? "" : "Телефон қосылмаған");
    set_text_if(M.track, ph->track[0] ? ph->track : "—");
    set_text_if(M.artist, ph->artist);
    set_text_if(M.play_icon, ph->playing ? ICON_PAUSE : ICON_PLAY);
}

void phone_open_music(void)
{
    lv_obj_t *scr = ui_sub_screen("Музыка", COL_LOVE);
    memset(&M, 0, sizeof(M));
    M.scr = scr;
    lv_obj_add_event_cb(scr, music_delete_cb, LV_EVENT_DELETE, NULL);
    ui_glow(scr, COL_LOVE, 55, false);
    M.state = ui_label(scr, &font_edith_s, COL_BAD, "");
    lv_obj_align(M.state, LV_ALIGN_TOP_MID, 0, 80);
    M.track = ui_label(scr, &font_edith_l, COL_TEXT, "");
    lv_obj_set_width(M.track, 340);
    lv_label_set_long_mode(M.track, LV_LABEL_LONG_MODE_SCROLL_CIRCULAR);
    lv_obj_set_style_text_align(M.track, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(M.track, LV_ALIGN_CENTER, 0, -98);
    M.artist = ui_label(scr, &font_edith_s, COL_MUTED, "");
    lv_obj_set_width(M.artist, 300);
    lv_label_set_long_mode(M.artist, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_style_text_align(M.artist, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(M.artist, LV_ALIGN_CENTER, 0, -62);

    lv_obj_t *prev = ui_round_btn(scr, 84, COL_LOVE, ICON_PREV, NULL, music_cmd_cb, (void *)"previous");
    lv_obj_align(prev, LV_ALIGN_CENTER, -118, 24);
    lv_obj_t *play = ui_round_btn(scr, 108, COL_LOVE, ICON_PLAY, NULL, music_cmd_cb, (void *)"playpause");
    lv_obj_align(play, LV_ALIGN_CENTER, 0, 24);
    M.play_icon = lv_obj_get_child(lv_obj_get_child(play, 0), 0);
    lv_obj_t *next = ui_round_btn(scr, 84, COL_LOVE, ICON_NEXT, NULL, music_cmd_cb, (void *)"next");
    lv_obj_align(next, LV_ALIGN_CENTER, 118, 24);
    lv_obj_t *vd = ui_round_btn(scr, 72, COL_MUTED, ICON_MINUS, NULL, music_cmd_cb, (void *)"volumedown");
    lv_obj_align(vd, LV_ALIGN_CENTER, -52, 134);
    lv_obj_t *vu = ui_round_btn(scr, 72, COL_MUTED, ICON_PLUS, NULL, music_cmd_cb, (void *)"volumeup");
    lv_obj_align(vu, LV_ALIGN_CENTER, 52, 134);
    music_refresh();
}

/* ---- pairing ------------------------------------------------------------------------------------------- */
static struct {
    lv_obj_t *scr, *state;
    lv_timer_t *tick;
} R;

static void pairing_delete_cb(lv_event_t *e)
{
    if (lv_event_get_target(e) != R.scr) return;
    lv_timer_delete(R.tick);
    memset(&R, 0, sizeof(R));
    hal_phone_pairing(false);   /* new phones may pair only while this screen is open */
}

static void pairing_refresh(void);
static void pairing_tick(lv_timer_t *t) { (void)t; pairing_refresh(); }

static void pairing_refresh(void)
{
    if (!R.scr) return;
    bool on = hal_phone_state() == HAL_PHONE_CONNECTED;
    const bool dead = !on && !hal_phone_works();
    set_text_if(R.state, on ? ICON_OK "  Қосылды!" : dead ? "Bluetooth істемей тұр" : "Телефонды күтіп тұрмын...");
    lv_obj_set_style_text_color(R.state, on ? COL_GOOD : dead ? COL_BAD : COL_ACCENT, 0);
}

void phone_open_pairing(void)
{
    lv_obj_t *scr = ui_sub_screen("Телефон қосу", COL_AI);
    if (R.tick) lv_timer_delete(R.tick);   /* the screen before is still sliding out */
    memset(&R, 0, sizeof(R));
    R.scr = scr;
    lv_obj_add_event_cb(scr, pairing_delete_cb, LV_EVENT_DELETE, NULL);
    hal_phone_pairing(true);

    lv_obj_t *steps = ui_label(scr, &font_edith_s, COL_TEXT,
                               "1. QR-ды телефонмен оқы\n"
                               "2. «Эдит» қосымшасын орнат\n"
                               "3. Онда «Қосу» түймесін бас");
    lv_obj_align(steps, LV_ALIGN_TOP_MID, 0, 84);
    /* scan with the phone: the page of the Edith app */
    lv_obj_t *qr = ui_app_qr(scr, 156);
    lv_obj_align(qr, LV_ALIGN_TOP_MID, 0, 186);
    R.state = ui_label(scr, &font_edith_s, COL_ACCENT, "");
    lv_obj_align(R.state, LV_ALIGN_BOTTOM_MID, 0, -58);
    R.tick = lv_timer_create(pairing_tick, 1000, NULL);   /* Bluetooth may start, or fail, a moment later */
    pairing_refresh();
}

/* ---- refresh --------------------------------------------------------------------------------------- */
void ui_phone_changed(void)
{
    page_phone_refresh();
    music_refresh();
    pairing_refresh();
}
