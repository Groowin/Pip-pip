// SPDX-License-Identifier: MIT
// Edith: a pocket robot helper for the Waveshare ESP32-S3-Touch-AMOLED-1.75C.
//
// Tasks:
//   LVGL (BSP adapter)  UI, pet logic, all app_* calls; drains board events every 20 ms
//   sensors (50 Hz)     IMU -> gestures + steps, PMU key + battery, BOOT button
//   touch               the touch chip (its own task: a stuck bus cannot stop the screen)
//   worker              saves to flash, hands recordings to the bridge
//   audio               sound effects, voice replies, push-to-talk recording, offline "Edith" phrases
//   net                 Wi-Fi, SNTP, requests to the AI bridge
//   nimble_host         Bluetooth link to the phone (Gadgetbridge)
#include <sys/time.h>

#include "app.h"
#include "ble_gb.h"
#include "board.h"
#include "bsp/esp-bsp.h"
#include "driver/gpio.h"
#include "esp_app_desc.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "lvgl.h"
#include "nvs_flash.h"

static const char *TAG = "bota";

#define BOOT_GPIO        GPIO_NUM_0
#define TALK_HOLD_MS     350   /* hold BOOT this long to talk */
#define SENSOR_PERIOD_MS 20

typedef enum { EV_MOTION, EV_STEPS, EV_KEY, EV_TALK_START, EV_TALK_STOP } ev_kind_t;
typedef struct {
    ev_kind_t kind;
    uint32_t value;
} board_ev_t;

volatile float g_tilt_x, g_tilt_y;
static QueueHandle_t s_events;

/* The BSP gives LVGL two 50-line draw buffers in PSRAM. The QSPI panel DMA then
 * reads PSRAM while the CPU also runs code from PSRAM (XIP), and the SPI FIFO
 * can run dry: the panel shows stripes, shifted pieces and a missing
 * background. Two small buffers in internal DMA RAM avoid that, and the SPI
 * driver no longer copies every flush into a bounce buffer. The PSRAM buffers
 * stay allocated (the adapter still owns them); they are only 91 KB of 8 MB.
 * It is skipped when internal RAM is short: the radios and the voice engine need it more. */
#define DRAW_ROWS        16           /* even: the CO5300 needs even-aligned rows */
#define INTERNAL_RESERVE (96 * 1024)  /* left for Wi-Fi, Bluetooth, MultiNet and task stacks */

