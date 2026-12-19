/* SPDX-License-Identifier: MPL-2.0 */
/* CHOPPAH's packs read (choppah/pack/pack.h, docs/PACK_FORMAT.md). Every offset and length is checked before it is
 * used; numbers are read a byte at a time, so nothing has to be aligned and the machine's byte order doesn't matter. */
#include "pack_internal.h"
#include "choppah/engine/adpcm.h"
#include "choppah/engine/brk_fx.h"
#include "choppah/engine/brk_math.h"
#include <string.h>

#define TAG(a, b, c, d) ((uint32_t)(a) | (uint32_t)(b) << 8 | (uint32_t)(c) << 16 | (uint32_t)(d) << 24)
#define M_CHPK TAG('C', 'H', 'P', 'K')
#define M_CHIM TAG('C', 'H', 'I', 'M')
#define M_BANK TAG('C', 'H', 'B', '1')
#define M_PAT2 TAG('P', 'A', 'T', '2')
#define SLOT 168u                        /* a break in a bank's table */
#define PADS_BYTES 616u
#define KEYS_BYTES 44u
#define SLICES_LEGACY_BYTES 176u
#define SLICES_BYTES 212u
#define FX_BYTES 852u                    /* CHOPPAH 1.11's chain */
#define FX_DUB_BYTES 1224u               /* and with every DUB's own settings */
#define PATTERNS_TABLE 272u
#define PATTERNS_EVENTS 4096u
#define MIDI_EVENTS 16000u
#define LAYER_MIN 64u
#define LAYER_MAX (160u * 4096u)         /* a loop: the engine marks where decoding may start in 160 places */
#define BREAK_MAX (1u << 22)             /* 95 seconds at 44.1 kHz: more is a wrong number, not a break */
#define RATE_MIN 4000u
#define RATE_MAX 48000u

/* These SDK types are written into packs as they are in memory. Growing or reordering one changes the file format:
 * the new layout then needs its own chunk or length, and docs/PACK_FORMAT.md its description. */
#define STORED(t, n) typedef char stored_##t[sizeof(t) == (n) ? 1 : -1]
STORED(brk_fxslot_t, 20u);
STORED(brk_fxx_t, 36u);
STORED(brk_mbc_t, 80u);
STORED(brk_fx_t, 116u);
STORED(brk_dub_params_t, 52u);
STORED(brk_keyset_t, 4u);
STORED(brk_slicefx_t, 4u);
STORED(brk_padset_t, 84u);
typedef char stored_pads[CHPK_PADS * (sizeof(brk_fxslot_t) + sizeof(brk_fxx_t)) == PADS_BYTES ? 1 : -1];
typedef char stored_slices[16u * (sizeof(brk_keyset_t) + sizeof(brk_slicefx_t)) + sizeof(brk_padset_t) == SLICES_BYTES ? 1 : -1];
typedef char stored_fx[sizeof(brk_fx_t) + 6u * (sizeof(brk_mbc_t) + sizeof(brk_fxx_t)) + 2u * sizeof(brk_fxslot_t) == FX_BYTES ? 1 : -1];
typedef char stored_dub[FX_BYTES + 8u + 7u * sizeof(brk_dub_params_t) == FX_DUB_BYTES ? 1 : -1];

const chpk_theme_t CHPK_AMBER = {{0x000000, 0x18181e, 0x96969e, 0x4a4a52, 0xffb846, 0xe8881e, 0xffb846, 0xff6848}, ""};

const char *chpk_why(chpk_err_t e)
{
    static const char *const WHY[CHPK_ERRORS] = {"fine", "not a CHOPPAH pack", "the file is cut short", "the file is damaged",
        "made for a newer version", "a part is missing or wrong", "its details are wrong", "a break is wrong", "a loop is wrong",
        "a one-shot is wrong", "its effects are wrong", "its patterns are wrong", "its MIDI is wrong"};
    return (unsigned)e < CHPK_ERRORS ? WHY[e] : "unknown";
}

