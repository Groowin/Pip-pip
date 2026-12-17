// SPDX-License-Identifier: MIT
// Renders screenshots of Bota's UI on a 466 x 466 virtual AMOLED. Usage: bota_sim <out_dir> [scene]
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "face.h"
#include "hal_sim.h"
#include "lvgl.h"

#define W 466
#define H 466

static uint16_t s_fb[W * H];
static uint8_t s_draw_buf[W * H * 2] __attribute__((aligned(64)));
static const char *s_out = "out";
static lv_indev_t *s_indev;
static int32_t s_tx, s_ty;
static bool s_pressed;

static void flush_cb(lv_display_t *d, const lv_area_t *a, uint8_t *px)
{
    int32_t w = lv_area_get_width(a);
    for (int32_t y = a->y1; y <= a->y2; y++) {
        memcpy(&s_fb[y * W + a->x1], px + (size_t)(y - a->y1) * w * 2, (size_t)w * 2);
    }
    lv_display_flush_ready(d);
}

static void read_cb(lv_indev_t *in, lv_indev_data_t *data)
{
    (void)in;
    data->point.x = s_tx;
    data->point.y = s_ty;
    data->state = s_pressed ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

/* Run the UI for ms of simulated time. */
void sim_run(uint32_t ms)
{
    for (uint32_t t = 0; t < ms; t += 5) {
        lv_tick_inc(5);
        sim_advance(5);
        lv_timer_handler();
    }
}

void sim_touch(int32_t x, int32_t y, uint32_t hold_ms)
{
    s_tx = x;
    s_ty = y;
    s_pressed = true;
    sim_run(hold_ms < 40 ? 40 : hold_ms);
    s_pressed = false;
    sim_run(60);
}

void sim_swipe(int32_t x0, int32_t y0, int32_t x1, int32_t y1)
{
    s_pressed = true;
    for (int i = 0; i <= 12; i++) {
        s_tx = x0 + (x1 - x0) * i / 12;
        s_ty = y0 + (y1 - y0) * i / 12;
        sim_run(15);
    }
    s_pressed = false;
    sim_run(600);
}

/* Screenshot as binary PPM; tools/sim_to_png.py turns these into round PNGs. */
void sim_shot(const char *name)
{
    lv_refr_now(NULL);
    char path[512];
    snprintf(path, sizeof(path), "%s/%s.ppm", s_out, name);
    FILE *f = fopen(path, "wb");
    if (!f) {
        perror(path);
        return;
    }
    fprintf(f, "P6\n%d %d\n255\n", W, H);
    for (int i = 0; i < W * H; i++) {
        uint16_t c = s_fb[i];
        uint8_t rgb[3] = { (uint8_t)(((c >> 11) & 0x1F) * 255 / 31), (uint8_t)(((c >> 5) & 0x3F) * 255 / 63),
                           (uint8_t)((c & 0x1F) * 255 / 31) };
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
    printf("shot %s\n", path);
}

void scene_faces(void);
void scene_species(void);
void scene_app(void);
int scene_regress(void);

int main(int argc, char **argv)
{
    if (argc > 1) s_out = argv[1];
    mkdir(s_out, 0755);
    const char *scene = argc > 2 ? argv[2] : "all";

    lv_init();
    lv_display_t *d = lv_display_create(W, H);
    lv_display_set_color_format(d, LV_COLOR_FORMAT_RGB565);
    lv_display_set_buffers(d, s_draw_buf, NULL, sizeof(s_draw_buf), LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(d, flush_cb);
    s_indev = lv_indev_create();
    lv_indev_set_type(s_indev, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(s_indev, read_cb);

    if (!strcmp(scene, "faces") || !strcmp(scene, "all")) scene_faces();
    if (!strcmp(scene, "species") || !strcmp(scene, "all")) scene_species();
    if (!strcmp(scene, "app") || !strcmp(scene, "all")) scene_app();
    if (!strcmp(scene, "regress")) return scene_regress();
    return 0;
}

/* ---- scenes ---- */
void scene_faces(void)
{
    lv_obj_t *scr = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(scr, lv_color_black(), 0);
    lv_screen_load(scr);
    lv_obj_t *face = face_create(scr, 340);
    lv_obj_center(face);

    face_look_t look = { PET_STAGE_ADULT, PET_FORM_CLASSIC, PET_FACE_IDLE, 0, false, 0 };
    for (int i = 0; i < PET_FACE_COUNT; i++) {
        look.rest = (pet_face_t)i;
        look.poop = (i == PET_FACE_SAD) ? 2 : 0;
        face_set_look(face, &look);
        sim_run(1100);
        char name[64];
        snprintf(name, sizeof(name), "face_%02d_%s", i, pet_face_name((pet_face_t)i));
        sim_shot(name);
    }
    look.rest = PET_FACE_HAPPY;
    look.form = PET_FORM_STAR;
    face_set_look(face, &look);
    sim_run(600);
    sim_shot("form_star");
    look.form = PET_FORM_RASCAL;
    look.rest = PET_FACE_IDLE;
    face_set_look(face, &look);
    sim_run(600);
    sim_shot("form_rascal");
    look.form = PET_FORM_NONE;
    look.stage = PET_STAGE_BABY;
    face_set_look(face, &look);
    sim_run(600);
    sim_shot("stage_baby");
    look.stage = PET_STAGE_EGG;
    look.hatch = 0.8f;
    face_set_look(face, &look);
    sim_run(600);
    sim_shot("stage_egg");
    lv_obj_delete(scr);
}

/* Every species: baby, everyday adult, star, rascal, legendary, and the egg that leans to it. */
void scene_species(void)
{
    static const char *const ID[PET_SP_COUNT] = { "camel", "foal", "leopard", "eagle", "fox" };
    lv_obj_t *scr = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(scr, lv_color_black(), 0);
    lv_screen_load(scr);
    lv_obj_t *face = face_create(scr, 340);
    lv_obj_center(face);
    for (int sp = 0; sp < PET_SP_COUNT; sp++) {
        struct { pet_stage_t st; pet_form_t fm; pet_face_t ex; bool legend; const char *tag; } v[] = {
            { PET_STAGE_EGG, PET_FORM_NONE, PET_FACE_IDLE, false, "0egg" },
            { PET_STAGE_BABY, PET_FORM_NONE, PET_FACE_HAPPY, false, "1baby" },
            { PET_STAGE_ADULT, PET_FORM_CLASSIC, PET_FACE_IDLE, false, "2classic" },
            { PET_STAGE_ADULT, PET_FORM_STAR, PET_FACE_LOVE, false, "3star" },
            { PET_STAGE_ADULT, PET_FORM_RASCAL, PET_FACE_ANGRY, false, "4rascal" },
            { PET_STAGE_ADULT, PET_FORM_STAR, PET_FACE_HAPPY, true, "5legend" },
        };
        for (size_t i = 0; i < sizeof(v) / sizeof(v[0]); i++) {
            face_look_t look;
            memset(&look, 0, sizeof(look));
            look.stage = v[i].st;
            look.form = v[i].fm;
            look.rest = v[i].ex;
            look.legend = v[i].legend;
            look.species = (pet_species_t)sp;
            look.egg_lean = (pet_species_t)sp;
            look.hatch = 0.5f;
            face_set_look(face, &look);
            sim_run(900);
            char name[64];
            snprintf(name, sizeof(name), "sp_%d%s_%s", sp, ID[sp], v[i].tag);
            sim_shot(name);
        }
    }
    lv_obj_delete(scr);
}

__attribute__((weak)) void scene_app(void) {}
