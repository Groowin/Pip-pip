// SPDX-License-Identifier: MIT
// app/hal.h on the real board.
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>

#include "board.h"
#include "bsp/esp-bsp.h"
#include "esp_app_desc.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_sleep.h"
#include "driver/gpio.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "hal.h"
#include "nvs.h"
#include "storeq.h"

static const char *TAG = "hal";

#define NVS_NS          "bota"
#define VALID_AFTER     1735689600LL /* 2025-01-01: anything earlier is a clock that was never set */
#define MIN_CLIP        (AUDIO_RATE * 3 / 10)

static int s_utc_offset_min = 300;
static QueueHandle_t s_ai_q;
static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
static int64_t s_jump;

/* written by the sensor task in main.c */
extern volatile float g_tilt_x, g_tilt_y;

/* ---- glue ---------------------------------------------------------------------------------------- */
void board_post_ai(int kind, const char *face, const char *text, const char *heard, const char *action)
{
    if (!s_ai_q) return;
    hal_ai_msg_t *m = heap_caps_calloc(1, sizeof(*m), MALLOC_CAP_SPIRAM);   /* too big for a small stack */
    if (!m) return;
    m->kind = (hal_ai_kind_t)kind;
    snprintf(m->face, sizeof(m->face), "%s", face ? face : "");
    snprintf(m->text, sizeof(m->text), "%s", text ? text : "");
    snprintf(m->heard, sizeof(m->heard), "%s", heard ? heard : "");
    snprintf(m->action, sizeof(m->action), "%s", action ? action : "");
    if (xQueueSend(s_ai_q, m, pdMS_TO_TICKS(100)) != pdTRUE) ESP_LOGW(TAG, "ai queue full");
    heap_caps_free(m);
}

void board_time_stepped(int64_t delta)
{
    portENTER_CRITICAL(&s_mux);
    s_jump += delta;
    portEXIT_CRITICAL(&s_mux);
}

/* ---- time ---------------------------------------------------------------------------------------- */
int64_t hal_clock(void) { return (int64_t)time(NULL); }
uint32_t hal_millis(void) { return (uint32_t)(esp_timer_get_time() / 1000); }
void hal_set_time(int64_t epoch) { net_set_time(epoch); }
bool hal_time_valid(void) { return hal_clock() > VALID_AFTER; }

void hal_local_time(struct tm *out)
{
    time_t t = (time_t)(hal_clock() + (int64_t)s_utc_offset_min * 60);
    gmtime_r(&t, out);
}

void hal_set_utc_offset_min(int minutes) { s_utc_offset_min = minutes; }

int64_t hal_take_time_jump(void)
{
    portENTER_CRITICAL(&s_mux);
    int64_t j = s_jump;
    s_jump = 0;
    portEXIT_CRITICAL(&s_mux);
    return j;
}

/* ---- sound --------------------------------------------------------------------------------------- */
void hal_sfx(sfx_id_t id) { audio_play_sfx(id); }
void hal_set_volume(int percent) { audio_set_volume(percent); }
bool hal_audio_busy(void) { return audio_busy(); }

/* ---- display / power ----------------------------------------------------------------------------- */
void hal_set_brightness(int percent)
{
    if (percent < 0) percent = 0;
    if (percent > 100) percent = 100;
    bsp_display_brightness_set(percent);
}

int  hal_battery_percent(void) { return pmu_battery_percent(); }
bool hal_charging(void) { return pmu_charging(); }
bool hal_usb_power(void) { return pmu_vbus(); }

void hal_tilt(float *x, float *y)
{
    *x = g_tilt_x;
    *y = g_tilt_y;
}

extern volatile bool g_reps_on;
extern volatile uint32_t g_reps;
void hal_reps_enable(bool on) { g_reps_on = on; }
uint32_t hal_reps_count(void) { return g_reps; }

/* ---- background worker --------------------------------------------------------------------------- */
/* The LVGL task never waits for flash or for the network: saves are copied (storeq.h) and written
 * here, and a finished recording is handed to the bridge here. */
static storeq_t s_sq;
static SemaphoreHandle_t s_sq_lock;
static TaskHandle_t s_worker;
static char *s_talk_json;              /* a recording to send (heap), taken by the worker */
static volatile bool s_talk_pending;

static void *psram_alloc(size_t n) { return heap_caps_malloc_prefer(n, 2, MALLOC_CAP_SPIRAM, MALLOC_CAP_INTERNAL); }

bool board_store_now(const char *key, const void *buf, size_t len)
{
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) != ESP_OK) return false;
    esp_err_t err = nvs_set_blob(h, key, buf, len);
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    if (err != ESP_OK) ESP_LOGW(TAG, "save %s: %s", key, esp_err_to_name(err));
    return err == ESP_OK;
}

/* Writes one waiting blob; false when there was none or it failed. */
static bool store_one(void)
{
    char key[SQ_KEY];
    void *copy = NULL;
    size_t len = 0;
    xSemaphoreTake(s_sq_lock, portMAX_DELAY);
    const int i = sq_take(&s_sq);
    if (i >= 0) {
        len = s_sq.slot[i].len;
        memcpy(key, s_sq.slot[i].key, sizeof(key));
        copy = psram_alloc(len);
        if (copy) memcpy(copy, s_sq.slot[i].data, len);
    }
    xSemaphoreGive(s_sq_lock);
    if (i < 0) return false;
    const bool ok = copy && board_store_now(key, copy, len);   /* outside the lock: this is the slow part */
    free(copy);
    if (!ok) {
        xSemaphoreTake(s_sq_lock, portMAX_DELAY);
        sq_failed(&s_sq, i);
        xSemaphoreGive(s_sq_lock);
    }
    return ok;
}

