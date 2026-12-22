// SPDX-License-Identifier: MIT
#include "storeq.h"

#include <string.h>

void sq_init(storeq_t *q, void *(*alloc)(size_t), void (*release)(void *))
{
    memset(q, 0, sizeof(*q));
    q->alloc = alloc;
    q->release = release;
}

static int find(const storeq_t *q, const char *key)
{
    for (int i = 0; i < SQ_SLOTS; i++)
        if (q->slot[i].data && !strcmp(q->slot[i].key, key)) return i;
    return -1;
}

static void drop_slot(storeq_t *q, int i)
{
    q->release(q->slot[i].data);
    memset(&q->slot[i], 0, sizeof(q->slot[i]));
}

sq_put_t sq_put(storeq_t *q, const char *key, const void *buf, size_t len)
{
    if (strlen(key) >= SQ_KEY || !len) return SQ_FULL;
    int i = find(q, key);
    if (i >= 0 && q->slot[i].len == len) {
        if (!memcmp(q->slot[i].data, buf, len)) return SQ_SAME;
    } else {
        if (i >= 0) drop_slot(q, i);
        else
            for (i = 0; i < SQ_SLOTS && q->slot[i].data; i++) {}
        if (i >= SQ_SLOTS) return SQ_FULL;
        void *p = q->alloc(len);
        if (!p) return SQ_FULL;
        strcpy(q->slot[i].key, key);
        q->slot[i].data = p;
        q->slot[i].len = len;
    }
    memcpy(q->slot[i].data, buf, len);
    q->slot[i].dirty = true;
    return SQ_QUEUED;
}

bool sq_get(const storeq_t *q, const char *key, void *buf, size_t len)
{
    const int i = find(q, key);
    if (i < 0 || q->slot[i].len != len) return false;
    memcpy(buf, q->slot[i].data, len);
    return true;
}

int sq_take(storeq_t *q)
{
    for (int i = 0; i < SQ_SLOTS; i++)
        if (q->slot[i].dirty) {
            q->slot[i].dirty = false;
            return i;
        }
    return -1;
}

void sq_failed(storeq_t *q, int i)
{
    if (i >= 0 && i < SQ_SLOTS && q->slot[i].data) q->slot[i].dirty = true;
}

void sq_drop(storeq_t *q, const char *key)
{
    const int i = find(q, key);
    if (i >= 0) drop_slot(q, i);
}

bool sq_pending(const storeq_t *q)
{
    for (int i = 0; i < SQ_SLOTS; i++)
        if (q->slot[i].dirty) return true;
    return false;
}
