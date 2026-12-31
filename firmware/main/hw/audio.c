// SPDX-License-Identifier: MIT
// One audio task owns the I2S bus: it plays synthesized sound effects, streams the bridge's voice
// reply and records push-to-talk clips. Both codecs run at 16 kHz, 16 bit, 2 slots (as Waveshare's
// examples do); we write the mono signal to both slots and average the two microphones.
// When nothing plays or records and the app allows it, the microphone feeds the offline "Edith"
// phrase recogniser (wake.c).
#include "board.h"

#include <math.h>
#include <string.h>

#include "bsp/esp-bsp.h"
#include "esp_codec_dev.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/stream_buffer.h"
#include "freertos/task.h"
#include "wake.h"

static const char *TAG = "audio";

#define FRAMES        256                         /* per write: 16 ms */
#define VOICE_BUF     (AUDIO_RATE * 2 * 3)        /* 3 s of mono PCM */
#define REC_SAMPLES   (AUDIO_RATE * AUDIO_REC_MAX_S)
#define MIC_GAIN_DB   27.0f

static esp_codec_dev_handle_t s_spk, s_mic;
static TaskHandle_t s_task;
static StreamBufferHandle_t s_voice;
static sfx_player_t s_player;

static volatile int  s_pending_sfx = -1;
static volatile bool s_sfx_on;
static volatile bool s_voice_on, s_voice_ending;
static volatile bool s_rec_req, s_recording;
static volatile TickType_t s_rec_at;   /* start recording after this tick (lets the beep play) */
static volatile float s_level;
static int16_t *s_rec;
static volatile size_t s_rec_n;
static volatile int s_volume = 70;
static volatile bool s_volume_new;   /* the audio task writes it to the codec (I2C can wait 100 ms) */
static bool s_wake_ok;                 /* model loaded */
static volatile bool s_wake_on;
static volatile int s_voice_id = -1;   /* last phrase heard, -1 when none */
static int16_t *s_wake_buf;            /* one MultiNet chunk of mono samples */
static int s_wake_n;

static void wake(void)
{
    if (s_task) xTaskNotifyGive(s_task);
}

static void write_mono(const int16_t *mono, size_t n)
{
    static int16_t st[FRAMES * 2];
    while (n) {
        size_t k = n > FRAMES ? FRAMES : n;
        for (size_t i = 0; i < k; i++) st[2 * i] = st[2 * i + 1] = mono[i];
        esp_codec_dev_write(s_spk, st, (int)(k * 4));
        mono += k;
        n -= k;
    }
}

static void record_chunk(void)
{
    static int16_t st[320 * 2]; /* 20 ms stereo */
    if (esp_codec_dev_read(s_mic, st, sizeof(st)) != ESP_CODEC_DEV_OK) {
        vTaskDelay(pdMS_TO_TICKS(5));
        return;
    }
    double acc = 0;
    size_t n = s_rec_n;
    for (int i = 0; i < 320; i++) {
        int32_t m = ((int32_t)st[2 * i] + st[2 * i + 1]) / 2;
        acc += (double)m * m;
        if (n < REC_SAMPLES) s_rec[n++] = (int16_t)m;
    }
    __atomic_thread_fence(__ATOMIC_RELEASE);   /* audio_rec_peek() reads it on the other core */
    s_rec_n = n;
    float lvl = sqrtf((float)(acc / 320)) / 5000.0f;
    if (lvl > 1) lvl = 1;
    s_level = s_level * 0.6f + lvl * 0.4f;
    if (s_rec_n >= REC_SAMPLES) s_recording = false; /* full: hal_ai_listen_stop() still sends it */
}

/* 20 ms of microphone into the phrase recogniser. */
static void wake_listen_chunk(void)
{
    static int16_t st[320 * 2];
    if (esp_codec_dev_read(s_mic, st, sizeof(st)) != ESP_CODEC_DEV_OK) {
        vTaskDelay(pdMS_TO_TICKS(5));
        return;
    }
    const int chunk = wake_chunk_samples();
    for (int i = 0; i < 320; i++) {
        s_wake_buf[s_wake_n++] = (int16_t)(((int32_t)st[2 * i] + st[2 * i + 1]) / 2);
        if (s_wake_n == chunk) {
            s_wake_n = 0;
            int id = wake_detect(s_wake_buf);
            if (id >= 0) s_voice_id = id;   /* keeps listening: "Edith" may be followed by a command */
        }
    }
}

static void apply_volume(void);

static void audio_task(void *arg)
{
    static int16_t mono[FRAMES];
    static uint8_t vbuf[FRAMES * 2 + 1];
    size_t carry = 0; /* an odd byte left from the voice stream */

    for (;;) {
        if (s_volume_new) {
            s_volume_new = false;
            apply_volume();
        }
        int id = s_pending_sfx;
        if (id >= 0) {
            s_pending_sfx = -1;
            sfx_start(&s_player, (sfx_id_t)id, AUDIO_RATE);
            s_sfx_on = true;
        }
        if (s_sfx_on) {
            size_t n = sfx_fill(&s_player, mono, FRAMES);
            if (n) write_mono(mono, n);
            else s_sfx_on = false;
            continue;
        }
        if (s_rec_req) {
            /* start after the "listening" beep so it is not in the clip */
            if ((int32_t)(xTaskGetTickCount() - s_rec_at) < 0) {
                vTaskDelay(pdMS_TO_TICKS(10));
                continue;
            }
            s_rec_req = false;
            s_rec_n = 0;
            s_level = 0;
            s_recording = true;
        }
        if (s_recording) {
            record_chunk();
            continue;
        }
        if (s_voice_on) {
            size_t got = xStreamBufferReceive(s_voice, vbuf + carry, sizeof(vbuf) - 1 - carry, pdMS_TO_TICKS(30));
            size_t have = carry + got;
            if (have >= 2) {
                size_t even = have & ~(size_t)1;
                memcpy(mono, vbuf, even);
                write_mono(mono, even / 2);
                carry = have - even;
                if (carry) vbuf[0] = vbuf[even];
            } else {
                carry = have;
                if (!got && s_voice_ending && xStreamBufferIsEmpty(s_voice)) {
                    s_voice_on = false;
                    carry = 0;
                }
            }
            continue;
        }
        if (s_wake_on) {
            wake_listen_chunk();
            continue;
        }
        if (s_wake_n) {   /* stopped mid-chunk: start clean next time */
            s_wake_n = 0;
            wake_reset();
        }
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(500));
    }
}

