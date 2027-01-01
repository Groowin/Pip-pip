// SPDX-License-Identifier: MIT
// Gadgetbridge "Bangle.js" protocol: the Android app sends JavaScript-ish lines (GB({...}), setTime(...))
// over the Nordic UART service; the device answers with JSON lines. Pure C, host-tested.
// Notification text is only ever parsed here and shown on the device: it is never sent anywhere.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define GB_TEXT_MAX 2048   /* UTF-8 bytes incl. NUL, cut on a code point boundary */

#define GB_ACTION_MAX 160  /* what the AI wants done, several at once (core/devcmd.h) */

typedef enum { GB_NONE = 0, GB_NOTIFY, GB_NOTIFY_DEL, GB_CALL, GB_MUSIC_INFO, GB_MUSIC_STATE,
               GB_WEATHER, GB_FIND, GB_CALENDAR, GB_CALENDAR_DEL, GB_TIME, GB_CAL_SYNC, GB_NAV,
               GB_APP, GB_AI, GB_SAY, GB_PATH, GB_MAP, GB_POS } gb_type_t;
typedef enum { GB_CALL_INCOMING, GB_CALL_OUTGOING, GB_CALL_START, GB_CALL_END, GB_CALL_OTHER } gb_call_t;
/* The next turn, in the words Gadgetbridge uses for it (gb_proto.c, NAV_WORDS). */
typedef enum { GB_NAV_CONTINUE = 0, GB_NAV_LEFT, GB_NAV_LEFT_SLIGHT, GB_NAV_LEFT_SHARP, GB_NAV_RIGHT,
               GB_NAV_RIGHT_SLIGHT, GB_NAV_RIGHT_SHARP, GB_NAV_KEEP_LEFT, GB_NAV_KEEP_RIGHT, GB_NAV_UTURN_LEFT,
               GB_NAV_UTURN_RIGHT, GB_NAV_OFFROUTE, GB_NAV_ROUND_RIGHT, GB_NAV_ROUND_LEFT, GB_NAV_ROUND_STRAIGHT,
               GB_NAV_ROUND_UTURN, GB_NAV_FINISH, GB_NAV_COUNT } gb_nav_t;

typedef struct {
    gb_type_t type;
    int64_t   id;                          /* notify / calendar id */
    char      src[32], title[96], sender[GB_ACTION_MAX], body[GB_TEXT_MAX];
    /* notify: title, sender, body; call: title = name, sender = number;
     * musicinfo: title = track, sender = artist; weather: title = place, body = description;
     * calendar: title, body = description, sender = location;
     * nav: title = street or instruction, sender = distance to the turn, src = arrival time,
     *      body = the map's own arrow (icon_len bytes, see GB_ICON), when it sends one;
     * The Edith app only (not Gadgetbridge):
     * app: on = it can answer questions (AI), title = the owner's name ("" when not told);
     * ai: src = face, title = what the owner said, body = the answer, sender = action, on = it worked,
     *     asks = Edith speaks first (nobody asked), more = she waits for an answer, spoken = her voice follows;
     * say: her voice begins (on) or ends; the sound itself comes beside these lines, see GB_SOUND; music = a song;
     * path: the whole way before it begins: title = where to, sender = how far, src = how long,
     *       body = its shape, icon_len bytes: x, y of each point, 0..255, north is up;
     * map: the streets around the owner: id = the trip, body = icon_len bytes of a tile (core/navmap.h);
     * pos: where the owner is, once a second: id = the trip, and the fields below */
    gb_call_t call;
    gb_nav_t  nav;
    bool      asks, more, spoken;          /* ai */
    bool      music;                       /* say */
    int16_t   along;                       /* nav: how much of the path is behind, 0..1000; -1 = not told */
    float     x, y;                        /* pos: metres from where the trip began, east and north */
    int16_t   dir, kmh;                    /* pos: degrees from north, speed; -1 = not known */
    int16_t   limit, low;                  /* pos: the speed limit here, the phone's battery when it is low; 0 = none */
    bool      over;                        /* pos: too fast */
    bool      playing, on;                 /* musicstate play / find n / nav: a route is being followed */
    int32_t   temp_c, hi_c, lo_c, hum, rain, code, dur_s;   /* weather (Kelvin - 273), music / event length */
    int64_t   ts;                          /* calendar timestamp, time: unix s */
    int32_t   tz_min;                      /* time: zone offset minutes */
    bool      all_day;
    uint16_t  icon_len;                    /* nav: 0 or GB_ICON_BYTES; path, map: bytes of its shape */
} gb_event_t;

/* The map's arrow: GB_ICON x GB_ICON pixels, 2 bits of cover each, first pixel in the high bits. */
#define GB_ICON       44
#define GB_ICON_BYTES (GB_ICON * GB_ICON / 4)
#define GB_PATH_MAX   72       /* points of a path */

/* 2000 bytes of Kazakh text are 1000 letters of six characters each (\uXXXX), and the title comes on top. */
typedef struct { char buf[8192]; size_t n; bool overflow; } gb_rx_t;

/* A write that begins with this byte is not text: an ADPCM block (core/adpcm.h) of the Edith app's voice.
 * No text ever begins with it. */
#define GB_SOUND 0x01

void   gb_rx_init(gb_rx_t *rx);
/* Feed raw bytes; calls cb for every complete line (without \x10 and \r\n). A line longer than the
 * buffer is dropped whole. */
void   gb_rx_feed(gb_rx_t *rx, const uint8_t *data, size_t len, void (*cb)(const char *line, void *u), void *u);
bool   gb_parse_line(const char *line, gb_event_t *out);      /* false: ignored or malformed */

/* Shortens s in place to at most max bytes without splitting a UTF-8 character. */
void   gb_utf8_cut(char *s, size_t max);

/* Device -> phone lines ("\r\n{json}\r\n"). Return the length written (always NUL-terminated). */
size_t gb_fmt_status(char *out, size_t n, int bat, bool chg);
size_t gb_fmt_music(char *out, size_t n, const char *cmd);
size_t gb_fmt_call(char *out, size_t n, const char *cmd);
size_t gb_fmt_notify(char *out, size_t n, const char *cmd, int64_t id);
size_t gb_fmt_find_phone(char *out, size_t n, bool on);
size_t gb_fmt_steps(char *out, size_t n, uint32_t steps);
/* The owner's question, recorded here and sent beside these lines as ADPCM blocks: "start", then "end" with
 * the number of samples and our state (a JSON object). "cancel": nothing to send. */
size_t gb_fmt_voice(char *out, size_t n, const char *what, uint32_t samples, const char *state_json);
size_t gb_fmt_version(char *out, size_t n, const char *fw);
/* Answer to force_calendar_sync_start (and sent on connect): the calendar ids we hold. As many ids as
 * fit; 0 and "" when not even the empty list fits. */
size_t gb_fmt_cal_sync(char *out, size_t n, const int64_t *ids, int count);

/* Set our clock from the phone's time ts? Yes when ours is not valid or differs by more than 2 s. */
bool   gb_should_set_clock(bool valid, int64_t now, int64_t ts);
/* Step report since the last one: 0 (out = "") when unchanged, else an act line with the delta
 * (the whole new total when the counter went back, e.g. after the daily reset). */
size_t gb_steps_report(uint32_t last_sent, uint32_t now_total, char *out, size_t n);

#ifdef __cplusplus
}
#endif