static uint32_t crc32_of(const uint8_t *p, uint32_t n)
{
    static const uint32_t T[16] = {0x00000000, 0x1DB71064, 0x3B6E20C8, 0x26D930AC, 0x76DC4190, 0x6B6B51F4, 0x4DB26158, 0x5005713C,
        0xEDB88320, 0xF00F9344, 0xD6D6A3E8, 0xCB61B38C, 0x9B64C2B0, 0x86D3D2D4, 0xA00AE278, 0xBDBDF21C};
    uint32_t c = 0xFFFFFFFFu;
    while (n--) {
        c ^= *p++;
        c = T[c & 15u] ^ c >> 4;
        c = T[c & 15u] ^ c >> 4;
    }
    return ~c;
}
static uint32_t adpcm_bytes(uint32_t len) { return len / 2u + (len & 1u); }
static uint32_t zeros(uint32_t n) { return (0u - n) & 3u; }   /* after a chunk, up to 4 bytes */
static uint32_t least(uint32_t a, uint32_t b) { return a < b ? a : b; }
static int8_t between(int8_t v, int lo, int hi) { return (int8_t)(v < lo ? lo : v > hi ? hi : v); }

/* a fixed-length name, up to its first zero */
static void plain(char *out, const uint8_t *s, uint32_t n)
{
    uint32_t i;
    for (i = 0; i < n && s[i] >= ' ' && s[i] < 127; i++)
        out[i] = (char)s[i];
    while (i && out[i - 1u] == ' ')
        i--;
    out[i] = 0;
}

void chpk_break_defaults(chpk_break_t *b)
{
    b->loop_steps = 32u;
    b->loop_start = b->swing = 0u;
    b->pitch = b->gain_db = 0;
    b->bpm_set_x100 = 0u;
    memset(b->roles, 0xFF, sizeof b->roles);
}

/* ---- a bank: the breaks, and from version 2 on the pack's chunks ---- */
typedef struct {
    const uint8_t *b;
    uint32_t size, n, version, chunks, nchunks;   /* chunks: where they start, 0 none */
} bank_t;

static chpk_err_t bank_open(bank_t *k, const uint8_t *b, uint32_t len)
{
    uint32_t body;
    memset(k, 0, sizeof *k);
    if (len < 16u)
        return CHPK_E_CUT;
    if (rd32(b) != M_BANK)
        return CHPK_E_KIND;
    k->version = rd16(b + 4);
    k->n = rd16(b + 6);
    body = rd32(b + 8);
    if (k->version < 1u || k->version > 2u)
        return CHPK_E_VERSION;
    if (body > len - 16u)
        return CHPK_E_CUT;
    if (crc32_of(b + 16, body) != rd32(b + 12))
        return CHPK_E_DAMAGED;
    k->b = b;
    k->size = 16u + body;
    if (k->n > 16u || body < SLOT * k->n)
        return CHPK_E_CHUNKS;
    if (k->version == 2u) {
        k->chunks = 16u + SLOT * k->n;
        if (k->size - k->chunks < 4u)
            return CHPK_E_CHUNKS;
        k->nchunks = rd32(b + k->chunks);
        k->chunks += 4u;
    } else if (!k->n)
        return CHPK_E_CHUNKS;
    return CHPK_OK;
}

