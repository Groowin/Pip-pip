// SPDX-License-Identifier: MIT
#include "profile.h"

#include <stdio.h>
#include <string.h>

#define VAL_MAX 256

void profile_init(profile_t *p)
{
    memset(p, 0, sizeof(*p));
    p->version = PROFILE_VERSION;
}

static int month_len(int m) { return m == 2 ? 29 : (m == 4 || m == 6 || m == 9 || m == 11) ? 30 : 31; }

static bool date_ok(int m, int d) { return m >= 1 && m <= 12 && d >= 1 && d <= month_len(m); }

bool profile_valid(profile_t *p)
{
    if (p->version != PROFILE_VERSION) return false;
    p->owner[sizeof(p->owner) - 1] = 0;
    p->phone[sizeof(p->phone) - 1] = 0;
    p->link[sizeof(p->link) - 1] = 0;
    if (!date_ok(p->bday_m, p->bday_d)) p->bday_m = p->bday_d = 0;
    return true;
}

bool profile_birthday(const profile_t *p, int month, int day)
{
    return p->bday_m != 0 && p->bday_m == month && p->bday_d == day;
}

/* ---- reading ------------------------------------------------------------------------------------- */
static void ws(const char **s)
{
    while (**s == ' ' || **s == '\t' || **s == '\r' || **s == '\n') (*s)++;
}

static int hex4(const char *s)
{
    int v = 0;
    for (int i = 0; i < 4; i++) {
        char c = s[i];
        v <<= 4;
        if (c >= '0' && c <= '9') v |= c - '0';
        else if (c >= 'a' && c <= 'f') v |= c - 'a' + 10;
        else if (c >= 'A' && c <= 'F') v |= c - 'A' + 10;
        else return -1;
    }
    return v;
}

typedef struct { char *p; size_t cap, n; bool overflow; } buf_t;

static void put(buf_t *b, char c)
{
    if (b->n + 1 < b->cap) b->p[b->n++] = c;
    else b->overflow = true;
}

static void put_cp(buf_t *b, unsigned cp)
{
    if (cp < 0x80) {
        put(b, (char)cp);
    } else if (cp < 0x800) {
        put(b, (char)(0xC0 | (cp >> 6)));
        put(b, (char)(0x80 | (cp & 0x3F)));
    } else if (cp < 0x10000) {
        put(b, (char)(0xE0 | (cp >> 12)));
        put(b, (char)(0x80 | ((cp >> 6) & 0x3F)));
        put(b, (char)(0x80 | (cp & 0x3F)));
    } else {
        put(b, (char)(0xF0 | (cp >> 18)));
        put(b, (char)(0x80 | ((cp >> 12) & 0x3F)));
        put(b, (char)(0x80 | ((cp >> 6) & 0x3F)));
        put(b, (char)(0x80 | (cp & 0x3F)));
    }
}

/* A JSON string at *s (on the opening quote). False on a syntax error. */
static bool read_str(const char **s, buf_t *b)
{
    const char *r = *s;
    if (*r != '"') return false;
    r++;
    b->n = 0;
    b->overflow = false;
    for (;;) {
        unsigned char c = (unsigned char)*r;
        if (c == 0 || c < 0x20) return false;
        if (c == '"') { r++; break; }
        if (c != '\\') { put(b, (char)c); r++; continue; }
        r++;
        switch (*r) {
        case '"': put(b, '"'); break;
        case '\\': put(b, '\\'); break;
        case '/': put(b, '/'); break;
        case 'b': put(b, '\b'); break;
        case 'f': put(b, '\f'); break;
        case 'n': put(b, '\n'); break;
        case 'r': put(b, '\r'); break;
        case 't': put(b, '\t'); break;
        case 'u': {
            int cp = hex4(r + 1);
            if (cp <= 0) return false;   /* malformed, or \u0000 */
            r += 4;
            if (cp >= 0xDC00 && cp <= 0xDFFF) return false;
            if (cp >= 0xD800 && cp <= 0xDBFF) {
                if (r[1] != '\\' || r[2] != 'u') return false;
                int lo = hex4(r + 3);
                if (lo < 0xDC00 || lo > 0xDFFF) return false;
                cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                r += 6;
            }
            put_cp(b, (unsigned)cp);
            break;
        }
        default: return false;
        }
        r++;
    }
    b->p[b->n] = 0;
    *s = r;
    return true;
}

