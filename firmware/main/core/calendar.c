// SPDX-License-Identifier: MIT
#include "calendar.h"

#include <stdio.h>
#include <string.h>

/* floor division for possibly negative values */
static int64_t fdiv(int64_t a, int64_t b) { return a / b - ((a % b != 0) && ((a < 0) != (b < 0))); }

int32_t cal_days_from_civil(int y, int m, int d)
{
    /* Howard Hinnant's days_from_civil */
    y -= m <= 2;
    const int era = (int)fdiv(y, 400);
    const int yoe = y - era * 400;
    const int doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return (int32_t)(era * 146097 + doe - 719468);
}

void cal_civil_from_days(int32_t z, int *y, int *m, int *d)
{
    int64_t zz = (int64_t)z + 719468;
    const int64_t era = fdiv(zz, 146097);
    const int64_t doe = zz - era * 146097;
    const int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const int64_t mp = (5 * doy + 2) / 153;
    *d = (int)(doy - (153 * mp + 2) / 5 + 1);
    *m = (int)(mp < 10 ? mp + 3 : mp - 9);
    *y = (int)(yoe + era * 400 + (*m <= 2));
}

int cal_weekday(int32_t day) { return (int)(((int64_t)day % 7 + 7 + 3) % 7); }

int cal_month_len(int y, int m)
{
    static const int len[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    if (m < 1 || m > 12) return 0;
    if (m == 2 && ((y % 4 == 0 && y % 100 != 0) || y % 400 == 0)) return 29;
    return len[m - 1];
}

int32_t cal_local_day(int64_t epoch, int utc_off_min) { return (int32_t)fdiv(epoch + utc_off_min * 60LL, 86400); }

int32_t cal_event_day(const cal_event_t *e, int utc_off_min)
{
    return e->all_day ? cal_local_day(e->ts, 0) : cal_local_day(e->ts, utc_off_min);
}

static void copy_title(char *dst, const char *src)
{
    snprintf(dst, CAL_TITLE, "%s", src ? src : "");
    size_t n = strlen(dst);
    if (n == CAL_TITLE - 1) {   /* may have cut a character: drop the partial tail */
        size_t i = n;
        while (i > 0 && ((unsigned char)dst[i - 1] & 0xC0) == 0x80) i--;   /* continuation bytes */
        if (i > 0) {
            unsigned char lead = (unsigned char)dst[i - 1];
            size_t want = lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3 : lead >= 0xC0 ? 2 : 1;
            if (n - (i - 1) < want) dst[i - 1] = 0;
        }
    }
}

void cal_init(cal_store_t *c)
{
    memset(c, 0, sizeof(*c));
    c->version = CAL_VERSION;
}

bool cal_valid(cal_store_t *c)
{
    if (c->version != CAL_VERSION || c->n < 0 || c->n > CAL_MAX) return false;
    for (int i = 0; i < c->n; i++) c->ev[i].title[CAL_TITLE - 1] = 0;
    return true;
}

bool cal_put(cal_store_t *c, int64_t id, int64_t ts, int32_t dur_s, bool all_day, const char *title)
{
    int slot = -1;
    for (int i = 0; i < c->n; i++)
        if (c->ev[i].id == id) slot = i;
    if (slot < 0 && c->n < CAL_MAX) {
        slot = c->n++;
        memset(&c->ev[slot], 0, sizeof(c->ev[slot]));
    } else if (slot < 0) {   /* full: the furthest one gives way to a sooner one */
        slot = 0;
        for (int i = 1; i < c->n; i++)
            if (c->ev[i].ts > c->ev[slot].ts) slot = i;
        if (c->ev[slot].ts <= ts) return false;
        memset(&c->ev[slot], 0, sizeof(c->ev[slot]));
    }
    cal_event_t *e = &c->ev[slot];
    if (e->id != id || e->ts != ts) e->reminded = false;
    e->id = id;
    e->ts = ts;
    e->dur_s = dur_s < 0 ? 0 : dur_s;
    e->all_day = all_day;
    copy_title(e->title, title);
    return true;
}

bool cal_del(cal_store_t *c, int64_t id)
{
    for (int i = 0; i < c->n; i++) {
        if (c->ev[i].id != id) continue;
        c->ev[i] = c->ev[--c->n];
        return true;
    }
    return false;
}

int cal_prune(cal_store_t *c, int64_t now)
{
    int removed = 0;
    for (int i = 0; i < c->n;) {
        const cal_event_t *e = &c->ev[i];
        if (e->ts + e->dur_s + 86400 <= now) {
            c->ev[i] = c->ev[--c->n];
            removed++;
        } else {
            i++;
        }
    }
    return removed;
}

int cal_ids(const cal_store_t *c, int64_t *out, int max)
{
    int n = 0;
    for (int i = 0; i < c->n && n < max; i++) out[n++] = c->ev[i].id;
    return n;
}

static bool before(const cal_event_t *a, const cal_event_t *b)
{
    if (a->all_day != b->all_day) return a->all_day;
    return a->ts < b->ts || (a->ts == b->ts && a->id < b->id);
}

int cal_on_day(const cal_store_t *c, int32_t day, int utc_off_min, const cal_event_t **out, int max)
{
    const cal_event_t *all[CAL_MAX];
    int n = 0;
    for (int i = 0; i < c->n; i++)
        if (cal_event_day(&c->ev[i], utc_off_min) == day) all[n++] = &c->ev[i];
    for (int i = 1; i < n; i++) {   /* insertion sort: at most CAL_MAX */
        const cal_event_t *k = all[i];
        int j = i - 1;
        while (j >= 0 && before(k, all[j])) {
            all[j + 1] = all[j];
            j--;
        }
        all[j + 1] = k;
    }
    if (n > max) n = max;
    for (int i = 0; i < n; i++) out[i] = all[i];
    return n;
}

uint32_t cal_month_mask(const cal_store_t *c, int year, int month, int utc_off_min)
{
    const int32_t first = cal_days_from_civil(year, month, 1);
    const int len = cal_month_len(year, month);
    uint32_t mask = 0;
    for (int i = 0; i < c->n; i++) {
        const int32_t d = cal_event_day(&c->ev[i], utc_off_min) - first;
        if (d >= 0 && d < len) mask |= 1u << d;
    }
    return mask;
}

const cal_event_t *cal_due(cal_store_t *c, int64_t now, int lead_s)
{
    cal_event_t *best = NULL;
    for (int i = 0; i < c->n; i++) {
        cal_event_t *e = &c->ev[i];
        if (e->all_day || e->reminded || e->ts < now || e->ts - now > lead_s) continue;
        if (!best || e->ts < best->ts) best = e;
    }
    if (best) best->reminded = true;
    return best;
}
