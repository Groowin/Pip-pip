// SPDX-License-Identifier: MIT
#include <stdio.h>
#include <string.h>

#include "profile.h"

static int failures, checks;
#define CHECK(c)                                                       \
    do {                                                               \
        checks++;                                                      \
        if (!(c)) {                                                    \
            fprintf(stderr, "%s:%d: CHECK(%s)\n", __FILE__, __LINE__, #c); \
            failures++;                                                \
        }                                                              \
    } while (0)

static profile_t p;
static netcfg_t net;
static unsigned changed;
static char err[32];

static pl_result_t line(const char *l)
{
    changed = 0xFF;
    strcpy(err, "?");
    return profile_line(l, &p, &net, &changed, err, sizeof(err));
}

static void reset(void)
{
    profile_init(&p);
    memset(&net, 0, sizeof(net));
}

static void test_not_ours(void)
{
    reset();
    CHECK(line("") == PL_NONE);
    CHECK(line("I (1234) bota: hello") == PL_NONE);
    CHECK(line("EDITHX {}") == PL_NONE);
    CHECK(line("edith ?") == PL_NONE);
    CHECK(line(NULL) == PL_NONE);
    CHECK(line("EDITH ?") == PL_QUERY);
    CHECK(line("EDITH ?\r") == PL_QUERY);
    CHECK(line("  EDITH ?") == PL_QUERY);
}

static void test_profile_fields(void)
{
    reset();
    CHECK(line("EDITH {\"owner\":\"Алмас\",\"phone\":\"+7 (701) 123-45-67\",\"link\":\"https://t.me/almas\","
               "\"bday\":\"05-14\"}") == PL_SAVED);
    CHECK(changed == PL_CHANGED_PROFILE);
    CHECK(!strcmp(p.owner, "Алмас") && !strcmp(p.phone, "+7 (701) 123-45-67"));
    CHECK(!strcmp(p.link, "https://t.me/almas") && p.bday_m == 5 && p.bday_d == 14);
    CHECK(profile_birthday(&p, 5, 14) && !profile_birthday(&p, 5, 15));
    /* only the keys given change */
    CHECK(line("EDITH {\"phone\":\"\"}") == PL_SAVED);
    CHECK(p.phone[0] == 0 && !strcmp(p.owner, "Алмас"));
    CHECK(line("EDITH {\"bday\":\"\"}") == PL_SAVED && p.bday_m == 0 && !profile_birthday(&p, 0, 0));
    CHECK(line("EDITH {\"bday\":\"02-29\"}") == PL_SAVED && p.bday_m == 2 && p.bday_d == 29);
    /* whitespace around values and keys, spaces trimmed from the name */
    CHECK(line("EDITH { \"owner\" : \"  Айгерім  \" }") == PL_SAVED && !strcmp(p.owner, "Айгерім"));
    /* escapes */
    CHECK(line("EDITH {\"owner\":\"A\\\"b\\\\c \\u04d8\"}") == PL_SAVED);
    CHECK(!strcmp(p.owner, "A\"b\\c Ә"));
    CHECK(line("EDITH {\"owner\":\"\\ud83d\\ude00\"}") == PL_SAVED && !strcmp(p.owner, "\xF0\x9F\x98\x80"));
    /* a long name is cut on a character boundary */
    CHECK(line("EDITH {\"owner\":\"ӘӘӘӘӘӘӘӘӘӘӘӘӘӘӘӘӘӘӘӘ\"}") == PL_SAVED);
    CHECK(strlen(p.owner) == 22);
    /* unknown keys are ignored */
    CHECK(line("EDITH {\"owner\":\"Bek\",\"color\":\"red\"}") == PL_SAVED && !strcmp(p.owner, "Bek"));
}

static void test_rejects(void)
{
    reset();
    line("EDITH {\"owner\":\"Bek\",\"link\":\"https://a.kz\"}");
    const char *bad[][2] = {
        { "EDITH {\"link\":\"javascript:alert(1)\"}", "link" },
        { "EDITH {\"link\":\"https://a b\"}", "link" },
        { "EDITH {\"phone\":\"call me\"}", "phone" },
        { "EDITH {\"bday\":\"13-01\"}", "bday" },
        { "EDITH {\"bday\":\"02-30\"}", "bday" },
        { "EDITH {\"bday\":\"5-14\"}", "bday" },
        { "EDITH {\"owner\":\"a\\nb\"}", "owner" },
        { "EDITH {\"pass\":\"short\"}", "pass" },
        { "EDITH {\"ssid\":\"123456789012345678901234567890123\"}", "ssid" },
        { "EDITH {\"bridge\":\"ftp://x\"}", "bridge" },
        { "EDITH {\"owner\":5}", "owner" },
        { "EDITH {\"owner\":\"x\"", "json" },
        { "EDITH {owner:\"x\"}", "json" },
        { "EDITH {\"owner\":\"x\"} trailing", "json" },
        { "EDITH [1]", "json" },
        { "EDITH {\"owner\":\"\\u00\"}", "json" },
    };
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
        CHECK(line(bad[i][0]) == PL_ERROR);
        if (strcmp(err, bad[i][1])) fprintf(stderr, "  %s -> %s\n", bad[i][0], err);
        CHECK(!strcmp(err, bad[i][1]));
        CHECK(changed == 0);
    }
    /* all or nothing: a good owner with a bad link changes neither */
    CHECK(line("EDITH {\"owner\":\"New\",\"link\":\"nope\"}") == PL_ERROR);
    CHECK(!strcmp(p.owner, "Bek") && !strcmp(p.link, "https://a.kz"));
}

