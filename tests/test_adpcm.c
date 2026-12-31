// SPDX-License-Identifier: MIT
#include <math.h>

#define TAU 6.283185307179586
#include <stdio.h>
#include <string.h>

#include "adpcm.h"

static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("%s:%d: CHECK(%s)\n", __FILE__, __LINE__, #c); } } while (0)

#define N 4800
static int16_t in[N], out[N];

static double snr(int from, int n)
{
    double s = 0, e = 0;
    for (int i = from; i < from + n; i++) {
        s += (double)in[i] * in[i];
        e += ((double)in[i] - out[i]) * ((double)in[i] - out[i]);
    }
    return 10 * log10(s / (e + 1e-9));
}

int main(void)
{
    for (int i = 0; i < N; i++)
        in[i] = (int16_t)(6000 * sin(i * TAU * 220 / 16000) + 3000 * sin(i * TAU * 900 / 16000));
    adpcm_t st = { 0, 0 };
    uint8_t b[4 + 240], tag;
    for (int k = 0; k < N / 480; k++) {
        CHECK(adpcm_encode(&st, in + k * 480, 480, (uint8_t)k, b) == 244);
        if (k == 4) continue;                              /* a lost block */
        CHECK(adpcm_decode(b, 244, out + k * 480, 480, &tag) == 480 && tag == k);
    }
    CHECK(snr(480, 480 * 3) > 20);
    CHECK(snr(480 * 5, 480 * 5) > 20);                      /* nothing after the lost one suffers */

    /* extremes stay in range; short and odd clips */
    for (int i = 0; i < 480; i++) in[i] = i & 1 ? 32767 : -32768;
    memset(&st, 0, sizeof(st));
    CHECK(adpcm_encode(&st, in, 480, 0, b) == 244 && st.idx <= 88);
    CHECK(adpcm_encode(&st, in, 3, 0, b) == 5 && adpcm_encode(&st, in, 0, 0, b) == 4);
    /* bad blocks and a small buffer */
    CHECK(adpcm_decode(b, 3, out, 480, &tag) == 0);
    b[2] = 89;
    CHECK(adpcm_decode(b, 10, out, 480, &tag) == 0);
    b[2] = 0;
    CHECK(adpcm_decode(b, 200, out, 11, &tag) == 10);
    /* the same bytes the phone's test uses (app/.../AdpcmTest.kt) */
    static const int16_t ramp[8] = { 0, 100, 400, 900, 700, -200, -3000, -3100 };
    memset(&st, 0, sizeof(st));
    const size_t n = adpcm_encode(&st, ramp, 8, 7, b);
    printf("vector:");
    for (size_t i = 0; i < n; i++) printf(" %02x", b[i]);
    adpcm_decode(b, n, out, 8, NULL);
    printf(" ->");
    for (int i = 0; i < 8; i++) printf(" %d", out[i]);
    printf("\nadpcm: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