static chpk_err_t bank_breaks(chpk_t *p, const bank_t *k)
{
    uint32_t i, j;
    for (i = 0; i < k->n; i++) {
        const uint8_t *s = k->b + 16u + SLOT * i;
        chpk_break_t *o = &p->breaks[p->nbreaks];
        uint32_t off = rd32(s + 24), bytes = rd32(s + 28);
        p->at = p->nbreaks + 1u;
        if (p->nbreaks >= CHPK_BREAKS)
            return CHPK_E_BREAK;
        plain(o->name, s, 12u);
        o->bpm_x100 = rd32(s + 12);
        o->rate = rd32(s + 16);
        o->len = rd32(s + 20);
        o->bars = s[32];
        o->nslices = s[33];
        if (o->len < LAYER_MIN || o->len > BREAK_MAX || o->rate < RATE_MIN || o->rate > RATE_MAX || o->bpm_x100 < 1000u ||
            o->bpm_x100 > 100000u || !o->bars || o->bars > 4u || !o->nslices || o->nslices > BRK_MAX_SLICES)
            return CHPK_E_BREAK;
        if (off < 16u || off > k->size || bytes > k->size - off || bytes < adpcm_bytes(o->len))
            return CHPK_E_BREAK;
        o->adpcm = k->b + off;
        for (j = 0; j <= BRK_MAX_SLICES; j++)
            o->slice[j] = j <= o->nslices ? rd32(s + 36u + 4u * j) : o->len;
        for (j = 1; j <= o->nslices; j++)
            if (o->slice[j] < o->slice[j - 1u])
                return CHPK_E_BREAK;
        if (o->slice[o->nslices] > o->len)
            return CHPK_E_BREAK;
        o->slice[o->nslices] = o->len;   /* (a maker's rounding may leave it a few short) */
        p->nbreaks++;
    }
    p->at = 0u;
    return CHPK_OK;
}

/* ---- the chunks ---- */
static void pack_chunk(chpk_t *p, const uint8_t *d)
{
    memcpy(p->id, d, 16u);
    p->has_id = 1u;
    plain(p->name, d + 16, 16u);
    plain(p->author, d + 32, 16u);
    p->created = rd32(d + 48);
    p->updated = rd32(d + 52);
}

static void settings_chunk(chpk_t *p, const uint8_t *d, uint32_t len)
{
    uint32_t i, n = least(len / 40u, CHPK_BREAKS);
    for (i = 0; i < n; i++, d += 40) {
        chpk_break_t *b = &p->breaks[i];
        b->loop_steps = d[0] == 4u || d[0] == 8u || d[0] == 16u ? d[0] : 32u;
        b->loop_start = d[1] & 31u;
        b->pitch = between((int8_t)d[2], -24, 24);
        b->gain_db = between((int8_t)d[3], -24, 12);
        b->bpm_set_x100 = rd16(d + 4) >= 4000u ? rd16(d + 4) : 0u;
        b->swing = d[6] >= 50u && d[6] <= 75u ? d[6] : 0u;
        memcpy(b->roles, d + 8, BRK_MAX_SLICES);
    }
}

static void themes_chunk(chpk_t *p, const uint8_t *d, uint32_t len)
{
    uint32_t t, i, any;
    for (t = 0; t < CHPK_THEMES && 16u * (t + 1u) <= len; t++, d += 16) {   /* up to one of zeros */
        for (any = i = 0; i < 16u; i++)
            any |= d[i];
        if (t && !any)
            break;
        for (i = 0; i < CHPK_COLOURS; i++) {
            uint32_t c = rd16(d + 2u * i), r = c >> 11, g = c >> 5 & 63u, b = c & 31u;
            p->themes[t].rgb[i] = (r << 3 | r >> 2) << 16 | (g << 2 | g >> 4) << 8 | (b << 3 | b >> 2);
        }
        p->themes[t].name[0] = 0;
    }
    if (t)
        p->nthemes = (uint8_t)t;
}

typedef struct { uint32_t rate, len, bpm_x100, bars; const uint8_t *adpcm; } overlay_t;

static int overlay_chunk(overlay_t *o, const uint8_t *d, uint32_t len)
{
    if (len < 16u)
        return 0;
    o->rate = rd32(d);
    o->len = rd32(d + 4);
    o->bpm_x100 = rd32(d + 8);
    o->bars = d[12];
    o->adpcm = d + 16;
    return o->rate >= RATE_MIN && o->rate <= RATE_MAX && o->bars >= 1u && o->bars <= 32u && o->len >= LAYER_MIN &&
           o->len <= LAYER_MAX && len - 16u >= adpcm_bytes(o->len);
}

