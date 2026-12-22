// SPDX-License-Identifier: MIT
// CST9217 touch, read in its own task.
//
// The stock path reads the chip over I2C inside the LVGL task with no timeout at all (the driver's IO
// config leaves transaction_timeout_ms at 0, which IDF takes as "wait forever"), and on an error it
// sleeps through retries and resets for 200+ ms. One stuck transfer froze the screen for good. Here
// every transfer has a timeout, recovery happens in this task, and LVGL only copies the last point.
#include "board.h"

#include "bsp/esp-bsp.h"
#include "bsp/touch.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lvgl.h"

#define CST9217_ADDR 0x5A

static const char *TAG = "touch";

#define XFER_MS        20    /* a 10-byte transfer takes under 1 ms */
#define POLL_DOWN_MS   12    /* finger on the glass */
#define POLL_IDLE_MS   60    /* nothing: the interrupt wakes us, this is the safety net */
#define LOST_MS        120   /* no good answer this long while pressed: the finger is gone */
#define RESET_AFTER    8     /* failed reads in a row */
#define RESET_GAP_MS   2000  /* between chip resets; doubles up to the maximum until a read works, */
#define RESET_GAP_MAX  60000 /* because a chip asleep with no finger on it may also not answer */

static i2c_master_dev_handle_t s_dev;
static TaskHandle_t s_task;
static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
static struct {
    int16_t x, y;
    bool down;
} s_pt;
static volatile uint32_t s_errors;

uint32_t touch_errors(void) { return s_errors; }

static void IRAM_ATTR int_isr(void *arg)
{
    BaseType_t woken = pdFALSE;
    vTaskNotifyGiveFromISR(s_task, &woken);
    portYIELD_FROM_ISR(woken);
}

typedef enum { RD_FAIL, RD_NONE, RD_POINT } rd_t;

static rd_t read_point(int *x, int *y)
{
    static const uint8_t reg[2] = {0xD0, 0x00};
    uint8_t d[10] = {0};
    if (i2c_master_transmit(s_dev, reg, sizeof(reg), XFER_MS) != ESP_OK) return RD_FAIL;
    vTaskDelay(pdMS_TO_TICKS(2));   /* the chip needs it to fetch the report */
    if (i2c_master_receive(s_dev, d, sizeof(d), XFER_MS) != ESP_OK) return RD_FAIL;
    if (d[6] != 0xAB) return RD_NONE;                                  /* no report yet */
    if (!(d[5] & 0x7F) || (d[0] & 0x0F) != 0x06) return RD_NONE;       /* no finger */
    *x = BSP_LCD_H_RES - 1 - ((d[1] << 4) | (d[3] >> 4));              /* the panel is mirrored both ways */
    *y = BSP_LCD_V_RES - 1 - ((d[2] << 4) | (d[3] & 0x0F));
    if (*x < 0 || *y < 0 || *x >= BSP_LCD_H_RES || *y >= BSP_LCD_V_RES) return RD_NONE;
    return RD_POINT;
}

/* The chip only. The I2C driver frees a stuck bus itself, under its lock; i2c_master_bus_reset() takes
 * no lock and could cut a sensor's transfer on the same bus. */
static void chip_reset(void)
{
    ESP_LOGW(TAG, "no answer, resetting the touch chip");
    gpio_set_level(BSP_LCD_TOUCH_RST, 0);
    vTaskDelay(pdMS_TO_TICKS(10));
    gpio_set_level(BSP_LCD_TOUCH_RST, 1);
    vTaskDelay(pdMS_TO_TICKS(100));
}

static void touch_task(void *arg)
{
    int fails = 0;
    uint32_t gap = RESET_GAP_MS;
    TickType_t last_reset = xTaskGetTickCount();
    bool down = false;
    TickType_t last_good = 0;
    for (;;) {
        const bool asked = ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(down ? POLL_DOWN_MS : POLL_IDLE_MS)) > 0;
        int x = 0, y = 0;
        const rd_t r = read_point(&x, &y);
        const TickType_t now = xTaskGetTickCount();
        if (r == RD_FAIL) {
            if (asked || down) s_errors++;   /* silence while nothing is touched is not an error */
            if (++fails >= RESET_AFTER && now - last_reset >= pdMS_TO_TICKS(gap)) {
                chip_reset();
                fails = 0;
                last_reset = xTaskGetTickCount();
                gap = gap * 2 > RESET_GAP_MAX ? RESET_GAP_MAX : gap * 2;
            }
            if (down && now - last_good < pdMS_TO_TICKS(LOST_MS)) continue;   /* one bad read is not a release */
        } else {
            fails = 0;
            gap = RESET_GAP_MS;
            last_good = now;
        }
        down = r == RD_POINT;
        portENTER_CRITICAL(&s_mux);
        if (down) {
            s_pt.x = (int16_t)x;
            s_pt.y = (int16_t)y;
        }
        s_pt.down = down;
        portEXIT_CRITICAL(&s_mux);
    }
}

/* LVGL task: a copy, no bus access. */
static void indev_read(lv_indev_t *in, lv_indev_data_t *data)
{
    portENTER_CRITICAL(&s_mux);
    data->point.x = s_pt.x;
    data->point.y = s_pt.y;
    data->state = s_pt.down ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
    portEXIT_CRITICAL(&s_mux);
}

esp_err_t touch_take_over(void)
{
    lv_indev_t *in = bsp_display_get_input_dev();
    if (!in) return ESP_ERR_INVALID_STATE;
    esp_err_t err = i2c_reg_add(CST9217_ADDR, &s_dev);
    if (err != ESP_OK) return err;
    bsp_display_lock((uint32_t)-1);
    lv_indev_set_read_cb(in, indev_read);   /* from here on the stock driver is not called any more */
    bsp_display_unlock();
    if (xTaskCreatePinnedToCore(touch_task, "touch", 3072, NULL, 6, &s_task, 0) != pdPASS) return ESP_ERR_NO_MEM;
    gpio_isr_handler_remove(BSP_LCD_TOUCH_INT);
    err = gpio_isr_handler_add(BSP_LCD_TOUCH_INT, int_isr, NULL);
    if (err != ESP_OK) ESP_LOGW(TAG, "no interrupt (%s), polling", esp_err_to_name(err));
    return ESP_OK;
}
