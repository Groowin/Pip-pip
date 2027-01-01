// SPDX-License-Identifier: MIT
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gb_proto.h"
#include "notif.h"

static int failures, checks;
#define CHECK(c)                                                       \
    do {                                                               \
        checks++;                                                      \
        if (!(c)) {                                                    \
            fprintf(stderr, "%s:%d: CHECK(%s)\n", __FILE__, __LINE__, #c); \
            failures++;                                                \
        }                                                              \
    } while (0)

static gb_event_t ev;

static bool parse(const char *line)
{
    memset(&ev, 0x5A, sizeof(ev));   /* the parser must set every field it reports */
    return gb_parse_line(line, &ev);
}

static void test_notify_text(void)
{
    CHECK(parse("GB({\"t\":\"notify\",\"id\":12,\"src\":\"Telegram\",\"title\":\"\\u0410\\u043b\\u043c\\u0430\\u0441\","
                "\"body\":\"\\u04d9\\u0493\\u049b\\u04a3\\u04e9\\u04b1\\u04af\\u04bb\\u0456\",\"sender\":\"\"})"));
    CHECK(ev.type == GB_NOTIFY && ev.id == 12);
    CHECK(!strcmp(ev.src, "Telegram"));
    CHECK(!strcmp(ev.title, "Алмас"));
    CHECK(!strcmp(ev.body, "әғқңөұүһі"));
    CHECK(!strcmp(ev.sender, ""));

    CHECK(parse("GB({\"t\":\"notify\",\"id\":1,\"body\":\"hi \\uD83D\\uDE00\"})"));
    CHECK(!strcmp(ev.body, "hi \xF0\x9F\x98\x80"));
    CHECK(parse("GB({\"t\":\"notify\",\"id\":1,\"body\":\"caf\\xe9\"})"));
    CHECK(!strcmp(ev.body, "caf\xC3\xA9"));
    CHECK(parse("GB({\"t\":\"notify\",\"id\":1,\"body\":atob(\"SGVsbG8=\")})"));
    CHECK(!strcmp(ev.body, "Hello"));
    CHECK(parse("GB({\"t\":\"notify\",\"id\":1,\"body\":\"a\\nb \\\"q\\\" \\\\ c\\0d\\ve\"})"));
    CHECK(!strcmp(ev.body, "a\nb \"q\" \\ cd\ve"));   /* NUL cannot live in a C string: dropped */
    CHECK(parse("GB({\"t\":\"notify\",\"id\":1,\"body\":\"x\\20y\\x41\"})"));
    CHECK(!strcmp(ev.body, "x\x10yA"));
    /* raw Latin-1 bytes (the phone sends ISO-8859-1) */
    CHECK(parse("GB({\"t\":\"notify\",\"id\":1,\"body\":\"na\xefve\"})"));
    CHECK(!strcmp(ev.body, "na\xC3\xAFve"));
}

static const char *body_of(const char *escaped)
{
    char line[512];
    snprintf(line, sizeof(line), "GB({\"t\":\"notify\",\"id\":1,\"body\":\"%s\"})", escaped);
    CHECK(parse(line));
    return ev.body;
}

static void test_emoji(void)
{
    CHECK(!strcmp(body_of("\\u2764\\ufe0f!"), "\u2764!"));                          /* "as a picture" */
    CHECK(!strcmp(body_of("\\ud83d\\udc4d\\ud83c\\udffd ok"), "\U0001F44D ok"));       /* skin */
    CHECK(!strcmp(body_of("\\ud83e\\udd37\\ud83c\\udffb\\u200d\\u2642\\ufe0fx"), "\U0001F937x"));  /* joined */
    CHECK(!strcmp(body_of("\\ud83d\\udc68\\u200d\\ud83d\\udc69\\u200d\\ud83d\\udc67"), "\U0001F468"));
    CHECK(!strcmp(body_of("\\ud83c\\uddf0\\ud83c\\uddff\\ud83c\\uddf9\\ud83c\\uddf7"), "\U000F011D\U000F01FF"));   /* KZ TR */
    CHECK(!strcmp(body_of("\\ud83c\\uddf0a"), "a"));                                 /* half a flag */
    CHECK(!strcmp(body_of("1\\ufe0f\\u20e3"), "1"));
    CHECK(!strcmp(body_of("\\ud835\\udc00\\ud835\\udc1b\\uff01"), "Ab!"));             /* dressed up letters */
    CHECK(!strcmp(body_of("a\\u200db"), "ab"));                                        /* not an emoji before it */
    CHECK(!strcmp(body_of("\\u2018a\\u2019 \\u201cb\\u201d"), "'a' \"b\""));
}

static void test_edith_app(void)
{
    /* several things to do in one answer */
    char line[400], act[GB_ACTION_MAX] = "";
    while (strlen(act) + 9 < sizeof(act)) strcat(act, "volume:5;");
    snprintf(line, sizeof(line), "GB({\"t\":\"ai\",\"line\":\"Hi\",\"action\":\"%s\"})", act);
    CHECK(parse(line) && !strcmp(ev.sender, act));
    CHECK(parse("GB({\"t\":\"edith\",\"ai\":true,\"owner\":\"\\u0410\\u043b\\u043c\\u0430\\u0441\"})"));
    CHECK(ev.type == GB_APP && ev.on && !strcmp(ev.title, "Алмас"));
    CHECK(parse("GB({\"t\":\"edith\",\"ai\":false})") && !ev.on && !ev.title[0]);
    CHECK(parse("GB({\"t\":\"ai\",\"line\":\"Hi\",\"asks\":true,\"more\":true,\"voice\":true})"));
    CHECK(ev.type == GB_AI && ev.on && ev.asks && ev.more && ev.spoken);
    CHECK(parse("GB({\"t\":\"ai\",\"ok\":true,\"line\":\"Hi\"})") && ev.on && !ev.asks && !ev.more && !ev.spoken);
    CHECK(parse("GB({\"t\":\"say\",\"n\":true})") && ev.type == GB_SAY && ev.on);
    CHECK(parse("GB({\"t\":\"say\",\"n\":false})") && ev.type == GB_SAY && !ev.on);
}

static void test_long_body_cut(void)
{
    size_t cap = 1100 * 6 + 64;
    char *line = malloc(cap);
    strcpy(line, "GB({\"t\":\"notify\",\"id\":3,\"body\":\"");
    for (int i = 0; i < 1100; i++) strcat(line, "\\u049b");
    strcat(line, "\"})");
    CHECK(parse(line));
    size_t n = strlen(ev.body);
    CHECK(n < GB_TEXT_MAX && n >= GB_TEXT_MAX - 3);
    CHECK(n % 2 == 0);                                       /* whole 2-byte letters only */
    unsigned char last = (unsigned char)ev.body[n - 1];
    CHECK(!(last >= 0xC0));
    free(line);

    char s[] = "aқ";            /* 'a' + 2 bytes */
    gb_utf8_cut(s, 2);
    CHECK(!strcmp(s, "a"));
}

static void test_time(void)
{
    CHECK(parse("\x10setTime(1766000000);E.setTimeZone(5);(s=>{s&&(s.timezone=5)&&require('Storage').write('setting.json',s);})(require('Storage').readJSON('setting.json',1))"));
    CHECK(ev.type == GB_TIME && ev.ts == 1766000000 && ev.tz_min == 300);
    CHECK(parse("setTime(1766000000);E.setTimeZone(5.5);"));
    CHECK(ev.tz_min == 330);
    CHECK(parse("setTime(1766000000);E.setTimeZone(-3.5);"));
    CHECK(ev.tz_min == -210);
}

static void test_types(void)
{
    CHECK(parse("GB({\"t\":\"call\",\"cmd\":\"incoming\",\"name\":\"\\u0410\\u043d\\u0430\",\"number\":\"+77011234567\"})"));
    CHECK(ev.type == GB_CALL && ev.call == GB_CALL_INCOMING && !strcmp(ev.title, "Ана") && !strcmp(ev.sender, "+77011234567"));
    CHECK(parse("GB({\"t\":\"call\",\"cmd\":\"end\",\"name\":\"\",\"number\":\"\"})") && ev.call == GB_CALL_END);
    CHECK(parse("GB({\"t\":\"call\",\"cmd\":\"accept\"})") && ev.call == GB_CALL_START);
    CHECK(parse("GB({\"t\":\"call\",\"cmd\":\"\"})") && ev.call == GB_CALL_OTHER);
    CHECK(parse("GB({\"t\":\"musicstate\",\"state\":\"play\",\"position\":12,\"shuffle\":1,\"repeat\":0})"));
    CHECK(ev.type == GB_MUSIC_STATE && ev.playing);
    CHECK(parse("GB({\"t\":\"musicstate\",\"state\":\"pause\"})") && !ev.playing);
    CHECK(parse("GB({\"t\":\"musicinfo\",\"artist\":\"Dimash\",\"album\":\"A\",\"track\":\"SOS\",\"dur\":245,\"c\":-1,\"n\":-1})"));
    CHECK(ev.type == GB_MUSIC_INFO && !strcmp(ev.title, "SOS") && !strcmp(ev.sender, "Dimash") && ev.dur_s == 245);
    CHECK(parse("GB({\"t\":\"weather\",\"temp\":268,\"hi\":273,\"lo\":263,\"hum\":80,\"rain\":10,\"uv\":1,\"code\":600,"
                "\"txt\":\"Snow\",\"wind\":3.5,\"wdir\":180,\"loc\":\"Astana\"})"));
    CHECK(ev.type == GB_WEATHER && ev.temp_c == -5 && ev.hi_c == 0 && ev.lo_c == -10 && ev.hum == 80 && ev.code == 600);
    CHECK(!strcmp(ev.title, "Astana") && !strcmp(ev.body, "Snow"));
    CHECK(parse("GB({\"t\":\"find\",\"n\":true})") && ev.type == GB_FIND && ev.on);
    CHECK(parse("GB({\"t\":\"find\",\"n\":false})") && !ev.on);
    CHECK(parse("GB({\"t\":\"notify-\",\"id\":7})") && ev.type == GB_NOTIFY_DEL && ev.id == 7);
    CHECK(parse("GB({\"t\":\"calendar\",\"id\":5,\"type\":0,\"timestamp\":1766050000,\"durationInSeconds\":3600,"
                "\"title\":\"Meet\",\"description\":\"\",\"location\":\"Room\",\"calName\":\"x\",\"color\":-1,\"allDay\":true})"));
    CHECK(ev.type == GB_CALENDAR && ev.id == 5 && ev.ts == 1766050000 && ev.dur_s == 3600 && ev.all_day);
    CHECK(!strcmp(ev.title, "Meet"));
    CHECK(parse("GB({\"t\":\"calendar-\",\"id\":5})") && ev.type == GB_CALENDAR_DEL && ev.id == 5);
    /* nested values and unknown keys are skipped */
    CHECK(parse("GB({\"t\":\"notify\",\"x\":{\"a\":[1,2,{\"b\":null}]},\"id\":9,\"title\":\"T\"})") && ev.id == 9);
    CHECK(parse("GB({t:\"notify\",aVeryLongUnquotedKeyNameThatGoesOn:1,id:8})") && ev.id == 8);
    /* navigation: what onSetNavigationInfo sends; without an instruction or an action the route ended */
    CHECK(parse("GB({\"t\":\"nav\",\"instr\":\"\\u0410\\u0431\\u0430\\u0439\",\"distance\":\"650 m\",\"action\":\"left_slight\",\"eta\":\"08:39\"})"));
    CHECK(ev.type == GB_NAV && ev.on && ev.nav == GB_NAV_LEFT_SLIGHT);
    CHECK(!strcmp(ev.title, "Абай") && !strcmp(ev.sender, "650 m") && !strcmp(ev.src, "08:39"));
    CHECK(parse("GB({\"t\":\"nav\",\"instr\":\"X\",\"distance\":\"\",\"action\":\"roundabout_straight\"})") &&
          ev.nav == GB_NAV_ROUND_STRAIGHT);
    CHECK(parse("GB({\"t\":\"nav\",\"instr\":\"X\",\"distance\":1234,\"action\":\"finish\"})"));
    CHECK(ev.nav == GB_NAV_FINISH && !strcmp(ev.sender, "1.2 km") && !ev.src[0]);
    CHECK(parse("GB({\"t\":\"nav\",\"distance\":80,\"action\":\"teleport\"})"));   /* unknown: straight on */
    CHECK(ev.on && ev.nav == GB_NAV_CONTINUE && !strcmp(ev.sender, "80 m"));
    CHECK(parse("GB({\"t\":\"nav\"})") && ev.type == GB_NAV && !ev.on);
    CHECK(parse("GB({\"t\":\"nav\",\"distance\":\"\"})") && !ev.on);
    CHECK(ev.along == -1);
    CHECK(parse("GB({\"t\":\"nav\",\"instr\":\"X\",\"along\":420})") && ev.along == 420);
    CHECK(parse("GB({\"t\":\"nav\",\"instr\":\"X\",\"along\":-7})") && ev.along == 0);
    CHECK(parse("GB({\"t\":\"nav\",\"instr\":\"X\",\"along\":1e9})") && ev.along == 1000);
    /* the whole way: at least two points, never more than there is room for */
    CHECK(parse("GB({\"t\":\"path\",\"icon\":\"AAD/gP//\",\"instr\":\"Mega\",\"distance\":\"4,6 km\",\"eta\":\"13 min\"})"));
    CHECK(ev.type == GB_PATH && ev.icon_len == 6 && (uint8_t)ev.body[2] == 255 && (uint8_t)ev.body[3] == 128);
    CHECK(!strcmp(ev.title, "Mega") && !strcmp(ev.sender, "4,6 km") && !strcmp(ev.src, "13 min"));
    CHECK(!parse("GB({\"t\":\"path\",\"icon\":\"AAA=\"})"));
    CHECK(!parse("GB({\"t\":\"path\",\"icon\":\"AAD/\"})"));
    CHECK(!parse("GB({\"t\":\"path\"})"));
    {
        char big[600] = "GB({\"t\":\"path\",\"icon\":\"";
        size_t n = strlen(big);
        memset(big + n, 'A', 196);                              /* 147 bytes */
        strcpy(big + n + 196, "\"})");
        CHECK(!parse(big));
        strcpy(big + n + 192, "\"})");                           /* 144: 72 points */
        CHECK(parse(big) && ev.icon_len == GB_PATH_MAX * 2);
    }
    /* the streets around the owner, and where the owner is */
    CHECK(parse("GB({\"t\":\"map\",\"id\":3,\"icon\":\"AAAAAAAAAAAAAgAAAAAKAAoA\"})"));
    CHECK(ev.type == GB_MAP && ev.id == 3 && ev.icon_len == 18 && ev.body[9] == 2 && ev.body[14] == 10);
    CHECK(!parse("GB({\"t\":\"map\",\"id\":3})"));
    CHECK(!parse("GB({\"t\":\"map\",\"id\":3,\"icon\":\"AAAA\"})"));
    {
        static char big[4200];
        strcpy(big, "GB({\"t\":\"map\",\"icon\":\"");
        const size_t n = strlen(big);
        memset(big + n, 'A', 2732);                             /* 2049 bytes: more than there is room for */
        strcpy(big + n + 2732, "\"})");
        CHECK(!parse(big));
        strcpy(big + n + 2728, "\"})");                         /* 2046 */
        CHECK(!parse(big));                                     /* room enough, but lines of no points */
    }
    CHECK(parse("GB({\"t\":\"pos\",\"id\":3,\"x\":12.5,\"y\":-40,\"dir\":87,\"kmh\":54,\"limit\":50,\"over\":true,\"low\":9})"));
    CHECK(ev.type == GB_POS && ev.id == 3 && ev.x == 12.5f && ev.y == -40 && ev.dir == 87);
    CHECK(ev.kmh == 54 && ev.limit == 50 && ev.over && ev.low == 9);
    CHECK(parse("GB({\"t\":\"pos\",\"x\":1,\"y\":2})") && ev.dir == -1 && ev.kmh == -1 && !ev.limit && !ev.over && !ev.low);
    CHECK(parse("GB({\"t\":\"pos\",\"x\":1,\"y\":2,\"kmh\":1e9,\"dir\":1e9,\"limit\":-4,\"low\":1e9})") && ev.kmh == 999 && ev.dir == -1 && !ev.limit && ev.low == 100);
    CHECK(!parse("GB({\"t\":\"pos\",\"kmh\":5})"));              /* nowhere */
    CHECK(!parse("GB({\"t\":\"pos\",\"x\":1e30,\"y\":2})"));
    CHECK(parse("GB({\"t\":\"say\",\"n\":true,\"music\":true})") && ev.type == GB_SAY && ev.on && ev.music);
    CHECK(parse("GB({\"t\":\"say\",\"n\":true})") && !ev.music);
    CHECK(!parse("GB({\"t\":\"vibrate\",\"n\":2})"));
    CHECK(!parse("GB({\"t\":"));
    CHECK(!parse("GB({\"t\":\"notify\",\"body\":\"unterminated"));
    CHECK(!parse("GB({\"t\":\"notify\",\"x\":[[[[[[[[1]]]]]]]]})"));   /* too deep */
    CHECK(!parse(""));
    CHECK(!parse("print(1)"));
}

/* ---- line framing ---- */
static int n_lines;
static char last_line[2048];
static void on_line(const char *line, void *u)
{
    (void)u;
    n_lines++;
    snprintf(last_line, sizeof(last_line), "%s", line);
}

static void feed_chunks(gb_rx_t *rx, const char *s, size_t chunk)
{
    size_t len = strlen(s);
    for (size_t i = 0; i < len; i += chunk) {
        size_t k = len - i < chunk ? len - i : chunk;
        gb_rx_feed(rx, (const uint8_t *)s + i, k, on_line, NULL);
    }
}

static void test_rx(void)
{
    const char *line = "\x10GB({\"t\":\"notify\",\"id\":1,\"title\":\"\\u0430\\u0431\",\"body\":\"hello there friend\"})\n";
    const char *want = "GB({\"t\":\"notify\",\"id\":1,\"title\":\"\\u0430\\u0431\",\"body\":\"hello there friend\"})";
    size_t chunks[] = { 20, 1, 128 };
    for (int c = 0; c < 3; c++) {
        gb_rx_t rx;
        gb_rx_init(&rx);
        n_lines = 0;
        feed_chunks(&rx, line, chunks[c]);
        CHECK(n_lines == 1 && !strcmp(last_line, want));
    }
    /* split inside an escape: "\u04" | "30" */
    gb_rx_t rx;
    gb_rx_init(&rx);
    n_lines = 0;
    const char *a = "\x10GB({\"t\":\"notify\",\"id\":1,\"body\":\"\\u04", *b = "30\"})\r\n";
    gb_rx_feed(&rx, (const uint8_t *)a, strlen(a), on_line, NULL);
    gb_rx_feed(&rx, (const uint8_t *)b, strlen(b), on_line, NULL);
    CHECK(n_lines == 1 && parse(last_line) && !strcmp(ev.body, "а"));
    /* two lines in one write */
    n_lines = 0;
    const char *two = "\x10GB({\"t\":\"find\",\"n\":true})\n\x10GB({\"t\":\"notify-\",\"id\":4})\n";
    gb_rx_feed(&rx, (const uint8_t *)two, strlen(two), on_line, NULL);
    CHECK(n_lines == 2 && parse(last_line) && ev.type == GB_NOTIFY_DEL);
    /* a 9 KB line is dropped whole; the next line still works */
    n_lines = 0;
    char *big = malloc(9300);
    strcpy(big, "\x10GB({\"t\":\"notify\",\"id\":1,\"body\":\"");
    memset(big + strlen(big), 'x', 9100);
    big[9100 + 33] = 0;
    strcat(big, "\"})\n");
    feed_chunks(&rx, big, 20);
    CHECK(n_lines == 0);
    feed_chunks(&rx, "\x10GB({\"t\":\"find\",\"n\":false})\n", 20);
    CHECK(n_lines == 1 && parse(last_line) && ev.type == GB_FIND && !ev.on);
    free(big);
    /* empty lines and bare \r\n are not reported */
    n_lines = 0;
    gb_rx_feed(&rx, (const uint8_t *)"\r\n\n\x10\n", 5, on_line, NULL);
    CHECK(n_lines == 0);
}

/* Gadgetbridge asks for our calendar ids after setting the time; we answer with the ids we hold,
 * it deletes the stale ones and sends the missing ones. */
static void test_cal_sync(void)
{
    CHECK(parse("GB({\"t\":\"force_calendar_sync_start\"})") && ev.type == GB_CAL_SYNC);
    char b[128];
    const int64_t ids[] = { 12, 7000000001LL, -3 };
    size_t n = gb_fmt_cal_sync(b, sizeof(b), ids, 3);
    CHECK(!strcmp(b, "\r\n{\"t\":\"force_calendar_sync\",\"ids\":[12,7000000001,-3]}\r\n") && n == strlen(b));
    n = gb_fmt_cal_sync(b, sizeof(b), NULL, 0);
    CHECK(!strcmp(b, "\r\n{\"t\":\"force_calendar_sync\",\"ids\":[]}\r\n") && n == strlen(b));
    /* too small for every id: the ids that fit, still valid JSON */
    char s[48];
    n = gb_fmt_cal_sync(s, sizeof(s), ids, 3);
    CHECK(n == strlen(s) && n < sizeof(s));
    CHECK(strstr(s, "\"ids\":[12]}\r\n") != NULL);
    char t[8];
    n = gb_fmt_cal_sync(t, sizeof(t), ids, 3);
    CHECK(n == 0 && t[0] == 0);         /* not even the frame fits: nothing */
}

static void test_fmt(void)
{
    char b[128];
    size_t n = gb_fmt_music(b, sizeof(b), "next");
    CHECK(!strcmp(b, "\r\n{\"t\":\"music\",\"n\":\"next\"}\r\n") && n == strlen(b));
    gb_fmt_status(b, sizeof(b), 57, true);
    CHECK(strstr(b, "\"t\":\"status\"") && strstr(b, "\"bat\":57") && strstr(b, "\"chg\":1"));
    gb_fmt_notify(b, sizeof(b), "dismiss", 42);
    CHECK(strstr(b, "\"t\":\"notify\"") && strstr(b, "\"n\":\"dismiss\"") && strstr(b, "\"id\":42"));
    gb_fmt_call(b, sizeof(b), "reject");
    CHECK(!strcmp(b, "\r\n{\"t\":\"call\",\"n\":\"reject\"}\r\n"));
    gb_fmt_find_phone(b, sizeof(b), true);
    CHECK(strstr(b, "\"t\":\"findPhone\"") && strstr(b, "\"n\":true"));
    gb_fmt_steps(b, sizeof(b), 4230);
    CHECK(strstr(b, "\"t\":\"act\"") && strstr(b, "\"stp\":4230") && strstr(b, "\"rt\":1"));
    gb_fmt_version(b, sizeof(b), "1.2.0");
    CHECK(strstr(b, "\"t\":\"ver\"") && strstr(b, "\"fw\":\"1.2.0\""));
    char s[10];
    n = gb_fmt_music(s, sizeof(s), "next");
    CHECK(n == strlen(s) && n < sizeof(s));
}

/* every prefix of real lines, and random bytes: never a crash or an ASan report */
static void test_garbage(void)
{
    const char *lines[] = {
        "GB({\"t\":\"notify\",\"id\":1,\"title\":\"\\u0410\",\"body\":atob(\"SGVsbG8=\"),\"x\":[{\"a\":\"\\uD83D\\uDE00\"}]})",
        "setTime(1766000000);E.setTimeZone(5.5);",
        "GB({\"t\":\"weather\",\"temp\":268.5,\"txt\":\"\\x41\\101\"})",
    };
    char buf[256];
    for (size_t l = 0; l < 3; l++)
        for (size_t n = 0; n <= strlen(lines[l]); n++) {
            char *h = malloc(n + 1);
            memcpy(h, lines[l], n);
            h[n] = 0;
            gb_parse_line(h, &ev);
            free(h);
        }
    /* a line that ends right after a backslash, inside nested values, in an exact-size buffer */
    const char *cut = "GB({\"t\":\"notify\",\"x\":[\"a\\";
    char *exact = malloc(strlen(cut) + 1);
    strcpy(exact, cut);
    CHECK(!gb_parse_line(exact, &ev));
    free(exact);
    uint32_t x = 1;
    for (int i = 0; i < 200000; i++) {
        size_t n = 3 + (x % 120);
        memcpy(buf, "GB(", 3);
        for (size_t k = 3; k < n; k++) {
            x ^= x << 13; x ^= x >> 17; x ^= x << 5;
            static const char alpha[] = "{}[]\":,\\'abtnux0123456789.-atob(\x10\xff";
            buf[k] = alpha[x % (sizeof(alpha) - 1)];
        }
        buf[n] = 0;
        char *h = malloc(n + 1);   /* exact size, so ASan sees any read past the end */
        memcpy(h, buf, n + 1);
        gb_parse_line(h, &ev);
        free(h);
    }
    CHECK(1);
}

static gb_event_t note(int64_t id, const char *src, const char *title, const char *sender, const char *body)
{
    gb_event_t e;
    memset(&e, 0, sizeof(e));
    e.type = GB_NOTIFY;
    e.id = id;
    snprintf(e.src, sizeof(e.src), "%s", src);
    snprintf(e.title, sizeof(e.title), "%s", title);
    snprintf(e.sender, sizeof(e.sender), "%s", sender);
    snprintf(e.body, sizeof(e.body), "%s", body);
    return e;
}

static void test_store(void)
{
    static notif_store_t st;
    notif_init(&st);
    CHECK(st.count == 0 && notif_get(&st, 0) == NULL && notif_unread(&st) == 0);
    char b[16];
    for (int i = 1; i <= 21; i++) {
        snprintf(b, sizeof(b), "msg %d", i);
        gb_event_t e = note(i, "SMS", "", "", b);
        CHECK(notif_add(&st, &e, 1000 + i) != NULL);
    }
    CHECK(st.count == NOTIF_MAX);
    CHECK(notif_get(&st, 0)->id == 21 && !strcmp(notif_get(&st, 0)->body, "msg 21"));
    CHECK(notif_get(&st, NOTIF_MAX - 1)->id == 2);          /* id 1 dropped: oldest goes first */
    CHECK(notif_get(&st, NOTIF_MAX) == NULL && notif_get(&st, -1) == NULL);
    CHECK(notif_unread(&st) == 20);

    gb_event_t e = note(5, "SMS", "", "", "edited");
    const notif_t *n = notif_add(&st, &e, 2000);
    CHECK(st.count == NOTIF_MAX && n->id == 5 && !strcmp(n->body, "edited"));
    int found = 0;
    for (int i = 0; i < st.count; i++) found += notif_get(&st, i)->id == 5;
    CHECK(found == 1);

    CHECK(!notif_remove(&st, 999) && st.count == NOTIF_MAX);
    CHECK(notif_remove(&st, 10) && st.count == NOTIF_MAX - 1);
    for (int i = 0; i < st.count; i++) CHECK(notif_get(&st, i)->id != 10);
    /* order is kept: newest first */
    for (int i = 1; i < st.count; i++) CHECK(notif_get(&st, i - 1)->id > notif_get(&st, i)->id);
    CHECK(notif_get(&st, 0)->id == 21);

    notif_mark_read(&st, 21);
    notif_mark_read(&st, 21);
    notif_mark_read(&st, 777);
    CHECK(notif_unread(&st) == st.count - 1);
    /* adding after a removal still drops the oldest only when full */
    e = note(30, "SMS", "", "", "new");
    notif_add(&st, &e, 3000);
    CHECK(st.count == NOTIF_MAX && notif_get(&st, 0)->id == 30 && notif_get(&st, NOTIF_MAX - 1)->id == 2);

    /* title: sender, else title, else src */
    e = note(40, "WhatsApp", "Group", "Алмас", "x");
    CHECK(!strcmp(notif_add(&st, &e, 1)->title, "Алмас"));
    e = note(41, "WhatsApp", "Group", "", "x");
    CHECK(!strcmp(notif_add(&st, &e, 1)->title, "Group"));
    e = note(42, "WhatsApp", "", "", "x");
    const notif_t *w = notif_add(&st, &e, 1);
    CHECK(!strcmp(w->title, "WhatsApp") && !strcmp(w->src, "WhatsApp") && w->at == 1 && w->unread);

    notif_clear(&st);
    CHECK(st.count == 0 && notif_unread(&st) == 0 && notif_get(&st, 0) == NULL);
    CHECK(!notif_remove(&st, 42));
}

static void test_helpers(void)
{
    /* clock: set when ours is not valid, or off by more than 2 s */
    CHECK(gb_should_set_clock(false, 1000, 1000));
    CHECK(!gb_should_set_clock(true, 1000, 1002));
    CHECK(!gb_should_set_clock(true, 1002, 1000));
    CHECK(gb_should_set_clock(true, 1000, 1003));
    CHECK(gb_should_set_clock(true, 1003, 1000));

    /* steps: nothing when unchanged, else the delta (or the new total after a daily reset) */
    char out[96];
    CHECK(gb_steps_report(500, 500, out, sizeof(out)) == 0);
    size_t n = gb_steps_report(500, 620, out, sizeof(out));
    CHECK(n > 0 && n == strlen(out));
    CHECK(!strcmp(out, "\r\n{\"t\":\"act\",\"stp\":120,\"rt\":1}\r\n"));
    gb_steps_report(9000, 40, out, sizeof(out));
    CHECK(!strcmp(out, "\r\n{\"t\":\"act\",\"stp\":40,\"rt\":1}\r\n"));
    CHECK(gb_steps_report(1, 2, out, 4) < 4 && strlen(out) < 4);
}

/* What only the Edith app sends. */
static void test_app(void)
{
    gb_event_t e;
    CHECK(gb_parse_line("GB({\"t\":\"edith\",\"ai\":true})", &e) && e.type == GB_APP && e.on);
    CHECK(gb_parse_line("GB({\"t\":\"edith\"})", &e) && e.type == GB_APP && !e.on);
    CHECK(gb_parse_line("GB({\"t\":\"ai\",\"face\":\"love\",\"heard\":\"\\u0441\",\"line\":\"\\u04d9\\u0436\","
                        "\"action\":\"remind:water:60\"})", &e));
    CHECK(e.type == GB_AI && e.on && !strcmp(e.src, "love") && !strcmp(e.title, "с") && !strcmp(e.body, "әж"));
    CHECK(!strcmp(e.sender, "remind:water:60"));
    CHECK(gb_parse_line("GB({\"t\":\"ai\",\"ok\":false,\"line\":\"x\"})", &e) && e.type == GB_AI && !e.on);

    /* the longest answer fits a line, with every letter escaped */
    static char line[4096];
    static gb_rx_t rx;
    strcpy(line, "GB({\"t\":\"ai\",\"face\":\"surprised\",\"action\":\"remind:water:60\",\"heard\":\"");
    for (int i = 0; i < 47; i++) strcat(line, "\\u0441");
    strcat(line, "\",\"line\":\"");
    for (int i = 0; i < 255; i++) strcat(line, "\\u0441");
    strcat(line, "\"})");
    CHECK(strlen(line) + 1 < sizeof(rx.buf));
    CHECK(gb_parse_line(line, &e) && strlen(e.body) == 510 && strlen(e.title) == 94);

    /* the map's arrow */
    strcpy(line, "GB({\"t\":\"nav\",\"instr\":\"A\",\"distance\":\"5 m\",\"icon\":\"");
    const size_t at = strlen(line);
    for (int i = 0; i < (GB_ICON_BYTES + 2) / 3 * 4 - 2; i++) line[at + (size_t)i] = i ? 'A' : '/';
    strcpy(line + at + (GB_ICON_BYTES + 2) / 3 * 4 - 2, "==\"})");
    CHECK(gb_parse_line(line, &e) && e.type == GB_NAV && e.icon_len == GB_ICON_BYTES);
    CHECK((uint8_t)e.body[0] == 0xFC && e.body[1] == 0 && !strcmp(e.title, "A"));
    CHECK(gb_parse_line("GB({\"t\":\"nav\",\"instr\":\"A\",\"icon\":\"AAAA\"})", &e) && e.icon_len == 0);

    char out[128];
    gb_fmt_voice(out, sizeof(out), "start", 0, NULL);
    CHECK(!strcmp(out, "\r\n{\"t\":\"voice\",\"n\":\"start\"}\r\n"));
    gb_fmt_voice(out, sizeof(out), "end", 32000, "{\"a\":1}");
    CHECK(!strcmp(out, "\r\n{\"t\":\"voice\",\"n\":\"end\",\"samples\":32000,\"st\":{\"a\":1}}\r\n"));
}

int main(void)
{
    test_app();
    test_helpers();
    test_store();
    test_garbage();
    test_notify_text();
    test_emoji();
    test_edith_app();
    test_long_body_cut();
    test_time();
    test_types();
    test_rx();
    test_fmt();
    test_cal_sync();
    printf("gb: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