static chpk_err_t loops_chunk(chpk_t *p, const uint8_t *d, uint32_t len, const overlay_t *ov)
{
    uint32_t i, n = len < 4u ? 99u : rd32(d);
    if (n > CHPK_LOOPS || len < 4u + 32u * n)
        return CHPK_E_LOOP;
    for (i = 0; i < n; i++) {
        const uint8_t *r = d + 4u + 32u * i;
        chpk_loop_t *l = &p->loops[i];
        uint32_t off = rd32(r + 20);
        p->at = i + 1u;
        plain(l->name, r, 8u);
        l->rate = rd32(r + 8);
        l->len = rd32(r + 12);
        l->bpm_x100 = rd32(r + 16);
        l->bars = r[24];
        l->autoplay = !i || (r[25] & 1u);
        l->level = (uint8_t)least(r[26], 100u);
        l->filter = between((int8_t)r[27], -50, 50);
        l->quant = r[28] % LYQ_N;
        l->wstart = r[29] & 31u;
        l->wbars = r[30] > 32u ? 0u : r[30];
        l->group = r[31] ? (r[31] - 1u) & 3u : (uint8_t)i;
        if (!l->bars || l->bars > 32u || l->len < LAYER_MIN || l->len > LAYER_MAX)
            return CHPK_E_LOOP;
        if (r[25] & 2u) {                /* its sound is the overlay's */
            if (!ov->adpcm || ov->len != l->len)
                return CHPK_E_LOOP;
            l->adpcm = ov->adpcm;
            l->rate = ov->rate;
        } else {
            if (l->rate < RATE_MIN || l->rate > RATE_MAX || off < 4u + 32u * n || off > len || adpcm_bytes(l->len) > len - off)
                return CHPK_E_LOOP;
            l->adpcm = d + off;
        }
    }
    p->at = 0u;
    p->nloops = (uint8_t)n;
    return CHPK_OK;
}

static chpk_err_t shots_chunk(chpk_t *p, const uint8_t *d, uint32_t len)
{
    uint32_t i, n = len < 4u ? 99u : rd32(d);
    if (n > CHPK_SHOTS || len < 4u + 32u * n)
        return CHPK_E_SHOT;
    for (i = 0; i < n; i++) {
        const uint8_t *r = d + 4u + 32u * i;
        chpk_shot_t *s = &p->shots[i];
        uint32_t off = rd32(r + 20);
        p->at = i + 1u;
        plain(s->name, r, 8u);
        s->rate = rd32(r + 8);
        s->len = rd32(r + 12);
        s->bpm_x100 = rd32(r + 16);
        s->level = (uint8_t)least(r[24], 100u);
        s->mode = r[25] % SHM_N;
        s->choke = r[26] > 4u ? 0u : r[26];
        s->quant = r[27] % SHQ_N;
        s->pitch = between((int8_t)r[28], -24, 24);
        s->decay = r[29] & 31u;
        s->cut = r[30] & 1u;
        s->chromatic = s->attack = 0u;   /* SHEX's, when it isn't there */
        s->root = 60u;
        s->env_decay = s->release = 24u;
        s->sustain = 96u;
        if (s->rate < RATE_MIN || s->rate > RATE_MAX || s->len < 2u || s->len > BREAK_MAX || off < 4u + 32u * n || off > len ||
            adpcm_bytes(s->len) > len - off)
            return CHPK_E_SHOT;
        s->adpcm = d + off;
    }
    p->at = 0u;
    p->nshots = (uint8_t)n;
    return CHPK_OK;
}

static int instruments_chunk(chpk_t *p, const uint8_t *d, uint32_t len)
{
    uint32_t i;
    if (len < 4u || rd32(d) != p->nshots || len < 4u + 8u * p->nshots)
        return 0;
    for (i = 0; i < p->nshots; i++) {
        const uint8_t *r = d + 4u + 8u * i;
        chpk_shot_t *s = &p->shots[i];
        s->chromatic = r[0] & 1u;
        s->root = r[1] & 127u;
        s->attack = r[2] & 127u;
        s->env_decay = r[3] & 127u;
        s->sustain = r[4] & 127u;
        s->release = r[5] & 127u;
    }
    return 1;
}

