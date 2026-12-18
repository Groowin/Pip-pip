// SPDX-License-Identifier: MIT
// Mini-games. Each runs on its own sub screen and reports to app_game_over() exactly once.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app.h"
#include "hal.h"
#include "icons.h"
#include "rules.h"
#include "ui.h"

#define CX 233
#define CY 233
#define MAX_ITEMS 6

typedef struct {
    lv_obj_t *obj;
    float x, y, vy;
    bool bad;
    bool live;
} item_t;

static struct {
    int kind;                  /* 1 catch, 2 simon, 3 reflex */
    lv_obj_t *scr, *score_lbl, *info, *face, *over;
    lv_timer_t *timer;
    int score, lives, round;
    bool finished;
    uint32_t t, next_spawn;
    /* catch */
    float px;
    item_t items[MAX_ITEMS];
    /* simon */
    lv_obj_t *quad[4];
    uint8_t seq[32];
    int seq_len, input_pos, play_pos;
    uint32_t play_until;
    bool showing;
    /* reflex */
    lv_obj_t *star;
    uint32_t shown_at, wait_until;
    uint32_t best_ms, total_ms;
    int hits;
} G;

static void game_deleted_cb(lv_event_t *e)
{
    /* a closed screen is deleted 260 ms later: by then G may belong to the next game already */
    if (lv_event_get_target(e) != G.scr) return;
    if (G.timer) lv_timer_delete(G.timer);
    memset(&G, 0, sizeof(G));
}

static void restart_cb(lv_event_t *e);
static void exit_cb(lv_event_t *e)
{
    (void)e;
    ui_close_sub_screen();
}

