/* SPDX-License-Identifier: MPL-2.0 */
/* A .chpk's META: just enough JSON for the pack's own details, read without allocating. Everything in it is checked
 * as JSON, also what is skipped; values outside their range come out as app/site/chpk.js checkMeta gives them. */
#include "pack_internal.h"
#include <math.h>
#include <string.h>

#define DEPTH 48

typedef struct { const uint8_t *p, *end; } js_t;
typedef struct { const uint8_t *s; uint32_t len; } str_t;   /* between the quotes, its escapes still in */

static void ws(js_t *j)
{
    while (j->p < j->end && (*j->p == ' ' || *j->p == '\t' || *j->p == '\n' || *j->p == '\r'))
        j->p++;
}
static int eat(js_t *j, char c)
{
    ws(j);
    if (j->p >= j->end || *j->p != (uint8_t)c)
        return 0;
    j->p++;
    return 1;
}
static int peek(js_t *j)
{
    ws(j);
    return j->p < j->end ? *j->p : 0;
}
static int hex4(const uint8_t *p, uint32_t *v)
{
    int i;
    for (*v = 0, i = 0; i < 4; i++) {
        uint32_t c = p[i], d = c >= '0' && c <= '9' ? c - '0' : (c | 32u) >= 'a' && (c | 32u) <= 'f' ? (c | 32u) - 'a' + 10u : 99u;
        if (d > 15u)
            return 0;
        *v = *v << 4 | d;
    }
    return 1;
}
static int string(js_t *j, str_t *out)
{
    uint32_t v;
    if (!eat(j, '"'))
        return 0;
    out->s = j->p;
    for (; j->p < j->end; j->p++) {
        if (*j->p == '"') {
            out->len = (uint32_t)(j->p - out->s);
            j->p++;
            return 1;
        }
        if (*j->p < 0x20)
            return 0;
        if (*j->p != '\\')
            continue;
        if (++j->p >= j->end || !strchr("\"\\/bfnrtu", *j->p) || !*j->p)
            return 0;
        if (*j->p == 'u') {
            if (j->end - j->p < 5 || !hex4(j->p + 1, &v))
                return 0;
            j->p += 4;
        }
    }
    return 0;
}
static int number(js_t *j, double *out)
{
    double v = 0.0, scale = 1.0;
    int neg = 0, digits = 0, e = 0, eneg = 0;
    ws(j);
    if (j->p < j->end && *j->p == '-') {
        neg = 1;
        j->p++;
    }
    if (j->p + 1 < j->end && *j->p == '0' && j->p[1] >= '0' && j->p[1] <= '9')
        return 0;
    for (; j->p < j->end && *j->p >= '0' && *j->p <= '9'; j->p++, digits++)
        v = v * 10.0 + (*j->p - '0');
    if (!digits)
        return 0;
    if (j->p < j->end && *j->p == '.') {
        j->p++;
        for (digits = 0; j->p < j->end && *j->p >= '0' && *j->p <= '9'; j->p++, digits++) {
            v = v * 10.0 + (*j->p - '0');
            scale *= 10.0;
        }
        if (!digits)
            return 0;
        v /= scale;
        if (!(v == v))                   /* (hundreds of digits) */
            v = 0.0;
    }
    if (j->p < j->end && (*j->p | 32) == 'e') {
        j->p++;
        if (j->p < j->end && (*j->p == '+' || *j->p == '-'))
            eneg = *j->p++ == '-';
        for (digits = 0; j->p < j->end && *j->p >= '0' && *j->p <= '9'; j->p++, digits++)
            e = e < 400 ? e * 10 + (*j->p - '0') : e;
        if (!digits)
            return 0;
        v *= pow(10.0, eneg ? -e : e);
    }
    *out = neg ? -v : v;
    return 1;
}
static int word(js_t *j, const char *w)
{
    size_t n = strlen(w);
    ws(j);
    if ((size_t)(j->end - j->p) < n || memcmp(j->p, w, n))
        return 0;
    j->p += n;
    return 1;
}
static int skip(js_t *j, int depth)
{
    str_t s;
    double d;
    int c = peek(j), close = c == '{' ? '}' : ']';
    if (c == '"')
        return string(j, &s);
    if (c == 't')
        return word(j, "true");
    if (c == 'f')
        return word(j, "false");
    if (c == 'n')
        return word(j, "null");
    if (c != '{' && c != '[')
        return number(j, &d);
    if (depth >= DEPTH)
        return 0;
    j->p++;
    if (eat(j, (char)close))
        return 1;
    do {
        if (c == '{' && (!string(j, &s) || !eat(j, ':')))
            return 0;
        if (!skip(j, depth + 1))
            return 0;
    } while (eat(j, ','));
    return eat(j, (char)close);
}

