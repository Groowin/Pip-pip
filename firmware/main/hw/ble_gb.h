// SPDX-License-Identifier: MIT
// Phone link: Gadgetbridge's "Bangle.js" device over BLE (Nordic UART service, NimBLE).
// Implements the hal_phone_* calls of app/hal.h.
#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Starts the NimBLE host. Advertises as "Bangle.js Edith" while pairing is open or a phone is bonded. */
esp_err_t ble_gb_init(void);

#ifdef __cplusplus
}
#endif
