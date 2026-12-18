// SPDX-License-Identifier: MIT
// Health and the USB link to the web page:
//  - why the last boot happened, and the panic text of the last crash (from the core dump in flash),
//    kept in NVS so Settings can show them and the owner can tell what went wrong;
//  - a line reader on the USB Serial/JTAG port: the web page sends "EDITH ..." lines (profile.h).
//    Only those lines are queued; none of them is ever logged (they may carry the Wi-Fi password).
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "board.h"
#include "driver/usb_serial_jtag.h"
#include "esp_core_dump.h"
#include "esp_log.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "hal.h"
#include "profile.h"

static const char *TAG = "sys";

static void sys_usb_start(void);

static char s_reason[48];
static char s_crash[96];
static uint32_t s_crash_n;

/* ---- reset reason and crash log ------------------------------------------------------------------- */
static const char *reason_text(esp_reset_reason_t r)
{
    switch (r) {
    case ESP_RST_PANIC: return "бағдарлама қатесі";
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT: return "қатып қалдым";
    case ESP_RST_BROWNOUT: return "қуат жетпей қалды";
    default: return "";   /* power-on, our own restart, USB reset, deep sleep */
    }
}

static void read_core_dump(void)
{
    if (esp_core_dump_image_check() != ESP_OK) return;
    char why[64] = "";
    esp_core_dump_summary_t *sum = calloc(1, sizeof(*sum));
    if (sum && esp_core_dump_get_summary(sum) == ESP_OK) {
        esp_core_dump_get_panic_reason(why, sizeof(why));
        snprintf(s_crash, sizeof(s_crash), "%.15s: %.70s", sum->exc_task, why[0] ? why : "panic");
        ESP_LOGW(TAG, "last crash in %s, pc 0x%08lx: %s", sum->exc_task, (unsigned long)sum->exc_pc, why);
    }
    free(sum);
    esp_core_dump_image_erase();   /* read once; the text stays in NVS */
}

void health_init(void)
{
    hal_store_load("crashn", &s_crash_n, sizeof(s_crash_n));
    hal_store_load("crash", s_crash, sizeof(s_crash));
    s_crash[sizeof(s_crash) - 1] = 0;

    const esp_reset_reason_t r = esp_reset_reason();
    snprintf(s_reason, sizeof(s_reason), "%s", reason_text(r));
    if (s_reason[0]) {
        s_crash_n++;
        if (r != ESP_RST_PANIC) snprintf(s_crash, sizeof(s_crash), "%s", s_reason);
        read_core_dump();
        hal_store_save("crashn", &s_crash_n, sizeof(s_crash_n));
        hal_store_save("crash", s_crash, sizeof(s_crash));
        ESP_LOGW(TAG, "unexpected reset (%d): %s", (int)r, s_crash);
    } else if (esp_core_dump_image_check() == ESP_OK) {
        esp_core_dump_image_erase();   /* an old dump from before a reflash */
    }

    /* USB line reader */
    usb_serial_jtag_driver_config_t cfg = USB_SERIAL_JTAG_DRIVER_CONFIG_DEFAULT();
    if (usb_serial_jtag_driver_install(&cfg) != ESP_OK) {
        ESP_LOGW(TAG, "USB serial reader unavailable");
        return;
    }
    sys_usb_start();
}

const char *hal_reset_reason(void) { return s_reason; }
const char *hal_crash_info(void) { return s_crash; }
uint32_t hal_crash_count(void) { return s_crash_n; }

/* ---- USB lines -------------------------------------------------------------------------------------- */
typedef struct { char s[PROFILE_LINE_MAX]; } line_t;
static QueueHandle_t s_lines;

static void usb_task(void *arg)
{
    static line_t cur;      /* static: off the small task stack */
    static uint8_t buf[64];
    size_t n = 0;
    bool overflow = false;
    for (;;) {
        int got = usb_serial_jtag_read_bytes(buf, sizeof(buf), portMAX_DELAY);
        for (int i = 0; i < got; i++) {
            const char c = (char)buf[i];
            if (c == '\n' || c == '\r') {
                if (n && !overflow && !strncmp(cur.s, "EDITH ", 6)) {
                    cur.s[n] = 0;
                    if (xQueueSend(s_lines, &cur, 0) != pdTRUE) ESP_LOGW(TAG, "line dropped (busy)");
                }
                memset(cur.s, 0, sizeof(cur.s));
                n = 0;
                overflow = false;
            } else if (n + 1 < sizeof(cur.s)) {
                cur.s[n++] = c;
            } else {
                overflow = true;   /* a line too long: dropped whole */
            }
        }
    }
}

static void sys_usb_start(void)
{
    s_lines = xQueueCreate(2, sizeof(line_t));
    if (!s_lines) return;
    xTaskCreatePinnedToCore(usb_task, "usb_line", 3072, NULL, 2, NULL, 0);
}

bool hal_serial_poll(char *line, size_t n)
{
    static line_t l;   /* LVGL task only */
    if (!s_lines || xQueueReceive(s_lines, &l, 0) != pdTRUE) return false;
    snprintf(line, n, "%s", l.s);
    memset(&l, 0, sizeof(l));
    return true;
}

void hal_serial_write(const char *line)
{
    /* stdout goes to both consoles (UART and USB); one printf so the line stays whole */
    printf("%s\n", line);
    fflush(stdout);
}
