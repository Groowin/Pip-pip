// SPDX-License-Identifier: MIT
#include "emoji.h"

/* The pictures that are being drawn: a line of text describes a glyph, then draws it, and only the UI task does
 * this, but the drawing itself may lag behind by a few glyphs. */
#define KEEP 64
static lv_image_dsc_t s_img[KEEP];
static uint32_t s_next;

static int find(uint32_t code)
{
    int lo = 0, hi = (int)emoji_count - 1;
    while (lo <= hi) {
        const int mid = (lo + hi) / 2;
        if (emoji_code[mid] == code) return mid;
        if (emoji_code[mid] < code) lo = mid + 1;
        else hi = mid - 1;
    }
    return -1;
}

static const lv_image_dsc_t *picture(int i)
{
    for (int k = 0; k < KEEP; k++)
        if (s_img[k].data == emoji_data[i]) return &s_img[k];
    lv_image_dsc_t *d = &s_img[s_next++ % KEEP];
    *d = (lv_image_dsc_t){
        .header = { .magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_I4, .w = EMOJI_SIZE, .h = EMOJI_SIZE,
                    .stride = EMOJI_SIZE / 2 },
        .data_size = EMOJI_BYTES,
        .data = emoji_data[i],
    };
    return d;
}

static bool glyph(const lv_font_t *font, lv_font_glyph_dsc_t *out, uint32_t code, uint32_t next)
{
    (void)font;
    (void)next;
    const int i = find(code);
    if (i < 0) return false;
    out->is_placeholder = 0;
    out->adv_w = EMOJI_SIZE + 2;
    out->box_w = out->box_h = EMOJI_SIZE;
    out->ofs_x = 1;
    out->ofs_y = -5;
    out->format = LV_FONT_GLYPH_FORMAT_IMAGE;
    out->gid.src = picture(i);
    return true;
}

static const void *bitmap(lv_font_glyph_dsc_t *g, lv_draw_buf_t *buf)
{
    (void)buf;
    return g->gid.src;
}

const lv_font_t font_emoji = {
    .get_glyph_dsc = glyph,
    .get_glyph_bitmap = bitmap,
    .line_height = EMOJI_SIZE,
    .base_line = 5,
};
