// SPDX-License-Identifier: MIT
// The last NOTIF_MAX phone notifications, in RAM only (never saved, never sent anywhere). Pure C.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "gb_proto.h"

#ifdef __cplusplus
extern "C" {
#endif

#define NOTIF_MAX 20

typedef struct {
    int64_t id;
    int64_t at;          /* when it arrived (unix s) */
    bool    unread;
    char    src[32], title[96], body[GB_TEXT_MAX];
} notif_t;

/* Ring buffer: head is the slot after the newest item. */
typedef struct { notif_t item[NOTIF_MAX]; int count; int head; } notif_store_t;

void           notif_init(notif_store_t *s);
/* Adds a GB_NOTIFY event (same id = update in place, unread again); drops the oldest when full.
 * title = sender if non-empty, else title, else src. */
const notif_t *notif_add(notif_store_t *s, const gb_event_t *e, int64_t now);
bool           notif_remove(notif_store_t *s, int64_t id);
const notif_t *notif_get(const notif_store_t *s, int i);   /* 0 = newest, NULL when out of range */
int            notif_unread(const notif_store_t *s);
void           notif_mark_read(notif_store_t *s, int64_t id);
void           notif_clear(notif_store_t *s);

#ifdef __cplusplus
}
#endif
