// SPDX-License-Identifier: MIT
// The way from LVGL to the AMOLED panel.
//
// The BSP gives LVGL draw buffers in PSRAM. The SPI driver cannot send those directly: for every
// flush it allocates a copy in internal DMA RAM, up to 46 KB in one piece. Once Wi-Fi, Bluetooth and
// the voice engine have taken their share there is no such piece. Then the write command has already
// gone out, the pixels never follow and chip select stays low, so the panel takes the next bytes for
// something else: inverted colours, stripes, a picture that no longer changes.
//
// So the buffers are static, in internal DMA RAM: nothing is allocated while drawing and no other
// part of the firmware can take them. If a flush fails all the same, the panel is reset and the
// whole picture is drawn again.
#include "board.h"

#include "bsp/esp-bsp.h"
#include "esp_lcd_panel_ops.h"
#include "esp_log.h"
#include "esp_lv_adapter_display.h"
#include "esp_timer.h"
#include "hal.h"
#include "lvgl.h"

static const char *TAG = "screen";

#define DRAW_ROWS    12      /* even: the CO5300 needs even-aligned rows */
#define DRAW_BYTES   (BSP_LCD_H_RES * 2 * DRAW_ROWS)
#define REPAIR_MS    100
#define REPAIR_GAP_MS 5000   /* a repair takes about 1.4 s; never one after another */

static __attribute__((aligned(64))) uint8_t s_buf[2][DRAW_BYTES];

static esp_lcd_panel_handle_t s_panel;
static volatile bool s_broken;
static uint32_t s_errors;
static int64_t s_repaired_at;

uint32_t screen_errors(void) { return s_errors; }

/* LVGL task. On an error the adapter ends the flush itself. */
static esp_err_t draw(lv_display_t *disp, esp_lcd_panel_handle_t panel, int x1, int y1, int x2, int y2,
                      const void *px, void *ctx)
{
    s_panel = panel;
    const esp_err_t err = esp_lcd_panel_draw_bitmap(panel, x1, y1, x2, y2, px);
    if (err != ESP_OK) {
        s_errors++;
        s_broken = true;
    }
    return err;
}

/* LVGL task, between frames. */
static void repair_cb(lv_timer_t *t)
{
    if (!s_broken) return;
    const int64_t now = esp_timer_get_time() / 1000;
    if (s_repaired_at && now - s_repaired_at < REPAIR_GAP_MS) return;
    ESP_LOGW(TAG, "a flush failed (%u so far), restarting the panel", (unsigned)s_errors);
    const int level = bsp_display_brightness_get();
    s_broken = false;
    esp_err_t err = esp_lcd_panel_reset(s_panel);
    if (err == ESP_OK) err = esp_lcd_panel_init(s_panel);
    if (err == ESP_OK) err = esp_lcd_panel_disp_on_off(s_panel, true);
    if (err != ESP_OK) s_broken = true;   /* try again after the gap */
    bsp_display_brightness_set(level);
    s_repaired_at = esp_timer_get_time() / 1000;
    lv_obj_invalidate(lv_screen_active());
    lv_obj_invalidate(lv_layer_top());
}

void screen_init(lv_display_t *disp)
{
    static const esp_lv_adapter_draw_bitmap_callbacks_t cbs = {.custom_draw_bitmap = draw};
    bsp_display_lock((uint32_t)-1);
    /* the adapter keeps its own PSRAM buffers allocated: 91 KB of 8 MB */
    lv_display_set_buffers(disp, s_buf[0], s_buf[1], DRAW_BYTES, LV_DISPLAY_RENDER_MODE_PARTIAL);
    const esp_err_t err = esp_lv_adapter_set_draw_bitmap_callbacks(disp, &cbs, NULL);
    lv_timer_create(repair_cb, REPAIR_MS, NULL);
    bsp_display_unlock();
    if (err != ESP_OK) ESP_LOGW(TAG, "no draw hook (%s)", esp_err_to_name(err));
}
