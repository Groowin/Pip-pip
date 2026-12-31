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
#include "reps.h"
#include "ble_gb.h"
#include "board.h"
#include "bsp/esp-bsp.h"
#include "driver/gpio.h"
#include "esp_app_desc.h"
#include "esp_log.h"
#include "esp_task_wdt.h"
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
/* The whole app runs in the LVGL task. The adapter's default of 8 KB is not enough: random use in an
 * ESP32-S3 emulator took 8148 bytes of the 8192, without the panel driver, and the board froze or
 * restarted. Settings shows how much was never used. */
#define UI_STACK         (20 * 1024)

typedef enum { EV_MOTION, EV_STEPS, EV_KEY, EV_TALK_START, EV_TALK_STOP } ev_kind_t;
typedef struct {
    ev_kind_t kind;
    uint32_t value;
} board_ev_t;

volatile float g_tilt_x, g_tilt_y;
volatile bool g_reps_on;        /* set by the UI, read by the sensor task */
volatile uint32_t g_reps;
static QueueHandle_t s_events;

static void post(ev_kind_t kind, uint32_t value)
{
    board_ev_t e = {kind, value};
    xQueueSend(s_events, &e, 0);
}

/* ---- sensors task -------------------------------------------------------------------------------- */
static void sensor_task(void *arg)
{
    static motion_t motion;
    static reps_t reps;
    bool reps_was_on = false;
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
                const bool on = g_reps_on;
                if (on && !reps_was_on) reps_init(&reps);
                if (on && reps_feed(&reps, s.ax, s.ay, s.az, now)) g_reps = g_reps + 1;
                reps_was_on = on;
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
    /* a start that hangs restarts the board after 10 s; from the end of app_main on, the UI is watched instead */
    esp_task_wdt_add(NULL);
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

    bsp_display_cfg_t cfg = {
        .lv_adapter_cfg = ESP_LV_ADAPTER_DEFAULT_CONFIG(),
        .rotation = ESP_LV_ADAPTER_ROTATE_0,
        .tear_avoid_mode = ESP_LV_ADAPTER_TEAR_AVOID_MODE_NONE,
        .touch_flags = {.mirror_x = 1, .mirror_y = 1},
    };
    cfg.lv_adapter_cfg.task_stack_size = UI_STACK;
    lv_display_t *disp = bsp_display_start_with_config(&cfg);
    if (!disp) {
        ESP_LOGE(TAG, "display init failed");
        return;
    }
    /* Under the lock: the LVGL task is already drawing, and two tasks that use the panel at once can wait for each
     * other for ever. That left LVGL's empty white screen and a board that never finished starting. */
    bsp_display_lock((uint32_t)-1);
    lv_obj_set_style_bg_color(lv_screen_active(), lv_color_black(), 0);
    bsp_display_brightness_set(0); /* stay dark until the first frame is ready */
    bsp_display_unlock();
    screen_init(disp);
    esp_task_wdt_reset();
    if (touch_take_over() != ESP_OK) ESP_LOGW(TAG, "touch stays on the stock driver");

    /* Bluetooth first: its controller needs large pieces of internal RAM and does not start without them */
    if (ble_gb_init() != ESP_OK) ESP_LOGE(TAG, "Bluetooth unavailable");
    esp_task_wdt_delete(NULL);   /* the voice model may take its time */
    if (audio_init() != ESP_OK) ESP_LOGW(TAG, "audio unavailable");
    esp_task_wdt_add(NULL);
    net_init();
    esp_task_wdt_reset();

    s_events = xQueueCreate(16, sizeof(board_ev_t));
    bsp_display_lock((uint32_t)-1); /* -1: wait forever */
    app_init(); /* builds the UI and sets the saved brightness */
    lv_timer_create(drain_events, 20, NULL);
    health_watch_ui();
    bsp_display_unlock();
    esp_task_wdt_delete(NULL);

    xTaskCreatePinnedToCore(sensor_task, "sensors", 4096, NULL, 5, NULL, 0);
    ESP_LOGI(TAG, "Edith %s up", esp_app_get_description()->version);
}
