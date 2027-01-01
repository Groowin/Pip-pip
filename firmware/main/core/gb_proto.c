// SPDX-License-Identifier: MIT
#include "gb_proto.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bigvar.h"
#include "navmap.h"
#include "rules.h"

#define MAX_DEPTH 4

/* ===================================== line framing ============================================ */
void gb_rx_init(gb_rx_t *rx) { memset(rx, 0, sizeof(*rx)); }

void gb_rx_feed(gb_rx_t *rx, const uint8_t *data, size_t len, void (*cb)(const char *line, void *u), void *u)
{
    for (size_t i = 0; i < len; i++) {
        uint8_t c = data[i];
        if (c == '\n') {
            if (!rx->overflow) {
                size_t n = rx->n;
                while (n && rx->buf[n - 1] == '\r') n--;
                rx->buf[n] = 0;
                const char *s = rx->buf;
                while (*s == 0x10) s++;   /* DLE: "clear the input line" for Espruino */
                if (*s && cb) cb(s, u);
            }
            rx->n = 0;
            rx->overflow = false;
        } else if (rx->overflow) {
            continue;
        } else if (rx->n + 1 >= sizeof(rx->buf)) {
            rx->overflow = true;   /* too long: drop the whole line, never a partial parse */
            rx->n = 0;
        } else {
            rx->buf[rx->n++] = (char)c;
        }
    }
}

/* ===================================== text helpers ============================================ */
void gb_utf8_cut(char *s, size_t max)
{
    size_t n = strlen(s);
    if (n <= max) return;
    n = max;
    while (n > 0 && ((unsigned char)s[n] & 0xC0) == 0x80) n--;   /* s[n] is a continuation byte */
    s[n] = 0;
}

typedef struct {
    char  *p;
    size_t cap, n;
    bool   full;
    uint32_t last, half;      /* the character before; the first letter of a flag */
    bool   joined;            /* the next one only changes the one before */
} sbuf_t;

static bool is_emoji(uint32_t cp) { return cp >= 0x1F000 || (cp >= 0x2190 && cp < 0x3300) || (cp >= 0xF0000 && cp < 0xF02A4); }

