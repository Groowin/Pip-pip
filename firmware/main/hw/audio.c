// SPDX-License-Identifier: MIT
// One audio task owns the I2S bus: it plays synthesized sound effects, streams the bridge's voice
// reply and records push-to-talk clips. Both codecs run at 16 kHz, 16 bit, 2 slots (as Waveshare's
// examples do); we write the mono signal to both slots and average the two microphones.
// When nothing plays or records and the app allows it, the microphone feeds the detector of the name
// (core/kws.c), which also learns how the owner says it.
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
#include "nvs.h"

static const char *TAG = "audio";

#define FRAMES        256                         /* per write: 16 ms */
#define VOICE_BUF     (AUDIO_RATE * 2 * 10)       /* 10 s of mono PCM */
#define VOICE_LEAD    (AUDIO_RATE * 2 * 35 / 100) /* that much is there before it starts: no holes in the words */
#define VOICE_LOST_MS 2500                        /* the sender went away without an end */
#define PRE_SAMPLES   (AUDIO_RATE * 14 / 10)      /* heard before the recording began */
#define REC_SAMPLES   (AUDIO_RATE * AUDIO_REC_MAX_S)
#define MIC_GAIN_DB   30.0f

static esp_codec_dev_handle_t s_spk, s_mic;
static TaskHandle_t s_task;
static StreamBufferHandle_t s_voice;
static sfx_player_t s_player;

static volatile int  s_pending_sfx = -1;
static volatile bool s_sfx_on;
static volatile bool s_voice_on, s_voice_ending;
static bool s_voice_plays;             /* enough has come to begin */
static TickType_t s_voice_last;
static volatile bool s_rec_req, s_recording, s_rec_pre;
static volatile TickType_t s_rec_at;   /* start recording after this tick (lets the beep play) */
static volatile float s_level;
static int16_t *s_rec;
static volatile size_t s_rec_n;
static volatile int s_volume = 70;
static volatile bool s_volume_new;   /* the audio task writes it to the codec (I2C can wait 100 ms) */
static volatile bool s_wake_on;
static volatile kws_level_t s_level_name = KWS_NORMAL;
static volatile bool s_name;           /* the name was heard */
static kws_t *s_kws;
static volatile bool s_learn, s_learn_new, s_own_new;   /* the audio task owns s_kws and takes these up */
static volatile int s_learned;
static volatile float s_sure;          /* the surest of the last second */
static kws_voice_t s_own;              /* how the owner says it: model 0 = not learned */
static int16_t *s_pre;                 /* ring of what the waiting microphone heard */
static size_t s_pre_at, s_pre_n;
static vad_t s_vad;                    /* audio task */
static volatile vad_state_t s_speech;
static volatile float s_room;          /* how loud the quiet here is */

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
    float acc = 0;
    size_t n = s_rec_n;
    for (int i = 0; i < 320; i++) {
        int32_t m = ((int32_t)st[2 * i] + st[2 * i + 1]) / 2;
        acc += (float)m * (float)m;
        if (n < REC_SAMPLES) s_rec[n++] = (int16_t)m;
    }
    __atomic_thread_fence(__ATOMIC_RELEASE);   /* audio_rec_peek() reads it on the other core */
    s_rec_n = n;
    const float rms = sqrtf(acc / 320);
    s_speech = vad_frame(&s_vad, rms);
    s_room = vad_room(&s_vad);
    float lvl = rms / 4000.0f;
    if (lvl > 1) lvl = 1;
    s_level = s_level * 0.6f + lvl * 0.4f;
    if (s_rec_n >= REC_SAMPLES) s_recording = false; /* full: hal_ai_listen_stop() still sends it */
}

/* The last second of the waiting microphone becomes the beginning of the clip. */
static void rec_begin(void)
{
    size_t n = 0;
    if (s_rec_pre && s_pre) {
        n = s_pre_n;
        for (size_t i = 0; i < n; i++) s_rec[i] = s_pre[(s_pre_at + PRE_SAMPLES - n + i) % PRE_SAMPLES];
    }
    s_pre_n = 0;
    __atomic_thread_fence(__ATOMIC_RELEASE);
    s_rec_n = n;
    s_level = 0;
    vad_start(&s_vad, s_room);
    s_speech = VAD_WAIT;
    s_recording = true;
}

