// SPDX-License-Identifier: MIT
// Wi-Fi station, SNTP (-> RTC) and the HTTP client for the free AI bridge (bridge/server.py).
//
// Protocol (all requests carry X-Pet-Key and X-Pet-State = base64(JSON of the pet's state)):
//   GET  /health                -> 200
//   POST /talk   body: PCM s16le mono 16 kHz (the owner's question)
//   POST /event?name=<event>    body: empty
// Replies to /talk and /event: headers X-Face, X-Line-B64, X-Heard-B64, X-Action and a body of
// PCM s16le mono 16 kHz (Bota's voice, may be empty). The body is streamed straight to the speaker.
#include "board.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>

#include "esp_event.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_netif_sntp.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "hal.h"
#include "mbedtls/base64.h"

#if __has_include("secrets.h")
#include "secrets.h"
#endif
#ifndef BOTA_WIFI_SSID
#define BOTA_WIFI_SSID ""
#define BOTA_WIFI_PASS ""
#define BOTA_BRIDGE_URL ""
#define BOTA_PET_KEY ""
#endif

static const char *TAG = "net";

/* Wi-Fi and bridge settings: written from the web page (NVS key "netcfg"), else secrets.h. s_cfg is
 * what this boot runs with; s_view is what the page sees (a saved change waits for the restart). */
static netcfg_t s_cfg, s_view;
static portMUX_TYPE s_cfg_mux = portMUX_INITIALIZER_UNLOCKED;

static void load_cfg(void)
{
    static bool loaded;
    if (loaded) return;
    loaded = true;
    if (!hal_store_load("netcfg", &s_cfg, sizeof(s_cfg)) || !s_cfg.ssid[0]) {
        memset(&s_cfg, 0, sizeof(s_cfg));
        snprintf(s_cfg.ssid, sizeof(s_cfg.ssid), "%s", BOTA_WIFI_SSID);
        snprintf(s_cfg.pass, sizeof(s_cfg.pass), "%s", BOTA_WIFI_PASS);
        snprintf(s_cfg.bridge, sizeof(s_cfg.bridge), "%s", BOTA_BRIDGE_URL);
        snprintf(s_cfg.key, sizeof(s_cfg.key), "%s", BOTA_PET_KEY);
    }
    s_cfg.ssid[sizeof(s_cfg.ssid) - 1] = 0;
    s_cfg.pass[sizeof(s_cfg.pass) - 1] = 0;
    s_cfg.bridge[sizeof(s_cfg.bridge) - 1] = 0;
    s_cfg.key[sizeof(s_cfg.key) - 1] = 0;
    s_view = s_cfg;
}

void hal_net_get(netcfg_t *out)
{
    load_cfg();
    portENTER_CRITICAL(&s_cfg_mux);
    *out = s_view;
    portEXIT_CRITICAL(&s_cfg_mux);
}

bool hal_net_save(const netcfg_t *cfg)
{
    load_cfg();
    if (!board_store_now("netcfg", cfg, sizeof(*cfg))) return false;   /* the page is told the truth */
    portENTER_CRITICAL(&s_cfg_mux);
    s_view = *cfg;
    portEXIT_CRITICAL(&s_cfg_mux);
    ESP_LOGI(TAG, "Wi-Fi settings saved (used after the restart)");   /* never the values */
    return true;
}

#define HEALTH_EVERY_OK_MS   (120 * 1000)
#define HEALTH_EVERY_BAD_MS  (20 * 1000)
#define HTTP_TIMEOUT_MS      30000
#define STATE_JSON_MAX       900

typedef enum { REQ_TALK, REQ_EVENT } req_kind_t;

typedef struct {
    req_kind_t kind;
    char event[24];
    char *state_b64;          /* heap */
    const int16_t *pcm;       /* REQ_TALK: the recording buffer (owned by audio.c) */
    size_t samples;
} net_req_t;

typedef struct {
    char face[16];
    char line[416];               /* the bridge sends no more: brain.py MAX_LINE_BYTES */
    char heard[HAL_AI_HEARD_MAX];
    char action[DEVCMD_LEN];
} reply_t;