/* A non-string value we do not keep (number, true, false, null). */
static bool skip_literal(const char **s)
{
    const char *r = *s;
    while (*r && *r != ',' && *r != '}' && *r != ' ' && *r != '\t' && *r != '"' && *r != '{' && *r != '[') r++;
    if (r == *s) return false;
    *s = r;
    return true;
}

/* ---- checks -------------------------------------------------------------------------------------- */
static void trim(char *s)
{
    size_t n = strlen(s);
    while (n && s[n - 1] == ' ') s[--n] = 0;
    size_t i = 0;
    while (s[i] == ' ') i++;
    if (i) memmove(s, s + i, n - i + 1);
}

static bool no_ctrl(const char *s)
{
    for (; *s; s++)
        if ((unsigned char)*s < 0x20 || *s == 0x7F) return false;
    return true;
}

static bool printable_ascii(const char *s, bool spaces)
{
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        if (c < 0x20 || c > 0x7E || (!spaces && c == ' ')) return false;
    }
    return true;
}

/* Copy into dst (cap bytes) cutting on a UTF-8 boundary. */
static void copy_cut(char *dst, size_t cap, const char *src)
{
    size_t n = strlen(src);
    if (n >= cap) {
        n = cap - 1;
        while (n > 0 && ((unsigned char)src[n] & 0xC0) == 0x80) n--;   /* src[n] starts the next char */
    }
    memcpy(dst, src, n);
    dst[n] = 0;
}

static bool url_ok(const char *v, size_t cap)
{
    if (!v[0]) return true;
    size_t n = strlen(v);
    if (n >= cap) return false;
    const char *rest = !strncmp(v, "https://", 8) ? v + 8 : !strncmp(v, "http://", 7) ? v + 7 : NULL;
    if (!rest || !*rest) return false;
    for (const char *c = v; *c; c++)
        if ((unsigned char)*c <= 0x20 || *c == 0x7F) return false;
    return true;
}

static bool set_field(const char *key, char *v, bool overflow, profile_t *p, netcfg_t *net)
{
    if (!strcmp(key, "owner")) {
        trim(v);
        if (!no_ctrl(v)) return false;
        copy_cut(p->owner, sizeof(p->owner), v);
    } else if (!strcmp(key, "phone")) {
        trim(v);
        if (overflow || strlen(v) >= sizeof(p->phone) || strspn(v, "0123456789+-() ") != strlen(v)) return false;
        strcpy(p->phone, v);
    } else if (!strcmp(key, "link")) {
        trim(v);
        if (overflow || !url_ok(v, sizeof(p->link))) return false;
        strcpy(p->link, v);
    } else if (!strcmp(key, "bday")) {
        trim(v);
        if (!v[0]) {
            p->bday_m = p->bday_d = 0;
            return true;
        }
        if (strlen(v) != 5 || v[2] != '-' || strspn(v, "0123456789-") != 5) return false;
        int m = (v[0] - '0') * 10 + (v[1] - '0'), d = (v[3] - '0') * 10 + (v[4] - '0');
        if (!date_ok(m, d)) return false;
        p->bday_m = (uint8_t)m;
        p->bday_d = (uint8_t)d;
    } else if (!strcmp(key, "ssid")) {
        if (overflow || strlen(v) >= sizeof(net->ssid) || !no_ctrl(v)) return false;
        strcpy(net->ssid, v);
    } else if (!strcmp(key, "pass")) {
        size_t n = strlen(v);
        if (overflow || (n && (n < 8 || n > 63)) || !printable_ascii(v, true)) return false;
        strcpy(net->pass, v);
    } else if (!strcmp(key, "bridge")) {
        trim(v);
        if (overflow || !url_ok(v, sizeof(net->bridge))) return false;
        strcpy(net->bridge, v);
    } else if (!strcmp(key, "key")) {
        trim(v);
        if (overflow || strlen(v) >= sizeof(net->key) || !printable_ascii(v, false)) return false;
        strcpy(net->key, v);
    }
    return true;   /* unknown keys: ignored */
}

static bool known(const char *key)
{
    static const char *const K[] = { "owner", "phone", "link", "bday", "ssid", "pass", "bridge", "key" };
    for (size_t i = 0; i < sizeof(K) / sizeof(K[0]); i++)
        if (!strcmp(key, K[i])) return true;
    return false;
}

