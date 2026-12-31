// SPDX-License-Identifier: MIT
// Counts repetitions of an exercise from the accelerometer: the device is held in the hand (or tied to
// what moves), and a repetition is a swing away from the starting position and back. Pure C, host-tested.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    float    lp[3], lo[3], hi[3];   /* smoothed acceleration and its recent range, per axis, g */
    int      axis;                  /* the axis that swings the most */
    int      side, home;            /* -1 low end, +1 high end, 0 unknown; home = where it started */
    uint32_t moved_at, counted_at;
    uint32_t count;
    bool     inited, counted;
} reps_t;

void reps_init(reps_t *r);
/* One sample (g) at about 50 Hz; true when it completed a repetition. */
bool reps_feed(reps_t *r, float ax, float ay, float az, uint32_t t_ms);

#ifdef __cplusplus
}
#endif