static void use_internal_draw_buffers(lv_display_t *disp)
{
    uint32_t stride = lv_draw_buf_width_to_stride(lv_display_get_horizontal_resolution(disp),
                                                  lv_display_get_color_format(disp));
    size_t bytes = (size_t)stride * DRAW_ROWS;
    const uint32_t caps = MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL;
    if (heap_caps_get_free_size(MALLOC_CAP_INTERNAL) < 2 * bytes + INTERNAL_RESERVE) {
        ESP_LOGW(TAG, "internal RAM low, draw buffers stay in PSRAM");
        return;
    }
    void *a = heap_caps_aligned_alloc(LV_DRAW_BUF_ALIGN, bytes, caps);
    void *b = heap_caps_aligned_alloc(LV_DRAW_BUF_ALIGN, bytes, caps);
    if (!a || !b) {
        heap_caps_free(a);
        heap_caps_free(b);
        ESP_LOGW(TAG, "no internal RAM for draw buffers, staying on PSRAM");
        return;
    }
    bsp_display_lock((uint32_t)-1);
    lv_display_set_buffers(disp, a, b, bytes, LV_DISPLAY_RENDER_MODE_PARTIAL);
    bsp_display_unlock();
    ESP_LOGI(TAG, "draw buffers: 2 x %u B internal, %u B internal left", (unsigned)bytes,
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
}

static void post(ev_kind_t kind, uint32_t value)
{
    board_ev_t e = {kind, value};
    xQueueSend(s_events, &e, 0);
}

/* ---- sensors task -------------------------------------------------------------------------------- */
static void sensor_task(void *arg)
{
    static motion_t motion;
    motion_init(&motion);
    const bool imu_ok = imu_init() == ESP_OK;
    uint32_t boot_down_at = 0;
    bool boot_was_down = false, talking = false;
    TickType_t wake = xTaskGetTickCount();
    uint32_t tick = 0;

    for (;;) {
        vTaskDelayUntil(&wake, pdMS_TO_TICKS(SENSOR_PERIOD_MS));
        const uint32_t now = (uint32_t)(esp_timer_get_time() / 1000);
        tick++;

        if (imu_ok) {
            motion_sample_t s;
            if (imu_read(&s)) {
                s.t_ms = now;
                motion_event_t ev = motion_feed(&motion, &s);
                if (ev != MOTION_NONE) post(EV_MOTION, ev);
                float tx, ty;
                motion_tilt(&motion, &tx, &ty);
                g_tilt_x = tx;
                g_tilt_y = ty;
            }
        }

        /* BOOT button: tap = power-key action, hold = push-to-talk */
        const bool down = gpio_get_level(BOOT_GPIO) == 0;
        if (down && !boot_was_down) boot_down_at = now;
        if (down && !talking && now - boot_down_at >= TALK_HOLD_MS) {
            talking = true;
            post(EV_TALK_START, 0);
        }
        if (!down && boot_was_down) {
            if (talking) post(EV_TALK_STOP, 0);
            else if (now - boot_down_at >= 30) post(EV_KEY, 1);
            talking = false;
        }
        boot_was_down = down;

        if (tick % 10 == 0) { /* 5 Hz: PWR key */
            int k = pmu_take_key();
            if (k) post(EV_KEY, (uint32_t)k);
        }
        if (tick % 50 == 0) { /* 1 Hz */
            pmu_poll();
            uint32_t steps = motion_take_steps(&motion);
            if (steps) post(EV_STEPS, steps);
        }
    }
}

/* Runs inside the LVGL task (lock held), so app_* calls are safe here. */
static void drain_events(lv_timer_t *t)
{
    board_ev_t e;
    while (xQueueReceive(s_events, &e, 0) == pdTRUE) {
        switch (e.kind) {
        case EV_MOTION: app_motion((motion_event_t)e.value); break;
        case EV_STEPS: app_steps(e.value); break;
        case EV_KEY: app_power_key(); break; /* short or long: same friendly action */
        case EV_TALK_START: app_listen_start(); break;
        case EV_TALK_STOP: app_listen_stop(); break;
        }
    }
}

/* ---- boot ---------------------------------------------------------------------------------------- */
static void restore_clock(void)
{
    time_t t;
    if (extrtc_init() == ESP_OK && extrtc_get(&t)) {
        struct timeval tv = {.tv_sec = t};
        settimeofday(&tv, NULL);
        ESP_LOGI(TAG, "clock from RTC: %lld", (long long)t);
    } else {
        ESP_LOGW(TAG, "RTC has no time yet; waiting for SNTP");
    }
}

void app_main(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);
    health_init();   /* reset reason, last crash, the USB reader for the web page */

    ESP_ERROR_CHECK(bsp_i2c_init());
    pmu_init();
    restore_clock();

    const gpio_config_t boot = {
        .pin_bit_mask = 1ULL << BOOT_GPIO,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
    };
    gpio_config(&boot);

    lv_display_t *disp = bsp_display_start();
    if (!disp) {
        ESP_LOGE(TAG, "display init failed");
        return;
    }
    bsp_display_brightness_set(0); /* stay dark until the first frame is ready */
    use_internal_draw_buffers(disp);
    if (touch_take_over() != ESP_OK) ESP_LOGW(TAG, "touch stays on the stock driver");

    if (audio_init() != ESP_OK) ESP_LOGW(TAG, "audio unavailable");
    net_init();
    if (ble_gb_init() != ESP_OK) ESP_LOGW(TAG, "Bluetooth unavailable");

    s_events = xQueueCreate(16, sizeof(board_ev_t));
    bsp_display_lock((uint32_t)-1); /* -1: wait forever */
    app_init(); /* builds the UI and sets the saved brightness */
    lv_timer_create(drain_events, 20, NULL);
    health_watch_ui();
    bsp_display_unlock();

    xTaskCreatePinnedToCore(sensor_task, "sensors", 4096, NULL, 5, NULL, 0);
    ESP_LOGI(TAG, "Edith %s up", esp_app_get_description()->version);
}
