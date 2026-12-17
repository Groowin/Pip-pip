// SPDX-License-Identifier: MIT
// Gesture and step detection from the QMI8658 accelerometer + gyroscope. Pure C (host-testable).
// Feed samples at ~50 Hz with motion_feed(); it returns at most one event per sample.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    MOTION_NONE = 0,
    MOTION_SHAKE,       /* several hard jolts within a second */
    MOTION_PICKUP,      /* was resting still, now lifted */
    MOTION_PUTDOWN,     /* was moving, now resting still again */
    MOTION_FLIP,        /* turned screen-down */
    MOTION_UNFLIP,      /* back screen-up */
    MOTION_TAP,         /* a single sharp knock on the case */
} motion_event_t;

typedef struct {
    float ax, ay, az;   /* g */
    float gx, gy, gz;   /* deg/s */
    uint32_t t_ms;
} motion_sample_t;

typedef struct {
    /* filtered gravity direction (for tilt games) */
    float lx, ly, lz;
    /* smoothed "activity": deviation of |a| from 1 g plus rotation */
    float activity;
    bool  still;
    uint32_t still_since;
    uint32_t moving_since;
    bool  lifted;           /* picked up and not put down yet */
    bool  flipped;
    uint32_t flip_since;
    /* shake */
    uint32_t jolt_t[8];
    uint8_t  jolt_n;
    uint32_t last_shake;
    uint32_t last_tap;
    uint32_t last_jolt;
    /* steps */
    float    mag_lp;
    bool     above;
    uint32_t last_peak;
    uint8_t  streak;        /* regular steps in a row */
    uint32_t steps;         /* confirmed steps since init */
    uint32_t pending_steps; /* steps in the current streak not yet confirmed */
    bool     inited;
} motion_t;

void motion_init(motion_t *m);
motion_event_t motion_feed(motion_t *m, const motion_sample_t *s);

/* Confirmed steps since the last call (and resets the counter). */
uint32_t motion_take_steps(motion_t *m);

/* Tilt for games: -1..1 on x and y, from the filtered gravity vector. */
void motion_tilt(const motion_t *m, float *tx, float *ty);

const char *motion_event_name(motion_event_t e);

#ifdef __cplusplus
}
#endif
