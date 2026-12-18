// SPDX-License-Identifier: MIT
#include <stdio.h>
#include <string.h>

#include "calendar.h"

static int failures, checks;
#define CHECK(c)                                                       \
    do {                                                               \
        checks++;                                                      \
        if (!(c)) {                                                    \
            fprintf(stderr, "%s:%d: CHECK(%s)\n", __FILE__, __LINE__, #c); \
            failures++;                                                \
        }                                                              \
    } while (0)

#define KZ (5 * 60)   /* UTC+5 */

static void test_civil(void)
{
    CHECK(cal_days_from_civil(1970, 1, 1) == 0);
    CHECK(cal_days_from_civil(2026, 12, 18) == 20805);
    CHECK(cal_days_from_civil(2000, 3, 1) - cal_days_from_civil(2000, 2, 28) == 2);   /* leap */
    CHECK(cal_days_from_civil(1900, 3, 1) - cal_days_from_civil(1900, 2, 28) == 1);   /* not leap */
    int y, m, d;
    cal_civil_from_days(20805, &y, &m, &d);
    CHECK(y == 2026 && m == 12 && d == 18);
    for (int32_t z = -1000; z < 80000; z += 37) {   /* round trip */
        cal_civil_from_days(z, &y, &m, &d);
        CHECK(cal_days_from_civil(y, m, d) == z);
    }
    CHECK(cal_weekday(0) == 3);                       /* 1970-01-01 was a Thursday */
    CHECK(cal_weekday(20805) == 4);                   /* 2026-12-18 is a Friday */
    CHECK(cal_weekday(-1) == 2);
    CHECK(cal_month_len(2024, 2) == 29 && cal_month_len(2026, 2) == 28 && cal_month_len(2026, 12) == 31);
    CHECK(cal_month_len(2026, 4) == 30 && cal_month_len(2100, 2) == 28 && cal_month_len(2000, 2) == 29);
    /* 2026-12-18 19:30 UTC is already the 19th at UTC+5 */
    const int64_t t = (int64_t)20805 * 86400 + 19 * 3600 + 30 * 60;
    CHECK(cal_local_day(t, 0) == 20805);
    CHECK(cal_local_day(t, KZ) == 20806);
    CHECK(cal_local_day(-1, 0) == -1);
}

static void test_put_del(void)
{
    cal_store_t c;
    cal_init(&c);
    CHECK(cal_valid(&c) && c.n == 0);
    CHECK(cal_put(&c, 1, 1000, 60, false, "Жиналыс"));
    CHECK(cal_put(&c, 2, 500, 60, false, "Дәрігер"));
    CHECK(c.n == 2);
    CHECK(cal_put(&c, 1, 2000, 120, false, "Жиналыс (ауысты)"));   /* update keeps one copy */
    CHECK(c.n == 2);
    int64_t ids[4];
    CHECK(cal_ids(&c, ids, 4) == 2);
    CHECK((ids[0] == 1 && ids[1] == 2) || (ids[0] == 2 && ids[1] == 1));
    CHECK(cal_ids(&c, ids, 1) == 1);
    CHECK(cal_del(&c, 2));
    CHECK(!cal_del(&c, 2));
    CHECK(c.n == 1 && c.ev[0].ts == 2000 && c.ev[0].dur_s == 120 && !strcmp(c.ev[0].title, "Жиналыс (ауысты)"));
    /* a long title is cut on a character boundary */
    char lng[200];
    memset(lng, 0, sizeof(lng));
    for (int i = 0; i < 60; i++) strcat(lng, "ә");   /* 2 bytes each */
    CHECK(cal_put(&c, 9, 5000, 0, false, lng));
    const cal_event_t *e = &c.ev[1];
    CHECK(strlen(e->title) < CAL_TITLE && strlen(e->title) % 2 == 0);
    CHECK(cal_put(&c, 10, 5000, 0, false, NULL) && c.ev[2].title[0] == 0);
}

static void test_full(void)
{
    cal_store_t c;
    cal_init(&c);
    for (int i = 0; i < CAL_MAX; i++) CHECK(cal_put(&c, 100 + i, 1000 + i * 100, 60, false, "x"));
    CHECK(c.n == CAL_MAX);
    CHECK(!cal_put(&c, 999, 999999, 60, false, "later"));   /* further than all: dropped */
    CHECK(cal_put(&c, 998, 10, 60, false, "sooner"));        /* replaces the furthest */
    CHECK(c.n == CAL_MAX);
    bool has_furthest = false, has_new = false;
    for (int i = 0; i < c.n; i++) {
        if (c.ev[i].id == 100 + CAL_MAX - 1) has_furthest = true;
        if (c.ev[i].id == 998) has_new = true;
    }
    CHECK(!has_furthest && has_new);
}

static void test_prune(void)
{
    cal_store_t c;
    cal_init(&c);
    const int64_t now = 2000000000;
    cal_put(&c, 1, now - 3 * 86400, 3600, false, "old");
    cal_put(&c, 2, now - 3600, 1800, false, "today");          /* ended half an hour ago: kept */
    cal_put(&c, 3, now + 3600, 1800, false, "soon");
    cal_put(&c, 4, now - 2 * 86400, 86400, true, "all day");   /* ended a day ago */
    CHECK(cal_prune(&c, now) == 2);
    CHECK(c.n == 2);
    int64_t ids[4];
    cal_ids(&c, ids, 4);
    CHECK((ids[0] == 2 && ids[1] == 3) || (ids[0] == 3 && ids[1] == 2));
}

static void test_day_month(void)
{
    cal_store_t c;
    cal_init(&c);
    const int32_t day = cal_days_from_civil(2026, 12, 18);
    const int64_t mid = (int64_t)day * 86400;
    cal_put(&c, 1, mid + 9 * 3600 - KZ * 60, 3600, false, "09:00");    /* local 09:00 */
    cal_put(&c, 2, mid + 7 * 3600 - KZ * 60, 3600, false, "07:00");
    cal_put(&c, 3, mid, 86400, true, "Туған күн");                      /* all day, UTC midnight */
    cal_put(&c, 4, mid + 22 * 3600, 600, false, "next day local");      /* 03:00 on the 19th at +5 */
    cal_put(&c, 5, (int64_t)cal_days_from_civil(2027, 1, 2) * 86400, 0, true, "January");
    const cal_event_t *out[8];
    int n = cal_on_day(&c, day, KZ, out, 8);
    CHECK(n == 3);
    CHECK(n == 3 && out[0]->id == 3 && out[1]->id == 2 && out[2]->id == 1);
    CHECK(cal_on_day(&c, day, KZ, out, 2) == 2);
    CHECK(cal_on_day(&c, day + 1, KZ, out, 8) == 1 && out[0]->id == 4);
    CHECK(cal_on_day(&c, day + 1, 0, out, 8) == 0);
    CHECK(cal_event_day(&c.ev[2], -12 * 60) == day);   /* all-day ignores the zone */
    uint32_t mask = cal_month_mask(&c, 2026, 12, KZ);
    CHECK(mask == ((1u << 17) | (1u << 18)));
    CHECK(cal_month_mask(&c, 2027, 1, KZ) == (1u << 1));
    CHECK(cal_month_mask(&c, 2026, 11, KZ) == 0);
}

static void test_due(void)
{
    cal_store_t c;
    cal_init(&c);
    const int64_t now = 2000000000;
    cal_put(&c, 1, now + 900, 600, false, "15 min");
    cal_put(&c, 2, now + 300, 600, false, "5 min");
    cal_put(&c, 3, now + 60, 0, true, "all day");      /* all-day events are not announced */
    cal_put(&c, 4, now - 60, 600, false, "started");   /* too late to say "soon" */
    const cal_event_t *e = cal_due(&c, now, 600);
    CHECK(e && e->id == 2);
    CHECK(cal_due(&c, now, 600) == NULL);              /* once */
    e = cal_due(&c, now + 400, 600);
    CHECK(e && e->id == 1);
    /* moved by the phone: announce again */
    cal_put(&c, 2, now + 5000, 600, false, "5 min");
    CHECK(cal_due(&c, now + 4500, 600) && c.ev[1].reminded);
    cal_put(&c, 1, now + 900, 600, false, "15 min renamed");   /* same time: stays announced */
    CHECK(cal_due(&c, now + 400, 600) == NULL);
}

static void test_valid(void)
{
    cal_store_t c;
    cal_init(&c);
    CHECK(cal_valid(&c));
    c.n = CAL_MAX + 1;
    CHECK(!cal_valid(&c));
    c.n = -1;
    CHECK(!cal_valid(&c));
    cal_init(&c);
    c.version = 0;
    CHECK(!cal_valid(&c));
    cal_init(&c);
    cal_put(&c, 1, 5, 0, false, "a");
    memset(c.ev[0].title, 'x', CAL_TITLE);   /* no terminator: repaired */
    CHECK(cal_valid(&c) && strlen(c.ev[0].title) == CAL_TITLE - 1);
}

int main(void)
{
    test_civil();
    test_put_del();
    test_full();
    test_prune();
    test_day_month();
    test_due();
    test_valid();
    printf("calendar: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
