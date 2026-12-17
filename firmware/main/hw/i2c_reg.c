// SPDX-License-Identifier: MIT
#include "board.h"

#include "bsp/esp-bsp.h"

#define I2C_TIMEOUT_MS 50

esp_err_t i2c_reg_add(uint8_t addr, i2c_master_dev_handle_t *out)
{
    i2c_master_bus_handle_t bus = bsp_i2c_get_handle();
    if (!bus) return ESP_ERR_INVALID_STATE;
    const i2c_device_config_t cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = addr,
        .scl_speed_hz = 400000,
    };
    return i2c_master_bus_add_device(bus, &cfg, out);
}

esp_err_t i2c_reg_read(i2c_master_dev_handle_t dev, uint8_t reg, uint8_t *buf, size_t len)
{
    return i2c_master_transmit_receive(dev, &reg, 1, buf, len, I2C_TIMEOUT_MS);
}

esp_err_t i2c_reg_write(i2c_master_dev_handle_t dev, uint8_t reg, uint8_t val)
{
    const uint8_t b[2] = {reg, val};
    return i2c_master_transmit(dev, b, 2, I2C_TIMEOUT_MS);
}

bool i2c_probe(uint8_t addr)
{
    i2c_master_bus_handle_t bus = bsp_i2c_get_handle();
    return bus && i2c_master_probe(bus, addr, I2C_TIMEOUT_MS) == ESP_OK;
}
