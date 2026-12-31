// SPDX-License-Identifier: MIT
#include "kws.h"

#include <math.h>
#include <string.h>

#include "bigvar.h"
#include "kws_model.h"

#define NFFT 512
#define HALF (NFFT / 2)

/* ---- sound -> 40 bands of loudness --------------------------------------------------------------- */
static BIGVAR float s_cos[HALF], s_sin[HALF], s_hann[KWS_WIN];   /* 4 KB of tables, filled once */
static uint16_t s_edge[KWS_MELS + 2];                     /* only to skip bins that a band does not touch */
static float s_mel_hz[KWS_MELS + 2];
static bool s_ready;

static void tables(void)
{
    if (s_ready) return;
    for (int i = 0; i < HALF; i++) {
        s_cos[i] = cosf(2 * (float)M_PI * (float)i / NFFT);
        s_sin[i] = sinf(2 * (float)M_PI * (float)i / NFFT);
    }
    for (int i = 0; i < KWS_WIN; i++) s_hann[i] = 0.5f - 0.5f * cosf(2 * (float)M_PI * (float)i / KWS_WIN);
    const float lo = 1127 * logf(1 + 80.0f / 700), hi = 1127 * logf(1 + 7600.0f / 700);
    for (int i = 0; i < KWS_MELS + 2; i++) {
        s_mel_hz[i] = 700 * (expf((lo + (hi - lo) * (float)i / (KWS_MELS + 1)) / 1127) - 1);
        s_edge[i] = (uint16_t)(s_mel_hz[i] * NFFT / KWS_RATE);
    }
    s_ready = true;
}

/* The power spectrum of a real signal: a complex FFT of half the length, then split. */
static void power(float *x, float *p)
{
    float *re = x, *im = x + 1;   /* interleaved */
    for (unsigned i = 1, j = 0; i < HALF; i++) {
        unsigned bit = HALF >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) {
            const float a = re[2 * i], b = im[2 * i];
            re[2 * i] = re[2 * j];
            im[2 * i] = im[2 * j];
            re[2 * j] = a;
            im[2 * j] = b;
        }
    }
    for (unsigned len = 2; len <= HALF; len <<= 1) {
        const unsigned half = len / 2, step = NFFT / len;
        for (unsigned k = 0; k < half; k++) {
            const float c = s_cos[k * step], s = -s_sin[k * step];
            for (unsigned i = k; i < HALF; i += len) {
                float *u = x + 2 * i, *v = x + 2 * (i + half);
                const float tr = v[0] * c - v[1] * s, ti = v[0] * s + v[1] * c;
                v[0] = u[0] - tr;
                v[1] = u[1] - ti;
                u[0] += tr;
                u[1] += ti;
            }
        }
    }
    for (unsigned k = 0; k <= HALF; k++) {
        const float *a = x + 2 * (k & (HALF - 1)), *b = x + 2 * ((HALF - k) & (HALF - 1));
        const float er = (a[0] + b[0]) / 2, ei = (a[1] - b[1]) / 2, or = (a[1] + b[1]) / 2, oi = (b[0] - a[0]) / 2;
        const float c = k == HALF ? -1 : s_cos[k], s = k == HALF ? 0 : -s_sin[k];
        const float r = er + or * c - oi * s, i = ei + or * s + oi * c;
        p[k] = (r * r + i * i) / NFFT;
    }
}

static int16_t fit(float v)
{
    return (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : lrintf(v));
}

static void bands(const int16_t *pcm, int16_t *out)
{
    static BIGVAR float x[NFFT], p[HALF + 1];   /* one listener at a time: the audio task */
    for (int i = 0; i < KWS_WIN; i++) x[i] = (float)pcm[i] * s_hann[i];
    memset(x + KWS_WIN, 0, sizeof(float) * (NFFT - KWS_WIN));
    power(x, p);
    for (int m = 0; m < KWS_MELS; m++) {
        const float a = s_mel_hz[m], b = s_mel_hz[m + 1], c = s_mel_hz[m + 2];
        float e = 0;
        for (int k = s_edge[m]; k <= s_edge[m + 2] + 1 && k <= HALF; k++) {
            const float hz = (float)k * KWS_RATE / NFFT, up = (hz - a) / (b - a), down = (c - hz) / (c - b);
            const float w = up < down ? up : down;
            if (w > 0) e += w * p[k];
        }
        out[m] = fit((logf(e + 1e3f) - 12.0f) * 0.25f * KWS_IN_Q);
    }
}

/* ---- the network --------------------------------------------------------------------------------- */
static int32_t dot(const int8_t *w, const int16_t *x, int n)
{
    int32_t s = 0;
    for (int i = 0; i < n; i++) s += (int32_t)w[i] * x[i];
    return s;
}

