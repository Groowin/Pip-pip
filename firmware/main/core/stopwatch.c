// SPDX-License-Identifier: MIT
#include "stopwatch.h"

#include <stdio.h>
#include <string.h>

void sw_reset(stopwatch_t *sw) { memset(sw, 0, sizeof(*sw)); }

void sw_start(stopwatch_t *sw, uint32_t now)
{
    if (sw->running) return;
    sw->running = true;
    sw->start_ms = now;
}

void sw_stop(stopwatch_t *sw, uint32_t now)
{
    if (!sw->running) return;
    sw->acc_ms += now - sw->start_ms;
    sw->running = false;
}

uint32_t sw_elapsed(const stopwatch_t *sw, uint32_t now)
{
    return sw->running ? sw->acc_ms + (now - sw->start_ms) : sw->acc_ms;
}

bool sw_lap(stopwatch_t *sw, uint32_t now)
{
    if (!sw->running || sw->nlaps >= SW_LAPS) return false;
    sw->laps[sw->nlaps++] = sw_elapsed(sw, now);
    return true;
}

uint32_t sw_lap_split(const stopwatch_t *sw, int i)
{
    if (i < 0 || i >= sw->nlaps) return 0;
    return i == 0 ? sw->laps[0] : sw->laps[i] - sw->laps[i - 1];
}

void sw_format(uint32_t ms, char *out, size_t n)
{
    if (!n) return;
    const unsigned s = ms / 1000u;
    if (s >= 3600u)
        snprintf(out, n, "%u:%02u:%02u", s / 3600u, s / 60u % 60u, s % 60u);
    else
        snprintf(out, n, "%02u:%02u.%02u", s / 60u, s % 60u, (unsigned)(ms % 1000u / 10u));
}
