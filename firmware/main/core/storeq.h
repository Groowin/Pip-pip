// SPDX-License-Identifier: MIT
// Write-behind cache for the small saved blobs. The UI task puts a blob (a memory copy, never flash);
// a background task takes it and writes it. Unchanged blobs are dropped, so flash is not worn and the
// screen never waits for an erase. Pure C, host-tested; the caller does the locking.
#pragma once

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SQ_SLOTS 10
#define SQ_KEY   16      /* the NVS key limit, with the NUL */

typedef struct {
    char   key[SQ_KEY];
    void  *data;         /* latest value */
    size_t len;
    bool   dirty;        /* not written yet */
} sq_slot_t;

typedef struct {
    sq_slot_t slot[SQ_SLOTS];
    void *(*alloc)(size_t n);
    void  (*release)(void *p);
} storeq_t;

typedef enum { SQ_SAME = 0, SQ_QUEUED, SQ_FULL } sq_put_t;

void     sq_init(storeq_t *q, void *(*alloc)(size_t), void (*release)(void *));
/* SQ_FULL: no slot or no memory: the caller must write it itself. */
sq_put_t sq_put(storeq_t *q, const char *key, const void *buf, size_t len);
/* The latest value, written or not. False when the key is not cached or has another length. */
bool     sq_get(const storeq_t *q, const char *key, void *buf, size_t len);
/* Index of a blob that still has to be written (-1: none); it counts as written from now on. */
int      sq_take(storeq_t *q);
void     sq_failed(storeq_t *q, int i);          /* the write failed: try again later */
void     sq_drop(storeq_t *q, const char *key);  /* erased */
bool     sq_pending(const storeq_t *q);

#ifdef __cplusplus
}
#endif
