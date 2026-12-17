// SPDX-License-Identifier: MIT
#include <stdio.h>
#include <stdlib.h>

#include "sfx.h"

int main(void)
{
    int failures = 0;
    static int16_t buf[256];
    for (int id = 1; id < SFX_COUNT; id++) {
        sfx_player_t p;
        sfx_start(&p, (sfx_id_t)id, 16000);
        size_t total = 0, got;
        int peak = 0;
        while ((got = sfx_fill(&p, buf, 256)) > 0) {
            for (size_t i = 0; i < got; i++) {
                int a = abs(buf[i]);
                if (a > peak) peak = a;
            }
            total += got;
            if (total > 16000 * 10) break;
        }
        uint32_t want = sfx_duration_ms((sfx_id_t)id) * 16;
        /* each note rounds down by < 1 sample */
        if (want == 0 || total > want || total + 40 < want || peak < 2000) {
            fprintf(stderr, "sfx %d: samples %zu want %u peak %d\n", id, total, want, peak);
            failures++;
        }
    }
    sfx_player_t p;
    sfx_start(&p, SFX_NONE, 16000);
    if (sfx_fill(&p, buf, 256) != 0) failures++;
    printf("sfx: %d sounds, %d failures\n", SFX_COUNT - 1, failures);
    return failures ? 1 : 0;
}