static volatile int s_state = HAL_NET_OFF;
static char s_ip[16] = "";
static QueueHandle_t s_queue;
static TaskHandle_t s_task;
static volatile bool s_busy;
static volatile bool s_streaming;   /* upload done, only playing the reply: the owner may talk over it */
static bool s_sntp_started;
static int s_retry;
static int64_t s_wall_base; /* wall clock minus uptime, to measure SNTP steps */
static esp_timer_handle_t s_reconnect;

int net_state(void) { return s_state; }
const char *net_ip(void) { return s_ip; }

/* ---- time ---------------------------------------------------------------------------------------- */
static int64_t uptime_s(void) { return esp_timer_get_time() / 1000000; }

static void on_time_sync(struct timeval *tv)
{
    const int64_t expected = s_wall_base + uptime_s();
    const int64_t delta = (int64_t)tv->tv_sec - expected;
    s_wall_base = (int64_t)tv->tv_sec - uptime_s();
    extrtc_set(tv->tv_sec);
    ESP_LOGI(TAG, "time synced (step %lld s)", (long long)delta);
    if (delta > 120 || delta < -120) board_time_stepped(delta);
}

void net_set_time(int64_t epoch)
{
    const int64_t delta = epoch - (int64_t)time(NULL);
    struct timeval tv = {.tv_sec = (time_t)epoch};
    settimeofday(&tv, NULL);
    s_wall_base = epoch - uptime_s();
    extrtc_set((time_t)epoch);
    ESP_LOGI(TAG, "time from phone (step %lld s)", (long long)delta);
    if (delta > 120 || delta < -120) board_time_stepped(delta);
}

static void start_sntp(void)
{
    if (s_sntp_started) return;
    s_sntp_started = true;
    s_wall_base = (int64_t)time(NULL) - uptime_s();
    esp_sntp_config_t cfg = ESP_NETIF_SNTP_DEFAULT_CONFIG_MULTIPLE(2, ESP_SNTP_SERVER_LIST("pool.ntp.org", "time.google.com"));
    cfg.sync_cb = on_time_sync;
    esp_netif_sntp_init(&cfg);
}

/* ---- Wi-Fi --------------------------------------------------------------------------------------- */
static void on_wifi(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        esp_wifi_connect();
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        s_state = HAL_NET_CONNECTING;
        s_ip[0] = 0;
        /* back off up to 30 s so a missing router does not burn the battery; never block the
         * event loop, a one-shot timer reconnects */
        int64_t delay_ms = 1000LL << (s_retry < 5 ? s_retry : 5);
        s_retry++;
        if (delay_ms > 30000) delay_ms = 30000;
        esp_timer_stop(s_reconnect);
        esp_timer_start_once(s_reconnect, (uint64_t)delay_ms * 1000);
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *e = data;
        snprintf(s_ip, sizeof(s_ip), IPSTR, IP2STR(&e->ip_info.ip));
        ESP_LOGI(TAG, "got ip %s", s_ip);
        s_retry = 0;
        s_state = HAL_NET_ONLINE;
        start_sntp();
        if (s_task) xTaskNotifyGive(s_task); /* check the bridge now */
    }
}

static void reconnect_cb(void *arg) { esp_wifi_connect(); }

/* ---- HTTP ---------------------------------------------------------------------------------------- */
static void b64_decode_to(const char *in, char *out, size_t cap)
{
    size_t n = 0;
    if (mbedtls_base64_decode((unsigned char *)out, cap - 1, &n, (const unsigned char *)in, strlen(in)) != 0) n = 0;
    out[n] = 0;
}

static esp_err_t on_http(esp_http_client_event_t *e)
{
    reply_t *r = e->user_data;
    if (e->event_id != HTTP_EVENT_ON_HEADER || !r) return ESP_OK;
    const char *k = e->header_key, *v = e->header_value;
    if (!strcasecmp(k, "X-Face")) snprintf(r->face, sizeof(r->face), "%s", v);
    else if (!strcasecmp(k, "X-Action")) snprintf(r->action, sizeof(r->action), "%s", v);
    else if (!strcasecmp(k, "X-Line-B64")) b64_decode_to(v, r->line, sizeof(r->line));
    else if (!strcasecmp(k, "X-Heard-B64")) b64_decode_to(v, r->heard, sizeof(r->heard));
    return ESP_OK;
}

