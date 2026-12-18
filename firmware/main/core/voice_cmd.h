// SPDX-License-Identifier: MIT
// Offline voice commands: the English phrases MultiNet listens for, and when a heard phrase counts.
// Pure C. The name works alone ("Edith" -> wait for a command, or talk to the AI when it is
// reachable) or in one breath with the command ("Edith, what time is it"). A bare command counts
// only right after the name, so a TV saying "play music" does nothing.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    VC_NONE = 0,
    VC_WAKE,          /* the name alone */
    VC_ASK,           /* talk to the AI bridge */
    VC_TIME,
    VC_TIMER_1, VC_TIMER_3, VC_TIMER_5, VC_TIMER_10, VC_TIMER_15, VC_TIMER_30,
    VC_TIMER_STOP,
    VC_POMODORO,
    VC_MUSIC_PLAY, VC_MUSIC_PAUSE, VC_MUSIC_NEXT, VC_MUSIC_PREV,
    VC_VOLUME_UP, VC_VOLUME_DOWN,
    VC_FIND_PHONE,
    VC_BREATHE,
    VC_GAME,
    VC_SLEEP,         /* "good night": screen off */
    VC_HOW_ARE_YOU,
    VC_LOVE,
    VC_COUNT
} vcmd_t;

/* MultiNet only knows English sounds: Kazakh and Russian phrases are written the way English
 * letter-to-sound rules read them ("sagat neshe" for «Сағат неше»). */
typedef enum { VC_EN = 0, VC_KK, VC_RU } vcmd_lang_t;

typedef struct {
    vcmd_t cmd;
    const char *text;   /* lower-case Latin words, as MultiNet's g2p wants them */
    vcmd_lang_t lang;   /* English phrases follow "edith", Kazakh and Russian ones "edit" («Эдит») */
} vcmd_phrase_t;

#define VCMD_PHRASE_MAX 63    /* MultiNet's ESP_MN_MAX_PHRASE_LEN */
#define VCMD_ID_LIMIT   400   /* MultiNet's ESP_MN_MAX_PHRASE_NUM: every id is below this */
#define VLISTEN_ARM_MS  6000  /* after the name alone, a bare command counts this long */

int                  vcmd_phrase_count(void);
const vcmd_phrase_t *vcmd_phrase(int i);   /* NULL when out of range */
/* The text to register for phrase i, bare or after the name ("edith ..." / "edit ..."). Returns its length, 0 when that
 * form does not exist (the name has no prefixed form), -1 when out of range or it does not fit. */
int  vcmd_phrase_text(int i, bool prefixed, char *out, size_t n);
/* MultiNet command id for phrase i (bare or prefixed), -1 when that form does not exist. */
int  vcmd_id(int i, bool prefixed);
bool vcmd_decode(int id, vcmd_t *cmd, bool *prefixed);
/* Seconds for the VC_TIMER_* commands, 0 for the rest. */
uint32_t vcmd_timer_seconds(vcmd_t cmd);

typedef struct {
    bool armed;          /* the name was heard: a bare command may follow */
    uint32_t armed_at;   /* ms */
} vlisten_t;

/* One phrase heard (MultiNet command id) at now_ms: returns what to do, VC_NONE to ignore it.
 * The name alone returns VC_ASK when ai_ready, else VC_WAKE and starts waiting for a command. */
vcmd_t vlisten_heard(vlisten_t *l, int id, uint32_t now_ms, bool ai_ready);
/* True once when the wait after the name ran out without a command. */
bool   vlisten_expired(vlisten_t *l, uint32_t now_ms);
void   vlisten_cancel(vlisten_t *l);

#ifdef __cplusplus
}
#endif
