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

/* How the owner says it: the picture the network makes of the name in this one voice, and the network it belongs to.
 * Saved in flash as it is. */
typedef struct {
    uint32_t model;                                  /* kws_model_id(), 0 = nothing learned */
    float    v[KWS_CH];                              /* length 1 */
} kws_voice_t;

typedef struct {
    int16_t pcm[KWS_WIN];                            /* the last 25 ms */
    int16_t mel[5][KWS_MELS];                        /* rings: the slot of frame n is n modulo the length */
    int16_t act[KWS_BLOCKS][KWS_KEEP][KWS_CH];
    uint32_t frame;
    uint16_t warm, rest;                             /* frames until it may answer: after a start, after an answer */
    float score[3];
    float seen[3][KWS_CH];                           /* the last pictures */
    kws_voice_t own;                                 /* set it after kws_reset(); an old model's is ignored */
} kws_t;

/* Sensitivity: how sure it has to be. */
typedef enum { KWS_STRICT = 0, KWS_NORMAL, KWS_EASY } kws_level_t;

void  kws_reset(kws_t *k);
/* True once when the name has just been said. */
bool  kws_feed(kws_t *k, const int16_t pcm[KWS_HOP], kws_level_t level);
/* How sure it is about the last moment, 0..1. */
float kws_sure(const kws_t *k);

/* Learning a voice: the owner says the name KWS_LESSONS times. Start from a zeroed struct and call kws_lesson()
 * after every kws_feed(). */
#define KWS_LESSONS 4
typedef struct {
    float take[KWS_LESSONS][KWS_CH];
    float best, best_v[KWS_CH];                      /* the surest moment of what is being said */
    uint16_t since;                                  /* frames after it */
    uint8_t n, refused;
} kws_lesson_t;
/* Returns how often the name was taken in so far; at KWS_LESSONS out is ready. */
int      kws_lesson(const kws_t *k, kws_lesson_t *l, kws_voice_t *out);
uint32_t kws_model_id(void);

#ifdef __cplusplus
}
#endif