/* the values this reader wants: a wrong kind is read past and leaves what is there */
static int want_string(js_t *j, str_t *s)   /* 1 a string, 0 something else, -1 not JSON */
{
    if (peek(j) == '"')
        return string(j, s) ? 1 : -1;
    return skip(j, 0) ? 0 : -1;
}
static int want_number(js_t *j, double *v)
{
    int c = peek(j);
    if (c == '-' || (c >= '0' && c <= '9'))
        return !number(j, v) ? -1 : *v - *v == 0.0;   /* (1e999: as if it weren't said) */
    return skip(j, 0) ? 0 : -1;
}
static int is(const str_t *k, const char *w) { return k->len == strlen(w) && !memcmp(k->s, w, k->len); }

/* one character of a string, its escapes undone. Not UTF-8, or half a pair: U+FFFD */
static uint32_t next(const uint8_t **pp, const uint8_t *end)
{
    const uint8_t *p = *pp;
    uint32_t c = *p++, v;
    int more, i;
    if (c == '\\') {
        c = *p++;
        if (c == 'u') {
            hex4(p, &c);
            p += 4;
            if (c >= 0xD800u && c < 0xDC00u && end - p >= 6 && p[0] == '\\' && p[1] == 'u' && hex4(p + 2, &v) && v >= 0xDC00u && v < 0xE000u) {
                c = 0x10000u + ((c - 0xD800u) << 10) + (v - 0xDC00u);
                p += 6;
            } else if (c >= 0xD800u && c < 0xE000u)
                c = 0xFFFDu;
        } else
            c = c == 'n' ? '\n' : c == 't' ? '\t' : c == 'r' ? '\r' : c == 'b' ? '\b' : c == 'f' ? '\f' : c;
        *pp = p;
        return c;
    }
    more = c < 0x80u ? 0 : c >= 0xF0u && c < 0xF5u ? 3 : c >= 0xE0u && c < 0xF0u ? 2 : c >= 0xC2u && c < 0xE0u ? 1 : -1;
    if (more > 0)
        c &= 0x3Fu >> more;
    for (i = 0; i < more; i++) {
        if (p >= end || (*p & 0xC0u) != 0x80u) {
            more = -1;
            break;
        }
        c = c << 6 | (*p++ & 0x3Fu);
    }
    *pp = p;
    return more < 0 ? 0xFFFDu : c;
}

void chpk_name(char *out, uint32_t cap, const uint8_t *s, uint32_t len)
{
    const uint8_t *end = s + len;
    uint32_t n = 0;
    int gap = 0;                         /* a space is only written before something */
    while (s < end && n + 1u < cap) {
        uint32_t c = next(&s, end);
        if (c >= 'a' && c <= 'z')
            c -= 32u;
        if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-')) {
            gap = n != 0u;
            continue;
        }
        if (gap)
            out[n++] = ' ';
        gap = 0;
        if (n + 1u < cap)
            out[n++] = (char)c;
    }
    out[n] = 0;
}

