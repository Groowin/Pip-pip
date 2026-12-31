// SPDX-License-Identifier: MIT
#include "ui_slide.h"

#include "src/misc/cache/instance/lv_image_cache.h"
#include "ui.h"

static lv_draw_buf_t *s_pic;           /* made once and kept: 434 KB that are always there when needed */
static lv_obj_t *s_img;
static slide_side_t s_side;
static int32_t s_away, s_from, s_to;
static void (*s_done)(void);

bool slide_take(lv_obj_t *scr)
{
    if (!s_pic) s_pic = lv_draw_buf_create(UI_W, UI_H, LV_COLOR_FORMAT_RGB565, LV_STRIDE_AUTO);
    if (!s_pic) return false;
    lv_image_cache_drop(s_pic);
    return lv_snapshot_take_to_draw_buf(scr, LV_COLOR_FORMAT_RGB565, s_pic) == LV_RESULT_OK;
}

static void place(int32_t away, lv_area_t *a)
{
    const int32_t x = s_side == SLIDE_RIGHT ? away : s_side == SLIDE_LEFT ? -away : 0;
    const int32_t y = s_side == SLIDE_BOTTOM ? away : s_side == SLIDE_TOP ? -away : 0;
    *a = (lv_area_t){ x, y, x + UI_W - 1, y + UI_H - 1 };
}

/* What was under the picture and is not any more is a strip of its own: joined with the picture, the screen
 * below would be drawn in full for every step. */
static void go(int32_t away)
{
    away = LV_CLAMP(0, away, UI_W) & ~1;       /* the panel takes even columns and rows */
    if (away == s_away) return;
    lv_obj_t *under = lv_obj_get_parent(s_img);
    lv_display_t *d = lv_obj_get_display(s_img);
    lv_area_t was, is;
    place(s_away, &was);
    place(away, &is);
    lv_display_enable_invalidation(d, false);
    lv_obj_set_pos(s_img, is.x1, is.y1);
    lv_obj_update_layout(s_img);
    lv_display_enable_invalidation(d, true);
    if (away > s_away) {
        if (s_side == SLIDE_RIGHT) was.x2 = is.x1 - 1;
        else if (s_side == SLIDE_LEFT) was.x1 = is.x2 + 1;
        else if (s_side == SLIDE_BOTTOM) was.y2 = is.y1 - 1;
        else was.y1 = is.y2 + 1;
        lv_obj_invalidate_area(under, &was);
    }
    lv_obj_invalidate_area(under, &is);
    s_away = away;
}

void slide_put(lv_obj_t *over, slide_side_t side, int32_t away)
{
    if (!s_img) {
        s_side = side;
        s_away = UI_W;
        lv_area_t a;
        place(s_away, &a);
        s_img = lv_image_create(over);
        lv_image_set_src(s_img, s_pic);
        lv_obj_remove_flag(s_img, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_flag(s_img, LV_OBJ_FLAG_IGNORE_LAYOUT | LV_OBJ_FLAG_FLOATING);
        lv_obj_set_pos(s_img, a.x1, a.y1);
    }
    go(away);
}

static void end(void)
{
    lv_obj_t *img = s_img;
    void (*const done)(void) = s_done;
    s_img = NULL;
    s_done = NULL;
    if (done) done();                 /* first: the screen below may be another one now */
    if (img) lv_obj_delete(img);
}

static void step_cb(void *var, int32_t t)
{
    (void)var;
    const int32_t r = 1024 - t;       /* fast at first, then it settles: 1 - (1 - t)^3 */
    go(s_to + (int32_t)((int64_t)(s_from - s_to) * r * r * r >> 30));
}

static void end_cb(lv_anim_t *a)
{
    (void)a;
    end();
}

void slide_run(bool in, uint32_t ms, void (*done)(void))
{
    if (!s_img) return;
    s_from = s_away;
    s_to = in ? 0 : UI_W;
    s_done = done;
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, &s_img);
    lv_anim_set_exec_cb(&a, step_cb);
    lv_anim_set_values(&a, 0, 1024);
    lv_anim_set_duration(&a, ms);
    lv_anim_set_completed_cb(&a, end_cb);
    lv_anim_start(&a);
}

bool slide_busy(void) { return s_img != NULL; }

void slide_finish(void)
{
    if (!s_img) return;
    lv_anim_delete(&s_img, step_cb);
    end();
}