static esp_http_client_handle_t client_for(const char *path, esp_http_client_method_t method, reply_t *r)
{
    char url[192];
    snprintf(url, sizeof(url), "%s%s", s_cfg.bridge, path);
    esp_http_client_config_t cfg = {
        .url = url,
        .method = method,
        .timeout_ms = HTTP_TIMEOUT_MS,
        .event_handler = on_http,
        .user_data = r,
        .buffer_size = 4096,     /* whole reply header block in one read */
        .buffer_size_tx = 2048,  /* X-Pet-State can be ~1 KB */
        .keep_alive_enable = true,
    };
    esp_http_client_handle_t c = esp_http_client_init(&cfg);
    if (c) esp_http_client_set_header(c, "X-Pet-Key", s_cfg.key);
    return c;
}

static bool check_health(void)
{
    if (!s_cfg.bridge[0]) return false;   /* Wi-Fi only: time from SNTP, no AI */
    esp_http_client_handle_t c = client_for("/health", HTTP_METHOD_GET, NULL);
    if (!c) return false;
    esp_http_client_set_timeout_ms(c, 4000);
    bool ok = esp_http_client_perform(c) == ESP_OK && esp_http_client_get_status_code(c) == 200;
    esp_http_client_cleanup(c);
    return ok;
}

/* Sends one request and streams the voice reply into the speaker. */
static void do_request(net_req_t *q)
{
    static reply_t r;   /* ~800 bytes: keep it off the net task stack (only this task uses it) */
    memset(&r, 0, sizeof(r));
    char path[64];
    if (q->kind == REQ_TALK) snprintf(path, sizeof(path), "/talk");
    else snprintf(path, sizeof(path), "/event?name=%s", q->event);

    esp_http_client_handle_t c = client_for(path, HTTP_METHOD_POST, &r);
    if (!c) {
        board_post_ai(HAL_AI_ERROR, "", "", "", "");
        return;
    }
    esp_http_client_set_header(c, "Content-Type", "application/octet-stream");
    esp_http_client_set_header(c, "X-Sample-Rate", "16000");
    esp_http_client_set_header(c, "X-Pet-State", q->state_b64 ? q->state_b64 : "");

    const size_t body = q->kind == REQ_TALK ? q->samples * 2 : 0;
    bool ok = esp_http_client_open(c, (int)body) == ESP_OK;
    const uint8_t *p = (const uint8_t *)q->pcm;
    size_t left = body;
    while (ok && left) {
        int w = esp_http_client_write(c, (const char *)p, left > 4096 ? 4096 : (int)left);
        if (w <= 0) ok = false;
        else {
            p += w;
            left -= (size_t)w;
        }
    }
    if (ok && esp_http_client_fetch_headers(c) < 0) ok = false;
    int status = ok ? esp_http_client_get_status_code(c) : 0;
    if (!ok || status != 200) {
        ESP_LOGW(TAG, "%s failed (status %d)", path, status);
        if (!ok) s_state = s_ip[0] ? HAL_NET_ONLINE : HAL_NET_CONNECTING; /* re-check health later */
        board_post_ai(HAL_AI_ERROR, "", "", "", "");
        esp_http_client_close(c);
        esp_http_client_cleanup(c);
        return;
    }

    /* subtitles appear as the voice starts */
    board_post_ai(HAL_AI_REPLY, r.face, r.line, r.heard, r.action);
    static uint8_t buf[2048];
    bool voice = false;
    s_streaming = true;
    for (;;) {
        int n = esp_http_client_read(c, (char *)buf, sizeof(buf));
        if (n <= 0) break;
        if (!voice) {
            audio_voice_begin();
            voice = true;
        }
        if (audio_voice_push(buf, (size_t)n, 5000) < (size_t)n) break; /* interrupted (owner talks) */
    }
    s_streaming = false;
    if (voice) audio_voice_end();
    esp_http_client_close(c);
    esp_http_client_cleanup(c);
}