static void utf8(char *out, uint32_t cap, uint32_t units, const str_t *t)   /* at most so many of JavaScript's characters */
{
    const uint8_t *s = t->s, *end = s + t->len;
    uint32_t n = 0, u = 0;
    while (s < end) {
        uint32_t c = next(&s, end), w = c < 0x80u ? 1u : c < 0x800u ? 2u : c < 0x10000u ? 3u : 4u;
        u += c >= 0x10000u ? 2u : 1u;
        if (u > units || n + w + 1u > cap || !c)
            break;
        if (w == 1u)
            out[n] = (char)c;
        else {
            uint32_t k;
            for (k = w - 1u; k; k--, c >>= 6)
                out[n + k] = (char)(0x80u | (c & 0x3Fu));
            out[n] = (char)((0xF00u >> w & 0xF0u) | c);
        }
        n += w;
    }
    out[n] = 0;
}

static double clampd(double v, double a, double b) { return v < a ? a : v > b ? b : v; }
static int roundi(double v, double a, double b) { return (int)floor(clampd(v, a, b) + 0.5); }

static int uuid(uint8_t *out, const str_t *s)
{
    uint32_t i, n = 0, v;
    uint8_t pair[4] = {'0', '0', 0, 0};
    if (s->len != 36u)
        return 0;
    for (i = 0; i < 36u;) {
        if (i == 8u || i == 13u || i == 18u || i == 23u) {
            if (s->s[i++] != '-')
                return 0;
            continue;
        }
        pair[2] = s->s[i];
        pair[3] = s->s[i + 1u];
        if (!hex4(pair, &v))
            return 0;
        out[n++] = (uint8_t)v;
        i += 2u;
    }
    return 1;
}

static int theme(js_t *j, chpk_theme_t *t)
{
    static const char *const KEY[CHPK_COLOURS] = {"bg", "panel", "text", "dim", "hi", "mid", "wave", "warn"};
    str_t k, v;
    int r;
    *t = CHPK_AMBER;
    if (peek(j) != '{')
        return skip(j, 0);
    j->p++;
    if (eat(j, '}'))
        return 1;
    do {
        uint32_t i;
        if (!string(j, &k) || !eat(j, ':') || (r = want_string(j, &v)) < 0)
            return 0;
        if (!r)
            continue;
        if (is(&k, "name"))
            chpk_name(t->name, sizeof t->name, v.s, v.len);
        for (i = 0; i < CHPK_COLOURS; i++)
            if (is(&k, KEY[i])) {
                uint32_t hi, lo;
                uint8_t p[8] = {'0', '0', 0, 0, 0, 0, 0, 0};
                t->rgb[i] = CHPK_AMBER.rgb[i];
                if (v.len != 7u || v.s[0] != '#')
                    continue;
                memcpy(p + 2, v.s + 1, 6u);
                if (hex4(p, &hi) && hex4(p + 4, &lo))
                    t->rgb[i] = hi << 16 | lo;
            }
    } while (eat(j, ','));
    return eat(j, '}');
}

static int slot(js_t *j, chpk_break_t *b)
{
    str_t k, v;
    double d;
    int r;
    chpk_break_defaults(b);
    if (peek(j) != '{')
        return skip(j, 0);
    j->p++;
    if (eat(j, '}'))
        return 1;
    do {
        if (!string(j, &k) || !eat(j, ':'))
            return 0;
        if (is(&k, "roles")) {
            uint32_t i;
            if ((r = want_string(j, &v)) < 0)
                return 0;
            memset(b->roles, 0xFF, sizeof b->roles);
            if (!r || !v.len || v.len > BRK_MAX_SLICES)
                continue;
            for (i = 0; i < v.len && strchr("KSHP-", v.s[i]) && v.s[i]; i++)
                ;
            if (i == v.len)
                for (i = 0; i < v.len; i++)
                    b->roles[i] = v.s[i] == 'K' ? 1u << ROLE_KICK : v.s[i] == 'S' ? 1u << ROLE_SNARE : v.s[i] == 'H' ? 1u << ROLE_HAT :
                                  v.s[i] == 'P' ? 1u << ROLE_PERC : 0u;
            continue;
        }
        if ((r = want_number(j, &d)) < 0)
            return 0;
        if (is(&k, "loop_steps"))
            b->loop_steps = r && (d == 4.0 || d == 8.0 || d == 16.0) ? (uint8_t)d : 32u;
        else if (is(&k, "loop_start"))
            b->loop_start = r ? (uint8_t)roundi(d, 0, 31) : 0u;
        else if (is(&k, "pitch"))
            b->pitch = r ? (int8_t)roundi(d, -24, 24) : 0;
        else if (is(&k, "gain_db"))
            b->gain_db = r ? (int8_t)roundi(d, -24, 12) : 0;
        else if (is(&k, "bpm"))
            b->bpm_set_x100 = r ? (uint32_t)floor(clampd(d, 40, 300) * 100.0 + 0.5) : 0u;
        else if (is(&k, "swing"))
            b->swing = r ? (uint8_t)roundi(d, 50, 75) : 0u;
    } while (eat(j, ','));
    return eat(j, '}');
}