static float network(kws_t *k)
{
    const uint32_t f = k->frame;
    int16_t *cur = k->act[0][f % KWS_KEEP];
    for (int c = 0; c < KWS_CH; c++) {
        float v = KWS_C0_B[c];
        for (int t = 0; t < 5; t++)   /* t = 0 is the oldest */
            v += (float)dot(KWS_C0_W[c][t], k->mel[(f + 1 + (uint32_t)t) % 5], KWS_MELS) * KWS_C0_S[c];
        cur[c] = fit(v > 0 ? v * KWS_ACT_Q[0] : 0);
    }
    float out[KWS_CH];
    for (int b = 0; b < KWS_BLOCKS; b++) {
        cur = k->act[b][f % KWS_KEEP];
        int16_t mid[KWS_CH];
        for (int c = 0; c < KWS_CH; c++) {
            int32_t s = 0;
            for (uint32_t t = 0; t < 9; t++)
                s += (int32_t)KWS_DW_W[b][c][t] * k->act[b][(f + KWS_KEEP - (8 - t) * KWS_DIL[b]) % KWS_KEEP][c];
            mid[c] = fit((float)s * KWS_DW_S[b][c]);
        }
        for (int c = 0; c < KWS_CH; c++) {
            const float v = (float)dot(KWS_PW_W[b][c], mid, KWS_CH) * KWS_PW_S[b][c] + KWS_PW_B[b][c];
            out[c] = (float)cur[c] / KWS_ACT_Q[b] + (v > 0 ? v : 0);
        }
        if (b + 1 < KWS_BLOCKS) {
            int16_t *next = k->act[b + 1][f % KWS_KEEP];
            for (int c = 0; c < KWS_CH; c++) next[c] = fit(out[c] * KWS_ACT_Q[b + 1]);
        }
    }
    float z = KWS_OUT_B;
    for (int c = 0; c < KWS_CH; c++) z += out[c] * KWS_OUT_W[c];
    memcpy(k->seen[f % 3], out, sizeof(out));
    return z;
}

uint32_t kws_model_id(void)
{
    uint32_t h = 2166136261u;
    const uint8_t *b = (const uint8_t *)KWS_OUT_W;
    for (size_t i = 0; i < sizeof(KWS_OUT_W); i++) h = (h ^ b[i]) * 16777619u;
    return h | 1;
}

void kws_reset(kws_t *k)
{
    const kws_voice_t own = k->own;
    memset(k, 0, sizeof(*k));
    k->own = own;
    k->warm = 25;
    tables();
}

static float score(const kws_t *k) { return (k->score[0] + k->score[1] + k->score[2]) / 3; }

/* What the network sees in the last three frames, scaled to length 1. */
static void picture(const kws_t *k, float v[KWS_CH])
{
    float len = 1e-9f;
    for (int c = 0; c < KWS_CH; c++) {
        v[c] = k->seen[0][c] + k->seen[1][c] + k->seen[2][c];
        len += v[c] * v[c];
    }
    len = 1 / sqrtf(len);
    for (int c = 0; c < KWS_CH; c++) v[c] *= len;
}

static float likeness(const float *a, const float *b)
{
    float s = 0;
    for (int c = 0; c < KWS_CH; c++) s += a[c] * b[c];
    return s;
}

#define WEAK       (-6.0f)   /* below this the network saw nothing like the name; in between the owner's voice decides */

/* The network alone, or a weaker answer of it in the voice it knows. */
static bool said(const kws_t *k, kws_level_t level)
{
    static const float ALIKE[] = { 0.93f, 0.90f, 0.87f };
    const float z = score(k);
    if (z >= KWS_LIMIT[level]) return true;
    if (z < WEAK || k->own.model != kws_model_id()) return false;
    float v[KWS_CH];
    picture(k, v);
    return likeness(v, k->own.v) >= ALIKE[level];
}

bool kws_feed(kws_t *k, const int16_t pcm[KWS_HOP], kws_level_t level)
{
    memmove(k->pcm, k->pcm + KWS_HOP, sizeof(int16_t) * (KWS_WIN - KWS_HOP));
    memcpy(k->pcm + KWS_WIN - KWS_HOP, pcm, sizeof(int16_t) * KWS_HOP);
    k->frame++;
    bands(k->pcm, k->mel[k->frame % 5]);
    k->score[k->frame % 3] = network(k);
    if (k->warm) {
        k->warm--;
        return false;
    }
    if (k->rest) {
        k->rest--;
        return false;
    }
    if (!said(k, level)) return false;
    k->rest = 50;
    return true;
}

float kws_sure(const kws_t *k)
{
    return 1 / (1 + expf(-score(k)));
}

#define LESSON_QUIET 20          /* frames after the surest moment: the word is over */
int kws_lesson(const kws_t *k, kws_lesson_t *l, kws_voice_t *out)
{
    if (l->n >= KWS_LESSONS || k->warm) return l->n;
    const float z = score(k);
    if (z > WEAK && (l->since == 0 || z > l->best)) {
        l->best = z;
        l->since = 1;
        picture(k, l->best_v);
        return l->n;
    }
    if (l->since == 0 || ++l->since < LESSON_QUIET) return l->n;
    l->since = 0;
    /* something else that was said in between looks different from the others */
    float mean[KWS_CH] = { 0 };
    for (int i = 0; i < l->n; i++)
        for (int c = 0; c < KWS_CH; c++) mean[c] += l->take[i][c] / (float)l->n;
    if (l->n && likeness(mean, l->best_v) < 0.6f) {
        if (++l->refused < 2) return l->n;
        l->n = 0;                /* twice: the first one was the odd one */
    }
    l->refused = 0;
    memcpy(l->take[l->n++], l->best_v, sizeof(l->best_v));
    if (l->n < KWS_LESSONS) return l->n;
    float len = 1e-9f;
    memset(out, 0, sizeof(*out));
    for (int c = 0; c < KWS_CH; c++) {
        for (int i = 0; i < KWS_LESSONS; i++) out->v[c] += l->take[i][c];
        len += out->v[c] * out->v[c];
    }
    for (int c = 0; c < KWS_CH; c++) out->v[c] /= sqrtf(len);
    out->model = kws_model_id();
    return l->n;
}
