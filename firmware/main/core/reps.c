// SPDX-License-Identifier: MIT
#include "reps.h"

#include <string.h>

#define SMOOTH     0.18f     /* passes a repetition, flattens steps and tremor */
#define FORGET     0.0025f   /* the range shrinks to what is happening now in about 8 s */
#define MIN_RANGE  0.40f     /* g: less is a hand that is not quite still */
#define MIN_GAP_MS 700u      /* nobody repeats an exercise faster */
#define MIN_HALF_MS 300u     /* there or back quicker than this is walking or shaking */
#define IDLE_MS    7000u     /* no swing for this long: the next one starts afresh */

void reps_init(reps_t *r) { memset(r, 0, sizeof(*r)); }

static void restart(reps_t *r, uint32_t t)
{
    memcpy(r->lo, r->lp, sizeof(r->lo));
    memcpy(r->hi, r->lp, sizeof(r->hi));
    r->side = r->home = 0;
    r->moved_at = t;
}

bool reps_feed(reps_t *r, float ax, float ay, float az, uint32_t t)
{
    const float a[3] = { ax, ay, az };
    if (!r->inited) {
        r->inited = true;
        memcpy(r->lp, a, sizeof(r->lp));
        restart(r, t);
    }
    int widest = r->axis;
    for (int i = 0; i < 3; i++) {
        r->lp[i] += (a[i] - r->lp[i]) * SMOOTH;
        r->lo[i] += (r->lp[i] - r->lo[i]) * FORGET;
        r->hi[i] += (r->lp[i] - r->hi[i]) * FORGET;
        if (r->lp[i] < r->lo[i]) r->lo[i] = r->lp[i];
        if (r->lp[i] > r->hi[i]) r->hi[i] = r->lp[i];
        if (r->hi[i] - r->lo[i] > (r->hi[widest] - r->lo[widest]) * 1.3f) widest = i;
    }
    if (widest != r->axis) {
        /* another axis tells the movement better; a side already known there keeps its meaning */
        const float mid = (r->lo[widest] + r->hi[widest]) / 2;
        const bool at_home = r->side == r->home;
        r->axis = widest;
        if (r->home) {
            r->side = r->lp[widest] > mid ? 1 : -1;
            r->home = at_home ? r->side : -r->side;
        }
    }
    if (t - r->moved_at > IDLE_MS) restart(r, t);

    const float range = r->hi[r->axis] - r->lo[r->axis];
    if (range < MIN_RANGE) return false;
    const float u = (r->lp[r->axis] - r->lo[r->axis]) / range;
    const int side = u > 0.68f ? 1 : u < 0.32f ? -1 : 0;
    if (!side || side == r->side) return false;
    if (!r->home) r->home = -side;            /* it left the other end: that is the starting position */
    const bool quick = t - r->moved_at < MIN_HALF_MS;
    r->side = side;
    r->moved_at = t;
    if (quick || side != r->home || (r->counted && t - r->counted_at < MIN_GAP_MS)) return false;
    r->counted = true;
    r->counted_at = t;
    r->count++;
    return true;
}
