// SPDX-License-Identifier: MIT
// LVGL's heap. With plain malloc every widget and style (all under 4 KB) went to the ~90 KB of
// internal RAM that Wi-Fi, Bluetooth, the voice engine and task stacks need too; when it ran out,
// one of them failed. Widgets live in the 8 MB PSRAM instead, internal RAM is only the fallback.
#include "esp_heap_caps.h"
#include "lvgl.h"

#if LV_USE_STDLIB_MALLOC == LV_STDLIB_CUSTOM
#define WANT  (MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)
#define ELSE  (MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)

void lv_mem_init(void) {}
void lv_mem_deinit(void) {}
lv_mem_pool_t lv_mem_add_pool(void *mem, size_t bytes) { return NULL; }
void lv_mem_remove_pool(lv_mem_pool_t pool) {}
void *lv_malloc_core(size_t size) { return heap_caps_malloc_prefer(size, 2, WANT, ELSE); }
void *lv_realloc_core(void *p, size_t n) { return heap_caps_realloc_prefer(p, n, 2, WANT, ELSE); }
void lv_free_core(void *p) { heap_caps_free(p); }
void lv_mem_monitor_core(lv_mem_monitor_t *mon) {}
lv_result_t lv_mem_test_core(void) { return LV_RESULT_OK; }
#endif
