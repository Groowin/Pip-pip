// SPDX-License-Identifier: MIT
// Stopwatch with laps. Pure C, host-tested. Times are uint32 milliseconds from a monotonic clock;
// differences are wrap-safe.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SW_LAPS 20

typedef struct {
    bool     running;
    uint32_t start_ms;        /* clock value when it was last started */
    uint32_t acc_ms;          /* time counted before the last start */
    uint32_t laps[SW_LAPS];   /* total elapsed at each lap press, oldest first */
    int      nlaps;
} stopwatch_t;

void     sw_reset(stopwatch_t *sw);
void     sw_start(stopwatch_t *sw, uint32_t now);    /* no-op when running */
void     sw_stop(stopwatch_t *sw, uint32_t now);     /* no-op when stopped */
uint32_t sw_elapsed(const stopwatch_t *sw, uint32_t now);
bool     sw_lap(stopwatch_t *sw, uint32_t now);      /* false when stopped or the list is full */
uint32_t sw_lap_split(const stopwatch_t *sw, int i); /* length of lap i (from the previous lap) */
/* "MM:SS.cc" below an hour, "H:MM:SS" from an hour on. */
void     sw_format(uint32_t ms, char *out, size_t n);

#ifdef __cplusplus
}
#endif
