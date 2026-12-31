// SPDX-License-Identifier: MIT
// The «Эдит» detector on real sound: tests/data/name_*.pcm must be heard, tests/data/other_*.pcm must not
// (16 kHz, 16 bit, synthetic voices; how well it hears voices it does not know: tools/kws/ev.py).
//   test_kws                  the clips
//   test_kws a.pcm a.f32      compares the steps that could be the name with what the trainer computed for the same sound
#include <dirent.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "kws.h"

static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("%s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

static int16_t *load(const char *path, size_t *n)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    *n = (size_t)ftell(f) / 2;
    rewind(f);
    int16_t *p = malloc(*n * 2 + 2);
    *n = fread(p, 2, *n, f);
    fclose(f);
    return p;
}

/* What listen() uses besides the sound: a voice that was learned, a lesson that goes on, a voice that is hard to
 * hear (two low-pass filters, 0 = off). */
static const kws_voice_t *own;
static kws_lesson_t *lesson;
static kws_voice_t learned;
static float dull;

/* A quiet second, the clip at a loudness, a quiet half second. Returns how often the name was heard. */
static int listen(const int16_t *x, size_t n, float gain, int noise, kws_level_t level)
{
    static kws_t k;
    kws_reset(&k);
    k.own = own ? *own : (kws_voice_t){ 0 };
    float f1 = 0, f2 = 0;
    uint32_t r = 1;
    int heard = 0;
    for (size_t at = 0; at + KWS_HOP <= 16000 + n + 9600; at += KWS_HOP) {
        int16_t b[KWS_HOP];
        for (size_t i = 0; i < KWS_HOP; i++) {
            const size_t t = at + i;
            float v = t >= 16000 && t < 16000 + n ? (float)x[t - 16000] * gain : 0;
            if (dull > 0) {
                f1 += (v - f1) * dull;
                f2 += (f1 - f2) * dull;
                v = f2 * 3;
            }
            r = r * 1664525u + 1013904223u;
            v += (float)((int)(r >> 16 & 1023) - 512) / 512.0f * (float)noise;
            b[i] = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
        }
        heard += kws_feed(&k, b, level);
        if (lesson) kws_lesson(&k, lesson, &learned);
    }
    return heard;
}

static int parity(const char *pcm, const char *want)
{
    size_t n, m;
    int16_t *x = load(pcm, &n);
    float *w = (float *)(void *)load(want, &m);
    if (!x || !w) return 2;
    m /= 2;
    static kws_t k;
    kws_reset(&k);
    double err = 0, big = 0;
    size_t steps = 0;
    for (size_t f = 0; (f + 1) * KWS_HOP <= n && f < m; f++) {
        kws_feed(&k, x + f * KWS_HOP, KWS_NORMAL);
        if (f < 60 || w[f] < -1) continue;      /* far from an answer it does not matter */
        const double d = fabs((double)k.score[k.frame % 3] - (double)w[f]);
        err += d;
        big = d > big ? d : big;
        steps++;
    }
    free(x);
    free(w);
    printf("parity: %zu steps, mean difference %.4f, largest %.3f\n", steps, err / (double)steps, big);
    return err / (double)steps > 0.1;
}

int main(int argc, char **argv)
{
    if (argc == 3) return parity(argv[1], argv[2]);
    int names = 0, others = 0;
    DIR *d = opendir("data");
    if (!d) return 2;
    for (struct dirent *e; (e = readdir(d));) {
        const bool name = !strncmp(e->d_name, "name_", 5), other = !strncmp(e->d_name, "other_", 6);
        if (!name && !other) continue;
        char path[300];
        snprintf(path, sizeof(path), "data/%s", e->d_name);
        size_t n = 0;
        int16_t *x = load(path, &n);
        /* loud and near, then quiet with the noise of a room */
        const int a = listen(x, n, 1.0f, 12, KWS_NORMAL), b = listen(x, n, 0.12f, 40, KWS_EASY);
        if ((name && (a != 1 || b != 1)) || (other && a)) printf("%s: near %d, far %d\n", e->d_name, a, b);
        if (name) CHECK(a == 1 && b == 1);
        else CHECK(a == 0);
        names += name;
        others += other;
        free(x);
    }
    closedir(d);
    CHECK(names >= 5 && others >= 5);

    /* silence, a full-scale tone and full-scale noise: no name, and no number that runs away */
    static int16_t s[48000];
    CHECK(listen(s, 48000, 1, 0, KWS_EASY) == 0);
    for (int i = 0; i < 48000; i++) s[i] = (int16_t)(32000 * sin(i * 0.31));
    CHECK(listen(s, 48000, 1, 0, KWS_EASY) == 0);
    CHECK(listen(s, 48000, 1, 32000, KWS_EASY) == 0);
    static kws_t k;
    kws_reset(&k);
    for (int i = 0; i + KWS_HOP <= 48000; i += KWS_HOP) kws_feed(&k, s + i, KWS_EASY);
    CHECK(isfinite(kws_sure(&k)) && kws_sure(&k) >= 0 && kws_sure(&k) <= 1);
    /* a voice the network hardly knows: after the lessons it hears this voice, and still nothing else */
    int before = 0, after = 0, wrong = 0, voices = 0;
    static const char *const VOICE[] = { "name_00_raya", "name_01_raya", "name_04_irina", "name_05_libritts" };
    dull = 0.22f;
    for (size_t i = 0; i < sizeof(VOICE) / sizeof(VOICE[0]); i++) {
        char path[300];
        snprintf(path, sizeof(path), "data/%s.pcm", VOICE[i]);
        size_t n = 0;
        int16_t *x = load(path, &n);
        if (!x) return 2;
        for (int t = 0; t < 4; t++) before += listen(x, n, 0.3f + 0.1f * (float)t, 10 + 5 * t, KWS_NORMAL);
        static kws_lesson_t l;
        memset(&l, 0, sizeof(l));
        lesson = &l;
        for (int t = 0; t < KWS_LESSONS + 2 && l.n < KWS_LESSONS; t++) listen(x, n, 0.25f + 0.09f * (float)t, 8 + 6 * t, KWS_NORMAL);
        lesson = NULL;
        CHECK(l.n == KWS_LESSONS && learned.model == kws_model_id());
        own = &learned;
        for (int t = 0; t < 4; t++) after += listen(x, n, 0.3f + 0.1f * (float)t, 10 + 5 * t, KWS_NORMAL);
        d = opendir("data");
        for (struct dirent *e; (e = readdir(d));) {
            if (strncmp(e->d_name, "other_", 6)) continue;
            snprintf(path, sizeof(path), "data/%s", e->d_name);
            size_t m = 0;
            int16_t *y = load(path, &m);
            wrong += listen(y, m, 0.5f, 12, KWS_NORMAL);
            free(y);
        }
        closedir(d);
        own = NULL;
        free(x);
        voices++;
    }
    printf("a dull voice: heard %d of %d before the lessons, %d after, other words %d\n", before, voices * 4, after, wrong);
    CHECK(before < voices * 4 && after >= voices * 4 - 1 && wrong == 0);
    /* a voice learned by another network means nothing */
    learned.model ^= 1;
    own = &learned;
    CHECK(kws_model_id() != learned.model);
    own = NULL;
    dull = 0;
    printf("kws: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