static int patterns_chunk(chpk_t *p, const uint8_t *d, uint32_t len)
{
    uint32_t i, n;
    if (len < PATTERNS_TABLE || rd32(d) != M_PAT2)
        return 0;
    n = rd32(d + 4);
    if (n > PATTERNS_EVENTS || len < PATTERNS_TABLE + 4u * n)
        return 0;
    for (i = 0; i < 16u; i++) {
        const uint8_t *r = d + 16u + 16u * i;
        if (rd16(r) + rd16(r + 2) > n || r[4] > 8u || (r[5] >= 16u && r[5] != 0xFFu))
            return 0;
    }
    p->npatterns = n;
    return 1;
}

static int midi_chunk(chpk_t *p, const uint8_t *d, uint32_t len)
{
    uint32_t i, n, ms, last = 0u;
    if (len < 16u || rd16(d) != 1u || rd16(d + 2) & ~1u)
        return 0;
    n = rd32(d + 4);
    ms = rd32(d + 8);
    if (!n || n > MIDI_EVENTS || len != 16u + 8u * n || ms > 0x7FFFFFFFu || !rd32(d + 12) || rd32(d + 12) > 0xFFFFFFu)
        return 0;
    for (i = 0; i < n; i++) {
        const uint8_t *e = d + 16u + 8u * i;
        uint32_t t = rd32(e), kind = e[4] & 0xF0u;
        if (t < last || t > ms || kind < 0x80u || kind == 0xF0u || (e[5] | e[6]) > 127u || ((kind == 0xC0u || kind == 0xD0u) && e[6]))
            return 0;
        last = t;
    }
    p->nmidi = n;
    return 1;
}

static int is_picture(const uint8_t *d, uint32_t len)
{
    return (len > 12u && !memcmp(d, "RIFF", 4u) && !memcmp(d + 8, "WEBP", 4u)) || (len > 8u && !memcmp(d, "\x89PNG", 4u)) ||
           (len > 3u && d[0] == 0xFFu && d[1] == 0xD8u && d[2] == 0xFFu);
}

enum { C_META, C_BANK, C_PACK, C_SSET, C_THEM, C_OVLY, C_LOOP, C_SHOT, C_SHEX, C_PADS, C_KMAP, C_FXCH, C_SLCE, C_PATN, C_MIDI,
       C_THMB, C_KNOWN };
typedef struct { chpk_view_t v[C_KNOWN]; } chunks_t;

/* The chunks from at on sorted by what they are: each whole, inside size, and none twice. */
static chpk_err_t chunks_sort(chpk_t *p, chunks_t *c, const uint8_t *b, uint32_t at, uint32_t size, uint32_t n)
{
    static const char KNOWN[C_KNOWN][5] = {"META", "BANK", "PACK", "SSET", "THEM", "OVLY", "LOOP", "SHOT", "SHEX", "PADS", "KMAP",
        "FXCH", "SLCE", "PATN", "MIDI", "THMB"};
    static const char GONE[6][5] = {"SCNE", "CHAN", "GRUV", "EVNT", "GROO", "FILL"};   /* left out since CHOPPAH 2.0 */
    while (n--) {
        uint32_t len, i;
        const uint8_t *d;
        if (size - at < 8u || (len = rd32(b + at + 4u)) > size - at - 8u)
            return CHPK_E_CHUNKS;
        d = b + at + 8u;
        for (i = 0; i < C_KNOWN && memcmp(b + at, KNOWN[i], 4u); i++)
            ;
        if (i < C_KNOWN) {
            if (c->v[i].data)
                return CHPK_E_CHUNKS;
            c->v[i].data = d;
            c->v[i].len = len;
        } else {
            for (i = 0; i < 6u && memcmp(b + at, GONE[i], 4u); i++)
                ;
            if (i == 6u) {
                if (p->nunknown < CHPK_UNKNOWN)
                    for (i = 0; i < 4u; i++)
                        p->unknown[p->nunknown][i] = b[at + i] >= ' ' && b[at + i] < 127 ? (char)b[at + i] : '?';
                p->nunknown++;
            }
        }
        at += 8u + len;
        at += least(zeros(len), size - at);   /* (the last one's zeros may be missing) */
    }
    return CHPK_OK;
}