/* 20 ms of microphone into the detector of the name. */
static void wake_listen_chunk(void)
{
    static int16_t st[320 * 2], mono[320];
    if (esp_codec_dev_read(s_mic, st, sizeof(st)) != ESP_CODEC_DEV_OK) {
        vTaskDelay(pdMS_TO_TICKS(5));
        return;
    }
    static float acc;
    static int frames;
    for (int i = 0; i < 320; i++) {
        mono[i] = (int16_t)(((int32_t)st[2 * i] + st[2 * i + 1]) / 2);
        acc += (float)mono[i] * (float)mono[i];
        s_pre[s_pre_at] = mono[i];
        s_pre_at = (s_pre_at + 1) % PRE_SAMPLES;
    }
    s_pre_n = s_pre_n + 320 < PRE_SAMPLES ? s_pre_n + 320 : PRE_SAMPLES;
    /* the quiet of the room: falls at once, rises slowly */
    if (++frames == 5) {
        const float rms = sqrtf(acc / (320 * 5));
        s_room = s_room <= 0 || rms < s_room ? rms : s_room + (rms - s_room) * 0.02f;
        frames = 0;
        acc = 0;
    }
    float rms = 0;
    for (int i = 0; i < 320; i++) rms += (float)mono[i] * (float)mono[i];
    rms = sqrtf(rms / 320) / 4000.0f;
    s_level = s_level * 0.6f + (rms > 1 ? 1 : rms) * 0.4f;

    if (s_own_new) {
        s_own_new = false;
        s_kws->own = s_own;
    }
    const bool heard = kws_feed(s_kws, mono, s_level_name);
    const float sure = kws_sure(s_kws);
    s_sure = sure > s_sure ? sure : s_sure * 0.96f;
    static kws_lesson_t lesson;
    if (s_learn_new) {
        s_learn_new = false;
        memset(&lesson, 0, sizeof(lesson));
    }
    if (s_learn && s_learned < KWS_LESSONS) {
        kws_voice_t v;
        s_learned = kws_lesson(s_kws, &lesson, &v);
        if (s_learned < KWS_LESSONS) return;
        s_own = v;
        s_kws->own = v;
        s_name = false;
        return;
    }
    if (heard) s_name = true;
}

static void apply_volume(void);

static void audio_task(void *arg)
{
    static int16_t mono[FRAMES];
    static uint8_t vbuf[FRAMES * 2 + 1];
    size_t carry = 0; /* an odd byte left from the voice stream */
    bool waiting = false;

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
            rec_begin();
        }
        if (s_recording) {
            record_chunk();
            continue;
        }
        if (s_voice_on && !s_voice_plays) {
            const TickType_t t = xTaskGetTickCount();
            if (xStreamBufferBytesAvailable(s_voice) >= VOICE_LEAD || s_voice_ending) {
                s_voice_plays = true;
                s_voice_last = t;
            } else if (t - s_voice_last > pdMS_TO_TICKS(VOICE_LOST_MS)) {
                s_voice_on = false;
            } else {
                vTaskDelay(pdMS_TO_TICKS(10));
            }
            continue;
        }
        if (s_voice_on) {
            size_t got = xStreamBufferReceive(s_voice, vbuf + carry, sizeof(vbuf) - 1 - carry, pdMS_TO_TICKS(30));
            size_t have = carry + got;
            if (got) s_voice_last = xTaskGetTickCount();
            if (have >= 2) {
                size_t even = have & ~(size_t)1;
                memcpy(mono, vbuf, even);
                write_mono(mono, even / 2);
                carry = have - even;
                if (carry) vbuf[0] = vbuf[even];
            } else {
                carry = have;
                if (!got && xStreamBufferIsEmpty(s_voice) &&
                    (s_voice_ending || xTaskGetTickCount() - s_voice_last > pdMS_TO_TICKS(VOICE_LOST_MS))) {
                    s_voice_on = false;
                    carry = 0;
                }
            }
            continue;
        }
        if (s_wake_on) {
            waiting = true;
            wake_listen_chunk();
            continue;
        }
        if (waiting) {
            waiting = false;
            s_pre_n = 0;
            kws_reset(s_kws);
        }
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(500));
    }
}

