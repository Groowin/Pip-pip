// SPDX-License-Identifier: MIT
// Calendar: events synced from the phone (Gadgetbridge), kept on the device only, plus the date
// arithmetic the month view needs. Pure C, host-tested. Event titles never leave the device.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CAL_MAX     16
#define CAL_TITLE   64
#define CAL_VERSION 1

typedef struct {
    int64_t id, ts;          /* ts: start, unix s (all-day: midnight UTC of the day) */
    int32_t dur_s;
    bool    all_day;
    bool    reminded;        /* "starts soon" already said */
    char    title[CAL_TITLE];
} cal_event_t;

typedef struct {
    uint16_t    version;
    int16_t     n;
    cal_event_t ev[CAL_MAX];
} cal_store_t;

void cal_init(cal_store_t *c);
bool cal_valid(cal_store_t *c);   /* a loaded blob is sane (version, count); terminates titles */
/* Add or update by id. When full, the event furthest in the future gives way to a sooner one;
 * returns false when the new event was dropped. */
bool cal_put(cal_store_t *c, int64_t id, int64_t ts, int32_t dur_s, bool all_day, const char *title);
bool cal_del(cal_store_t *c, int64_t id);
int  cal_prune(cal_store_t *c, int64_t now);   /* drops events that ended over a day ago; count */
int  cal_ids(const cal_store_t *c, int64_t *out, int max);

/* Local day number (days since 1970-01-01) the event is on. */
int32_t cal_event_day(const cal_event_t *e, int utc_off_min);
/* Events on a local day, all-day first, then by start time. Returns how many were written. */
int cal_on_day(const cal_store_t *c, int32_t day, int utc_off_min, const cal_event_t **out, int max);
/* Bit d-1 set when day d of the month has an event. */
uint32_t cal_month_mask(const cal_store_t *c, int year, int month, int utc_off_min);
/* A timed event starting within lead_s from now that was not announced yet: marks it and returns
 * it, else NULL. */
const cal_event_t *cal_due(cal_store_t *c, int64_t now, int lead_s);

/* Civil calendar (proleptic Gregorian). month 1..12, weekday 0 = Monday .. 6 = Sunday. */
int32_t cal_days_from_civil(int y, int m, int d);
void    cal_civil_from_days(int32_t z, int *y, int *m, int *d);
int     cal_weekday(int32_t day);
int     cal_month_len(int y, int m);
int32_t cal_local_day(int64_t epoch, int utc_off_min);

#ifdef __cplusplus
}
#endif
