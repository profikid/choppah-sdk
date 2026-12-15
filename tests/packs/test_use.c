/* SPDX-License-Identifier: MPL-2.0 */
/* A pack from its file to the engine: the window, the gain, the Slice Map, the layer. And damaged files by the hundred
 * thousand: whatever chpk_read() lets through can be loaded and decoded without stepping outside the file. */
#include "choppah/engine/brk_context.h"
#include "choppah/pack/pack.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failed;
#define CHECK(x) do { if (!(x)) { printf("%s:%d: %s\n", __FILE__, __LINE__, #x); failed++; } } while (0)

static uint8_t *load(const char *path, uint32_t *len)
{
    FILE *f = fopen(path, "rb");
    uint8_t *b;
    long n;
    if (!f) {
        printf("no %s\n", path);
        exit(2);
    }
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    rewind(f);
    b = (uint8_t *)malloc(n ? (size_t)n : 1u);
    *len = (uint32_t)fread(b, 1, (size_t)n, f);
    fclose(f);
    return b;
}

static void breaks(const chpk_t *p)
{
    uint32_t i, k;
    for (i = 0; i < p->nbreaks; i++) {
        chpk_break_t b = p->breaks[i];
        int16_t *plain = (int16_t *)malloc(b.len * sizeof *plain), *pcm = (int16_t *)malloc(b.len * sizeof *pcm);
        uint8_t roles[BRK_MAX_SLICES];
        brk_break_t out;
        uint32_t steps, start;
        chpk_decode(b.adpcm, plain, b.len);
        for (steps = 4; steps <= 32u; steps *= 2u)
            for (start = 0; start < 32u; start += 5u) {
                uint32_t from = start + steps > 32u ? 32u - steps : start, wl = b.len * steps / 32u, ws = b.len * from / 32u;
                b.loop_steps = (uint8_t)steps;
                b.loop_start = (uint8_t)start;
                b.gain_db = 0;
                chpk_break_load(&b, pcm, &out, roles);
                for (k = 0; k < b.len && pcm[k] == plain[steps == 32u || wl < 64u ? k : ws + k % wl]; k++)   /* (a window under 64 samples: all of it) */
                    ;
                CHECK(k == b.len);
                CHECK(out.pcm == pcm && out.len == b.len && out.nslices >= 1u && out.nslices <= BRK_MAX_SLICES);
                CHECK(out.slice[0] == 0u && out.slice[out.nslices] == b.len && !strcmp(out.name, b.name));
                for (k = 1; k <= out.nslices; k++)
                    CHECK(out.slice[k] >= out.slice[k - 1u]);
                for (k = 0; k < out.nslices && steps == 32u; k++)
                    CHECK(out.slice[k] == b.slice[k] && roles[k] == (b.roles[k] == 0xFFu ? 0xFFu : b.roles[k] & 15u));
            }
        b.loop_steps = 32u;
        b.gain_db = 12;
        chpk_break_load(&b, pcm, &out, 0);
        for (k = 0; k < b.len; k++) {
            double want = plain[k] * 3.98107;
            want = want > 32767.0 ? 32767.0 : want < -32768.0 ? -32768.0 : want;
            CHECK(pcm[k] - want < 12.0 && want - pcm[k] < 12.0);
            if (failed > 20)
                exit(1);
        }
        free(plain);
        free(pcm);
    }
}

/* the pack's parts sounding through the engine */
static void play(const chpk_t *p)
{
    void *raw = malloc(brk_engine_context_size() + brk_engine_context_alignment());
    uintptr_t a = brk_engine_context_alignment();
    brk_engine_context_t *e = brk_engine_context_init((void *)(((uintptr_t)raw + a - 1u) / a * a), brk_engine_context_size());
    int16_t *pcm = (int16_t *)malloc(p->breaks[0].len * sizeof *pcm);
    float out[128], layer[128], loud = 0.0f, loud_layer = 0.0f;
    uint8_t roles[BRK_MAX_SLICES], heard[BRK_MAX_SLICES];
    brk_break_t b;
    uint32_t i, n;
    CHECK(e != 0);
    chpk_break_load(&p->breaks[0], pcm, &b, roles);
    roles_hear(&b, heard);
    for (i = 0; i < b.nslices; i++)
        if (roles[i] == 0xFFu)
            roles[i] = heard[i];
    brk_roles_ctx(e, roles, b.nslices);
    brk_set_break_ctx(e, &b);
    brk_tempo_ctx(e, (float)b.bpm_x100 / 100.0f);
    for (i = 0; i < p->nloops; i++) {
        brk_ly_loop_ctx(e, i, p->loops[i].adpcm, p->loops[i].len, p->loops[i].bars);
        brk_ly_loop_cfg_ctx(e, i, chpk_loop_cfg(&p->loops[i]));
        brk_ly_want_ctx(e, i, p->loops[i].autoplay, LYQ_NOW);
    }
    for (i = 0; i < p->nshots; i++) {
        const chpk_shot_t *s = &p->shots[i];
        brk_ly_shot_ctx(e, i, s->adpcm, s->len, s->rate, s->bpm_x100);
        brk_ly_shot_cfg_ctx(e, i, chpk_shot_cfg(s));
        brk_ly_shot_instrument_ctx(e, i, s->chromatic, s->root, s->attack, s->env_decay, s->sustain, s->release);
    }
    brk_overlay_on_ctx(e, 1);
    brk_play_ctx(e, 1);
    for (n = 0; n < 3000u; n++) {
        if (p->nshots && n % 500u == 0u)
            brk_ly_hit_ctx(e, n / 500u % p->nshots, 1);
        brk_overlay_out_ctx(e, layer);
        brk_engine_context_render(e, out, 128u);
        for (i = 0; i < 128u; i++) {
            float x = out[i] < 0.0f ? -out[i] : out[i], y = layer[i] < 0.0f ? -layer[i] : layer[i];
            CHECK(x < 4.0f && y < 8.0f);
            loud = x > loud ? x : loud;
            loud_layer = y > loud_layer ? y : loud_layer;
        }
    }
    if (loud <= 0.01f || (p->nloops && loud_layer <= 0.02f)) {
        printf("%s: the break %.3f, the layer %.3f\n", p->name, (double)loud, (double)loud_layer);
        failed++;
    }
    free(pcm);
    free(raw);
}

