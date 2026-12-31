// SPDX-License-Identifier: MIT
#include "adpcm.h"

static const int16_t STEP[89] = {
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107,
    118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876,
    963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358,
    5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086,
    29794, 32767,
};
static const int8_t MOVE[8] = { -1, -1, -1, -1, 2, 4, 6, 8 };

static int32_t clamp(int32_t v, int32_t lo, int32_t hi) { return v < lo ? lo : v > hi ? hi : v; }

/* What the decoder does with a code; the encoder runs it too, so both stay in step. */
static void apply(adpcm_t *st, unsigned code)
{
    const int32_t step = STEP[st->idx];
    int32_t d = step >> 3;
    if (code & 4) d += step;
    if (code & 2) d += step >> 1;
    if (code & 1) d += step >> 2;
    st->pred = clamp(st->pred + (code & 8 ? -d : d), -32768, 32767);
    st->idx = clamp(st->idx + MOVE[code & 7], 0, 88);
}

static unsigned encode_one(adpcm_t *st, int32_t s)
{
    int32_t step = STEP[st->idx], d = s - st->pred;
    unsigned code = 0;
    if (d < 0) {
        code = 8;
        d = -d;
    }
    for (unsigned bit = 4; bit; bit >>= 1, step >>= 1) {
        if (d >= step) {
            code |= bit;
            d -= step;
        }
    }
    apply(st, code);
    return code;
}

size_t adpcm_encode(adpcm_t *st, const int16_t *pcm, size_t n, uint8_t tag, uint8_t *out)
{
    const uint16_t p = (uint16_t)(int16_t)st->pred;
    out[0] = (uint8_t)(p & 0xFF);
    out[1] = (uint8_t)(p >> 8);
    out[2] = (uint8_t)st->idx;
    out[3] = tag;
    size_t k = ADPCM_HEAD;
    for (size_t i = 0; i + 1 < n; i += 2) {
        const unsigned lo = encode_one(st, pcm[i]);
        out[k++] = (uint8_t)(lo | encode_one(st, pcm[i + 1]) << 4);
    }
    return k;
}

size_t adpcm_decode(const uint8_t *in, size_t len, int16_t *pcm, size_t cap, uint8_t *tag)
{
    if (len < ADPCM_HEAD || in[2] > 88) return 0;
    adpcm_t st = { (int16_t)(uint16_t)(in[0] | in[1] << 8), in[2] };
    if (tag) *tag = in[3];
    size_t n = 0;
    for (size_t i = ADPCM_HEAD; i < len && n + 2 <= cap; i++) {
        apply(&st, in[i] & 15u);
        pcm[n++] = (int16_t)st.pred;
        apply(&st, in[i] >> 4);
        pcm[n++] = (int16_t)st.pred;
    }
    return n;
}
