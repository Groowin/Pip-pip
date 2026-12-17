// SPDX-License-Identifier: MIT
// QMI8658 6-axis IMU at 0x6B: accel +-4 g, gyro +-512 dps, both at 125 Hz, read by polling.
#include "board.h"

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "imu";

#define QMI_ADDR      0x6B
#define QMI_WHO_AM_I  0x00
#define QMI_CTRL1     0x02
#define QMI_CTRL2     0x03
#define QMI_CTRL3     0x04
#define QMI_CTRL5     0x06
#define QMI_CTRL7     0x08
#define QMI_AX_L      0x35
#define QMI_RESET     0x60

#define ACC_LSB_PER_G   8192.0f /* +-4 g */
#define GYR_LSB_PER_DPS 64.0f   /* +-512 dps */

static i2c_master_dev_handle_t s_dev;

esp_err_t imu_init(void)
{
    if (!i2c_probe(QMI_ADDR)) {
        ESP_LOGW(TAG, "QMI8658 not found");
        return ESP_ERR_NOT_FOUND;
    }
    esp_err_t err = i2c_reg_add(QMI_ADDR, &s_dev);
    if (err != ESP_OK) return err;

    i2c_reg_write(s_dev, QMI_RESET, 0xB0);
    vTaskDelay(pdMS_TO_TICKS(20));

    uint8_t id = 0;
    err = i2c_reg_read(s_dev, QMI_WHO_AM_I, &id, 1);
    if (err != ESP_OK || id != 0x05) {
        ESP_LOGW(TAG, "unexpected WHO_AM_I 0x%02x (%s)", id, esp_err_to_name(err));
        return ESP_ERR_INVALID_RESPONSE;
    }
    i2c_reg_write(s_dev, QMI_CTRL1, 0x40);  /* register auto-increment, little endian */
    i2c_reg_write(s_dev, QMI_CTRL2, 0x16);  /* accel +-4 g, 125 Hz */
    i2c_reg_write(s_dev, QMI_CTRL3, 0x56);  /* gyro +-512 dps, 125 Hz */
    i2c_reg_write(s_dev, QMI_CTRL5, 0x11);  /* low-pass filters on for both, narrow band */
    i2c_reg_write(s_dev, QMI_CTRL7, 0x03);  /* enable accel + gyro */
    vTaskDelay(pdMS_TO_TICKS(30));
    ESP_LOGI(TAG, "QMI8658 ready");
    return ESP_OK;
}

bool imu_read(motion_sample_t *out)
{
    if (!s_dev) return false;
    uint8_t b[12];
    if (i2c_reg_read(s_dev, QMI_AX_L, b, sizeof(b)) != ESP_OK) return false;
    int16_t v[6];
    for (int i = 0; i < 6; i++) v[i] = (int16_t)(b[2 * i] | (b[2 * i + 1] << 8));
    out->ax = v[0] / ACC_LSB_PER_G;
    out->ay = v[1] / ACC_LSB_PER_G;
    out->az = v[2] / ACC_LSB_PER_G;
    out->gx = v[3] / GYR_LSB_PER_DPS;
    out->gy = v[4] / GYR_LSB_PER_DPS;
    out->gz = v[5] / GYR_LSB_PER_DPS;
    return true;
}
