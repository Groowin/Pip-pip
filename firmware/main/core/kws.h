// SPDX-License-Identifier: MIT
// Hears the name «Эдит» in the sound of the microphone: a small neural network trained for this one word
// (tools/kws). It runs all the time while Edith may listen, so it is small: about two million simple steps a second.
// Pure C, host-tested.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define KWS_RATE  16000
#define KWS_HOP   320      /* samples per kws_feed(): 20 ms */
#define KWS_WIN   400
#define KWS_MELS  40
#define KWS_CH    64
#define KWS_BLOCKS 4
#define KWS_KEEP  17       /* the longest look back of a block, in frames (8 * 2 + 1) */

typedef struct {
    int16_t pcm[KWS_WIN];                            /* the last 25 ms */
    int16_t mel[5][KWS_MELS];                        /* rings: the slot of frame n is n modulo the length */
    int16_t act[KWS_BLOCKS][KWS_KEEP][KWS_CH];
    uint32_t frame;
    uint16_t warm, rest;                             /* frames until it may answer: after a start, after an answer */
    float score[3];
} kws_t;

/* Sensitivity: how sure it has to be. */
typedef enum { KWS_STRICT = 0, KWS_NORMAL, KWS_EASY } kws_level_t;

void  kws_reset(kws_t *k);
/* True once when the name has just been said. */
bool  kws_feed(kws_t *k, const int16_t pcm[KWS_HOP], kws_level_t level);
/* How sure it is about the last moment, 0..1. */
float kws_sure(const kws_t *k);

#ifdef __cplusplus
}
#endif
