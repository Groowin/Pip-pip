// SPDX-License-Identifier: MIT
// Offline voice: ESP-SR MultiNet 7 (English) from the "model" flash partition listens for "Edith"
// and the commands in core/voice_cmd.c. Called only from the audio task.
#pragma once

#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t wake_init(void);            /* fails when the model partition or the model is missing */
int       wake_chunk_samples(void);   /* mono 16 kHz samples per wake_detect() call */
int       wake_detect(int16_t *mono); /* a voice_cmd id when a phrase was just heard, else -1 */
void      wake_reset(void);           /* forget the audio heard so far */

#ifdef __cplusplus
}
#endif