esp_err_t audio_init(void)
{
    s_spk = bsp_audio_codec_speaker_init();
    s_mic = bsp_audio_codec_microphone_init();
    if (!s_spk || !s_mic) {
        ESP_LOGE(TAG, "codec init failed");
        return ESP_FAIL;
    }
    esp_codec_dev_sample_info_t fs = {
        .sample_rate = AUDIO_RATE,
        .channel = 2,
        .bits_per_sample = 16,
    };
    if (esp_codec_dev_open(s_spk, &fs) != ESP_CODEC_DEV_OK || esp_codec_dev_open(s_mic, &fs) != ESP_CODEC_DEV_OK) {
        ESP_LOGE(TAG, "codec open failed");
        return ESP_FAIL;
    }
    esp_codec_dev_set_in_gain(s_mic, MIC_GAIN_DB);
    audio_set_volume(s_volume);

    s_rec = heap_caps_malloc(REC_SAMPLES * sizeof(int16_t), MALLOC_CAP_SPIRAM);
    s_voice = xStreamBufferCreateWithCaps(VOICE_BUF, 1, MALLOC_CAP_SPIRAM);
    if (!s_rec || !s_voice) return ESP_ERR_NO_MEM;
    if (wake_init() == ESP_OK) {
        s_wake_buf = heap_caps_malloc(wake_chunk_samples() * sizeof(int16_t), MALLOC_CAP_INTERNAL);
        s_wake_ok = s_wake_buf != NULL;
    }
    /* MultiNet needs a bigger stack than the player alone */
    if (xTaskCreatePinnedToCore(audio_task, "audio", 12 * 1024, NULL, 6, &s_task, 1) != pdPASS) return ESP_ERR_NO_MEM;
    ESP_LOGI(TAG, "ready");
    return ESP_OK;
}

static void apply_volume(void)
{
    const int percent = s_volume;
    /* the codec's 0..100 scale is logarithmic-ish; keep the top 40 % for a usable range */
    esp_codec_dev_set_out_mute(s_spk, percent == 0);
    if (percent) esp_codec_dev_set_out_vol(s_spk, 40 + percent * 0.6f);
}

void audio_set_volume(int percent)
{
    if (percent < 0) percent = 0;
    if (percent > 100) percent = 100;
    s_volume = percent;
    s_volume_new = true;
    wake();
}

void audio_play_sfx(sfx_id_t id)
{
    if (!s_task || s_volume == 0 || s_recording) return;
    s_pending_sfx = (int)id;
    wake();
}

void audio_voice_begin(void)
{
    if (!s_voice) return;
    xStreamBufferReset(s_voice);
    s_voice_ending = false;
    s_voice_on = true;
    wake();
}

size_t audio_voice_push(const uint8_t *pcm, size_t len, uint32_t timeout_ms)
{
    if (!s_voice || !s_voice_on) return 0;
    size_t sent = 0;
    TickType_t until = xTaskGetTickCount() + pdMS_TO_TICKS(timeout_ms);
    while (sent < len && s_voice_on) {
        TickType_t now = xTaskGetTickCount();
        if ((int32_t)(until - now) <= 0) break;
        sent += xStreamBufferSend(s_voice, pcm + sent, len - sent, until - now);
    }
    return sent;
}

void audio_voice_end(void)
{
    s_voice_ending = true;
    wake();
}

void audio_voice_abort(void)
{
    s_voice_on = false;
    s_voice_ending = false;
    wake();
}

bool audio_busy(void)
{
    return s_sfx_on || s_pending_sfx >= 0 || s_voice_on;
}

bool audio_rec_start(void)
{
    if (!s_task || !s_rec) return false;
    s_voice_on = false; /* the owner talks over Bota: stop the reply */
    s_rec_n = 0;
    s_rec_at = xTaskGetTickCount() + pdMS_TO_TICKS(60);
    s_rec_req = true;
    wake();
    return true;
}

const int16_t *audio_rec_stop(size_t *samples)
{
    s_rec_req = false;
    s_recording = false;
    /* the task may be inside record_chunk(); one chunk is 20 ms */
    vTaskDelay(pdMS_TO_TICKS(30));
    *samples = s_rec_n;
    s_level = 0;
    return s_rec;
}

const int16_t *audio_rec_peek(size_t *samples)
{
    *samples = s_rec_n;
    __atomic_thread_fence(__ATOMIC_ACQUIRE);
    return s_rec;
}

void audio_rec_halt(void)
{
    s_rec_req = false;
    s_recording = false;
    s_level = 0;
}

float audio_mic_level(void) { return s_level; }

void audio_wake_enable(bool on)
{
    s_wake_on = on && s_wake_ok;
    wake();
}

int audio_voice_heard(void)
{
    return __atomic_exchange_n(&s_voice_id, -1, __ATOMIC_ACQ_REL);
}
