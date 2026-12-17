// SPDX-License-Identifier: MIT
#include "sfx.h"

#include <string.h>

typedef enum { W_SINE = 0, W_TRI, W_SQUARE, W_NOISE } wave_t;

typedef struct {
    uint16_t f0, f1;   /* Hz, glide from f0 to f1 over the note; f0 = 0 is a rest */
    uint16_t ms;
    uint8_t  wave;
    uint8_t  vol;      /* 0..100 */
} note_t;

/* Note frequencies (Hz). */
enum {
    C4 = 262, D4 = 294, E4 = 330, F4 = 349, G4 = 392, A4 = 440, B4 = 494,
    C5 = 523, D5 = 587, E5 = 659, F5 = 698, G5 = 784, A5 = 880, B5 = 988,
    C6 = 1047, D6 = 1175, E6 = 1319, G6 = 1568,
};

#define N(f, ms, w, v)        { f, f, ms, w, v }
#define GL(f0, f1, ms, w, v)  { f0, f1, ms, w, v }
#define REST(ms)              { 0, 0, ms, W_SINE, 0 }
#define END                   { 0, 0, 0, 0, 0 }

static const note_t S_TAP[]      = { N(1800, 18, W_SINE, 40), END };
static const note_t S_POKE[]     = { GL(500, 900, 70, W_SINE, 80), END };
static const note_t S_GIGGLE[]   = { GL(900, 1300, 60, W_TRI, 70), REST(30), GL(1000, 1500, 60, W_TRI, 70),
                                     REST(30), GL(1100, 1700, 80, W_TRI, 70), END };
static const note_t S_HAPPY[]    = { N(C5, 90, W_TRI, 70), N(E5, 90, W_TRI, 70), N(G5, 160, W_TRI, 70), END };
static const note_t S_SAD[]      = { GL(G4, E4, 260, W_SINE, 70), GL(E4, C4, 380, W_SINE, 60), END };
static const note_t S_LOVE[]     = { GL(C6, E6, 90, W_SINE, 60), GL(E6, C6, 90, W_SINE, 60),
                                     GL(C6, G6, 160, W_SINE, 60), END };
static const note_t S_SURPRISE[] = { GL(300, 1400, 140, W_SINE, 80), END };
static const note_t S_DIZZY[]    = { GL(800, 500, 120, W_TRI, 60), GL(500, 800, 120, W_TRI, 60),
                                     GL(800, 400, 120, W_TRI, 60), GL(400, 700, 160, W_TRI, 60), END };
static const note_t S_ANGRY[]    = { GL(220, 180, 120, W_SQUARE, 45), REST(40), GL(220, 160, 180, W_SQUARE, 45), END };
static const note_t S_EAT[]      = { N(300, 70, W_NOISE, 50), REST(60), N(300, 70, W_NOISE, 50),
                                     REST(60), N(300, 70, W_NOISE, 50), REST(40), GL(G5, C6, 90, W_SINE, 60), END };
static const note_t S_CLEAN[]    = { GL(2000, 3000, 60, W_SINE, 40), GL(2400, 3400, 60, W_SINE, 40),
                                     GL(2800, 3800, 90, W_SINE, 40), END };
static const note_t S_MEDICINE[] = { N(E5, 100, W_TRI, 60), N(C5, 100, W_TRI, 60), N(G5, 200, W_TRI, 60), END };
static const note_t S_SLEEP[]    = { N(G4, 260, W_SINE, 50), N(E4, 260, W_SINE, 50), N(C4, 420, W_SINE, 40), END };
static const note_t S_WAKE[]     = { N(C5, 120, W_TRI, 60), N(G5, 120, W_TRI, 60), N(C6, 220, W_TRI, 60), END };
static const note_t S_ALERT[]    = { N(A5, 90, W_TRI, 80), REST(70), N(A5, 90, W_TRI, 80), REST(70),
                                     N(E6, 140, W_TRI, 80), END };
static const note_t S_HATCH[]    = { N(C5, 110, W_TRI, 70), N(E5, 110, W_TRI, 70), N(G5, 110, W_TRI, 70),
                                     N(C6, 300, W_TRI, 70), REST(60), GL(C6, G6, 200, W_SINE, 50), END };
static const note_t S_EVOLVE[]   = { N(G4, 120, W_TRI, 70), N(C5, 120, W_TRI, 70), N(E5, 120, W_TRI, 70),
                                     N(G5, 120, W_TRI, 70), N(C6, 120, W_TRI, 70), N(E6, 120, W_TRI, 70),
                                     N(G6, 420, W_TRI, 70), END };
