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
uint32_t g_sim_flush_ms;   /* time that passes in one flush */

static void flush_cb(lv_display_t *d, const lv_area_t *a, uint8_t *px)
{
    int32_t w = lv_area_get_width(a);
    for (int32_t y = a->y1; y <= a->y2; y++) {
        memcpy(&s_fb[y * W + a->x1], px + (size_t)(y - a->y1) * w * 2, (size_t)w * 2);
    }
    if (g_sim_flush_ms) {
        lv_tick_inc(g_sim_flush_ms);
        sim_advance(g_sim_flush_ms);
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

void sim_press(int32_t x, int32_t y, bool down)
{
    s_tx = x;
    s_ty = y;
    s_pressed = down;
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

/* The same on a slow device: frame_ms passes between two rounds of the UI task. */
void sim_frames(uint32_t ms, uint32_t frame_ms)
{
    for (uint32_t t = 0; t < ms; t += frame_ms) {
        lv_tick_inc(frame_ms);
        sim_advance(frame_ms);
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

/* Pixels that would look different if everything were drawn again now: leftovers of something that moved. */
uint32_t sim_stale(void)
{
    static uint16_t was[W * H];
    lv_refr_now(NULL);
    memcpy(was, s_fb, sizeof(was));
    lv_obj_invalidate(lv_screen_active());
    lv_refr_now(NULL);
    uint32_t n = 0;
    for (int i = 0; i < W * H; i++) {
        const int a = was[i], b = s_fb[i];     /* one step is rounding: it depends on where a strip begins */
        n += abs((a >> 11) - (b >> 11)) > 1 || abs((a >> 5 & 63) - (b >> 5 & 63)) > 2 || abs((a & 31) - (b & 31)) > 1;
    }
    return n;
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
void scene_robot(void);
void scene_app(void);
int scene_regress(void);
void scene_perf(void);
int scene_monkey(uint32_t seed, uint32_t steps);

int main(int argc, char **argv)
{
    if (argc > 1) s_out = argv[1];
    mkdir(s_out, 0755);
    const char *scene = argc > 2 ? argv[2] : "all";
    static const char *const KNOWN[] = { "all", "faces", "robot", "app", "regress", "perf", "monkey" };
    bool known = false;
    for (size_t i = 0; i < sizeof(KNOWN) / sizeof(KNOWN[0]); i++) known |= !strcmp(scene, KNOWN[i]);
    if (!known) {
        fprintf(stderr, "unknown scene: %s\n", scene);
        return 2;
    }

    lv_init();
    lv_display_t *d = lv_display_create(W, H);
    lv_display_set_color_format(d, LV_COLOR_FORMAT_RGB565);
    /* perf: the device's two 16-row buffers, so the per-frame work matches */
    const bool perf = !strcmp(scene, "perf");
    lv_display_set_buffers(d, s_draw_buf, perf ? s_draw_buf + W * 2 * 16 : NULL,
                           perf ? W * 2 * 16 : sizeof(s_draw_buf), LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(d, flush_cb);
    s_indev = lv_indev_create();
    lv_indev_set_type(s_indev, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(s_indev, read_cb);

    if (!strcmp(scene, "faces") || !strcmp(scene, "all")) scene_faces();
    if (!strcmp(scene, "robot") || !strcmp(scene, "all")) scene_robot();
    if (!strcmp(scene, "app") || !strcmp(scene, "all")) scene_app();
    if (!strcmp(scene, "regress")) return scene_regress();
    if (!strcmp(scene, "monkey"))
        return scene_monkey(argc > 3 ? (uint32_t)atoi(argv[3]) : 1, argc > 4 ? (uint32_t)atoi(argv[4]) : 2000);
    if (perf) scene_perf();
    return 0;
}

/* ---- scenes ---- */
static lv_obj_t *face_alone(lv_obj_t **scr)
{
    *scr = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(*scr, lv_color_black(), 0);
    lv_screen_load(*scr);
    lv_obj_t *face = face_create(*scr, 340);
    lv_obj_center(face);
    return face;
}

/* Every expression, then what she does while she looks something up. */
void scene_faces(void)
{
    lv_obj_t *scr, *face = face_alone(&scr);
    char name[64];
    for (int i = 0; i < PET_FACE_COUNT; i++) {
        face_react(face, (pet_face_t)i, 5000);
        sim_run(1100);
        snprintf(name, sizeof(name), "face_%02d_%s", i, pet_face_name((pet_face_t)i));
        sim_shot(name);
    }
    sim_run(5000);
    face_set_mode(face, FACE_THINKING);
    for (int i = 0; i < 28; i++) {
        sim_run(480);
        snprintf(name, sizeof(name), "think_%02d", i);
        sim_shot(name);
    }
    lv_obj_delete(scr);
}

/* The characters: the colour of the eyes. */
void scene_robot(void)
{
    lv_obj_t *scr, *face = face_alone(&scr);
    char name[64];
    for (int sp = 0; sp < PET_SP_COUNT; sp++) {
        const face_look_t look = { .species = (pet_species_t)sp };
        face_set_look(face, &look);
        sim_run(900);
        snprintf(name, sizeof(name), "robot_%s", pet_species_id((pet_species_t)sp));
        sim_shot(name);
    }
    lv_obj_delete(scr);
}

__attribute__((weak)) void scene_app(void) {}