/* What both kinds of file have: the layer, the sound, the extras. */
static chpk_err_t chunks_read(chpk_t *p, const chunks_t *c)
{
    const chpk_view_t *v = c->v;
    overlay_t ov;
    chpk_err_t e;
    memset(&ov, 0, sizeof ov);
    p->at = 1u;
    if (v[C_OVLY].data && !overlay_chunk(&ov, v[C_OVLY].data, v[C_OVLY].len))
        return CHPK_E_LOOP;
    p->at = 0u;
    if (v[C_LOOP].data) {
        if ((e = loops_chunk(p, v[C_LOOP].data, v[C_LOOP].len, &ov)) != CHPK_OK)
            return e;
    } else if (ov.adpcm) {               /* a pack of CHOPPAH 1.7: the overlay is its one loop */
        chpk_loop_t *l = &p->loops[0];
        memcpy(l->name, "OVERLAY", 8u);
        l->rate = ov.rate;
        l->len = ov.len;
        l->bpm_x100 = ov.bpm_x100;
        l->adpcm = ov.adpcm;
        l->bars = (uint8_t)ov.bars;
        l->level = 100u;
        l->quant = LYQ_BAR;
        l->autoplay = 1u;
        p->nloops = 1u;
    }
    if (v[C_SHOT].data && (e = shots_chunk(p, v[C_SHOT].data, v[C_SHOT].len)) != CHPK_OK)
        return e;
    if (v[C_SHEX].data && !instruments_chunk(p, v[C_SHEX].data, v[C_SHEX].len))
        return CHPK_E_SHOT;
    /* A longer one than this reader knows: the part it knows. A shorter one is wrong. */
    if ((v[C_PADS].data && v[C_PADS].len < PADS_BYTES) || (v[C_KMAP].data && v[C_KMAP].len < KEYS_BYTES) ||
        (v[C_SLCE].data && v[C_SLCE].len < SLICES_LEGACY_BYTES) || (v[C_FXCH].data && v[C_FXCH].len < FX_BYTES))
        return CHPK_E_SOUND;
    if (v[C_PATN].data && !patterns_chunk(p, v[C_PATN].data, v[C_PATN].len))
        return CHPK_E_PATTERNS;
    if (v[C_MIDI].data && !midi_chunk(p, v[C_MIDI].data, v[C_MIDI].len))
        return CHPK_E_MIDI;
#define VIEW(to, k, n) if (v[k].data) { p->to.data = v[k].data; p->to.len = (n); }
    VIEW(pads, C_PADS, PADS_BYTES)
    VIEW(keys, C_KMAP, KEYS_BYTES)
    VIEW(slices, C_SLCE, v[C_SLCE].len >= SLICES_BYTES ? SLICES_BYTES : SLICES_LEGACY_BYTES)
    VIEW(fx, C_FXCH, v[C_FXCH].len >= FX_DUB_BYTES ? FX_DUB_BYTES : FX_BYTES)
    VIEW(patterns, C_PATN, PATTERNS_TABLE + 4u * p->npatterns)
    VIEW(midi, C_MIDI, v[C_MIDI].len)
#undef VIEW
    return CHPK_OK;
}