static void put_utf8(sbuf_t *b, uint32_t cp)
{
    if (!b || b->full || cp == 0) return;   /* NUL cannot live in a C string */
    char u[4];
    size_t k;
    if (cp < 0x80) {
        u[0] = (char)cp;
        k = 1;
    } else if (cp < 0x800) {
        u[0] = (char)(0xC0 | (cp >> 6));
        u[1] = (char)(0x80 | (cp & 0x3F));
        k = 2;
    } else if (cp < 0x10000) {
        u[0] = (char)(0xE0 | (cp >> 12));
        u[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
        u[2] = (char)(0x80 | (cp & 0x3F));
        k = 3;
    } else if (cp < 0x110000) {
        u[0] = (char)(0xF0 | (cp >> 18));
        u[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
        u[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
        u[3] = (char)(0x80 | (cp & 0x3F));
        k = 4;
    } else {
        return;
    }
    if (b->n + k >= b->cap) {   /* keep the NUL; never split a character */
        b->full = true;
        return;
    }
    memcpy(b->p + b->n, u, k);
    b->n += k;
    b->p[b->n] = 0;
}

/* A character of a message. An emoji may be several code points; the first one is a picture we have
 * (fonts/font_emoji.c), so what follows it is left out: skin, gender, "as a picture". The two letters of a flag
 * become one code point. Letters dressed up as mathematics or as wide ones become plain. */
static void put_cp(sbuf_t *b, uint32_t cp)
{
    if (!b) return;
    if (cp >= 0x1F1E6 && cp <= 0x1F1FF) {
        if (!b->half) {
            b->half = cp;
            return;
        }
        cp = 0xF0000 + (b->half - 0x1F1E6) * 26 + (cp - 0x1F1E6);
        b->half = 0;
    } else {
        b->half = 0;
    }
    if (cp == 0x200D) {
        b->joined = is_emoji(b->last);
        return;
    }
    if ((cp >= 0xFE00 && cp <= 0xFE0F) || (cp >= 0x1F3FB && cp <= 0x1F3FF) || cp == 0x20E3 || (cp >= 0xE0000 && cp < 0xE0080) ||
        (cp >= 0x200B && cp <= 0x200F) || (cp >= 0x202A && cp <= 0x202E) || (cp >= 0x2060 && cp <= 0x2069) || cp == 0xFEFF)
        return;
    const bool part = b->joined && is_emoji(cp);
    b->joined = false;
    if (part) return;
    if (cp >= 0x1D400 && cp < 0x1D6A4) {
        const uint32_t k = (cp - 0x1D400) % 52;
        cp = k < 26 ? 'A' + k : 'a' + k - 26;
    } else if (cp >= 0x1D7CE && cp <= 0x1D7FF) {
        cp = '0' + (cp - 0x1D7CE) % 10;
    } else if (cp >= 0xFF01 && cp <= 0xFF5E) {
        cp -= 0xFEE0;
    } else if (cp == 0x2028 || cp == 0x2029) {
        cp = '\n';
    } else if (cp >= 0x2000 && cp <= 0x200A) {
        cp = ' ';
    } else if (cp == 0x2010 || cp == 0x2011 || cp == 0x2212) {
        cp = '-';
    } else if (cp == 0x2018 || cp == 0x2019 || cp == 0x2032) {
        cp = '\'';
    } else if (cp >= 0x201C && cp <= 0x201F) {
        cp = '"';
    } else if (cp == 0x2022) {
        cp = 0xB7;
    }
    b->last = cp;
    put_utf8(b, cp);
}

/* ===================================== JS-ish value reader ===================================== */
typedef struct {
    const char *s;
    bool bad;
} rd_t;

static void ws(rd_t *r)
{
    while (*r->s == ' ' || *r->s == '\t' || *r->s == '\r' || *r->s == '\n') r->s++;
}

static int hexv(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static bool hexn(const char *s, int n, uint32_t *out)
{
    uint32_t v = 0;
    for (int i = 0; i < n; i++) {
        int h = hexv(s[i]);
        if (h < 0) return false;
        v = v * 16 + (uint32_t)h;
    }
    *out = v;
    return true;
}

/* "..." or '...' with JS escapes. Writes UTF-8 into b (may be NULL to skip). */
static void read_quoted(rd_t *r, sbuf_t *b)
{
    char q = *r->s++;
    uint32_t hi = 0;   /* pending high surrogate */
    for (;;) {
        unsigned char c = (unsigned char)*r->s;
        if (!c) {
            r->bad = true;   /* unterminated */
            return;
        }
        r->s++;
        if (c == (unsigned char)q) break;
        uint32_t cp;
        if (c != '\\') {
            cp = c;   /* raw byte: the phone sends ISO-8859-1, so a byte is a code point */
        } else {
            char e = *r->s;
            if (!e) {   /* line ends after the backslash: stay on the NUL */
                r->bad = true;
                return;
            }
            r->s++;
            switch (e) {
            case 'b': cp = '\b'; break;
            case 't': cp = '\t'; break;
            case 'n': cp = '\n'; break;
            case 'v': cp = '\v'; break;
            case 'f': cp = '\f'; break;
            case 'r': cp = '\r'; break;
            case 'x':
                if (!hexn(r->s, 2, &cp)) { r->bad = true; return; }
                r->s += 2;
                break;
            case 'u':
                if (!hexn(r->s, 4, &cp)) { r->bad = true; return; }
                r->s += 4;
                break;
            default:
                if (e >= '0' && e <= '7') {   /* legacy octal, up to \377 */
                    cp = (uint32_t)(e - '0');
                    for (int i = 0; i < 2 && *r->s >= '0' && *r->s <= '7' && cp * 8 + (uint32_t)(*r->s - '0') <= 0377; i++)
                        cp = cp * 8 + (uint32_t)(*r->s++ - '0');
                } else {
                    cp = (unsigned char)e;   /* \" \\ \' \/ and anything else: the character itself */
                }
                break;
            }
        }
        if (cp >= 0xD800 && cp <= 0xDBFF) {
            hi = cp;
            continue;
        }
        if (cp >= 0xDC00 && cp <= 0xDFFF) {
            if (hi) put_cp(b, 0x10000 + ((hi - 0xD800) << 10) + (cp - 0xDC00));
            hi = 0;   /* a lone low surrogate is dropped */
            continue;
        }
        hi = 0;
        put_cp(b, cp);
    }
}

static int b64v(char c)
{
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
}

/* atob("...") : base64 of Latin-1 bytes */
static void read_atob(rd_t *r, sbuf_t *b)
{
    r->s += 5;   /* atob( */
    ws(r);
    if (*r->s != '"' && *r->s != '\'') { r->bad = true; return; }
    char q = *r->s++;
    uint32_t acc = 0;
    int bits = 0;
    while (*r->s && *r->s != q) {
        int v = b64v(*r->s++);
        if (v < 0) continue;   /* '=' padding and stray characters */
        acc = (acc << 6) | (uint32_t)v;
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            put_cp(b, (acc >> bits) & 0xFF);
        }
    }
    if (*r->s != q) { r->bad = true; return; }
    r->s++;
    ws(r);
    if (*r->s != ')') { r->bad = true; return; }
    r->s++;
}

typedef enum { V_NONE, V_STR, V_NUM, V_BOOL, V_NULL, V_OBJ } vkind_t;

static void skip_value(rd_t *r, int depth);

static void skip_container(rd_t *r, int depth, char close)
{
    if (depth >= MAX_DEPTH) { r->bad = true; return; }
    r->s++;
    ws(r);
    while (!r->bad && *r->s && *r->s != close) {
        if (close == '}') {   /* key: quoted or identifier */
            if (*r->s == '"' || *r->s == '\'') read_quoted(r, NULL);
            else while (isalnum((unsigned char)*r->s) || *r->s == '_' || *r->s == '$') r->s++;
            if (r->bad) return;
            ws(r);
            if (*r->s != ':') { r->bad = true; return; }
            r->s++;
        }
        skip_value(r, depth + 1);
        if (r->bad) return;
        ws(r);
        if (*r->s == ',') { r->s++; ws(r); }
        else if (*r->s != close) { r->bad = true; return; }
    }
    if (*r->s != close) { r->bad = true; return; }
    r->s++;
}

/* Reads one value: strings go into b, numbers into *num, booleans into *bl. */
static vkind_t read_value(rd_t *r, sbuf_t *b, double *num, bool *bl, int depth)
{
    ws(r);
    const char *s = r->s;
    if (*s == '"' || *s == '\'') {
        read_quoted(r, b);
        return V_STR;
    }
    if (!strncmp(s, "atob(", 5)) {
        read_atob(r, b);
        return V_STR;
    }
    if (*s == '{' || *s == '[') {
        skip_container(r, depth, *s == '{' ? '}' : ']');
        return V_OBJ;
    }
    if (!strncmp(s, "true", 4)) { r->s += 4; *bl = true; *num = 1; return V_BOOL; }
    if (!strncmp(s, "false", 5)) { r->s += 5; *bl = false; *num = 0; return V_BOOL; }
    if (!strncmp(s, "null", 4)) { r->s += 4; return V_NULL; }
    if (!strncmp(s, "undefined", 9)) { r->s += 9; return V_NULL; }
    char *end;
    double d = strtod(s, &end);
    if (end == s) { r->bad = true; return V_NONE; }
    r->s = end;
    *num = d;
    *bl = d != 0;
    return V_NUM;
}

static void skip_value(rd_t *r, int depth)
{
    double d;
    bool b;
    read_value(r, NULL, &d, &b, depth);
}

/* ===================================== GB({...}) ================================================= */
typedef struct {
    char t[32], cmd[GB_ACTION_MAX], state[16], eta[32];
    char src[32], title[96], subject[96], sender[64], tel[64], name[96], number[64], track[96], artist[64];
    char txt[64], loc[96], loc2[64];
    char body[GB_TEXT_MAX];
    char icon[NM_BYTES * 4 / 3 + 8];
    double id, temp, hi, lo, hum, rain, code, dur, ts, cal_dur;
    bool has_temp, has_hi, has_lo, n_bool, all_day, ai, failed, asks, more, spoken, music, has_along, has_x, has_y, over;
    double along, x, y, dir, kmh, limit, low;
} fields_t;

typedef struct { const char *key; size_t off, cap; } str_field_t;
#define SF(k, f) { k, offsetof(fields_t, f), sizeof(((fields_t *)0)->f) }
static const str_field_t STR_FIELDS[] = {
    SF("t", t), SF("cmd", cmd), SF("state", state), SF("src", src), SF("title", title), SF("subject", subject),
    SF("sender", sender), SF("tel", tel), SF("name", name), SF("number", number), SF("track", track),
    SF("artist", artist), SF("txt", txt), SF("loc", loc), SF("location", loc2), SF("body", body),
    SF("description", body), SF("instr", title), SF("distance", number), SF("action", cmd), SF("eta", eta),
    SF("icon", icon), SF("face", src), SF("line", body), SF("heard", title), SF("owner", title),
};

static double within(double v, double lo, double hi) { return v > hi ? hi : v > lo ? v : lo; }

static int32_t kelvin_to_c(double k) { return (int32_t)lround(k - 273.15); }

static void copy_text(char *dst, size_t cap, const char *src)
{
    snprintf(dst, cap, "%s", src);
    gb_utf8_cut(dst, cap - 1);
}

/* Usually a text with its unit; a bare number is metres. */
static void fmt_distance(char *out, size_t n, double m)
{
    if (!(m >= 0 && m < 1e8)) out[0] = 0;
    else if (m >= 1000) snprintf(out, n, "%.1f km", m / 1000);
    else snprintf(out, n, "%d m", (int)m);
}

static gb_nav_t nav_action(const char *w)
{
    static const char *const NAV_WORDS[GB_NAV_COUNT] = {
        "continue", "left", "left_slight", "left_sharp", "right", "right_slight", "right_sharp", "keep_left",
        "keep_right", "uturn_left", "uturn_right", "offroute", "roundabout_right", "roundabout_left",
        "roundabout_straight", "roundabout_uturn", "finish",
    };
    for (int i = 0; i < GB_NAV_COUNT; i++)
        if (!strcmp(w, NAV_WORDS[i])) return (gb_nav_t)i;
    return GB_NAV_CONTINUE;
}

/* Base64 to at most cap bytes; returns the bytes the text holds (more than cap: it does not fit). */
static size_t b64_bytes(const char *s, uint8_t *out, size_t cap)
{
    uint32_t acc = 0;
    int bits = 0;
    size_t n = 0;
    for (; *s; s++) {
        const int v = b64v(*s);
        if (v < 0) continue;
        acc = (acc << 6) | (uint32_t)v;
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            if (n < cap) out[n] = (uint8_t)(acc >> bits);
            n++;
        }
    }
    return n;
}

static bool parse_gb(const char *json, gb_event_t *out)
{
    static BIGVAR fields_t f;   /* ~3 KB: off the stack (the BLE host task is small) */
    memset(&f, 0, sizeof(f));
    f.dir = f.kmh = -1;
    rd_t r = { json, false };
    ws(&r);
    if (*r.s != '{') return false;
    r.s++;
    ws(&r);
    while (!r.bad && *r.s && *r.s != '}') {
        char key[24];
        sbuf_t kb = { .p = key, .cap = sizeof(key) };
        key[0] = 0;
        if (*r.s == '"' || *r.s == '\'') {
            read_quoted(&r, &kb);
        } else {
            while (isalnum((unsigned char)*r.s) || *r.s == '_' || *r.s == '$') {
                if (kb.n + 1 < kb.cap) key[kb.n++] = *r.s;
                r.s++;   /* a long unknown key is read to its end (it matches no field) */
            }
            key[kb.n] = 0;
        }
        ws(&r);
        if (r.bad || *r.s != ':') return false;
        r.s++;
        sbuf_t *vb = NULL;
        sbuf_t tmp;
        for (size_t i = 0; i < sizeof(STR_FIELDS) / sizeof(STR_FIELDS[0]); i++) {
            if (!strcmp(key, STR_FIELDS[i].key)) {
                tmp = (sbuf_t){ .p = (char *)&f + STR_FIELDS[i].off, .cap = STR_FIELDS[i].cap };
                tmp.p[0] = 0;
                vb = &tmp;
                break;
            }
        }
        double num = 0;
        bool bl = false;
        vkind_t k = read_value(&r, vb, &num, &bl, 1);
        if (r.bad) return false;
        if (k == V_NUM || k == V_BOOL) {
            if (!strcmp(key, "id")) f.id = num;
            else if (!strcmp(key, "temp")) { f.temp = num; f.has_temp = true; }
            else if (!strcmp(key, "hi")) { f.hi = num; f.has_hi = true; }
            else if (!strcmp(key, "lo")) { f.lo = num; f.has_lo = true; }
            else if (!strcmp(key, "hum")) f.hum = num;
            else if (!strcmp(key, "rain")) f.rain = num;
            else if (!strcmp(key, "code")) f.code = num;
            else if (!strcmp(key, "dur")) f.dur = num;
            else if (!strcmp(key, "distance")) fmt_distance(f.number, sizeof(f.number), num);
            else if (!strcmp(key, "timestamp")) f.ts = num;
            else if (!strcmp(key, "durationInSeconds")) f.cal_dur = num;
            else if (!strcmp(key, "n")) f.n_bool = bl;
            else if (!strcmp(key, "allDay")) f.all_day = bl;
            else if (!strcmp(key, "ai")) f.ai = bl;
            else if (!strcmp(key, "ok")) f.failed = !bl;
            else if (!strcmp(key, "asks")) f.asks = bl;
            else if (!strcmp(key, "more")) f.more = bl;
            else if (!strcmp(key, "voice")) f.spoken = bl;
            else if (!strcmp(key, "music")) f.music = bl;
            else if (!strcmp(key, "along")) { f.along = num; f.has_along = true; }
            else if (!strcmp(key, "x")) { f.x = num; f.has_x = true; }
            else if (!strcmp(key, "y")) { f.y = num; f.has_y = true; }
            else if (!strcmp(key, "dir")) f.dir = num;
            else if (!strcmp(key, "kmh")) f.kmh = num;
            else if (!strcmp(key, "limit")) f.limit = num;
            else if (!strcmp(key, "low")) f.low = num;
            else if (!strcmp(key, "over")) f.over = bl;
        }
        ws(&r);
        if (*r.s == ',') { r.s++; ws(&r); }
        else if (*r.s != '}') return false;
    }
    if (r.bad || *r.s != '}') return false;

    memset(out, 0, sizeof(*out));
    out->id = (int64_t)f.id;
    if (!strcmp(f.t, "notify")) {
        out->type = GB_NOTIFY;
        copy_text(out->src, sizeof(out->src), f.src);
        copy_text(out->title, sizeof(out->title), f.title[0] ? f.title : f.subject);
        copy_text(out->sender, sizeof(out->sender), f.sender[0] ? f.sender : f.tel);
        copy_text(out->body, sizeof(out->body), f.body);
    } else if (!strcmp(f.t, "notify-")) {
        out->type = GB_NOTIFY_DEL;
    } else if (!strcmp(f.t, "call")) {
        out->type = GB_CALL;
        const char *c = f.cmd;
        out->call = !strcmp(c, "incoming") ? GB_CALL_INCOMING
                  : !strcmp(c, "outgoing") ? GB_CALL_OUTGOING
                  : (!strcmp(c, "start") || !strcmp(c, "accept")) ? GB_CALL_START
                  : (!strcmp(c, "end") || !strcmp(c, "reject")) ? GB_CALL_END
                  : GB_CALL_OTHER;
        copy_text(out->title, sizeof(out->title), f.name);
        copy_text(out->sender, sizeof(out->sender), f.number);
    } else if (!strcmp(f.t, "musicinfo")) {
        out->type = GB_MUSIC_INFO;
        copy_text(out->title, sizeof(out->title), f.track);
        copy_text(out->sender, sizeof(out->sender), f.artist);
        out->dur_s = (int32_t)f.dur;
    } else if (!strcmp(f.t, "musicstate")) {
        out->type = GB_MUSIC_STATE;
        out->playing = !strcmp(f.state, "play");
    } else if (!strcmp(f.t, "weather")) {
        out->type = GB_WEATHER;
        out->temp_c = f.has_temp ? kelvin_to_c(f.temp) : 0;
        out->hi_c = f.has_hi ? kelvin_to_c(f.hi) : out->temp_c;
        out->lo_c = f.has_lo ? kelvin_to_c(f.lo) : out->temp_c;
        out->hum = (int32_t)f.hum;
        out->rain = (int32_t)f.rain;
        out->code = (int32_t)f.code;
        copy_text(out->title, sizeof(out->title), f.loc);
        copy_text(out->body, sizeof(out->body), f.txt);
    } else if (!strcmp(f.t, "find")) {
        out->type = GB_FIND;
        out->on = f.n_bool;
    } else if (!strcmp(f.t, "calendar")) {
        out->type = GB_CALENDAR;
        out->ts = (int64_t)f.ts;
        out->dur_s = (int32_t)f.cal_dur;
        out->all_day = f.all_day;
        copy_text(out->title, sizeof(out->title), f.title);
        copy_text(out->body, sizeof(out->body), f.body);
        copy_text(out->sender, sizeof(out->sender), f.loc2);
    } else if (!strcmp(f.t, "calendar-")) {
        out->type = GB_CALENDAR_DEL;
    } else if (!strcmp(f.t, "force_calendar_sync_start")) {
        out->type = GB_CAL_SYNC;
    } else if (!strcmp(f.t, "nav")) {
        out->type = GB_NAV;
        out->on = f.title[0] || f.cmd[0];     /* neither: the route has ended */
        out->nav = nav_action(f.cmd);
        copy_text(out->title, sizeof(out->title), f.title);
        copy_text(out->sender, sizeof(out->sender), f.number);
        copy_text(out->src, sizeof(out->src), f.eta);
        if (b64_bytes(f.icon, (uint8_t *)out->body, GB_ICON_BYTES) == GB_ICON_BYTES) out->icon_len = GB_ICON_BYTES;
        else out->body[0] = 0;
        out->along = !f.has_along ? -1 : f.along >= 1000 ? 1000 : f.along > 0 ? (int16_t)f.along : 0;
    } else if (!strcmp(f.t, "path")) {
        const size_t n = b64_bytes(f.icon, (uint8_t *)out->body, GB_PATH_MAX * 2);
        if (n < 4 || n > GB_PATH_MAX * 2 || n % 2) return false;
        out->type = GB_PATH;
        out->icon_len = (uint16_t)n;
        copy_text(out->title, sizeof(out->title), f.title);
        copy_text(out->sender, sizeof(out->sender), f.number);
        copy_text(out->src, sizeof(out->src), f.eta);
    } else if (!strcmp(f.t, "map")) {
        const size_t n = b64_bytes(f.icon, (uint8_t *)out->body, NM_BYTES);
        if (!nm_tile_ok((const uint8_t *)out->body, n)) return false;
        out->type = GB_MAP;
        out->icon_len = (uint16_t)n;
    } else if (!strcmp(f.t, "pos")) {
        if (!f.has_x || !f.has_y || !(fabs(f.x) < 1e7) || !(fabs(f.y) < 1e7)) return false;
        out->type = GB_POS;
        out->x = (float)f.x;
        out->y = (float)f.y;
        out->dir = f.dir >= 0 && f.dir <= 360 ? (int16_t)f.dir : -1;
        out->kmh = (int16_t)within(f.kmh, -1, 999);
        out->limit = (int16_t)within(f.limit, 0, 200);
        out->low = (int16_t)within(f.low, 0, 100);
        out->over = f.over;
    } else if (!strcmp(f.t, "edith")) {
        out->type = GB_APP;
        out->on = f.ai;
        copy_text(out->title, sizeof(out->title), f.title);
    } else if (!strcmp(f.t, "say")) {
        out->type = GB_SAY;
        out->on = f.n_bool;
        out->music = f.music;
    } else if (!strcmp(f.t, "ai")) {
        out->type = GB_AI;
        out->on = !f.failed;
        out->asks = f.asks;
        out->more = f.more;
        out->spoken = f.spoken;
        copy_text(out->src, sizeof(out->src), f.src);
        copy_text(out->title, sizeof(out->title), f.title);
        copy_text(out->body, sizeof(out->body), f.body);
        copy_text(out->sender, sizeof(out->sender), f.cmd);
    } else {
        return false;   /* alarm, vibrate, http, ... are not used */
    }
    return true;
}

/* setTime(<unix s>);E.setTimeZone(<hours>);... */
static bool parse_time(const char *line, gb_event_t *out)
{
    const char *st = strstr(line, "setTime(");
    if (!st) return false;
    char *end;
    double ts = strtod(st + 8, &end);
    if (end == st + 8 || *end != ')') return false;
    memset(out, 0, sizeof(*out));
    out->type = GB_TIME;
    out->ts = (int64_t)ts;
    const char *tz = strstr(line, "E.setTimeZone(");
    if (tz) {
        double h = strtod(tz + 14, &end);
        if (end != tz + 14 && h >= -14 && h <= 14) out->tz_min = (int32_t)lround(h * 60);
    }
    return true;
}

bool gb_parse_line(const char *line, gb_event_t *out)
{
    if (!line || !out) return false;
    while (*line == 0x10 || *line == ' ') line++;
    if (!strncmp(line, "GB(", 3)) return parse_gb(line + 3, out);
    if (!strncmp(line, "setTime(", 8)) return parse_time(line, out);
    return false;
}

/* ===================================== device -> phone ========================================= */
static size_t fit(int n, size_t cap)
{
    if (n < 0 || cap == 0) return 0;
    return (size_t)n < cap ? (size_t)n : cap - 1;
}

size_t gb_fmt_cal_sync(char *out, size_t n, const int64_t *ids, int count)
{
    static const char head[] = "\r\n{\"t\":\"force_calendar_sync\",\"ids\":[";
    static const char tail[] = "]}\r\n";
    if (!n) return 0;
    out[0] = 0;
    size_t len = sizeof(head) - 1;
    if (len + sizeof(tail) > n) return 0;   /* sizeof(tail) counts the NUL */
    memcpy(out, head, len);
    for (int i = 0; ids && i < count; i++) {
        char num[24];
        int k = snprintf(num, sizeof(num), "%s%lld", i ? "," : "", (long long)ids[i]);
        if (k < 0 || len + (size_t)k + sizeof(tail) > n) break;
        memcpy(out + len, num, (size_t)k);
        len += (size_t)k;
    }
    memcpy(out + len, tail, sizeof(tail));
    return len + sizeof(tail) - 1;
}

size_t gb_fmt_status(char *out, size_t n, int bat, bool chg)
{
    return fit(snprintf(out, n, "\r\n{\"t\":\"status\",\"bat\":%d,\"chg\":%d}\r\n", bat, chg ? 1 : 0), n);
}

static size_t fmt_cmd(char *out, size_t n, const char *t, const char *cmd)
{
    char c[24];
    json_escape(c, sizeof(c), cmd);
    return fit(snprintf(out, n, "\r\n{\"t\":\"%s\",\"n\":\"%s\"}\r\n", t, c), n);
}

size_t gb_fmt_music(char *out, size_t n, const char *cmd) { return fmt_cmd(out, n, "music", cmd); }
size_t gb_fmt_call(char *out, size_t n, const char *cmd) { return fmt_cmd(out, n, "call", cmd); }

size_t gb_fmt_notify(char *out, size_t n, const char *cmd, int64_t id)
{
    char c[24];
    json_escape(c, sizeof(c), cmd);
    return fit(snprintf(out, n, "\r\n{\"t\":\"notify\",\"n\":\"%s\",\"id\":%lld}\r\n", c, (long long)id), n);
}

size_t gb_fmt_find_phone(char *out, size_t n, bool on)
{
    return fit(snprintf(out, n, "\r\n{\"t\":\"findPhone\",\"n\":%s}\r\n", on ? "true" : "false"), n);
}

size_t gb_fmt_steps(char *out, size_t n, uint32_t steps)
{
    return fit(snprintf(out, n, "\r\n{\"t\":\"act\",\"stp\":%u,\"rt\":1}\r\n", (unsigned)steps), n);
}

size_t gb_fmt_voice(char *out, size_t n, const char *what, uint32_t samples, const char *state_json)
{
    if (strcmp(what, "end") != 0) return fmt_cmd(out, n, "voice", what);
    return fit(snprintf(out, n, "\r\n{\"t\":\"voice\",\"n\":\"end\",\"samples\":%u,\"st\":%s}\r\n", (unsigned)samples,
                        state_json && state_json[0] == '{' ? state_json : "{}"), n);
}

size_t gb_fmt_version(char *out, size_t n, const char *fw)
{
    char v[32];
    json_escape(v, sizeof(v), fw);
    return fit(snprintf(out, n, "\r\n{\"t\":\"ver\",\"fw\":\"%s\",\"hw\":\"Edith\"}\r\n", v), n);
}

bool gb_should_set_clock(bool valid, int64_t now, int64_t ts)
{
    int64_t d = now - ts;
    return !valid || d > 2 || d < -2;
}

size_t gb_steps_report(uint32_t last_sent, uint32_t now_total, char *out, size_t n)
{
    if (n) out[0] = 0;
    if (now_total == last_sent) return 0;
    uint32_t delta = now_total > last_sent ? now_total - last_sent : now_total;
    return gb_fmt_steps(out, n, delta);
}