static void finish(bool won, const char *headline, const char *detail)
{
    if (G.finished) return;
    G.finished = true;
    if (G.timer) {
        lv_timer_delete(G.timer);
        G.timer = NULL;
    }
    uint32_t coins_before = app()->pet.coins;
    app_game_over(G.score, won);
    uint32_t earned = app()->pet.coins - coins_before;
    ui_sfx(won ? SFX_WIN : SFX_LOSE);
    if (G.face) face_react(G.face, won ? PET_FACE_HAPPY : PET_FACE_SAD, 60000);

    G.over = lv_obj_create(G.scr);
    lv_obj_remove_style_all(G.over);
    lv_obj_set_size(G.over, 466, 466);
    lv_obj_set_style_bg_color(G.over, lv_color_hex(0x0B0912), 0);
    lv_obj_set_style_bg_opa(G.over, LV_OPA_80, 0);
    lv_obj_add_flag(G.over, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_t *t = ui_label(G.over, &font_bota_32, won ? COL_COIN : COL_TEXT, headline);
    lv_obj_align(t, LV_ALIGN_CENTER, 0, -86);
    lv_obj_t *d = ui_label(G.over, &font_bota_24, COL_TEXT, detail);
    lv_obj_set_style_text_align(d, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(d, LV_ALIGN_CENTER, 0, -36);
    lv_obj_t *c = ui_label(G.over, &font_bota_24, COL_COIN, "");
    lv_label_set_text_fmt(c, "%s +%u", ICON_COINS, (unsigned)earned);
    lv_obj_align(c, LV_ALIGN_CENTER, 0, 6);
    lv_obj_t *again = ui_pill_btn(G.over, 150, 54, COL_GOOD, ICON_REFRESH "  Қайта", restart_cb, NULL);
    lv_obj_align(again, LV_ALIGN_CENTER, -82, 80);
    lv_obj_t *out = ui_pill_btn(G.over, 150, 54, COL_MUTED, ICON_HOME "  Шығу", exit_cb, NULL);
    lv_obj_align(out, LV_ALIGN_CENTER, 82, 80);
}

static lv_obj_t *mini_face(lv_obj_t *parent, int size)
{
    lv_obj_t *f = face_create(parent, size);
    face_look_t look;
    face_look_from_pet(&look, &app()->pet, hal_now());
    look.stage = PET_STAGE_ADULT;
    look.rest = PET_FACE_HAPPY;
    look.poop = 0;
    face_set_look(f, &look);
    lv_obj_remove_flag(f, LV_OBJ_FLAG_CLICKABLE);
    return f;
}

static lv_obj_t *game_screen(const char *title, lv_color_t col, int kind)
{
    lv_obj_t *scr = ui_sub_screen(title, col);
    if (G.timer) lv_timer_delete(G.timer);   /* the previous game's screen may still be alive */
    memset(&G, 0, sizeof(G));
    G.kind = kind;
    G.scr = scr;
    lv_obj_add_event_cb(scr, game_deleted_cb, LV_EVENT_DELETE, NULL);
    G.score_lbl = ui_label(scr, &font_bota_24, COL_TEXT, "");
    lv_obj_align(G.score_lbl, LV_ALIGN_TOP_MID, 0, 66);
    return scr;
}

/* ===================================== CATCH ====================================================== */
static float half_width_at(float y)
{
    float dy = y - CY;
    float r = 215;
    float s = r * r - dy * dy;
    return s > 0 ? sqrtf(s) : 0;
}

static void catch_spawn(void)
{
    for (int i = 0; i < MAX_ITEMS; i++) {
        item_t *it = &G.items[i];
        if (it->live) continue;
        it->live = true;
        it->bad = (hal_random() % 6) == 0 && G.score > 3;
        it->y = 70;
        float hw = half_width_at(140) - 30;
        it->x = CX - hw + (float)(hal_random() % (uint32_t)(2 * hw));
        it->vy = 2.2f + G.score * 0.12f + (float)(hal_random() % 100) / 100.0f;
        if (it->vy > 7.5f) it->vy = 7.5f;
        if (!it->obj) {
            it->obj = ui_label(G.scr, &font_bota_32, COL_BAD, ICON_APPLE);
        }
        lv_label_set_text(it->obj, it->bad ? ICON_BOMB : ICON_APPLE);
        lv_obj_set_style_text_color(it->obj, it->bad ? lv_color_hex(0x8E8A99) : (hal_random() & 1 ? COL_BAD : COL_GOOD), 0);
        lv_obj_remove_flag(it->obj, LV_OBJ_FLAG_HIDDEN);
        return;
    }
}

static void catch_hud(void)
{
    char hearts[64] = "";
    for (int i = 0; i < G.lives; i++) strcat(hearts, ICON_HEART " ");
    lv_label_set_text_fmt(G.score_lbl, "%s %d    #ff6b81 %s#", ICON_APPLE, G.score, hearts);
}

static void catch_tick(lv_timer_t *t)
{
    (void)t;
    if (G.finished) return;
    G.t += 30;
    /* move Edith with the tilt (or the finger, see catch_drag_cb) */
    float tx, ty;
    hal_tilt(&tx, &ty);
    (void)ty;
    G.px += tx * 14.0f;
    float hw = half_width_at(372) - 50;
    if (G.px < CX - hw) G.px = CX - hw;
    if (G.px > CX + hw) G.px = CX + hw;
    lv_obj_set_pos(G.face, (int32_t)G.px - 55, 318);

    if (G.t >= G.next_spawn) {
        catch_spawn();
        G.next_spawn = G.t + catch_spawn_gap_ms(G.score);
    }
    for (int i = 0; i < MAX_ITEMS; i++) {
        item_t *it = &G.items[i];
        if (!it->live) continue;
        it->y += it->vy;
        lv_obj_set_pos(it->obj, (int32_t)it->x - 16, (int32_t)it->y - 16);
        bool caught = it->y > 330 && it->y < 380 && fabsf(it->x - G.px) < 58;
        if (caught) {
            it->live = false;
            lv_obj_add_flag(it->obj, LV_OBJ_FLAG_HIDDEN);
            if (it->bad) {
                G.lives--;
                ui_sfx(SFX_ANGRY);
                face_react(G.face, PET_FACE_DIZZY, 900);
            } else {
                G.score++;
                ui_sfx(SFX_COIN);
                face_react(G.face, PET_FACE_EATING, 500);
            }
            catch_hud();
        } else if (it->y > 400) {
            it->live = false;
            lv_obj_add_flag(it->obj, LV_OBJ_FLAG_HIDDEN);
            if (!it->bad) {
                G.lives--;
                ui_sfx(SFX_POKE);
                face_react(G.face, PET_FACE_SAD, 700);
                catch_hud();
            }
        }
    }
    if (G.lives <= 0) {
        char d[64];
        snprintf(d, sizeof(d), "%d алма жиналды", G.score);
        finish(G.score >= 15, G.score >= 15 ? "Керемет!" : "Ойын бітті", d);
    }
}

static void catch_drag_cb(lv_event_t *e)
{
    (void)e;
    lv_point_t p;
    lv_indev_get_point(lv_indev_active(), &p);
    G.px = (float)p.x;
}

static void catch_start(void)
{
    G.score = 0;
    G.lives = 3;
    G.t = 0;
    G.next_spawn = 600;
    G.finished = false;
    G.px = CX;
    for (int i = 0; i < MAX_ITEMS; i++) {
        G.items[i].live = false;
        if (G.items[i].obj) lv_obj_add_flag(G.items[i].obj, LV_OBJ_FLAG_HIDDEN);
    }
    face_react(G.face, PET_FACE_HAPPY, 1);
    catch_hud();
    G.timer = lv_timer_create(catch_tick, 30, NULL);
}

void game_catch_open(void)
{
    lv_obj_t *scr = game_screen("Алма аулау", COL_GOOD, 1);
    lv_label_set_recolor(G.score_lbl, true);
    G.face = mini_face(scr, 110);
    lv_obj_t *hint = ui_label(scr, &font_bota_18, COL_MUTED, "Еңкейт немесе саусақпен жүргіз");
    lv_obj_align(hint, LV_ALIGN_TOP_MID, 0, 100);
    lv_obj_fade_out(hint, 600, 2500);
    lv_obj_add_flag(scr, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(scr, catch_drag_cb, LV_EVENT_PRESSING, NULL);
    catch_start();
}

/* ===================================== SIMON ====================================================== */
static const uint32_t SIMON_COL[4] = { 0x2ED573, 0xFF4757, 0xFECA57, 0x54A0FF };
static const sfx_id_t SIMON_SFX[4] = { SFX_SIMON_0, SFX_SIMON_1, SFX_SIMON_2, SFX_SIMON_3 };
#define SIMON_WIN_ROUND 10

static void simon_light(int q, bool on)
{
    lv_color_t c = lv_color_hex(SIMON_COL[q]);
    lv_obj_set_style_arc_color(G.quad[q], on ? lv_color_lighten(c, 90) : lv_color_mix(c, COL_BG, 120), LV_PART_MAIN);
    lv_obj_set_style_arc_width(G.quad[q], on ? 104 : 92, LV_PART_MAIN);
}

static void simon_next_round(void)
{
    G.seq[G.seq_len++] = (uint8_t)(hal_random() % 4);
    G.input_pos = 0;
    G.play_pos = 0;
    G.showing = true;
    G.play_until = G.t + 700;
    lv_label_set_text_fmt(G.score_lbl, "%s %d", ICON_BRAIN, G.seq_len);
    lv_label_set_text(G.info, "Мұқият қара...");
}

static void simon_tick(lv_timer_t *t)
{
    (void)t;
    if (G.finished) return;
    G.t += 20;
    if (!G.showing) return;
    uint32_t speed = G.seq_len > 6 ? 330 : 450;
    if (G.t < G.play_until) return;
    /* each step: on for speed ms, then off for 120 ms */
    int step = G.play_pos / 2;
    if (step >= G.seq_len) {
        G.showing = false;
        lv_label_set_text(G.info, "Сенің кезегің!");
        return;
    }
    int q = G.seq[step];
    if ((G.play_pos & 1) == 0) {
        simon_light(q, true);
        ui_sfx(SIMON_SFX[q]);
        G.play_until = G.t + speed;
    } else {
        simon_light(q, false);
        G.play_until = G.t + 140;
    }
    G.play_pos++;
}

static void simon_press_cb(lv_event_t *e)
{
    if (G.finished || G.showing || G.kind != 2) return;
    lv_event_code_t code = lv_event_get_code(e);
    lv_point_t p;
    lv_indev_get_point(lv_indev_active(), &p);
    float dx = (float)p.x - CX, dy = (float)p.y - CY;
    float r = sqrtf(dx * dx + dy * dy);
    if (r < 110 || r > 232) return;
    float ang = atan2f(dy, dx) * 180.0f / 3.14159265f;   /* -180..180, 0 = right, clockwise positive */
    if (ang < 0) ang += 360;
    int q = (int)(ang / 90.0f) % 4;   /* 0: right-bottom, 1: bottom-left, 2: left-top, 3: top-right */
    if (code == LV_EVENT_PRESSED) {
        simon_light(q, true);
        ui_sfx(SIMON_SFX[q]);
        return;
    }
    for (int i = 0; i < 4; i++) simon_light(i, false);
    if (code != LV_EVENT_CLICKED) return;
    if (q != G.seq[G.input_pos]) {
        G.score = (G.seq_len - 1) * 10;
        char d[64];
        snprintf(d, sizeof(d), "%d тізбек есте қалды", G.seq_len - 1);
        finish(G.seq_len - 1 >= SIMON_WIN_ROUND, "Қателестің!", d);
        return;
    }
    G.input_pos++;
    if (G.input_pos == G.seq_len) {
        face_react(G.face, PET_FACE_HAPPY, 800);
        if (G.seq_len >= SIMON_WIN_ROUND) {
            G.score = G.seq_len * 10;
            finish(true, "Чемпион!", "10 тізбектің бәрі есте!");
            return;
        }
        G.play_until = G.t + 600;
        simon_next_round();
    }
}

static void simon_start(void)
{
    G.seq_len = 0;
    G.finished = false;
    G.score = 0;
    G.t = 0;
    for (int i = 0; i < 4; i++) simon_light(i, false);
    simon_next_round();
    G.play_until = 900;
    G.timer = lv_timer_create(simon_tick, 20, NULL);
}

void game_simon_open(void)
{
    lv_obj_t *scr = game_screen("Есте сақта", COL_AI, 2);
    for (int i = 0; i < 4; i++) {
        lv_obj_t *a = lv_arc_create(scr);
        lv_obj_set_size(a, 440, 440);
        lv_obj_center(a);
        lv_arc_set_bg_angles(a, (lv_value_precise_t)(i * 90 + 4), (lv_value_precise_t)(i * 90 + 86));
        lv_obj_remove_style(a, NULL, LV_PART_KNOB);
        lv_obj_remove_style(a, NULL, LV_PART_INDICATOR);
        lv_obj_remove_flag(a, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_arc_rounded(a, false, LV_PART_MAIN);
        G.quad[i] = a;
    }
    G.face = mini_face(scr, 140);
    lv_obj_align(G.face, LV_ALIGN_CENTER, 0, -22);
    G.info = ui_label(scr, &font_bota_18, COL_TEXT, "");
    lv_obj_align(G.info, LV_ALIGN_CENTER, 0, 92);
    /* coloured ring behind everything; score under Edith */
    for (int i = 3; i >= 0; i--) lv_obj_move_background(G.quad[i]);
    lv_obj_align(G.score_lbl, LV_ALIGN_CENTER, 0, 62);
    lv_obj_add_flag(scr, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(scr, simon_press_cb, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(scr, simon_press_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_add_event_cb(scr, simon_press_cb, LV_EVENT_PRESS_LOST, NULL);
    simon_start();
}

/* ===================================== REFLEX ===================================================== */
#define REFLEX_ROUNDS 10

static void reflex_arm(void)
{
    lv_obj_add_flag(G.star, LV_OBJ_FLAG_HIDDEN);
    G.shown_at = 0;
    G.wait_until = G.t + 700 + hal_random() % 1800;
    lv_label_set_text_fmt(G.score_lbl, "%s %d/%d", ICON_STAR, G.hits, REFLEX_ROUNDS);
}

static void reflex_end(void)
{
    char d[80];
    uint32_t avg = G.hits ? G.total_ms / (uint32_t)G.hits : 0;
    snprintf(d, sizeof(d), "%d/%d ұсталды\nорташа %u мс", G.hits, REFLEX_ROUNDS, (unsigned)avg);
    G.score = G.hits * 10 + (avg && avg < 600 ? (int)(600 - avg) / 10 : 0);
    bool won = G.hits >= 8;
    finish(won, won ? "Найзағайдай!" : "Жақсы әрекет!", d);
}

static void reflex_tick(lv_timer_t *t)
{
    (void)t;
    if (G.finished) return;
    G.t += 20;
    if (!G.shown_at && G.t >= G.wait_until) {
        float ang = (float)(hal_random() % 360) * 3.14159265f / 180.0f;
        float r = 40 + (float)(hal_random() % 120);
        lv_obj_align(G.star, LV_ALIGN_CENTER, (int32_t)(cosf(ang) * r), (int32_t)(sinf(ang) * r) + 10);
        lv_obj_remove_flag(G.star, LV_OBJ_FLAG_HIDDEN);
        G.shown_at = G.t;
    }
    if (G.shown_at && G.t - G.shown_at > 1200) {   /* too slow */
        G.round++;
        ui_sfx(SFX_POKE);
        if (G.round >= REFLEX_ROUNDS) reflex_end();
        else reflex_arm();
    }
}

static void reflex_star_cb(lv_event_t *e)
{
    (void)e;
    if (G.finished || !G.shown_at) return;
    uint32_t dt = G.t - G.shown_at;
    G.hits++;
    G.total_ms += dt;
    if (!G.best_ms || dt < G.best_ms) G.best_ms = dt;
    ui_sfx(SFX_COIN);
    lv_label_set_text_fmt(G.info, "%u мс", (unsigned)dt);
    G.round++;
    if (G.round >= REFLEX_ROUNDS) reflex_end();
    else reflex_arm();
}

static void reflex_early_cb(lv_event_t *e)
{
    (void)e;
    if (G.finished || G.shown_at || G.kind != 3) return;
    lv_label_set_text(G.info, "Ерте! Күте тұр...");
    ui_sfx(SFX_ERROR);
    G.wait_until = G.t + 900 + hal_random() % 1200;
}

static void reflex_start(void)
{
    G.round = 0;
    G.hits = 0;
    G.total_ms = 0;
    G.best_ms = 0;
    G.t = 0;
    G.finished = false;
    lv_label_set_text(G.info, "Жұлдыз шыққанда бас!");
    reflex_arm();
    G.timer = lv_timer_create(reflex_tick, 20, NULL);
}

void game_reflex_open(void)
{
    lv_obj_t *scr = game_screen("Жылдам саусақ", COL_FUN, 3);
    G.info = ui_label(scr, &font_bota_18, COL_MUTED, "");
    lv_obj_align(G.info, LV_ALIGN_BOTTOM_MID, 0, -60);
    G.star = lv_button_create(scr);
    lv_obj_remove_style_all(G.star);
    lv_obj_set_size(G.star, 96, 96);
    lv_obj_set_style_radius(G.star, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(G.star, COL_FUN, 0);
    lv_obj_set_style_bg_opa(G.star, LV_OPA_20, 0);
    lv_obj_t *s = ui_label(G.star, &font_bota_32, COL_FUN, ICON_STAR);
    lv_obj_center(s);
    lv_obj_add_event_cb(G.star, reflex_star_cb, LV_EVENT_PRESSED, NULL);
    lv_obj_add_flag(scr, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(scr, reflex_early_cb, LV_EVENT_PRESSED, NULL);
    reflex_start();
}

/* ===================================== common ===================================================== */
static void restart_cb(lv_event_t *e)
{
    (void)e;
    if (G.over) {
        lv_obj_delete(G.over);
        G.over = NULL;
    }
    if (pet_can_play(&app()->pet) != PET_OK) {
        ui_toast("Эдит шаршады — демалсын");
        ui_close_sub_screen();
        return;
    }
    if (G.kind == 1) catch_start();
    else if (G.kind == 2) simon_start();
    else if (G.kind == 3) reflex_start();
}
