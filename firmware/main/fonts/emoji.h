// SPDX-License-Identifier: MIT
// Small colour emoji (Noto Emoji, tools/make_emoji.py) as a font that the text fonts fall back to.
#pragma once

#include "lvgl.h"

#define EMOJI_SIZE  26
#define EMOJI_BYTES (16 * 4 + EMOJI_SIZE * EMOJI_SIZE / 2)     /* palette, 4 bits per pixel */

extern const uint32_t emoji_count;
extern const uint32_t emoji_code[];                            /* sorted */
extern const uint8_t  emoji_data[][EMOJI_BYTES];

LV_FONT_DECLARE(font_emoji)