/* ---- the three kinds of file ---- */
static chpk_err_t read_chpk(chpk_t *p, const uint8_t *b, uint32_t len)
{
    chunks_t c;
    bank_t k;
    chpk_err_t e;
    uint32_t body, i;
    memset(&c, 0, sizeof c);
    if (len < 16u)
        return CHPK_E_CUT;
    if (rd16(b + 4) != 1u)
        return CHPK_E_VERSION;
    body = rd32(b + 8);
    if (body > len - 16u)
        return CHPK_E_CUT;
    if (crc32_of(b + 16, body) != rd32(b + 12))
        return CHPK_E_DAMAGED;
    if ((e = chunks_sort(p, &c, b, 16u, 16u + body, rd16(b + 6))) != CHPK_OK)
        return e;
    if (!c.v[C_META].data || !c.v[C_BANK].data)
        return CHPK_E_CHUNKS;
    if (!chpk_meta(p, c.v[C_META].data, c.v[C_META].len))
        return CHPK_E_META;
    if ((e = bank_open(&k, c.v[C_BANK].data, c.v[C_BANK].len)) != CHPK_OK)
        return e == CHPK_E_KIND ? CHPK_E_CHUNKS : e;
    if (k.version != 1u)
        return CHPK_E_VERSION;
    if ((e = bank_breaks(p, &k)) != CHPK_OK || (e = chunks_read(p, &c)) != CHPK_OK)
        return e;
    for (i = p->nbreaks; i < CHPK_BREAKS; i++)   /* (settings for breaks that aren't there) */
        chpk_break_defaults(&p->breaks[i]);
    if (c.v[C_THMB].data) {
        if (!is_picture(c.v[C_THMB].data, c.v[C_THMB].len))
            return CHPK_E_META;
        p->picture = c.v[C_THMB];
    }
    return CHPK_OK;
}

static chpk_err_t read_banks(chpk_t *p, const bank_t *k, uint32_t n)
{
    chunks_t c;
    chpk_err_t e;
    uint32_t i;
    memset(&c, 0, sizeof c);
    for (i = 0; i < CHPK_BREAKS; i++)
        chpk_break_defaults(&p->breaks[i]);
    p->themes[0] = CHPK_AMBER;
    p->nthemes = 1u;
    for (i = 0; i < n; i++) {
        if ((e = bank_breaks(p, &k[i])) != CHPK_OK)
            return e;
        if (k[i].chunks && (e = chunks_sort(p, &c, k[i].b, k[i].chunks, k[i].size, k[i].nchunks)) != CHPK_OK)
            return e;
    }
    if ((c.v[C_PACK].data && c.v[C_PACK].len < 56u) || c.v[C_META].data || c.v[C_BANK].data)
        return CHPK_E_CHUNKS;
    if (c.v[C_PACK].data)
        pack_chunk(p, c.v[C_PACK].data);
    if (c.v[C_SSET].data)
        settings_chunk(p, c.v[C_SSET].data, c.v[C_SSET].len);
    if (c.v[C_THEM].data)
        themes_chunk(p, c.v[C_THEM].data, c.v[C_THEM].len);
    return chunks_read(p, &c);
}

static chpk_err_t read_install(chpk_t *p, const uint8_t *b, uint32_t len)
{
    bank_t k[2];
    uint32_t i, n, at, size, have = 0u;
    chpk_err_t e;
    if (len < 8u)
        return CHPK_E_CUT;
    if (rd16(b + 4) != 1u)
        return CHPK_E_VERSION;
    n = rd16(b + 6);
    if (!n || n > 2u)
        return CHPK_E_CHUNKS;
    at = 8u + 4u * n;
    if (len < at)
        return CHPK_E_CUT;
    for (i = 0; i < n; i++) {
        size = rd32(b + 8u + 4u * i);
        if (size > len - at)
            return CHPK_E_CUT;
        if (size) {                      /* (0: a bank that is emptied) */
            if ((e = bank_open(&k[have++], b + at, size)) != CHPK_OK)
                return e == CHPK_E_KIND ? CHPK_E_CHUNKS : e;
        }
        at += size;
    }
    return have ? read_banks(p, k, have) : CHPK_E_CHUNKS;
}

chpk_err_t chpk_read(chpk_t *p, const void *data, uint32_t len)
{
    const uint8_t *b = (const uint8_t *)data;
    bank_t k;
    chpk_err_t e;
    memset(p, 0, sizeof *p);
    if (!b || len < 4u)
        return CHPK_E_KIND;
    switch (rd32(b)) {
    case M_CHPK:
        return read_chpk(p, b, len);
    case M_CHIM:
        return read_install(p, b, len);
    case M_BANK:
        return (e = bank_open(&k, b, len)) != CHPK_OK ? e : read_banks(p, &k, 1u);
    default:
        return CHPK_E_KIND;
    }
}

