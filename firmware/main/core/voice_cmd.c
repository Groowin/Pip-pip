// SPDX-License-Identifier: MIT
#include "voice_cmd.h"

#include <stdio.h>
#include <string.h>

/* The name the way an English, Kazakh or Russian speaker says it: "edit" is how «Эдит» sounds. */
static const vcmd_phrase_t PHRASES[] = {
    { VC_WAKE, "edith", VC_EN },
    { VC_WAKE, "hey edith", VC_EN },
    { VC_WAKE, "hi edith", VC_EN },
    { VC_WAKE, "ok edith", VC_EN },
    { VC_WAKE, "edit", VC_EN },
    { VC_WAKE, "hey edit", VC_EN },
    { VC_WAKE, "edeet", VC_RU },   /* «Эди́т», stressed the Russian way */

    { VC_ASK, "i have a question", VC_EN },
    { VC_ASK, "lets talk", VC_EN },

    { VC_TIME, "what time is it", VC_EN },
    { VC_TIME, "what is the time", VC_EN },

    { VC_TIMER_1, "set a timer for one minute", VC_EN },
    { VC_TIMER_1, "one minute timer", VC_EN },
    { VC_TIMER_3, "set a timer for three minutes", VC_EN },
    { VC_TIMER_3, "three minute timer", VC_EN },
    { VC_TIMER_5, "set a timer for five minutes", VC_EN },
    { VC_TIMER_5, "five minute timer", VC_EN },
    { VC_TIMER_10, "set a timer for ten minutes", VC_EN },
    { VC_TIMER_10, "ten minute timer", VC_EN },
    { VC_TIMER_15, "set a timer for fifteen minutes", VC_EN },
    { VC_TIMER_15, "fifteen minute timer", VC_EN },
    { VC_TIMER_30, "set a timer for thirty minutes", VC_EN },
    { VC_TIMER_30, "thirty minute timer", VC_EN },
    { VC_TIMER_STOP, "stop the timer", VC_EN },
    { VC_TIMER_STOP, "cancel the timer", VC_EN },

    { VC_POMODORO, "start pomodoro", VC_EN },
    { VC_POMODORO, "focus time", VC_EN },

    { VC_MUSIC_PLAY, "play music", VC_EN },
    { VC_MUSIC_PLAY, "resume music", VC_EN },
    { VC_MUSIC_PAUSE, "pause music", VC_EN },
    { VC_MUSIC_PAUSE, "stop music", VC_EN },
    { VC_MUSIC_NEXT, "next song", VC_EN },
    { VC_MUSIC_PREV, "previous song", VC_EN },
    { VC_VOLUME_UP, "volume up", VC_EN },
    { VC_VOLUME_UP, "louder", VC_EN },
    { VC_VOLUME_DOWN, "volume down", VC_EN },
    { VC_VOLUME_DOWN, "quieter", VC_EN },

    { VC_FIND_PHONE, "find my phone", VC_EN },
    { VC_FIND_PHONE, "where is my phone", VC_EN },

    { VC_BREATHE, "breathing exercise", VC_EN },
    { VC_BREATHE, "lets breathe", VC_EN },
    { VC_GAME, "lets play a game", VC_EN },
    { VC_GAME, "play a game", VC_EN },
    { VC_SLEEP, "good night", VC_EN },
    { VC_SLEEP, "go to sleep", VC_EN },
    { VC_HOW_ARE_YOU, "how are you", VC_EN },
    { VC_LOVE, "i love you", VC_EN },
    { VC_LOVE, "good robot", VC_EN },

    /* Kazakh */
    { VC_ASK, "suragim bar", VC_KK },
    { VC_TIME, "sagat neshe", VC_KK },
    { VC_TIME, "wakit kansha", VC_KK },
    { VC_TIMER_1, "bir minutka taymer", VC_KK },
    { VC_TIMER_3, "ush minutka taymer", VC_KK },
    { VC_TIMER_5, "bes minutka taymer", VC_KK },
    { VC_TIMER_10, "on minutka taymer", VC_KK },
    { VC_TIMER_15, "on bes minutka taymer", VC_KK },
    { VC_TIMER_30, "otiz minutka taymer", VC_KK },
    { VC_TIMER_STOP, "taymerdi toktat", VC_KK },
    { VC_POMODORO, "pomodoro kos", VC_KK },
    { VC_MUSIC_PLAY, "muzika kos", VC_KK },
    { VC_MUSIC_PAUSE, "muzikani toktat", VC_KK },
    { VC_MUSIC_NEXT, "kelesi an", VC_KK },
    { VC_MUSIC_PREV, "aldingi an", VC_KK },
    { VC_VOLUME_UP, "kattirak", VC_KK },
    { VC_VOLUME_DOWN, "akirinirak", VC_KK },
    { VC_FIND_PHONE, "telefonimdi tap", VC_KK },
    { VC_BREATHE, "tinis alayik", VC_KK },
    { VC_GAME, "oynayik", VC_KK },
    { VC_SLEEP, "kayirli tun", VC_KK },
    { VC_HOW_ARE_YOU, "kalaysin", VC_KK },
    { VC_HOW_ARE_YOU, "kal kalay", VC_KK },
    { VC_LOVE, "seni jaksi koremin", VC_KK },

    /* Russian */
    { VC_ASK, "u menya vopros", VC_RU },
    { VC_TIME, "skolko vremeni", VC_RU },
    { VC_TIME, "kotoriy chas", VC_RU },
    { VC_TIMER_1, "taymer na odnu minutu", VC_RU },
    { VC_TIMER_3, "taymer na tri minuti", VC_RU },
    { VC_TIMER_5, "taymer na pyat minut", VC_RU },
    { VC_TIMER_10, "taymer na desyat minut", VC_RU },
    { VC_TIMER_15, "taymer na pyatnadtsat minut", VC_RU },
    { VC_TIMER_30, "taymer na tridtsat minut", VC_RU },
    { VC_TIMER_STOP, "ostanovi taymer", VC_RU },
    { VC_POMODORO, "zapusti pomodoro", VC_RU },
    { VC_MUSIC_PLAY, "vklyuchi muziku", VC_RU },
    { VC_MUSIC_PAUSE, "pauza", VC_RU },
    { VC_MUSIC_NEXT, "sleduyushaya pesnya", VC_RU },
    { VC_MUSIC_PREV, "predidushaya pesnya", VC_RU },
    { VC_VOLUME_UP, "gromche", VC_RU },
    { VC_VOLUME_DOWN, "tishe", VC_RU },
    { VC_FIND_PHONE, "naydi moy telefon", VC_RU },
    { VC_BREATHE, "davay dishat", VC_RU },
    { VC_GAME, "davay poigraem", VC_RU },
    { VC_SLEEP, "spokoynoy nochi", VC_RU },
    { VC_HOW_ARE_YOU, "kak dela", VC_RU },
    { VC_LOVE, "ya tebya lyublyu", VC_RU },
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
    const char *name = !prefixed ? "" : p->lang == VC_EN ? "edith " : "edit ";
    int m = snprintf(out, n, "%s%s", name, p->text);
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
