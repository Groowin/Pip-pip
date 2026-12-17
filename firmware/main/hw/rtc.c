// SPDX-License-Identifier: MIT
// PCF85063 RTC at 0x51, kept in UTC. Restores the system clock at boot, written after each SNTP sync.
#include "board.h"

#include <string.h>

#include "esp_log.h"

static const char *TAG = "rtc";

#define RTC_ADDR    0x51
#define RTC_CTRL1   0x00
#define RTC_SECONDS 0x04

static i2c_master_dev_handle_t s_dev;

static uint8_t bcd2bin(uint8_t v) { return (uint8_t)((v >> 4) * 10 + (v & 0x0F)); }
static uint8_t bin2bcd(int v) { return (uint8_t)(((v / 10) << 4) | (v % 10)); }

esp_err_t extrtc_init(void)
{
    if (!i2c_probe(RTC_ADDR)) {
        ESP_LOGW(TAG, "PCF85063 not found");
        return ESP_ERR_NOT_FOUND;
    }
    esp_err_t err = i2c_reg_add(RTC_ADDR, &s_dev);
    if (err != ESP_OK) return err;
    return i2c_reg_write(s_dev, RTC_CTRL1, 0x00); /* running, 24 h mode, 12.5 pF */
}

bool extrtc_get(time_t *out)
{
    if (!s_dev) return false;
    uint8_t r[7];
    if (i2c_reg_read(s_dev, RTC_SECONDS, r, sizeof(r)) != ESP_OK) return false;
    if (r[0] & 0x80) return false; /* oscillator stopped: time is not trustworthy */
    struct tm tm;
    memset(&tm, 0, sizeof(tm));
    tm.tm_sec = bcd2bin(r[0] & 0x7F);
    tm.tm_min = bcd2bin(r[1] & 0x7F);
    tm.tm_hour = bcd2bin(r[2] & 0x3F);
    tm.tm_mday = bcd2bin(r[3] & 0x3F);
    tm.tm_mon = bcd2bin(r[5] & 0x1F) - 1;
    tm.tm_year = bcd2bin(r[6]) + 100;
    if (tm.tm_year < 124 || tm.tm_mon < 0 || tm.tm_mon > 11 || tm.tm_mday < 1) return false;
    /* system TZ is UTC (never set), so mktime is timegm */
    *out = mktime(&tm);
    return *out > 0;
}

void extrtc_set(time_t t)
{
    if (!s_dev) return;
    struct tm tm;
    gmtime_r(&t, &tm);
    const uint8_t buf[8] = {
        RTC_SECONDS,
        bin2bcd(tm.tm_sec), /* also clears the oscillator-stop flag */
        bin2bcd(tm.tm_min),
        bin2bcd(tm.tm_hour),
        bin2bcd(tm.tm_mday),
        (uint8_t)tm.tm_wday,
        bin2bcd(tm.tm_mon + 1),
        bin2bcd(tm.tm_year % 100),
    };
    if (i2c_master_transmit(s_dev, buf, sizeof(buf), 50) != ESP_OK) ESP_LOGW(TAG, "write failed");
}