/* ---- how the owner says «Эдит»: kept in flash ---- */
static void name_load(void)
{
    nvs_handle_t h;
    size_t n = sizeof(s_own);
    if (nvs_open("audio", NVS_READONLY, &h) != ESP_OK) return;
    if (nvs_get_blob(h, "name", &s_own, &n) != ESP_OK || n != sizeof(s_own)) memset(&s_own, 0, sizeof(s_own));
    nvs_close(h);
    s_own_new = true;
}

static void name_save(void)
{
    nvs_handle_t h;
    if (nvs_open("audio", NVS_READWRITE, &h) != ESP_OK) return;
    if (s_own.model) nvs_set_blob(h, "name", &s_own, sizeof(s_own));
    else nvs_erase_key(h, "name");
    nvs_commit(h);
    nvs_close(h);
}

void audio_name_learn(bool on)
{
    if (on) {
        s_learned = 0;
        s_learn_new = true;
        s_sure = 0;
    }
    s_learn = on;
}

int audio_name_learned(void)
{
    static bool saved;
    const int n = s_learned;
    if (n < KWS_LESSONS) saved = false;
    else if (!saved) {              /* the caller's task writes the flash, not the audio task */
        saved = true;
        name_save();
    }
    return n;
}

bool audio_name_own(void) { return s_own.model == kws_model_id(); }

void audio_name_forget(void)
{
    s_own.model = 0;
    s_own_new = true;
    name_save();
}

float audio_name_sure(void) { return s_sure; }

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
    s_pre = heap_caps_malloc(PRE_SAMPLES * sizeof(int16_t), MALLOC_CAP_SPIRAM);
    s_kws = heap_caps_malloc(sizeof(kws_t), MALLOC_CAP_SPIRAM);
    if (!s_rec || !s_voice || !s_pre || !s_kws) return ESP_ERR_NO_MEM;
    kws_reset(s_kws);
    name_load();
    if (xTaskCreatePinnedToCore(audio_task, "audio", 8 * 1024, NULL, 6, &s_task, 1) != pdPASS) return ESP_ERR_NO_MEM;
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
    if (s_recording || s_rec_req) return;   /* the owner is talking */
    xStreamBufferReset(s_voice);
    s_voice_ending = false;
    s_voice_plays = false;
    s_voice_last = xTaskGetTickCount();
    s_voice_on = true;
    wake();
}

size_t audio_voice_push(const uint8_t *pcm, size_t len, uint32_t timeout_ms)
{
    if (!s_voice || !s_voice_on) return 0;
    size_t sent = xStreamBufferSend(s_voice, pcm, len, 0);
    const TickType_t until = xTaskGetTickCount() + pdMS_TO_TICKS(timeout_ms);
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

bool audio_rec_start(bool pre)
{
    if (!s_task || !s_rec) return false;
    s_voice_on = false; /* the owner talks over Bota: stop the reply */
    s_rec_n = 0;
    s_speech = VAD_WAIT;
    s_rec_pre = pre;
    s_rec_at = xTaskGetTickCount() + pdMS_TO_TICKS(pre ? 0 : 60);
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

vad_state_t audio_rec_speech(void) { return s_rec_n >= REC_SAMPLES ? VAD_DONE : s_speech; }

void audio_wake_enable(bool on, kws_level_t level)
{
    if (on && !s_wake_on) s_name = false;
    s_level_name = level;
    if (!on && s_wake_on) s_level = 0;
    s_wake_on = on && s_kws;
    wake();
}

bool audio_name_heard(void)
{
    return __atomic_exchange_n(&s_name, false, __ATOMIC_ACQ_REL);
}