static const note_t S_COIN[]     = { N(B5, 60, W_SQUARE, 35), N(E6, 180, W_SQUARE, 35), END };
static const note_t S_WIN[]      = { N(C5, 100, W_TRI, 70), N(E5, 100, W_TRI, 70), N(G5, 100, W_TRI, 70),
                                     N(C6, 160, W_TRI, 70), REST(40), N(G5, 100, W_TRI, 70), N(C6, 360, W_TRI, 70), END };
static const note_t S_LOSE[]     = { N(G4, 180, W_TRI, 60), N(F4, 180, W_TRI, 60), N(E4, 180, W_TRI, 60),
                                     GL(D4, C4, 420, W_TRI, 60), END };
static const note_t S_SIMON0[]   = { N(E4, 300, W_TRI, 75), END };
static const note_t S_SIMON1[]   = { N(A4, 300, W_TRI, 75), END };
static const note_t S_SIMON2[]   = { N(C5 + 31, 300, W_TRI, 75), END };   /* C#5 */
static const note_t S_SIMON3[]   = { N(E5, 300, W_TRI, 75), END };
static const note_t S_TIMER[]    = { N(E5, 140, W_TRI, 80), N(G5, 140, W_TRI, 80), N(E6, 140, W_TRI, 80),
                                     N(C6, 140, W_TRI, 80), N(D6, 140, W_TRI, 80), N(G6, 320, W_TRI, 80), END };
/* Alarm: a cheerful wake-up melody (the app repeats it until dismissed). */
static const note_t S_ALARM[]    = { N(C5, 150, W_TRI, 90), N(E5, 150, W_TRI, 90), N(G5, 150, W_TRI, 90),
                                     N(E5, 150, W_TRI, 90), N(C6, 300, W_TRI, 90), REST(120),
                                     N(A5, 150, W_TRI, 90), N(G5, 150, W_TRI, 90), N(E5, 150, W_TRI, 90),
                                     N(G5, 300, W_TRI, 90), REST(400), END };
static const note_t S_REMIND[]   = { N(G5, 120, W_SINE, 70), N(C6, 120, W_SINE, 70), REST(80),
                                     N(G5, 120, W_SINE, 70), N(C6, 200, W_SINE, 70), END };
static const note_t S_LSTART[]   = { GL(600, 1200, 90, W_SINE, 60), END };
static const note_t S_LSTOP[]    = { GL(1200, 600, 90, W_SINE, 60), END };
static const note_t S_ERROR[]    = { N(300, 140, W_SQUARE, 40), REST(50), N(220, 220, W_SQUARE, 40), END };
static const note_t S_BIN[]      = { GL(C4, G4, 600, W_SINE, 25), END };
static const note_t S_BOUT[]     = { GL(G4, C4, 600, W_SINE, 25), END };

static const note_t *const SEQ[SFX_COUNT] = {
    [SFX_NONE] = NULL,          [SFX_TAP] = S_TAP,           [SFX_POKE] = S_POKE,
    [SFX_GIGGLE] = S_GIGGLE,    [SFX_HAPPY] = S_HAPPY,       [SFX_SAD] = S_SAD,
    [SFX_LOVE] = S_LOVE,        [SFX_SURPRISE] = S_SURPRISE, [SFX_DIZZY] = S_DIZZY,
    [SFX_ANGRY] = S_ANGRY,      [SFX_EAT] = S_EAT,           [SFX_CLEAN] = S_CLEAN,
    [SFX_MEDICINE] = S_MEDICINE, [SFX_SLEEP] = S_SLEEP,      [SFX_WAKE] = S_WAKE,
    [SFX_ALERT] = S_ALERT,      [SFX_HATCH] = S_HATCH,       [SFX_EVOLVE] = S_EVOLVE,
    [SFX_COIN] = S_COIN,        [SFX_WIN] = S_WIN,           [SFX_LOSE] = S_LOSE,
    [SFX_SIMON_0] = S_SIMON0,   [SFX_SIMON_1] = S_SIMON1,    [SFX_SIMON_2] = S_SIMON2,
    [SFX_SIMON_3] = S_SIMON3,   [SFX_TIMER_DONE] = S_TIMER,  [SFX_ALARM] = S_ALARM,
    [SFX_REMINDER] = S_REMIND,  [SFX_LISTEN_START] = S_LSTART, [SFX_LISTEN_STOP] = S_LSTOP,
    [SFX_ERROR] = S_ERROR,      [SFX_BREATH_IN] = S_BIN,     [SFX_BREATH_OUT] = S_BOUT,
};

