// SPDX-License-Identifier: MIT
#include "motion.h"

#include <math.h>
#include <string.h>

#define JOLT_G            1.0f    /* |a| deviation from 1 g that counts as a jolt */
#define JOLT_GAP_MS       80      /* jolts closer than this are the same jolt */
#define SHAKE_JOLTS       4
#define SHAKE_WINDOW_MS   1200
#define SHAKE_COOLDOWN_MS 2500

#define STILL_ACT         0.06f
#define MOVE_ACT          0.18f
#define STILL_HOLD_MS     1200    /* resting this long counts as put down */
#define PICKUP_REST_MS    1500    /* must have rested this long before a pickup counts */

#define FLIP_Z            -0.7f
#define UNFLIP_Z          0.3f
#define FLIP_HOLD_MS      600

#define TAP_G             0.55f
#define TAP_COOLDOWN_MS   400

#define STEP_HI           1.12f   /* low-passed |a| must rise above this ... */
#define STEP_LO           1.02f   /* ... and fall back below this between steps */
#define STEP_MIN_MS       280
#define STEP_MAX_MS       1600
#define STEP_CONFIRM      4       /* only count after this many regular steps in a row */

void motion_init(motion_t *m)
{
    memset(m, 0, sizeof(*m));
    m->lz = 1.0f;
    m->mag_lp = 1.0f;
    m->still = true;
}

static motion_event_t detect_shake(motion_t *m, uint32_t t, float dev)
{
    if (dev < JOLT_G) return MOTION_NONE;
    if (t - m->last_jolt < JOLT_GAP_MS) return MOTION_NONE;
    m->last_jolt = t;
    if (m->jolt_n < 8) {
        m->jolt_t[m->jolt_n++] = t;
    } else {
        memmove(m->jolt_t, m->jolt_t + 1, 7 * sizeof(uint32_t));
        m->jolt_t[7] = t;
    }
    /* count jolts inside the window */
    int n = 0;
    for (int i = 0; i < m->jolt_n; i++) {
        if (t - m->jolt_t[i] <= SHAKE_WINDOW_MS) n++;
    }
    if (n >= SHAKE_JOLTS && t - m->last_shake > SHAKE_COOLDOWN_MS) {
        m->last_shake = t;
        m->jolt_n = 0;
        return MOTION_SHAKE;
    }
    return MOTION_NONE;
}

static void detect_steps(motion_t *m, uint32_t t, float mag)
{
    m->mag_lp += (mag - m->mag_lp) * 0.35f;
    if (!m->above && m->mag_lp > STEP_HI) {
        m->above = true;
        uint32_t dt = t - m->last_peak;
        if (m->last_peak != 0 && dt >= STEP_MIN_MS && dt <= STEP_MAX_MS) {
            if (m->streak < 255) m->streak++;
            m->pending_steps++;
            if (m->streak >= STEP_CONFIRM) {
                m->steps += m->pending_steps;
                m->pending_steps = 0;
            }
        } else if (m->last_peak == 0 || dt > STEP_MAX_MS) {
            m->streak = 0;
            m->pending_steps = 1;          /* this peak may be the first step of a walk */
        }
        if (m->last_peak == 0 || dt >= STEP_MIN_MS) m->last_peak = t;
    } else if (m->above && m->mag_lp < STEP_LO) {
        m->above = false;
    }
    if (m->last_peak && t - m->last_peak > STEP_MAX_MS) {
        m->streak = 0;
        m->pending_steps = 0;
    }
}

motion_event_t motion_feed(motion_t *m, const motion_sample_t *s)
{
    const uint32_t t = s->t_ms;
    if (!m->inited) {
        m->inited = true;
        m->lx = s->ax;
        m->ly = s->ay;
        m->lz = s->az;
        m->still_since = t;
        m->last_peak = 0;
    }

    float mag = sqrtf(s->ax * s->ax + s->ay * s->ay + s->az * s->az);
    float dev = fabsf(mag - 1.0f);
    float rot = (fabsf(s->gx) + fabsf(s->gy) + fabsf(s->gz)) / 300.0f;

    /* gravity low-pass */
    m->lx += (s->ax - m->lx) * 0.15f;
    m->ly += (s->ay - m->ly) * 0.15f;
    m->lz += (s->az - m->lz) * 0.15f;

    m->activity += ((dev + rot) - m->activity) * 0.2f;

    detect_steps(m, t, mag);

    motion_event_t ev = detect_shake(m, t, dev);
    if (ev != MOTION_NONE) return ev;

    /* flip / unflip */
    if (!m->flipped) {
        if (m->lz < FLIP_Z) {
            if (m->flip_since == 0) m->flip_since = t ? t : 1;
            if (t - m->flip_since >= FLIP_HOLD_MS) {
                m->flipped = true;
                return MOTION_FLIP;
            }
        } else {
            m->flip_since = 0;
        }
    } else if (m->lz > UNFLIP_Z) {
        m->flipped = false;
        m->flip_since = 0;
        return MOTION_UNFLIP;
    }

    /* rest / pickup / put down */
    if (m->activity < STILL_ACT) {
        if (!m->still) {
            m->still = true;
            m->still_since = t;
        }
        if (m->lifted && t - m->still_since >= STILL_HOLD_MS) {
            m->lifted = false;
            return MOTION_PUTDOWN;
        }
    } else if (m->activity > MOVE_ACT) {
        bool rested = m->still && (t - m->still_since >= PICKUP_REST_MS);
        if (m->still) m->moving_since = t;
        m->still = false;
        if (rested && !m->lifted) {
            m->lifted = true;
            return MOTION_PICKUP;
        }
    }

    /* a single sharp knock while resting (not part of a shake) */
    if (m->still && dev > TAP_G && dev < JOLT_G && t - m->last_tap > TAP_COOLDOWN_MS) {
        m->last_tap = t;
        return MOTION_TAP;
    }
    return MOTION_NONE;
}

uint32_t motion_take_steps(motion_t *m)
{
    uint32_t s = m->steps;
    m->steps = 0;
    return s;
}

void motion_tilt(const motion_t *m, float *tx, float *ty)
{
    float x = m->lx, y = m->ly;
    if (x > 1.0f) x = 1.0f;
    if (x < -1.0f) x = -1.0f;
    if (y > 1.0f) y = 1.0f;
    if (y < -1.0f) y = -1.0f;
    *tx = x;
    *ty = y;
}

const char *motion_event_name(motion_event_t e)
{
    switch (e) {
    case MOTION_SHAKE: return "shake";
    case MOTION_PICKUP: return "pickup";
    case MOTION_PUTDOWN: return "putdown";
    case MOTION_FLIP: return "flip";
    case MOTION_UNFLIP: return "unflip";
    case MOTION_TAP: return "tap";
    default: return "none";
    }
}
