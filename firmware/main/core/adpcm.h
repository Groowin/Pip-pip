// SPDX-License-Identifier: MIT
// IMA ADPCM in independent blocks: 16 kHz speech over Bluetooth at a quarter of the size. Every block
// starts with its own decoder state, so a lost one costs 30 ms and nothing after it. Pure C.
//   block = predictor (s16 LE), step index (u8), tag (u8), then two samples a byte, low half first
#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define ADPCM_HEAD 4

typedef struct { int32_t pred; int32_t idx; } adpcm_t;   /* zero it before the first block */

/* Encodes n samples (an odd last one is dropped) into out (ADPCM_HEAD + n / 2 bytes). Returns the bytes. */
size_t adpcm_encode(adpcm_t *st, const int16_t *pcm, size_t n, uint8_t tag, uint8_t *out);
/* Decodes a block into at most cap samples; returns how many, 0 for a malformed block. */
size_t adpcm_decode(const uint8_t *in, size_t len, int16_t *pcm, size_t cap, uint8_t *tag);

#ifdef __cplusplus
}
#endif