/* Quarter-wave sine table, 64 entries, amplitude 32767. */
static const int16_t SINE_Q[65] = {
    0, 804, 1608, 2410, 3212, 4011, 4808, 5602, 6393, 7179, 7962, 8739, 9512, 10278, 11039, 11793,
    12539, 13279, 14010, 14732, 15446, 16151, 16846, 17530, 18204, 18868, 19519, 20159, 20787, 21403,
    22005, 22594, 23170, 23731, 24279, 24811, 25329, 25832, 26319, 26790, 27245, 27683, 28105, 28510,
    28898, 29268, 29621, 29956, 30273, 30571, 30852, 31113, 31356, 31580, 31785, 31971, 32137, 32285,
    32412, 32521, 32609, 32678, 32728, 32757, 32767,
};

static int32_t sine16(uint32_t phase16)   /* phase in 0..65535 */
{
    uint32_t q = (phase16 >> 14) & 3;
    uint32_t idx = (phase16 >> 8) & 63;   /* 64 steps per quarter */
    int32_t v;
    switch (q) {
    case 0: v = SINE_Q[idx]; break;
    case 1: v = SINE_Q[64 - idx]; break;
    case 2: v = -SINE_Q[idx]; break;
    default: v = -SINE_Q[64 - idx]; break;
    }
    return v;
}

static uint32_t note_samples(const note_t *n, uint32_t rate) { return (uint32_t)n->ms * rate / 1000u; }

static void load_note(sfx_player_t *p)
{
    const note_t *seq = SEQ[p->id];
    p->pos = 0;
    p->len = seq ? note_samples(&seq[p->note], p->rate) : 0;
}

void sfx_start(sfx_player_t *p, sfx_id_t id, uint32_t sample_rate)
{
    memset(p, 0, sizeof(*p));
    p->id = (id < SFX_COUNT) ? id : SFX_NONE;
    p->rate = sample_rate ? sample_rate : 16000;
    p->noise = 0xACE1u;
    if (SEQ[p->id]) load_note(p);
}

size_t sfx_fill(sfx_player_t *p, int16_t *out, size_t n)
{
    const note_t *seq = SEQ[p->id];
    if (!seq) return 0;
    size_t w = 0;
    while (w < n) {
        const note_t *nt = &seq[p->note];
        if (nt->ms == 0) {                    /* END */
            p->id = SFX_NONE;
            break;
        }
        if (p->pos >= p->len) {
            p->note++;
            load_note(p);
            continue;
        }
        int32_t s = 0;
        if (nt->f0 != 0 && nt->vol != 0) {
            /* glide: linear in frequency */
            int32_t f = nt->f0 + (int32_t)((int64_t)((int32_t)nt->f1 - nt->f0) * p->pos / (p->len ? p->len : 1));
            p->phase += (uint32_t)(((uint64_t)f << 16) / p->rate);
            uint32_t ph = p->phase & 0xFFFF;
            switch (nt->wave) {
            case W_SINE: s = sine16(ph); break;
            case W_TRI: s = ph < 32768 ? (int32_t)ph * 2 - 32767 : 32767 - ((int32_t)ph - 32768) * 2; break;
            case W_SQUARE: s = ph < 32768 ? 20000 : -20000; break;
            default:
                p->noise ^= p->noise << 7;
                p->noise ^= p->noise >> 9;
                p->noise ^= p->noise << 8;
                s = (int16_t)(p->noise & 0xFFFF) / 2;
                break;
            }
            /* envelope: 4 ms attack, 25 % release (min 8 ms) */
            uint32_t att = p->rate / 250;
            uint32_t rel = p->len / 4;
            if (rel < p->rate / 125) rel = p->rate / 125;
            int32_t env = 256;
            if (p->pos < att) env = (int32_t)(p->pos * 256 / att);
            else if (p->pos + rel > p->len) env = (int32_t)((p->len - p->pos) * 256 / rel);
            s = s * env / 256 * nt->vol / 100;
        }
        out[w++] = (int16_t)s;
        p->pos++;
    }
    return w;
}

uint32_t sfx_duration_ms(sfx_id_t id)
{
    if (id >= SFX_COUNT || !SEQ[id]) return 0;
    uint32_t ms = 0;
    for (const note_t *n = SEQ[id]; n->ms; n++) ms += n->ms;
    return ms;
}
