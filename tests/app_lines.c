// SPDX-License-Identifier: MIT
// Reads the lines the phone app writes (app/build/app_lines.txt, made by its LinkTest) with the firmware's own
// parser. Run: make -C tests app_lines && tests/app_lines app/build/app_lines.txt
#include <stdio.h>
#include <string.h>

#include "gb_proto.h"

static int n, failures;
static gb_event_t ev;
#define WANT(c) do { if (!(c)) { printf("line %d (type %d): %s\n", n, (int)ev.type, #c); failures++; } } while (0)

static void on_line(const char *l, void *u)
{
    (void)u;
    n++;
    if (!gb_parse_line(l, &ev)) {
        printf("line %d not understood: %.80s\n", n, l);
        failures++;
        return;
    }
    switch (n) {
    case 1: WANT(ev.type == GB_TIME && ev.ts == 1798700000 && ev.tz_min == 300); break;
    case 2: WANT(ev.type == GB_APP && ev.on); break;
    case 3: WANT(ev.type == GB_CAL_SYNC); break;
    case 4: WANT(ev.type == GB_NOTIFY && ev.id == 4000000001 && !strcmp(ev.title, "Әлия \"Ә\"") && strstr(ev.body, "https://a.kz")); break;
    case 5: WANT(ev.type == GB_NOTIFY && strlen(ev.body) > 480 && strlen(ev.title) > 90); break;
    case 6: WANT(ev.type == GB_NOTIFY_DEL && ev.id == 4000000001); break;
    case 7: WANT(ev.type == GB_CALL && ev.call == GB_CALL_INCOMING && !strcmp(ev.title, "Мама")); break;
    case 8: WANT(ev.type == GB_MUSIC_INFO && !strcmp(ev.title, "S.O.S") && !strcmp(ev.sender, "Димаш")); break;
    case 9: WANT(ev.type == GB_MUSIC_STATE && ev.playing); break;
    case 10: WANT(ev.type == GB_WEATHER && ev.temp_c == -7 && ev.lo_c == -12 && !strcmp(ev.title, "Алматы") && !strcmp(ev.body, "Қар")); break;
    case 11: WANT(ev.type == GB_FIND && ev.on); break;
    case 12: WANT(ev.type == GB_CALENDAR && ev.id == 77 && ev.ts == 1798701000 && ev.dur_s == 3600); break;
    case 13: WANT(ev.type == GB_CALENDAR_DEL && ev.id == 77); break;
    case 14: WANT(ev.type == GB_NAV && ev.on && ev.icon_len == GB_ICON_BYTES && (unsigned char)ev.body[200] == 200 && !strcmp(ev.src, "11:55") && !strcmp(ev.sender, "650 м")); break;
    case 15: WANT(ev.type == GB_NAV && !ev.on); break;
    case 16: WANT(ev.type == GB_AI && ev.on && !strcmp(ev.sender, "timer:300") && !strcmp(ev.src, "happy") && !strcmp(ev.body, "Жарайды!")); break;
    case 17: WANT(ev.type == GB_AI && ev.on && strlen(ev.body) > 380); break;
    case 18: WANT(ev.type == GB_AI && !ev.on && !strcmp(ev.body, "Интернет жоқ.")); break;
    case 19: WANT(ev.type == GB_APP && ev.on && !strcmp(ev.title, "Алмас")); break;
    case 20: WANT(ev.type == GB_NOTIFY && strlen(ev.body) > 1890); break;
    case 21: WANT(ev.type == GB_AI && ev.on && ev.asks && ev.more && ev.spoken && strlen(ev.body) > 1090); break;
    case 22: WANT(ev.type == GB_SAY && ev.on); break;
    case 23: WANT(ev.type == GB_SAY && !ev.on); break;
    case 24: WANT(ev.type == GB_PATH && ev.icon_len == 144 && (unsigned char)ev.body[143] == (143 * 3 & 255)); break;
    case 25: WANT(ev.type == GB_NAV && ev.on && ev.along == 420); break;
    case 26: WANT(ev.type == GB_SAY && ev.on && ev.music); break;
    case 27: WANT(ev.type == GB_NAV && ev.on && ev.along == -1); break;
    case 28: WANT(ev.type == GB_MAP && ev.id == 3 && ev.icon_len > 1700 && ev.body[8] == 0); break;
    case 29: WANT(ev.type == GB_POS && ev.id == 3 && ev.x > 1234.5f && ev.x < 1234.7f && ev.y == -40 && ev.dir == 87 && ev.kmh == 54 && ev.limit == 50 && ev.over && ev.low == 9); break;
    case 30: WANT(ev.type == GB_POS && ev.id == 4 && ev.dir == -1 && ev.kmh == -1 && !ev.limit && !ev.over && !ev.low); break;
    default: break;
    }
}

int main(int argc, char **argv)
{
    FILE *f = argc > 1 ? fopen(argv[1], "rb") : NULL;
    if (!f) return 2;
    static gb_rx_t rx;
    gb_rx_init(&rx);
    uint8_t buf[244];
    size_t k;
    while ((k = fread(buf, 1, sizeof(buf), f)) > 0) gb_rx_feed(&rx, buf, k, on_line, NULL);
    fclose(f);
    WANT(n == 30);
    printf("app lines: %d read, %d failures\n", n, failures);
    return failures != 0;
}