static pl_result_t fail(char *err, size_t errn, const char *what, unsigned *changed)
{
    if (errn) snprintf(err, errn, "%s", what);
    *changed = 0;
    return PL_ERROR;
}

pl_result_t profile_line(const char *line, profile_t *p, netcfg_t *net, unsigned *changed, char *err, size_t errn)
{
    *changed = 0;
    if (!line) return PL_NONE;
    const char *s = line;
    ws(&s);
    if (strncmp(s, "EDITH ", 6)) return PL_NONE;
    s += 6;
    ws(&s);
    if (*s == '?') {
        s++;
        ws(&s);
        return *s ? PL_NONE : PL_QUERY;
    }
    if (*s != '{') return fail(err, errn, "json", changed);
    s++;

    profile_t np = *p;
    netcfg_t nn = *net;
    char key[16], val[VAL_MAX];
    buf_t kb = { key, sizeof(key), 0, false }, vb = { val, sizeof(val), 0, false };
    ws(&s);
    while (*s != '}') {
        if (!read_str(&s, &kb)) return fail(err, errn, "json", changed);
        ws(&s);
        if (*s != ':') return fail(err, errn, "json", changed);
        s++;
        ws(&s);
        const bool is_known = !kb.overflow && known(key);
        if (*s == '"') {
            if (!read_str(&s, &vb)) return fail(err, errn, "json", changed);
            if (is_known && !set_field(key, val, vb.overflow, &np, &nn)) return fail(err, errn, key, changed);
        } else {
            if (is_known) return fail(err, errn, key, changed);
            if (!skip_literal(&s)) return fail(err, errn, "json", changed);
        }
        ws(&s);
        if (*s == ',') {
            s++;
            ws(&s);
            if (*s == '}') return fail(err, errn, "json", changed);
        } else if (*s != '}') {
            return fail(err, errn, "json", changed);
        }
    }
    s++;
    ws(&s);
    if (*s) return fail(err, errn, "json", changed);

    if (memcmp(&np, p, sizeof(np))) *changed |= PL_CHANGED_PROFILE;
    if (memcmp(&nn, net, sizeof(nn))) *changed |= PL_CHANGED_NET;
    *p = np;
    *net = nn;
    return PL_SAVED;
}

/* ---- writing ------------------------------------------------------------------------------------- */
static void esc(char *out, size_t cap, const char *s)
{
    size_t n = 0;
    for (; *s && n + 7 < cap; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == '"' || c == '\\') {
            out[n++] = '\\';
            out[n++] = (char)c;
        } else if (c < 0x20) {
            n += (size_t)snprintf(out + n, cap - n, "\\u%04x", c);
        } else {
            out[n++] = (char)c;
        }
    }
    out[n] = 0;
}

size_t profile_reply(const profile_t *p, const netcfg_t *net, const char *fw, char *out, size_t n)
{
    char owner[2 * sizeof(p->owner) + 8], phone[2 * sizeof(p->phone) + 8], link[2 * sizeof(p->link) + 8];
    char ssid[2 * sizeof(net->ssid) + 8], bridge[2 * sizeof(net->bridge) + 8], key[2 * sizeof(net->key) + 8];
    char fwe[48], bday[8] = "";
    esc(owner, sizeof(owner), p->owner);
    esc(phone, sizeof(phone), p->phone);
    esc(link, sizeof(link), p->link);
    esc(ssid, sizeof(ssid), net->ssid);
    esc(bridge, sizeof(bridge), net->bridge);
    esc(key, sizeof(key), net->key);
    esc(fwe, sizeof(fwe), fw ? fw : "");
    if (p->bday_m) snprintf(bday, sizeof(bday), "%02u-%02u", p->bday_m % 100u, p->bday_d % 100u);
    if (!n) return 0;
    int k = snprintf(out, n,
                     "EDITH {\"owner\":\"%s\",\"phone\":\"%s\",\"link\":\"%s\",\"bday\":\"%s\",\"ssid\":\"%s\","
                     "\"pass\":%s,\"bridge\":\"%s\",\"key\":\"%s\",\"fw\":\"%s\"}",
                     owner, phone, link, bday, ssid, net->pass[0] ? "true" : "false", bridge, key, fwe);
    if (k < 0 || (size_t)k >= n) {
        out[0] = 0;
        return 0;
    }
    return (size_t)k;
}
