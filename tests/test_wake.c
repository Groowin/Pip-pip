// SPDX-License-Identifier: MIT
#include <stdio.h>

#include "wake_gate.h"

static int failures, checks;
#define CHECK(c)                                                       \
    do {                                                               \
        checks++;                                                      \
        if (!(c)) {                                                    \
            fprintf(stderr, "%s:%d: CHECK(%s)\n", __FILE__, __LINE__, #c); \
            failures++;                                                \
        }                                                              \
    } while (0)

static wake_inputs_t ready(void)
{
    wake_inputs_t in = {0};
    in.enabled = true;
    in.screen_on = true;
    in.battery = 80;
    return in;
}

static void test_gate(void)
{
    wake_inputs_t in = ready();
    CHECK(wake_gate(&in));

    in = ready(); in.enabled = false;      CHECK(!wake_gate(&in));
    in = ready(); in.audio_busy = true;    CHECK(!wake_gate(&in));   /* Edith's own voice must not wake it */
    in = ready(); in.recording = true;     CHECK(!wake_gate(&in));
    in = ready(); in.touching = true;      CHECK(!wake_gate(&in));   /* the UI gets the CPU while swiping */
    in = ready(); in.screen_on = false;    CHECK(wake_gate(&in));    /* works with the screen off */

    in = ready(); in.battery = 19;                     CHECK(!wake_gate(&in));
    in = ready(); in.battery = 19; in.charging = true; CHECK(wake_gate(&in));
    in = ready(); in.battery = 20;                     CHECK(wake_gate(&in));
    in = ready(); in.battery = -1;                     CHECK(wake_gate(&in));   /* unknown */
    in = ready(); in.battery = 0;                      CHECK(!wake_gate(&in));
}

/* 20 ms frames of a steady loudness; returns the last state. */
static vad_state_t feed(vad_t *v, float rms, int ms)
{
    vad_state_t s = v->state;
    for (int t = 0; t < ms; t += VAD_FRAME_MS) s = vad_frame(v, rms);
    return s;
}

/* Syllables: loud and quiet by turns. */
static vad_state_t talk(vad_t *v, float rms, int ms)
{
    vad_state_t s = v->state;
    for (int t = 0; t < ms; t += 200) {
        feed(v, rms, 140);
        s = feed(v, rms * 0.3f, 60);
    }
    return s;
}

static void test_vad_waits_for_the_owner(void)
{
    /* the tail of the beep, then a second and a half of thinking, then the question */
    vad_t v;
    vad_start(&v, 0);
    CHECK(feed(&v, 3000, 120) == VAD_WAIT);
    CHECK(feed(&v, 80, 1500) == VAD_WAIT);
    CHECK(talk(&v, 1200, 2000) == VAD_TALK);
    CHECK(feed(&v, 80, 700) == VAD_TALK);         /* a breath between words */
    CHECK(talk(&v, 1200, 600) == VAD_TALK);
    CHECK(feed(&v, 80, 1300) == VAD_DONE);
    CHECK(feed(&v, 3000, 200) == VAD_DONE);        /* over is over */
}

static void test_vad_nobody_talks(void)
{
    vad_t v;
    vad_start(&v, 0);
    CHECK(feed(&v, 90, VAD_WAIT_MS - 100) == VAD_WAIT);
    CHECK(feed(&v, 90, 200) == VAD_NOTHING);
    /* a click is not speech */
    vad_start(&v, 0);
    feed(&v, 90, 1000);
    feed(&v, 8000, 40);
    CHECK(feed(&v, 90, 2000) == VAD_WAIT);
}

static void test_vad_quiet_and_noisy_rooms(void)
{
    vad_t v;
    /* a soft voice far away */
    vad_start(&v, 0);
    feed(&v, 40, 600);
    CHECK(talk(&v, 320, 1200) == VAD_TALK);
    CHECK(feed(&v, 40, 1300) == VAD_DONE);
    /* a loud fan: it is not speech, and the end of the speech over it is still heard */
    vad_start(&v, 0);
    CHECK(feed(&v, 900, 2500) == VAD_WAIT || v.state == VAD_TALK);
    vad_start(&v, 900);                             /* the noise was known before */
    CHECK(feed(&v, 900, 1500) == VAD_WAIT);
    CHECK(talk(&v, 5000, 1600) == VAD_TALK);
    CHECK(feed(&v, 900, 1400) == VAD_DONE);
}

/* Talking from the very first moment, evenly, in a room never heard before: better sent than lost. */
static void test_vad_never_loses_speech(void)
{
    vad_t v;
    vad_start(&v, 0);
    vad_state_t s = VAD_WAIT;
    for (int t = 0; t < 6500 && s < VAD_DONE; t += 200) {
        feed(&v, 1500, 140);
        s = feed(&v, 800, 60);
    }
    CHECK(s == VAD_DONE);
}

static void test_vad_longest(void)
{
    vad_t v;
    vad_start(&v, 0);
    int ms = 0;
    while (talk(&v, 2000, 200) != VAD_DONE && ms < 60000) ms += 200;
    CHECK(ms >= VAD_MAX_MS - 400 && ms <= VAD_MAX_MS);
}

int main(void)
{
    test_gate();
    test_vad_waits_for_the_owner();
    test_vad_nobody_talks();
    test_vad_quiet_and_noisy_rooms();
    test_vad_never_loses_speech();
    test_vad_longest();
    printf("wake: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
