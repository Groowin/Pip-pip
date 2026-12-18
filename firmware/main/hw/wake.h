// SPDX-License-Identifier: MIT
// "Hi Joy" wake word: ESP-SR WakeNet (wn9_hijoy_tts) from the "model" flash partition.
// Called only from the audio task.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t wake_init(void);            /* fails when the model partition or the model is missing */
int       wake_chunk_samples(void);   /* mono 16 kHz samples per wake_detect() call */
bool      wake_detect(int16_t *mono); /* true when "Hi Joy" was just heard */
void      wake_reset(void);           /* forget the audio heard so far */

#ifdef __cplusplus
}
#endif
