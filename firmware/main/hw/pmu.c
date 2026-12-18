// SPDX-License-Identifier: MIT
// AXP2101 PMU at 0x34: battery gauge, charger state and the PWR key. Rails are left as the board
// boots them (the BSP display already works with the defaults), we only read status.
#include "board.h"

#include "esp_log.h"

static const char *TAG = "pmu";

#define AXP_ADDR          0x34
#define AXP_STATUS1       0x00
#define AXP_STATUS2       0x01
#define AXP_IC_TYPE       0x03
#define AXP_COMMON_CFG    0x10   /* bit 0: soft power off */
#define AXP_GAUGE_WDT     0x18
#define AXP_ADC_CTRL      0x30
#define AXP_INTEN2        0x41
#define AXP_INTSTS2       0x49
#define AXP_BAT_DET       0x68
#define AXP_BAT_PERCENT   0xA4

#define AXP_IRQ_PKEY_LONG  (1u << 2)
#define AXP_IRQ_PKEY_SHORT (1u << 3)

static i2c_master_dev_handle_t s_dev;
static int  s_percent = -1;
static bool s_charging, s_vbus;

static void set_bits(uint8_t reg, uint8_t mask)
{
    uint8_t v = 0;
    if (i2c_reg_read(s_dev, reg, &v, 1) == ESP_OK) i2c_reg_write(s_dev, reg, v | mask);
}

esp_err_t pmu_init(void)
{
    if (!i2c_probe(AXP_ADDR)) {
        ESP_LOGW(TAG, "AXP2101 not found");
        return ESP_ERR_NOT_FOUND;
    }
    esp_err_t err = i2c_reg_add(AXP_ADDR, &s_dev);
    if (err != ESP_OK) return err;
    uint8_t type = 0;
    i2c_reg_read(s_dev, AXP_IC_TYPE, &type, 1);
    ESP_LOGI(TAG, "AXP2101 ic type 0x%02x", type);

    set_bits(AXP_BAT_DET, 0x01);    /* battery detection */
    set_bits(AXP_ADC_CTRL, 0x01);   /* battery voltage ADC */
    set_bits(AXP_GAUGE_WDT, 0x08);  /* fuel gauge */
    set_bits(AXP_INTEN2, AXP_IRQ_PKEY_LONG | AXP_IRQ_PKEY_SHORT);
    i2c_reg_write(s_dev, AXP_INTSTS2, 0xFF); /* clear stale key presses */
    pmu_poll();
    return ESP_OK;
}

void pmu_poll(void)
{
    if (!s_dev) return;
    uint8_t st[2];
    if (i2c_reg_read(s_dev, AXP_STATUS1, st, 2) != ESP_OK) return;
    const bool battery = st[0] & (1u << 3);
    s_vbus = st[0] & (1u << 5);
    s_charging = battery && ((st[1] >> 5) & 0x07) == 0x01;
    if (!battery) {
        s_percent = -1;
        return;
    }
    uint8_t pct = 0;
    if (i2c_reg_read(s_dev, AXP_BAT_PERCENT, &pct, 1) == ESP_OK && pct <= 100) s_percent = pct;
}

int pmu_take_key(void)
{
    if (!s_dev) return 0;
    uint8_t sts = 0;
    if (i2c_reg_read(s_dev, AXP_INTSTS2, &sts, 1) != ESP_OK) return 0;
    const uint8_t mine = sts & (AXP_IRQ_PKEY_LONG | AXP_IRQ_PKEY_SHORT);
    if (!mine) return 0;
    i2c_reg_write(s_dev, AXP_INTSTS2, mine); /* write 1 to clear */
    return (mine & AXP_IRQ_PKEY_LONG) ? 2 : 1;
}

int  pmu_battery_percent(void) { return s_percent; }
bool pmu_charging(void) { return s_charging; }
bool pmu_vbus(void) { return s_vbus; }

/* Cuts every rail; the PWR key turns the board on again (with USB in, it may stay powered). */
void pmu_power_off(void)
{
    if (!s_dev) return;
    ESP_LOGI(TAG, "power off");
    set_bits(AXP_COMMON_CFG, 0x01);
}
