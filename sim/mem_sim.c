// SPDX-License-Identifier: MIT
// LVGL's heap in the simulator: counts what the screens take, and can be as small as the one of the device
// (EDITH_HEAP_KB), where a screen that opens over another one has to live with what is left.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hal_sim.h"
#include "lvgl.h"

typedef struct { size_t n; size_t pad; } head_t;

static size_t s_used, s_peak, s_limit, s_refused;

size_t sim_heap_peak(void) { return s_peak; }
size_t sim_heap_used(void) { return s_used; }
size_t sim_heap_refused(void) { return s_refused; }
void sim_heap_limit(size_t bytes) { s_limit = bytes; }

void lv_mem_init(void)
{
    const char *kb = getenv("EDITH_HEAP_KB");
    if (kb) s_limit = (size_t)atoi(kb) * 1024;
}
void lv_mem_deinit(void) {}
lv_mem_pool_t lv_mem_add_pool(void *mem, size_t bytes) { return NULL; }
void lv_mem_remove_pool(lv_mem_pool_t pool) {}

void *lv_realloc_core(void *p, size_t n)
{
    head_t *h = p ? (head_t *)p - 1 : NULL;
    const size_t was = h ? h->n : 0;
    if (s_limit && s_used - was + n > s_limit) {
        s_refused++;
        return NULL;
    }
    h = realloc(h, sizeof(*h) + n);
    if (!h) return NULL;
    h->n = n;
    s_used += n - was;
    if (s_used > s_peak) s_peak = s_used;
    return h + 1;
}

void *lv_malloc_core(size_t n) { return lv_realloc_core(NULL, n); }

void lv_free_core(void *p)
{
    if (!p) return;
    head_t *h = (head_t *)p - 1;
    s_used -= h->n;
    free(h);
}

void lv_mem_monitor_core(lv_mem_monitor_t *mon) {}
lv_result_t lv_mem_test_core(void) { return LV_RESULT_OK; }