static void test_net(void)
{
    reset();
    CHECK(line("EDITH {\"ssid\":\"Home\",\"pass\":\"password1\",\"bridge\":\"http://192.168.1.5:8000\","
               "\"key\":\"k1\"}") == PL_SAVED);
    CHECK(changed == PL_CHANGED_NET);
    CHECK(!strcmp(net.ssid, "Home") && !strcmp(net.pass, "password1"));
    CHECK(!strcmp(net.bridge, "http://192.168.1.5:8000") && !strcmp(net.key, "k1"));
    CHECK(line("EDITH {\"pass\":\"\"}") == PL_SAVED && net.pass[0] == 0);   /* open network */
    CHECK(line("EDITH {\"owner\":\"A\",\"ssid\":\"B\"}") == PL_SAVED);
    CHECK(changed == (PL_CHANGED_NET | PL_CHANGED_PROFILE));
    /* the same values again: nothing changed, no restart needed */
    CHECK(line("EDITH {\"ssid\":\"B\"}") == PL_SAVED && changed == 0);
}

static void test_reply(void)
{
    reset();
    line("EDITH {\"owner\":\"Ал\\\"мас\",\"bday\":\"01-02\",\"ssid\":\"Home\",\"pass\":\"password1\"}");
    char b[PROFILE_LINE_MAX];
    size_t n = profile_reply(&p, &net, "1.5.0", b, sizeof(b));
    CHECK(n == strlen(b));
    CHECK(!strncmp(b, "EDITH {", 7));
    CHECK(strstr(b, "\"owner\":\"Ал\\\"мас\""));
    CHECK(strstr(b, "\"bday\":\"01-02\""));
    CHECK(strstr(b, "\"ssid\":\"Home\""));
    CHECK(strstr(b, "\"pass\":true"));
    CHECK(strstr(b, "\"fw\":\"1.5.0\""));
    CHECK(!strstr(b, "password1"));
    /* the reply parses back as a valid line (minus pass/fw, which are not strings we keep) */
    profile_t p2 = p;
    CHECK(profile_line(b, &p2, &net, &changed, err, sizeof(err)) != PL_NONE);
    char tiny[16];
    n = profile_reply(&p, &net, "1.5.0", tiny, sizeof(tiny));
    CHECK(n == 0 && tiny[0] == 0);   /* never a cut line */
    reset();
    profile_reply(&p, &net, "1.5.0", b, sizeof(b));
    CHECK(strstr(b, "\"bday\":\"\"") && strstr(b, "\"pass\":false"));
}

static void test_valid(void)
{
    reset();
    CHECK(profile_valid(&p));
    p.version = 7;
    CHECK(!profile_valid(&p));
    reset();
    memset(p.owner, 'x', sizeof(p.owner));
    p.bday_m = 13;
    CHECK(profile_valid(&p) && strlen(p.owner) == sizeof(p.owner) - 1 && p.bday_m == 0 && p.bday_d == 0);
}

int main(void)
{
    test_not_ours();
    test_profile_fields();
    test_rejects();
    test_net();
    test_reply();
    test_valid();
    printf("profile: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