/* ---- a break, a loop, a one-shot for the engine ---- */
void chpk_decode(const uint8_t *adpcm, int16_t *pcm, uint32_t n)
{
    adpcm_state_t st = {0, 0, 0};
    adpcm_decode(&st, adpcm, pcm, n);
}

/* The window: steps 32nds from start on to the front, then again to the end; from[i] is the slice i came from. */
static void window(brk_break_t *d, int16_t *pcm, uint32_t steps, uint32_t start, uint8_t *from)
{
    uint32_t len = d->len, wl = (uint32_t)((uint64_t)len * steps / 32u), ws, k, c, m = 0u, n = 0u;
    uint32_t rel[BRK_MAX_SLICES];
    uint8_t src[BRK_MAX_SLICES];
    if (steps >= 32u || wl < 64u)
        return;
    if (start + steps > 32u)
        start = 32u - steps;
    ws = (uint32_t)((uint64_t)len * start / 32u);
    for (k = 0; k < d->nslices; k++) {
        uint32_t a = d->slice[k], b = d->slice[k + 1u];
        if (b <= ws || a >= ws + wl)
            continue;
        rel[m] = a > ws ? a - ws : 0u;
        src[m++] = (uint8_t)k;
    }
    memmove(pcm, pcm + ws, wl * sizeof *pcm);
    for (k = wl; k < len; k++)
        pcm[k] = pcm[k - wl];
    for (c = 0; c < 32u / steps; c++)
        for (k = 0; k < m && n < BRK_MAX_SLICES; k++) {
            d->slice[n] = c * wl + rel[k];
            from[n++] = src[k];
        }
    d->nslices = n ? n : 1u;
    if (!n)
        d->slice[0] = 0u;
    for (k = d->nslices; k <= BRK_MAX_SLICES; k++)
        d->slice[k] = len;
}

void chpk_break_load(const chpk_break_t *b, int16_t *pcm, brk_break_t *out, uint8_t *roles)
{
    uint8_t from[BRK_MAX_SLICES];
    uint32_t i;
    memset(out, 0, sizeof *out);
    chpk_decode(b->adpcm, pcm, b->len);
    if (b->gain_db) {
        int32_t g = (int32_t)(brk_exp2f((float)b->gain_db * 0.16609640f) * 4096.0f);
        for (i = 0; i < b->len; i++) {
            int32_t v = (int32_t)(((int64_t)pcm[i] * g) >> 12);
            pcm[i] = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
        }
    }
    out->pcm = pcm;
    out->len = b->len;
    out->rate = b->rate;
    out->bpm_x100 = b->bpm_set_x100 ? b->bpm_set_x100 : b->bpm_x100;
    out->bars = b->bars;
    out->nslices = b->nslices;
    memcpy(out->slice, b->slice, sizeof out->slice);
    memcpy(out->name, b->name, sizeof out->name);
    for (i = 0; i < BRK_MAX_SLICES; i++)
        from[i] = (uint8_t)i;
    window(out, pcm, b->loop_steps, b->loop_start, from);
    if (!roles)
        return;
    memset(roles, 0xFF, BRK_MAX_SLICES);
    for (i = 0; i < out->nslices; i++)
        if (b->roles[from[i]] != 0xFFu)
            roles[i] = b->roles[from[i]] & 15u;
}

uint32_t chpk_loop_cfg(const chpk_loop_t *l)
{
    uint32_t bars = !l->wbars || l->wbars > 16u ? 16u : l->wbars;   /* (past the loop's own: all of it) */
    return BRK_LY_LCFG_G(l->level, l->filter, l->wstart & 15u, bars, l->quant, l->autoplay & 1u, l->group);
}
uint32_t chpk_shot_cfg(const chpk_shot_t *s)
{
    return BRK_LY_SCFG(s->level, s->pitch, s->decay, s->mode, s->choke, s->quant, s->cut);
}