/* ---- damage ---- */
static uint32_t rnd(void)
{
    static uint32_t s = 2463534242u;
    s ^= s << 13;
    s ^= s >> 17;
    return s ^= s << 5;
}
static uint32_t rd(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static void wr(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }
static void recheck(uint8_t *b, uint32_t len, uint32_t at)   /* a header's CRC made right again, so the damage is looked at */
{
    uint32_t n, c = 0xFFFFFFFFu, i, k;
    if (at > len || len - at < 16u || (n = rd(b + at + 8u)) > len - at - 16u)
        return;
    for (i = 0; i < n; i++)
        for (c ^= b[at + 16u + i], k = 0; k < 8u; k++)
            c = c & 1u ? 0xEDB88320u ^ c >> 1 : c >> 1;
    wr(b + at + 12u, ~c);
}
static uint32_t bank_at(const uint8_t *b, uint32_t len, uint32_t from)
{
    for (; from + 4u <= len; from++)
        if (rd(b + from) == 0x31424843u)
            return from;
    return len;
}

static uint32_t damage(const uint8_t *good, uint32_t len, uint32_t rounds)
{
    static const uint32_t ODD[8] = {0u, 1u, 0x7FFFFFFFu, 0x80000000u, 0xFFFFFFFFu, 0xFFFFFFF0u, 0xFFFFu, 64u};
    uint32_t r, i, through = 0u;
    chpk_t *p = (chpk_t *)malloc(sizeof *p);
    for (r = 0; r < rounds; r++) {
        uint32_t n = rnd() % 8u ? len : rnd() % (len + 1u), hits = 1u + rnd() % 4u, at;
        uint8_t *b = (uint8_t *)malloc(n ? n : 1u);
        memcpy(b, good, n);
        while (hits-- && n) {
            at = rnd() % 3u ? rnd() % (n < 1200u ? n : 1200u) : rnd() % n;   /* mostly where the numbers are */
            if (rnd() & 1u && n >= 4u)
                wr(b + (at < n - 4u ? at : n - 4u), rnd() % 3u ? ODD[rnd() % 8u] : rnd() % (2u * len));
            else
                b[at] = (uint8_t)rnd();
        }
        if (n >= 16u && rnd() % 8u) {
            for (at = bank_at(b, n, 0u); at < n; at = bank_at(b, n, at + 4u))   /* the banks inside first */
                recheck(b, n, at);
            recheck(b, n, 0u);
        }
        if (chpk_read(p, b, n) == CHPK_OK) {
            through++;
            for (i = 0; i < p->nbreaks; i++) {
                int16_t *pcm = (int16_t *)malloc(p->breaks[i].len * sizeof *pcm);
                uint8_t roles[BRK_MAX_SLICES];
                brk_break_t out;
                chpk_break_load(&p->breaks[i], pcm, &out, roles);
                CHECK(out.slice[out.nslices] == out.len && out.nslices && out.bpm_x100);
                free(pcm);
            }
            for (i = 0; i < (uint32_t)p->nloops + p->nshots; i++) {
                const uint8_t *d = i < p->nloops ? p->loops[i].adpcm : p->shots[i - p->nloops].adpcm;
                uint32_t k = i < p->nloops ? p->loops[i].len : p->shots[i - p->nloops].len;
                int16_t *pcm = (int16_t *)malloc(k * sizeof *pcm);
                chpk_decode(d, pcm, k);
                free(pcm);
            }
            CHECK(p->nthemes >= 1u && p->nthemes <= CHPK_THEMES);
        }
        free(b);
    }
    free(p);
    return through;
}

int main(int argc, char **argv)
{
    uint32_t rounds = argc > 2 ? (uint32_t)atoi(argv[1]) : 0u, total = 0u, through = 0u;
    int i;
    chpk_t *p = (chpk_t *)malloc(sizeof *p);
    for (i = 2; i < argc; i++) {
        uint32_t len;
        uint8_t *b = load(argv[i], &len);
        CHECK(chpk_read(p, b, len) == CHPK_OK);
        breaks(p);
        play(p);
        through += damage(b, len, rounds);
        total += rounds;
        free(b);
    }
    CHECK(chpk_read(p, 0, 100u) == CHPK_E_KIND && chpk_why((chpk_err_t)99) && chpk_why(CHPK_OK));
    free(p);
    printf("%d packs played; %u damaged files, %u still good enough; %d checks failed\n", argc - 2, (unsigned)total, (unsigned)through, failed);
    return failed != 0 || argc < 3;
}