static void send_talk(void)
{
    char *json = s_talk_json;
    s_talk_json = NULL;
    size_t n = 0;
    const int16_t *pcm = audio_rec_stop(&n);
    /* the interrupted reply's stream winds down as soon as the voice stops; give it a moment */
    for (int i = 0; i < 20 && net_busy(); i++) vTaskDelay(pdMS_TO_TICKS(50));
    if (n < MIN_CLIP || !net_talk(pcm, n, json ? json : "{}")) board_post_ai(HAL_AI_ERROR, "", "", "", "");
    free(json);
    s_talk_pending = false;
}

static void worker_task(void *arg)
{
    for (;;) {
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(5000));   /* the timeout retries a failed write */
        if (s_talk_pending) send_talk();
        while (store_one())
            if (s_talk_pending) send_talk();
    }
}

static void worker_start(void)
{
    if (s_sq_lock) return;
    s_ai_q = xQueueCreate(4, sizeof(hal_ai_msg_t));
    s_sq_lock = xSemaphoreCreateMutex();
    sq_init(&s_sq, psram_alloc, free);
    xTaskCreatePinnedToCore(worker_task, "worker", 4096, NULL, 3, &s_worker, 0);
}

/* ---- storage ------------------------------------------------------------------------------------- */
bool hal_store_load(const char *key, void *buf, size_t len)
{
    worker_start();
    xSemaphoreTake(s_sq_lock, portMAX_DELAY);
    const bool cached = sq_get(&s_sq, key, buf, len);
    xSemaphoreGive(s_sq_lock);
    if (cached) return true;
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READONLY, &h) != ESP_OK) return false;
    size_t got = len;
    esp_err_t err = nvs_get_blob(h, key, buf, &got);
    nvs_close(h);
    return err == ESP_OK && got == len;
}

bool hal_store_save(const char *key, const void *buf, size_t len)
{
    worker_start();
    xSemaphoreTake(s_sq_lock, portMAX_DELAY);
    const sq_put_t r = s_worker ? sq_put(&s_sq, key, buf, len) : SQ_FULL;
    xSemaphoreGive(s_sq_lock);
    if (r == SQ_FULL) return board_store_now(key, buf, len);
    if (r == SQ_QUEUED) xTaskNotifyGive(s_worker);
    return true;
}

void hal_store_erase(const char *key)
{
    worker_start();
    xSemaphoreTake(s_sq_lock, portMAX_DELAY);
    sq_drop(&s_sq, key);
    xSemaphoreGive(s_sq_lock);
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) != ESP_OK) return;
    nvs_erase_key(h, key);
    nvs_commit(h);
    nvs_close(h);
}

/* Before a restart or power off: everything still waiting goes to flash now. */
static void store_flush(void)
{
    worker_start();
    while (store_one()) {}
    vTaskDelay(pdMS_TO_TICKS(150));   /* a write the worker had already started */
}

/* ---- network / AI -------------------------------------------------------------------------------- */
hal_net_state_t hal_net_state(void) { return (hal_net_state_t)net_state(); }
const char *hal_net_ip(void) { return net_ip(); }

bool hal_ai_listen_start(bool pre)
{
    if (s_talk_pending) return false;   /* the last question is still being handed over */
    /* talking over the reply is fine: the upload is done and audio_rec_start stops the voice */
    if (net_busy() && !net_streaming()) return false;
    return audio_rec_start(pre);
}

void hal_ai_listen_stop(const char *state_json)
{
    s_talk_json = strdup(state_json ? state_json : "{}");
    s_talk_pending = true;
    if (s_worker) xTaskNotifyGive(s_worker);
}

void hal_ai_listen_cancel(void) { audio_rec_halt(); }

vad_state_t hal_rec_speech(void) { return audio_rec_speech(); }
float hal_mic_level(void) { return audio_mic_level(); }
void hal_wake_enable(bool on, kws_level_t level) { audio_wake_enable(on, level); }
bool hal_name_heard(void) { return audio_name_heard(); }
void hal_name_learn(bool on) { audio_name_learn(on); }
int hal_name_learned(void) { return audio_name_learned(); }
bool hal_name_own(void) { return audio_name_own(); }
void hal_name_forget(void) { audio_name_forget(); }
float hal_name_sure(void) { return audio_name_sure(); }

bool hal_ai_event(const char *event, const char *state_json) { return net_event(event, state_json); }

bool hal_ai_poll(hal_ai_msg_t *msg)
{
    if (!s_ai_q) return false;
    return xQueueReceive(s_ai_q, msg, 0) == pdTRUE;
}

/* ---- misc ---------------------------------------------------------------------------------------- */
uint32_t hal_rand(void) { return esp_random(); }
void hal_restart(void)
{
    store_flush();
    esp_restart();
}

void hal_power_off(void)
{
    bsp_display_brightness_set(0);
    store_flush();
    pmu_power_off();
    vTaskDelay(pdMS_TO_TICKS(800));
    /* still running (no PMU, or USB keeps the rails up): sleep until the BOOT button */
    ESP_LOGW(TAG, "PMU did not cut the power: deep sleep, BOOT wakes");
    esp_sleep_enable_ext0_wakeup(GPIO_NUM_0, 0);
    esp_deep_sleep_start();
}
const char *hal_version(void) { return esp_app_get_description()->version; }
