// SPDX-License-Identifier: MIT
#include "notif.h"

#include <stdio.h>
#include <string.h>

/* physical slot of logical index i (0 = newest) */
static int slot(const notif_store_t *s, int i) { return (s->head - 1 - i + 2 * NOTIF_MAX) % NOTIF_MAX; }

static int find(const notif_store_t *s, int64_t id)
{
    for (int i = 0; i < s->count; i++)
        if (s->item[slot(s, i)].id == id) return i;
    return -1;
}

void notif_init(notif_store_t *s) { memset(s, 0, sizeof(*s)); }

static void fill(notif_t *n, const gb_event_t *e, int64_t now)
{
    memset(n, 0, sizeof(*n));
    n->id = e->id;
    n->at = now;
    n->unread = true;
    snprintf(n->src, sizeof(n->src), "%s", e->src);
    const char *t = e->sender[0] ? e->sender : e->title[0] ? e->title : e->src;
    snprintf(n->title, sizeof(n->title), "%.*s", (int)sizeof(n->title) - 1, t);
    gb_utf8_cut(n->title, sizeof(n->title) - 1);   /* it may be cut in the middle of a character */
    snprintf(n->body, sizeof(n->body), "%s", e->body);
}

const notif_t *notif_add(notif_store_t *s, const gb_event_t *e, int64_t now)
{
    int i = find(s, e->id);
    if (i >= 0) {
        notif_t *n = &s->item[slot(s, i)];
        fill(n, e, now);
        return n;
    }
    notif_t *n = &s->item[s->head];   /* when full this is the oldest */
    fill(n, e, now);
    s->head = (s->head + 1) % NOTIF_MAX;
    if (s->count < NOTIF_MAX) s->count++;
    return n;
}

bool notif_remove(notif_store_t *s, int64_t id)
{
    int k = find(s, id);
    if (k < 0) return false;
    /* move every newer item one place older, then drop the newest slot */
    for (int i = k; i > 0; i--) s->item[slot(s, i)] = s->item[slot(s, i - 1)];
    s->head = (s->head - 1 + NOTIF_MAX) % NOTIF_MAX;
    s->count--;
    return true;
}

const notif_t *notif_get(const notif_store_t *s, int i)
{
    if (i < 0 || i >= s->count) return NULL;
    return &s->item[slot(s, i)];
}

int notif_unread(const notif_store_t *s)
{
    int n = 0;
    for (int i = 0; i < s->count; i++) n += s->item[slot(s, i)].unread;
    return n;
}

void notif_mark_read(notif_store_t *s, int64_t id)
{
    int i = find(s, id);
    if (i >= 0) s->item[slot(s, i)].unread = false;
}

void notif_clear(notif_store_t *s) { notif_init(s); }
