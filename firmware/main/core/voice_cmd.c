// SPDX-License-Identifier: MIT
#include "voice_cmd.h"

#include <stdio.h>
#include <string.h>

/* Say them the way a Kazakh or Russian speaker says "Эдит" too: "edit" sounds the same. */
static const vcmd_phrase_t PHRASES[] = {
    { VC_WAKE, "edith" },
    { VC_WAKE, "hey edith" },
    { VC_WAKE, "hi edith" },
    { VC_WAKE, "ok edith" },
    { VC_WAKE, "edit" },
    { VC_WAKE, "hey edit" },

    { VC_ASK, "i have a question" },
    { VC_ASK, "lets talk" },

    { VC_TIME, "what time is it" },
    { VC_TIME, "what is the time" },

    { VC_TIMER_1, "set a timer for one minute" },
    { VC_TIMER_1, "one minute timer" },
    { VC_TIMER_3, "set a timer for three minutes" },
    { VC_TIMER_3, "three minute timer" },
    { VC_TIMER_5, "set a timer for five minutes" },
    { VC_TIMER_5, "five minute timer" },
    { VC_TIMER_10, "set a timer for ten minutes" },
    { VC_TIMER_10, "ten minute timer" },
    { VC_TIMER_15, "set a timer for fifteen minutes" },
    { VC_TIMER_15, "fifteen minute timer" },
    { VC_TIMER_30, "set a timer for thirty minutes" },
    { VC_TIMER_30, "thirty minute timer" },
    { VC_TIMER_STOP, "stop the timer" },
    { VC_TIMER_STOP, "cancel the timer" },

    { VC_POMODORO, "start pomodoro" },
    { VC_POMODORO, "focus time" },

    { VC_MUSIC_PLAY, "play music" },
    { VC_MUSIC_PLAY, "resume music" },
    { VC_MUSIC_PAUSE, "pause music" },
    { VC_MUSIC_PAUSE, "stop music" },
    { VC_MUSIC_NEXT, "next song" },
    { VC_MUSIC_PREV, "previous song" },
    { VC_VOLUME_UP, "volume up" },
    { VC_VOLUME_UP, "louder" },
    { VC_VOLUME_DOWN, "volume down" },
    { VC_VOLUME_DOWN, "quieter" },

    { VC_FIND_PHONE, "find my phone" },
    { VC_FIND_PHONE, "where is my phone" },

    { VC_BREATHE, "breathing exercise" },
    { VC_BREATHE, "lets breathe" },
    { VC_GAME, "lets play a game" },
    { VC_GAME, "play a game" },
    { VC_SLEEP, "good night" },
    { VC_SLEEP, "go to sleep" },
    { VC_HOW_ARE_YOU, "how are you" },
    { VC_LOVE, "i love you" },
    { VC_LOVE, "good robot" },
};

#define COUNT ((int)(sizeof(PHRASES) / sizeof(PHRASES[0])))
_Static_assert(2 * (sizeof(PHRASES) / sizeof(PHRASES[0])) <= VCMD_ID_LIMIT, "too many phrases for MultiNet");

int vcmd_phrase_count(void) { return COUNT; }

const vcmd_phrase_t *vcmd_phrase(int i)
{
    return i >= 0 && i < COUNT ? &PHRASES[i] : NULL;
}

int vcmd_phrase_text(int i, bool prefixed, char *out, size_t n)
{
    const vcmd_phrase_t *p = vcmd_phrase(i);
    if (!p || !out || !n) return -1;
    out[0] = '\0';
    if (prefixed && p->cmd == VC_WAKE) return 0;
    int m = snprintf(out, n, "%s%s", prefixed ? "edith " : "", p->text);
    if (m < 0 || (size_t)m >= n || m > VCMD_PHRASE_MAX) {
        out[0] = '\0';
        return -1;
    }
    return m;
}

int vcmd_id(int i, bool prefixed)
{
    const vcmd_phrase_t *p = vcmd_phrase(i);
    if (!p || (prefixed && p->cmd == VC_WAKE)) return -1;
    return 2 * i + (prefixed ? 1 : 0);
}

bool vcmd_decode(int id, vcmd_t *cmd, bool *prefixed)
{
    if (id < 0 || id >= 2 * COUNT) return false;
    const vcmd_phrase_t *p = &PHRASES[id / 2];
    bool pre = id & 1;
    if (pre && p->cmd == VC_WAKE) return false;
    *cmd = p->cmd;
    *prefixed = pre;
    return true;
}

uint32_t vcmd_timer_seconds(vcmd_t cmd)
{
    switch (cmd) {
    case VC_TIMER_1: return 60;
    case VC_TIMER_3: return 180;
    case VC_TIMER_5: return 300;
    case VC_TIMER_10: return 600;
    case VC_TIMER_15: return 900;
    case VC_TIMER_30: return 1800;
    default: return 0;
    }
}

static bool waiting(const vlisten_t *l, uint32_t now_ms)
{
    return l->armed && (uint32_t)(now_ms - l->armed_at) < VLISTEN_ARM_MS;
}

vcmd_t vlisten_heard(vlisten_t *l, int id, uint32_t now_ms, bool ai_ready)
{
    vcmd_t cmd;
    bool prefixed;
    if (!vcmd_decode(id, &cmd, &prefixed)) return VC_NONE;
    if (cmd == VC_WAKE) {
        if (ai_ready) {
            l->armed = false;
            return VC_ASK;
        }
        l->armed = true;
        l->armed_at = now_ms;
        return VC_WAKE;
    }
    if (prefixed || waiting(l, now_ms)) {
        l->armed = false;
        return cmd;
    }
    l->armed = false;   /* a stale wait is over either way */
    return VC_NONE;
}

bool vlisten_expired(vlisten_t *l, uint32_t now_ms)
{
    if (!l->armed || waiting(l, now_ms)) return false;
    l->armed = false;
    return true;
}

void vlisten_cancel(vlisten_t *l) { l->armed = false; }
