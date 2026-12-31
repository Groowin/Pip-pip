// SPDX-License-Identifier: MIT
// Large static buffers go to the external RAM of the device: the internal RAM is needed by Bluetooth and Wi-Fi,
// which do not start without it.
#pragma once

#ifdef ESP_PLATFORM
#include "esp_attr.h"
#define BIGVAR EXT_RAM_BSS_ATTR
#else
#define BIGVAR
#endif