static uint32_t seconds(double d) { return d <= 0.0 ? 0u : d >= 4294967295.0 ? 0xFFFFFFFFu : (uint32_t)d; }

int chpk_meta(chpk_t *p, const uint8_t *json, uint32_t len)
{
    js_t j = {json, json + len};
    str_t k, v;
    double d;
    int r, full = 0, many = 0;
    uint32_t i;
    chpk_theme_t one = CHPK_AMBER;
    if (len >= 3u && json[0] == 0xEFu && json[1] == 0xBBu && json[2] == 0xBFu)
        j.p += 3;
    for (i = 0; i < CHPK_BREAKS; i++)
        chpk_break_defaults(&p->breaks[i]);
    if (!eat(&j, '{'))
        return 0;
    if (!eat(&j, '}')) {
        do {
            if (!string(&j, &k) || !eat(&j, ':'))
                return 0;
            if (is(&k, "id")) {
                if ((r = want_string(&j, &v)) < 0)
                    return 0;
                p->has_id = (uint8_t)(r && uuid(p->id, &v));
            } else if (is(&k, "name") || is(&k, "author")) {
                char *to = k.len == 4u ? p->name : p->author;
                if ((r = want_string(&j, &v)) < 0)
                    return 0;
                to[0] = 0;
                if (r) {
                    chpk_name(to, sizeof p->name, v.s, v.len);
                    if (k.len != 4u && !full)
                        utf8(p->author_full, sizeof p->author_full, 80u, &v);
                }
            } else if (is(&k, "author_full")) {
                if ((r = want_string(&j, &v)) < 0)
                    return 0;
                if (r && v.len) {
                    full = 1;
                    utf8(p->author_full, sizeof p->author_full, 80u, &v);
                }
            } else if (is(&k, "created") || is(&k, "updated")) {
                if ((r = want_number(&j, &d)) < 0)
                    return 0;
                *(k.s[0] == 'c' ? &p->created : &p->updated) = r ? seconds(d) : 0u;
            } else if (is(&k, "theme")) {
                if (!theme(&j, &one))
                    return 0;
            } else if (is(&k, "themes") && peek(&j) == '[') {
                j.p++;
                many = 0;
                if (!eat(&j, ']')) {
                    do {
                        if (many < (int)CHPK_THEMES ? !theme(&j, &p->themes[many++]) : !skip(&j, 1))
                            return 0;
                    } while (eat(&j, ','));
                    if (!eat(&j, ']'))
                        return 0;
                }
            } else if (is(&k, "slots") && peek(&j) == '[') {
                j.p++;
                for (i = 0; i < CHPK_BREAKS; i++)
                    chpk_break_defaults(&p->breaks[i]);
                i = 0;
                if (!eat(&j, ']')) {
                    do {
                        if (i < 16u ? !slot(&j, &p->breaks[i++]) : !skip(&j, 1))
                            return 0;
                    } while (eat(&j, ','));
                    if (!eat(&j, ']'))
                        return 0;
                }
            } else if (!skip(&j, 1))
                return 0;
        } while (eat(&j, ','));
        if (!eat(&j, '}'))
            return 0;
    }
    ws(&j);
    if (j.p != j.end || !p->has_id || !p->name[0])
        return 0;
    if (!many) {
        p->themes[0] = one;
        many = 1;
    }
    p->nthemes = (uint8_t)many;
    return 1;
}