static void net_task(void *arg)
{
    uint32_t last_health = 0;
    bool first = true;
    for (;;) {
        net_req_t q;
        if (xQueueReceive(s_queue, &q, pdMS_TO_TICKS(1000)) == pdTRUE) {
            if (s_state == HAL_NET_AI_READY) do_request(&q);
            else board_post_ai(HAL_AI_ERROR, "", "", "", "");
            free(q.state_b64);
            s_busy = false;
            continue;
        }
        if (ulTaskNotifyTake(pdTRUE, 0)) first = true;
        if (s_state < HAL_NET_ONLINE) continue;
        const uint32_t now = (uint32_t)(esp_timer_get_time() / 1000);
        const uint32_t every = s_state == HAL_NET_AI_READY ? HEALTH_EVERY_OK_MS : HEALTH_EVERY_BAD_MS;
        if (first || now - last_health >= every) {
            first = false;
            last_health = now;
            const bool ok = check_health();
            if (s_state >= HAL_NET_ONLINE) s_state = ok ? HAL_NET_AI_READY : HAL_NET_ONLINE;
            ESP_LOGI(TAG, "bridge %s", ok ? "ready" : "unreachable");
        }
    }
}

static bool enqueue(req_kind_t kind, const char *event, const int16_t *pcm, size_t samples, const char *json)
{
    if (!s_queue || s_busy) return false;
    net_req_t q = {.kind = kind, .pcm = pcm, .samples = samples};
    if (event) snprintf(q.event, sizeof(q.event), "%s", event);
    size_t jl = json ? strnlen(json, STATE_JSON_MAX) : 0;
    size_t cap = 4 * ((jl + 2) / 3) + 1, olen = 0;
    q.state_b64 = malloc(cap);
    if (!q.state_b64) return false;
    if (mbedtls_base64_encode((unsigned char *)q.state_b64, cap, &olen, (const unsigned char *)(json ? json : ""), jl) != 0)
        olen = 0;
    q.state_b64[olen] = 0;
    s_busy = true;
    if (xQueueSend(s_queue, &q, 0) != pdTRUE) {
        free(q.state_b64);
        s_busy = false;
        return false;
    }
    return true;
}

bool net_talk(const int16_t *pcm, size_t samples, const char *state_json)
{
    return enqueue(REQ_TALK, NULL, pcm, samples, state_json);
}

bool net_event(const char *event, const char *state_json)
{
    return enqueue(REQ_EVENT, event, NULL, 0, state_json);
}

bool net_busy(void) { return s_busy; }
bool net_streaming(void) { return s_streaming; }

void net_init(void)
{
    load_cfg();
    if (!s_cfg.ssid[0]) {
        ESP_LOGW(TAG, "no Wi-Fi set: offline mode (the web page or tools/gen_secrets.py sets one)");
        return;
    }
    const esp_timer_create_args_t ta = {.callback = reconnect_cb, .name = "wifi_rc"};
    ESP_ERROR_CHECK(esp_timer_create(&ta, &s_reconnect));
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_sta();
    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    esp_err_t err = esp_wifi_init(&init);
    if (err != ESP_OK) {   /* no memory for Wi-Fi: work without it instead of restarting for ever */
        ESP_LOGE(TAG, "no Wi-Fi: %s", esp_err_to_name(err));
        return;
    }
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_wifi, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_wifi, NULL));
    wifi_config_t wc = {0};
    memcpy(wc.sta.ssid, s_cfg.ssid, strnlen(s_cfg.ssid, sizeof(wc.sta.ssid)));
    memcpy(wc.sta.password, s_cfg.pass, strnlen(s_cfg.pass, sizeof(wc.sta.password)));
    wc.sta.threshold.authmode = s_cfg.pass[0] ? WIFI_AUTH_WPA_PSK : WIFI_AUTH_OPEN;
    wc.sta.pmf_cfg.capable = true;
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wc));
    err = esp_wifi_start();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Wi-Fi does not start: %s", esp_err_to_name(err));
        return;
    }
    esp_wifi_set_ps(WIFI_PS_MIN_MODEM);
    s_state = HAL_NET_CONNECTING;

    s_queue = xQueueCreate(1, sizeof(net_req_t));
    xTaskCreatePinnedToCore(net_task, "net", 6144, NULL, 4, &s_task, 0);
}
