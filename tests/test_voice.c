// SPDX-License-Identifier: MIT
#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "voice_cmd.h"

static int failures, checks;
#define CHECK(c)                                                       \
    do {                                                               \
        checks++;                                                      \
        if (!(c)) {                                                    \
            fprintf(stderr, "%s:%d: CHECK(%s)\n", __FILE__, __LINE__, #c); \
            failures++;                                                \
        }                                                              \
    } while (0)

/* the id of the first phrase for cmd, bare or "edith ..." */
static int id_of(vcmd_t cmd, bool prefixed)
{
    for (int i = 0; i < vcmd_phrase_count(); i++)
        if (vcmd_phrase(i)->cmd == cmd) return vcmd_id(i, prefixed);
    return -1;
}

static void test_phrases(void)
{
    const int n = vcmd_phrase_count();
    CHECK(n > 0);
    bool seen[VC_COUNT] = {0};
    for (int i = 0; i < n; i++) {
        const vcmd_phrase_t *p = vcmd_phrase(i);
        CHECK(p && p->text && p->cmd > VC_NONE && p->cmd < VC_COUNT);
        if (!p || !p->text) continue;
        seen[p->cmd] = true;
        size_t len = strlen(p->text);
        CHECK(len >= 2 && len <= VCMD_PHRASE_MAX);
        for (size_t k = 0; k < len; k++)   /* MultiNet's g2p wants plain lower-case English words */
            CHECK(islower((unsigned char)p->text[k]) || p->text[k] == ' ');
        CHECK(p->text[0] != ' ' && p->text[len - 1] != ' ' && !strstr(p->text, "  "));
        for (int j = 0; j < i; j++) CHECK(strcmp(vcmd_phrase(j)->text, p->text) != 0);

        char buf[VCMD_PHRASE_MAX + 1];
        int m = vcmd_phrase_text(i, true, buf, sizeof(buf));
        CHECK(p->lang == VC_EN || p->lang == VC_KK || p->lang == VC_RU);
        if (p->cmd == VC_WAKE) {
            CHECK(m == 0);                       /* "edith edith" makes no sense */
        } else {
            /* the name as each speaker says it: "Edith" in English, «Эдит» in Kazakh and Russian */
            const char *pre = p->lang == VC_EN ? "edith " : "edit ";
            size_t pl = strlen(pre);
            CHECK(m > 0 && (size_t)m <= VCMD_PHRASE_MAX && strncmp(buf, pre, pl) == 0 &&
                  strcmp(buf + pl, p->text) == 0);
        }
        CHECK(vcmd_phrase_text(i, false, buf, sizeof(buf)) == (int)len && strcmp(buf, p->text) == 0);
        CHECK(vcmd_phrase_text(i, true, buf, 4) <= 0);   /* too small: nothing half-written */
    }
    for (int c = VC_NONE + 1; c < VC_COUNT; c++) CHECK(seen[c]);   /* every command can be said */
    /* ... in English, Kazakh and Russian */
    for (int c = VC_WAKE + 1; c < VC_COUNT; c++) {
        bool lang[3] = { false, false, false };
        for (int i = 0; i < n; i++)
            if (vcmd_phrase(i)->cmd == (vcmd_t)c) lang[vcmd_phrase(i)->lang] = true;
        if (!(lang[VC_EN] && lang[VC_KK] && lang[VC_RU])) fprintf(stderr, "command %d misses a language\n", c);
        CHECK(lang[VC_EN] && lang[VC_KK] && lang[VC_RU]);
    }
    CHECK(vcmd_phrase(-1) == NULL && vcmd_phrase(n) == NULL);

    /* the name itself, the way a Kazakh speaker says it too */
    bool edith = false, hey = false, edit = false, edeet = false;
    for (int i = 0; i < n; i++) {
        const vcmd_phrase_t *p = vcmd_phrase(i);
        if (p->cmd != VC_WAKE) continue;
        edith |= strcmp(p->text, "edith") == 0;
        hey |= strcmp(p->text, "hey edith") == 0;
        edit |= strcmp(p->text, "edit") == 0;
        edeet |= strcmp(p->text, "edeet") == 0;   /* «Эди́т», stressed the Russian way */
    }
    CHECK(edith && hey && edit && edeet);
}

static void test_ids(void)
{
    for (int i = 0; i < vcmd_phrase_count(); i++) {
        for (int pre = 0; pre < 2; pre++) {
            int id = vcmd_id(i, pre);
            if (pre && vcmd_phrase(i)->cmd == VC_WAKE) {
                CHECK(id < 0);
                continue;
            }
            CHECK(id >= 0 && id < VCMD_ID_LIMIT);
            vcmd_t c = VC_NONE;
            bool p = !pre;
            CHECK(vcmd_decode(id, &c, &p) && c == vcmd_phrase(i)->cmd && p == (bool)pre);
        }
    }
    vcmd_t c;
    bool p;
    CHECK(!vcmd_decode(-1, &c, &p));
    CHECK(!vcmd_decode(VCMD_ID_LIMIT, &c, &p));
    CHECK(!vcmd_decode(vcmd_id(0, false) | 1, &c, &p) || vcmd_phrase(0)->cmd != VC_WAKE);
    CHECK(vcmd_id(-1, false) < 0 && vcmd_id(vcmd_phrase_count(), false) < 0);
}

static void test_listen(void)
{
    vlisten_t l = {0};
    const int wake = id_of(VC_WAKE, false);
    const int time_bare = id_of(VC_TIME, false), time_pre = id_of(VC_TIME, true);

    /* a bare command out of nowhere (TV, talk) is ignored */
    CHECK(vlisten_heard(&l, time_bare, 1000, false) == VC_NONE && !l.armed);
    /* "Edith, what time is it" in one breath works any time */
    CHECK(vlisten_heard(&l, time_pre, 1000, false) == VC_TIME && !l.armed);
    /* junk ids are ignored */
    CHECK(vlisten_heard(&l, -1, 1000, false) == VC_NONE);
    CHECK(vlisten_heard(&l, VCMD_ID_LIMIT + 5, 1000, false) == VC_NONE);

    /* "Edith" with the AI bridge: talk to the AI */
    CHECK(vlisten_heard(&l, wake, 2000, true) == VC_ASK && !l.armed);

    /* "Edith" offline: wait for a command */
    CHECK(vlisten_heard(&l, wake, 3000, false) == VC_WAKE && l.armed);
    CHECK(!vlisten_expired(&l, 3000 + VLISTEN_ARM_MS - 1));
    CHECK(vlisten_heard(&l, time_bare, 3000 + VLISTEN_ARM_MS - 1, false) == VC_TIME && !l.armed);
    CHECK(vlisten_heard(&l, time_bare, 3000 + VLISTEN_ARM_MS, false) == VC_NONE);   /* used up */

    /* too late */
    CHECK(vlisten_heard(&l, wake, 10000, false) == VC_WAKE);
    CHECK(vlisten_heard(&l, time_bare, 10000 + VLISTEN_ARM_MS, false) == VC_NONE && !l.armed);

    /* expiry is reported once */
    CHECK(vlisten_heard(&l, wake, 20000, false) == VC_WAKE);
    CHECK(vlisten_expired(&l, 20000 + VLISTEN_ARM_MS) && !l.armed);
    CHECK(!vlisten_expired(&l, 20000 + 2 * VLISTEN_ARM_MS));

    /* saying the name again restarts the wait; a prefixed command while waiting works too */
    CHECK(vlisten_heard(&l, wake, 30000, false) == VC_WAKE);
    CHECK(vlisten_heard(&l, wake, 30000 + VLISTEN_ARM_MS - 10, false) == VC_WAKE && l.armed);
    CHECK(!vlisten_expired(&l, 30000 + VLISTEN_ARM_MS + 10));
    CHECK(vlisten_heard(&l, time_pre, 30000 + VLISTEN_ARM_MS + 20, false) == VC_TIME && !l.armed);

    /* the millisecond clock wraps */
    CHECK(vlisten_heard(&l, wake, UINT32_MAX - 100, false) == VC_WAKE);
    CHECK(!vlisten_expired(&l, 200));
    CHECK(vlisten_heard(&l, time_bare, 200, false) == VC_TIME);

    /* «Эдит, сағат неше» */
    int kk_time = -1;
    for (int i = 0; i < vcmd_phrase_count(); i++)
        if (vcmd_phrase(i)->cmd == VC_TIME && vcmd_phrase(i)->lang == VC_KK) kk_time = vcmd_id(i, true);
    CHECK(kk_time >= 0 && vlisten_heard(&l, kk_time, 40000, false) == VC_TIME);

    /* vlisten_cancel forgets the wait */
    CHECK(vlisten_heard(&l, wake, 50000, false) == VC_WAKE);
    vlisten_cancel(&l);
    CHECK(!l.armed && vlisten_heard(&l, time_bare, 50001, false) == VC_NONE);
}

static void test_timers(void)
{
    CHECK(vcmd_timer_seconds(VC_TIMER_1) == 60);
    CHECK(vcmd_timer_seconds(VC_TIMER_3) == 180);
    CHECK(vcmd_timer_seconds(VC_TIMER_5) == 300);
    CHECK(vcmd_timer_seconds(VC_TIMER_10) == 600);
    CHECK(vcmd_timer_seconds(VC_TIMER_15) == 900);
    CHECK(vcmd_timer_seconds(VC_TIMER_30) == 1800);
    CHECK(vcmd_timer_seconds(VC_TIME) == 0 && vcmd_timer_seconds(VC_NONE) == 0);
}

int main(void)
{
    test_phrases();
    test_ids();
    test_listen();
    test_timers();
    printf("voice: %d phrases, %d checks, %d failures\n", vcmd_phrase_count(), checks, failures);
    return failures ? 1 : 0;
}
