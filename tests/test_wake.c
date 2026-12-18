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
    in = ready(); in.quiet_hours = true;   CHECK(!wake_gate(&in));
    in = ready(); in.touching = true;      CHECK(!wake_gate(&in));   /* the UI gets the CPU while swiping */
    in = ready(); in.screen_on = false;    CHECK(wake_gate(&in));    /* works with the screen off */

    in = ready(); in.battery = 19;                     CHECK(!wake_gate(&in));
    in = ready(); in.battery = 19; in.charging = true; CHECK(wake_gate(&in));
    in = ready(); in.battery = 20;                     CHECK(wake_gate(&in));
    in = ready(); in.battery = -1;                     CHECK(wake_gate(&in));   /* unknown */
    in = ready(); in.battery = 0;                      CHECK(!wake_gate(&in));
}

static void test_vad_silence_only(void)
{
    vad_end_t v;
    vad_end_start(&v, 1000);
    bool stopped = false;
    uint32_t t;
    for (t = 1000; t < 9000; t += 20) {
        if (vad_should_stop(&v, t, false, 900, 8000)) { stopped = true; break; }
    }
    CHECK(!stopped);
    CHECK(vad_should_stop(&v, 9000, false, 900, 8000));   /* exactly max_ms after the start */
}

static void test_vad_speech_then_quiet(void)
{
    vad_end_t v;
    vad_end_start(&v, 0);
    for (uint32_t t = 0; t <= 1000; t += 20) CHECK(!vad_should_stop(&v, t, true, 900, 8000));
    CHECK(!vad_should_stop(&v, 1899, false, 900, 8000));
    CHECK(vad_should_stop(&v, 1900, false, 900, 8000));

    /* quiet, then talking again resets the silence clock */
    vad_end_start(&v, 0);
    CHECK(!vad_should_stop(&v, 100, true, 900, 8000));
    CHECK(!vad_should_stop(&v, 800, false, 900, 8000));
    CHECK(!vad_should_stop(&v, 900, true, 900, 8000));
    CHECK(!vad_should_stop(&v, 1700, false, 900, 8000));
    CHECK(vad_should_stop(&v, 1800, false, 900, 8000));
}

static void test_vad_continuous_speech(void)
{
    vad_end_t v;
    vad_end_start(&v, 500);
    bool stopped = false;
    for (uint32_t t = 500; t < 8500; t += 20)
        if (vad_should_stop(&v, t, true, 900, 8000)) { stopped = true; break; }
    CHECK(!stopped);
    CHECK(vad_should_stop(&v, 8500, true, 900, 8000));
}

static void test_vad_wraparound(void)
{
    vad_end_t v;
    vad_end_start(&v, 0xFFFFFF00u);   /* the millisecond counter wraps after 49 days */
    CHECK(!vad_should_stop(&v, 0xFFFFFF80u, true, 900, 8000));
    CHECK(!vad_should_stop(&v, 0x00000100u, false, 900, 8000));
    CHECK(vad_should_stop(&v, 0x00000400u, false, 900, 8000));
}

int main(void)
{
    test_gate();
    test_vad_silence_only();
    test_vad_speech_then_quiet();
    test_vad_continuous_speech();
    test_vad_wraparound();
    printf("wake: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
