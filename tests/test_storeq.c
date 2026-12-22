// SPDX-License-Identifier: MIT
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "storeq.h"

static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { failures++; fprintf(stderr, "%s:%d: CHECK(%s)\n", __FILE__, __LINE__, #c); } } while (0)

static bool no_mem;
static void *t_alloc(size_t n) { return no_mem ? NULL : malloc(n); }

static void clear(storeq_t *q) { for (int i = 0; i < SQ_SLOTS; i++) free(q->slot[i].data); }

int main(void)
{
    storeq_t q;
    sq_init(&q, t_alloc, free);
    char out[8];
    CHECK(!sq_pending(&q) && sq_take(&q) == -1);
    CHECK(!sq_get(&q, "pet", out, 4));

    /* a new value waits to be written, but reads back at once */
    CHECK(sq_put(&q, "pet", "abc", 4) == SQ_QUEUED);
    CHECK(sq_get(&q, "pet", out, 4) && !strcmp(out, "abc"));
    CHECK(sq_pending(&q));

    /* two saves before the write: only the last one is written */
    CHECK(sq_put(&q, "pet", "abd", 4) == SQ_QUEUED);
    int i = sq_take(&q);
    CHECK(i >= 0 && !strcmp(q.slot[i].key, "pet") && !strcmp(q.slot[i].data, "abd"));
    CHECK(sq_take(&q) == -1 && !sq_pending(&q));

    /* the same value again never reaches flash */
    CHECK(sq_put(&q, "pet", "abd", 4) == SQ_SAME && !sq_pending(&q));

    /* a failed write is tried again */
    sq_failed(&q, i);
    CHECK(sq_pending(&q) && sq_take(&q) == i);
    /* unless a newer value came meanwhile: that one is written */
    sq_put(&q, "pet", "new", 4);
    sq_failed(&q, i);
    CHECK(sq_take(&q) == i && !strcmp(q.slot[i].data, "new"));

    /* another size replaces the blob; the old length is not readable */
    CHECK(sq_put(&q, "pet", "longer", 7) == SQ_QUEUED);
    CHECK(!sq_get(&q, "pet", out, 4) && sq_get(&q, "pet", out, 7) && !strcmp(out, "longer"));

    /* erased: nothing left to write or read */
    sq_drop(&q, "pet");
    CHECK(!sq_pending(&q) && !sq_get(&q, "pet", out, 7));

    /* every slot in use, too long a key, no memory: told, not lost silently */
    for (int k = 0; k < SQ_SLOTS; k++) {
        char key[16];
        snprintf(key, sizeof(key), "k%d", k);
        CHECK(sq_put(&q, key, "x", 2) == SQ_QUEUED);
    }
    CHECK(sq_put(&q, "one_more", "x", 2) == SQ_FULL);
    CHECK(sq_put(&q, "a_key_longer_than_nvs", "x", 2) == SQ_FULL);
    no_mem = true;
    CHECK(sq_put(&q, "k0", "yyyy", 5) == SQ_FULL);
    CHECK(sq_get(&q, "k0", out, 2) == false);    /* stale value must not be read back */
    no_mem = false;
    clear(&q);
    printf("storeq: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
