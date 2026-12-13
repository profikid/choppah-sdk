/* SPDX-License-Identifier: MPL-2.0 */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "choppah/engine/brk_context.h"
#include "choppah/engine/brk_fx.h"
#include "brk_synth.h"

#define RATE 22050u
#define BLOCK 256u
#define BLOCKS 32u
#define FRAMES (BLOCK * BLOCKS)
#define DUB_BLOCKS 96u
#define DUB_FRAMES (BLOCK * DUB_BLOCKS)

static int failures;

#define CHECK(condition, message) do { \
    if (!(condition)) { \
        fprintf(stderr, "FAIL: %s\\n", message); \
        failures++; \
    } \
} while (0)

static void *aligned_storage(size_t bytes, size_t alignment, void **raw)
{
    uintptr_t p, aligned;
    *raw = malloc(bytes + alignment - 1u);
    if (!*raw)
        return 0;
    p = (uintptr_t)*raw;
    aligned = ((p + alignment - 1u) / alignment) * alignment;
    return (void *)aligned;
}

static void configure(brk_engine_context_t *ctx, const brk_break_t *b, float tempo, float pitch, uint32_t seed)
{
    brk_set_break_ctx(ctx, b);
    brk_tempo_ctx(ctx, tempo);
    brk_pitch_ctx(ctx, pitch);
    brk_swing_ctx(ctx, 0.5f);
    brk_snap_ctx(ctx, 0.5f);
    brk_seed_ctx(ctx, seed);
    brk_play_ctx(ctx, 1);
}

static void render_all(brk_engine_context_t *ctx, float *out)
{
    uint32_t i;
    for (i = 0; i < BLOCKS; i++)
        brk_engine_context_render(ctx, out + i * BLOCK, BLOCK);
}

static float peak(const float *samples)
{
    uint32_t i;
    float p = 0.0f;
    for (i = 0; i < FRAMES; i++) {
        float a = fabsf(samples[i]);
        if (a > p)
            p = a;
    }
    return p;
}

static void test_fresh_context_defaults(void)
{
    const size_t bytes = brk_engine_context_size();
    const size_t alignment = brk_engine_context_alignment();
    void *raw = 0;
    void *memory = aligned_storage(bytes, alignment, &raw);
    brk_engine_context_t *ctx;
    brk_status_t status;
    brk_ly_status_t layer;

    CHECK(memory != 0, "fresh context storage allocated");
    if (!memory)
        goto done;
    memset(memory, 0xA5, bytes);
    ctx = brk_engine_context_init(memory, bytes);
    CHECK(ctx != 0, "fresh context initialized from nonzero caller memory");
    if (!ctx)
        goto done;
    CHECK(fabsf(brk_get_tempo_ctx(ctx) - 136.9f) < 0.001f,
          "fresh context restores default tempo");
    brk_status_ctx(ctx, &status);
    brk_ly_status_ctx(ctx, &layer);
    CHECK(!status.playing, "fresh context starts stopped");
    CHECK(layer.on == 0u, "fresh context starts with no active layers");
done:
    free(raw);
}

static void test_role_context_isolation(void)
{
    const size_t bytes = brk_engine_context_size();
    const size_t alignment = brk_engine_context_alignment();
    void *raw_a = 0, *raw_b = 0;
    void *mem_a = aligned_storage(bytes, alignment, &raw_a);
    void *mem_b = aligned_storage(bytes, alignment, &raw_b);
    brk_engine_context_t *a, *b;
    brk_break_t break_a, break_b;
    int16_t *pcm_a = 0, *pcm_b = 0;
    uint8_t roles_a[BRK_MAX_SLICES] = {0};
    uint8_t roles_b[BRK_MAX_SLICES] = {0};
    uint16_t off_a[32], off_b[32];
    uint8_t bits_a[32], bits_b[32];
    float out_a[BLOCK], out_b[BLOCK];
    uint32_t len_a = brk_synth_style_len(0u, RATE);
    uint32_t len_b = brk_synth_style_len(4u, RATE);
    uint32_t n_a, n_b;

    CHECK(mem_a && mem_b, "role-isolation context storage allocated");
    if (!mem_a || !mem_b)
        goto done;
    a = brk_engine_context_init(mem_a, bytes);
    b = brk_engine_context_init(mem_b, bytes);
    CHECK(a && b, "role-isolation contexts initialized");
    if (!a || !b)
        goto done;

    pcm_a = (int16_t *)malloc((size_t)len_a * sizeof(int16_t));
    pcm_b = (int16_t *)malloc((size_t)len_b * sizeof(int16_t));
    CHECK(pcm_a && pcm_b, "role-isolation break fixtures allocated");
    if (!pcm_a || !pcm_b)
        goto done;
    brk_synth_style(pcm_a, RATE, 0u, &break_a);
    brk_synth_style(pcm_b, RATE, 4u, &break_b);
    CHECK(break_a.nslices > 1u && break_b.nslices > 1u, "role-isolation fixtures have multiple slices");
    if (break_a.nslices < 2u || break_b.nslices < 2u)
        goto done;

    roles_a[1] = 1u;                      /* role 0 belongs only to slice 1 */
    brk_roles_ctx(a, roles_a, break_a.nslices);
    brk_roles_ctx(b, roles_b, break_b.nslices);
    configure(a, &break_a, 120.0f, 0.0f, 0x1234u);
    configure(b, &break_b, 174.0f, 5.0f, 0x9876u);
    brk_role_hit_ctx(a, 0u);

    brk_engine_context_render(a, out_a, BLOCK);
    brk_engine_context_render(b, out_b, BLOCK);
    n_a = brk_role_events_ctx(a, off_a, bits_a, 32u);
    n_b = brk_role_events_ctx(b, off_b, bits_b, 32u);
    CHECK(n_a == 1u, "a role hit is reported by the context that received it");
    if (n_a)
        CHECK(bits_a[0] == 1u, "role-hit event retains its assigned role bit");
    CHECK(n_b == 0u, "a role hit never leaks into another playback context");

done:
    free(pcm_a);
    free(pcm_b);
    free(raw_a);
    free(raw_b);
}

static void paired_render_block(brk_engine_context_t *play, brk_fx_context_t *fx,
                                 float *dry, float *echo, float *verb,
                                 float *left, float *right)
{
    brk_engine_context_render(play, dry, BLOCK);
    brk_fx_process_ctx(fx, dry, 0, echo, verb, 0, left, right, BLOCK, 0u);
}

static void configure_dub_context(brk_fx_context_t *ctx, int16_t *delay, uint32_t samples,
                                   float tempo, float feedback)
{
    brk_fx_t settings;
    brk_fxslot_t slot;
    brk_dub_params_t dub;

    brk_fx_delay_buffer_ctx(ctx, delay, samples);
    brk_fx_tempo_ctx(ctx, tempo);
    brk_fx_defaults(&settings);
    brk_fx_slot_defaults(&slot, FXT_DELAY);
    slot.on = 1u;
    slot.mix = 1.0f;
    settings.slot[0] = slot;
    brk_fx_set_ctx(ctx, &settings);
    brk_fx_dub_preset(0u, &dub);
    dub.division = 0u; /* 1/8 note: exercise a real musical repeat, not the 1 ms edge case */
    dub.feedback = feedback;
    dub.mix = 1.0f;
    dub.input = 1.0f;
    dub.output = 1.0f;
    dub.safe = 0u;
    brk_fx_set_dub_ctx(ctx, BRK_DUB_CHAIN, &dub);
}

static void render_dub_impulse(brk_fx_context_t *ctx, float *left, float *right)
{
    float in[BLOCK];
    uint32_t block, i;
    for (block = 0; block < DUB_BLOCKS; block++) {
        for (i = 0; i < BLOCK; i++)
            in[i] = (block * BLOCK + i == 3000u) ? 0.65f : 0.0f;
        brk_fx_process_ctx(ctx, in, 0, 0, 0, 0,
                           left + block * BLOCK, right + block * BLOCK, BLOCK, 0u);
    }
}

static void test_fx_dub_audio_context_isolation(void)
{
    const size_t bytes = brk_fx_context_size();
    const uint32_t delay_samples = 131072u;
    void *raw_a = 0, *raw_b = 0;
    void *mem_a = aligned_storage(bytes, 8u, &raw_a);
    void *mem_b = aligned_storage(bytes, 8u, &raw_b);
    brk_fx_context_t *a, *b;
    int16_t *delay_a = 0, *delay_b = 0;
    float ref_la[DUB_FRAMES], ref_ra[DUB_FRAMES], ref_lb[DUB_FRAMES], ref_rb[DUB_FRAMES];
    float alt_la[DUB_FRAMES], alt_ra[DUB_FRAMES], alt_lb[DUB_FRAMES], alt_rb[DUB_FRAMES];
    uint32_t i;
    float tail_a = 0.0f, tail_b = 0.0f, worst = 0.0f;

    CHECK(mem_a && mem_b, "DUB-audio FX context storage allocated");
    if (!mem_a || !mem_b)
        goto done;
    a = brk_fx_context_init(mem_a, bytes);
    b = brk_fx_context_init(mem_b, bytes);
    CHECK(a && b, "DUB-audio FX contexts initialized");
    if (!a || !b)
        goto done;
    delay_a = (int16_t *)malloc((size_t)delay_samples * sizeof(int16_t));
    delay_b = (int16_t *)malloc((size_t)delay_samples * sizeof(int16_t));
    CHECK(delay_a && delay_b, "DUB-audio delay pools allocated");
    if (!delay_a || !delay_b)
        goto done;

    configure_dub_context(a, delay_a, delay_samples, 120.0f, 0.72f);
    configure_dub_context(b, delay_b, delay_samples, 174.0f, 0.58f);
    CHECK(brk_fx_dub_available_ctx(a, BRK_DUB_CHAIN) &&
          brk_fx_dub_available_ctx(b, BRK_DUB_CHAIN),
          "both contexts independently expose their DUB chain");
    render_dub_impulse(a, ref_la, ref_ra);
    render_dub_impulse(b, ref_lb, ref_rb);

    /* The dry impulse is over; later energy proves that each context ran its own DUB tail. */
    for (i = BLOCK * 2u; i < DUB_FRAMES; i++) {
        float v = fabsf(ref_la[i]) + fabsf(ref_ra[i]);
        if (v > tail_a) tail_a = v;
        v = fabsf(ref_lb[i]) + fabsf(ref_rb[i]);
        if (v > tail_b) tail_b = v;
    }
    CHECK(tail_a > 1e-5f && tail_b > 1e-5f,
          "each caller-owned DUB context produces an audible delayed tail");

    a = brk_fx_context_init(mem_a, bytes);
    b = brk_fx_context_init(mem_b, bytes);
    configure_dub_context(a, delay_a, delay_samples, 120.0f, 0.72f);
    configure_dub_context(b, delay_b, delay_samples, 174.0f, 0.58f);
    for (i = 0; i < DUB_BLOCKS; i++) {
        float in[BLOCK];
        uint32_t j;
        for (j = 0; j < BLOCK; j++)
            in[j] = (i * BLOCK + j == 3000u) ? 0.65f : 0.0f;
        brk_fx_process_ctx(a, in, 0, 0, 0, 0, alt_la + i * BLOCK, alt_ra + i * BLOCK, BLOCK, 0u);
        brk_fx_process_ctx(b, in, 0, 0, 0, 0, alt_lb + i * BLOCK, alt_rb + i * BLOCK, BLOCK, 0u);
    }
    for (i = 0; i < DUB_FRAMES; i++) {
        float d = fabsf(ref_la[i] - alt_la[i]);
        if (d > worst) worst = d;
        d = fabsf(ref_ra[i] - alt_ra[i]);
        if (d > worst) worst = d;
        d = fabsf(ref_lb[i] - alt_lb[i]);
        if (d > worst) worst = d;
        d = fabsf(ref_rb[i] - alt_rb[i]);
        if (d > worst) worst = d;
    }
    CHECK(worst < 1e-6f,
          "independent DUB tails remain sample-identical when FX contexts are interleaved");

done:
    free(delay_a);
    free(delay_b);
    free(raw_a);
    free(raw_b);
}

static void setup_fx_source_context(brk_fx_context_t *ctx,
                                      const float *fills, const float *loops, const float *shots)
{
    const uint8_t at[BRK_SRC] = {0u, 0u, 2u, 4u};
    const float wet[BRK_SRC] = {1.0f, 1.0f, 1.0f, 1.0f};
    brk_fx_sources_ctx(ctx, fills, loops, shots);
    brk_fx_route_ctx(ctx, at, wet, 0u, 0.0f, 1.0f);
}

static void render_fx_source_context(brk_fx_context_t *ctx, float *left, float *right)
{
    uint32_t i;
    for (i = 0; i < BLOCKS; i++)
        brk_fx_process_ctx(ctx, 0, 0, 0, 0, 0,
                           left + i * BLOCK, right + i * BLOCK, BLOCK, 0u);
}

static void test_fx_source_route_context_isolation(void)
{
    const size_t bytes = brk_fx_context_size();
    void *raw_a = 0, *raw_b = 0;
    void *mem_a = aligned_storage(bytes, 8u, &raw_a);
    void *mem_b = aligned_storage(bytes, 8u, &raw_b);
    brk_fx_context_t *a, *b;
    float fills_a[BLOCK], loops_a[BLOCK], shots_a[BLOCK];
    float fills_b[BLOCK], loops_b[BLOCK], shots_b[BLOCK];
    float ref_la[FRAMES], ref_ra[FRAMES], ref_lb[FRAMES], ref_rb[FRAMES];
    float alt_la[FRAMES], alt_ra[FRAMES], alt_lb[FRAMES], alt_rb[FRAMES];
    uint32_t i;
    float worst = 0.0f, peak_a = 0.0f, peak_b = 0.0f;

    CHECK(mem_a && mem_b, "source-route FX context storage allocated");
    if (!mem_a || !mem_b)
        goto done;
    a = brk_fx_context_init(mem_a, bytes);
    b = brk_fx_context_init(mem_b, bytes);
    CHECK(a && b, "source-route FX contexts initialized");
    if (!a || !b)
        goto done;

    for (i = 0; i < BLOCK; i++) {
        fills_a[i] = 0.08f;
        loops_a[i] = 0.12f;
        shots_a[i] = 0.16f;
        fills_b[i] = -0.06f;
        loops_b[i] = -0.10f;
        shots_b[i] = -0.14f;
    }
    setup_fx_source_context(a, fills_a, loops_a, shots_a);
    setup_fx_source_context(b, fills_b, loops_b, shots_b);
    render_fx_source_context(a, ref_la, ref_ra);
    render_fx_source_context(b, ref_lb, ref_rb);
    for (i = 0; i < FRAMES; i++) {
        float va = fabsf(ref_la[i]) + fabsf(ref_ra[i]);
        float vb = fabsf(ref_lb[i]) + fabsf(ref_rb[i]);
        if (va > peak_a) peak_a = va;
        if (vb > peak_b) peak_b = vb;
    }
    CHECK(peak_a > 0.05f && peak_b > 0.05f,
          "each FX context renders its own routed fill/loop/shot sources");

    a = brk_fx_context_init(mem_a, bytes);
    b = brk_fx_context_init(mem_b, bytes);
    setup_fx_source_context(a, fills_a, loops_a, shots_a);
    setup_fx_source_context(b, fills_b, loops_b, shots_b);
    for (i = 0; i < BLOCKS; i++) {
        brk_fx_process_ctx(a, 0, 0, 0, 0, 0,
                           alt_la + i * BLOCK, alt_ra + i * BLOCK, BLOCK, 0u);
        brk_fx_process_ctx(b, 0, 0, 0, 0, 0,
                           alt_lb + i * BLOCK, alt_rb + i * BLOCK, BLOCK, 0u);
    }
    for (i = 0; i < FRAMES; i++) {
        float d = fabsf(ref_la[i] - alt_la[i]);
        if (d > worst) worst = d;
        d = fabsf(ref_ra[i] - alt_ra[i]);
        if (d > worst) worst = d;
        d = fabsf(ref_lb[i] - alt_lb[i]);
        if (d > worst) worst = d;
        d = fabsf(ref_rb[i] - alt_rb[i]);
        if (d > worst) worst = d;
    }
    CHECK(worst < 1e-6f,
          "fill/loop/shot source pointers and slot routes remain isolated when interleaved");

done:
    free(raw_a);
    free(raw_b);
}

static void test_fx_dub_buffer_context_isolation(void)
{
    const size_t bytes = brk_fx_context_size();
    void *raw_a = 0, *raw_b = 0;
    void *mem_a = aligned_storage(bytes, 8u, &raw_a);
    void *mem_b = aligned_storage(bytes, 8u, &raw_b);
    brk_fx_context_t *a, *b;
    const uint32_t samples = 32768u;
    int16_t *delay_a = 0, *delay_b = 0;

    CHECK(mem_a && mem_b, "DUB-isolation FX context storage allocated");
    if (!mem_a || !mem_b)
        goto done;
    a = brk_fx_context_init(mem_a, bytes);
    b = brk_fx_context_init(mem_b, bytes);
    CHECK(a && b, "DUB-isolation FX contexts initialized");
    if (!a || !b)
        goto done;

    delay_a = (int16_t *)malloc((size_t)samples * sizeof(int16_t));
    delay_b = (int16_t *)malloc((size_t)samples * sizeof(int16_t));
    CHECK(delay_a && delay_b, "DUB-isolation delay buffers allocated");
    if (!delay_a || !delay_b)
        goto done;
    memset(delay_a, 0x31, (size_t)samples * sizeof(int16_t));
    memset(delay_b, 0x52, (size_t)samples * sizeof(int16_t));

    brk_fx_delay_buffer_ctx(a, delay_a, samples);
    CHECK(brk_fx_dub_available_ctx(a, BRK_DUB_PAD),
          "context A binds its own DUB delay pool");
    CHECK(delay_b[0] == (int16_t)0x5252,
          "binding context A does not initialize context B's delay memory");

    brk_fx_delay_buffer_ctx(b, delay_b, samples);
    CHECK(brk_fx_dub_available_ctx(b, BRK_DUB_PAD),
          "context B binds its own DUB delay pool");
    CHECK(brk_fx_dub_available_ctx(a, BRK_DUB_PAD),
          "binding context B leaves context A's DUB pool available");

    brk_fx_delay_buffer_ctx(a, 0, 0u);
    CHECK(!brk_fx_dub_available_ctx(a, BRK_DUB_PAD),
          "clearing context A releases only its DUB binding");
    CHECK(brk_fx_dub_available_ctx(b, BRK_DUB_PAD),
          "clearing context A does not affect context B's DUB binding");

done:
    free(delay_a);
    free(delay_b);
    free(raw_a);
    free(raw_b);
}

static void setup_fx_pad_audio_context(brk_fx_context_t *ctx, void *pad_memory,
                                           const brk_fxslot_t *pad)
{
    brk_fx_pad_buffer_ctx(ctx, pad_memory);
    brk_fx_set_pad_ctx(ctx, 0u, pad, 1u);
}

static void render_fx_pad_audio_context(brk_fx_context_t *ctx, const float *in,
                                        float *left, float *right)
{
    uint32_t i;
    for (i = 0; i < BLOCKS; i++)
        brk_fx_process_ctx(ctx, in, 0, 0, 0, 0,
                           left + i * BLOCK, right + i * BLOCK, BLOCK, 0u);
}

static void test_fx_pad_audio_context_isolation(void)
{
    const size_t bytes = brk_fx_context_size();
    const size_t pad_bytes = (size_t)BRK_FX_POOL_ST * BRK_PAD_ST_BYTES;
    void *raw_a = 0, *raw_b = 0;
    void *mem_a = aligned_storage(bytes, 8u, &raw_a);
    void *mem_b = aligned_storage(bytes, 8u, &raw_b);
    brk_fx_context_t *a, *b;
    uint8_t *pad_mem_a = 0, *pad_mem_b = 0;
    brk_fxslot_t pad_a, pad_b;
    float in_a[BLOCK], in_b[BLOCK];
    float ref_la[FRAMES], ref_ra[FRAMES], ref_lb[FRAMES], ref_rb[FRAMES];
    float alt_la[FRAMES], alt_ra[FRAMES], alt_lb[FRAMES], alt_rb[FRAMES];
    uint32_t i;
    float worst = 0.0f, peak_a = 0.0f, peak_b = 0.0f;

    CHECK(mem_a && mem_b, "pad-audio FX context storage allocated");
    if (!mem_a || !mem_b)
        goto done;
    a = brk_fx_context_init(mem_a, bytes);
    b = brk_fx_context_init(mem_b, bytes);
    CHECK(a && b, "pad-audio FX contexts initialized");
    if (!a || !b)
        goto done;
    pad_mem_a = (uint8_t *)malloc(pad_bytes);
    pad_mem_b = (uint8_t *)malloc(pad_bytes);
    CHECK(pad_mem_a && pad_mem_b, "pad-audio external state pools allocated");
    if (!pad_mem_a || !pad_mem_b)
        goto done;
    for (i = 0; i < BLOCK; i++) {
        in_a[i] = 0.28f * sinf(6.2831853f * (float)i / 47.0f);
        in_b[i] = (i & 1u) ? 0.22f : -0.18f;
    }
    brk_fx_slot_defaults(&pad_a, FXT_DRIVE);
    pad_a.on = 1u;
    pad_a.p[0] = 0.75f;
    pad_a.mix = 1.0f;
    brk_fx_slot_defaults(&pad_b, FXT_CRUNCH);
    pad_b.on = 1u;
    pad_b.p[0] = 0.35f;
    pad_b.p[1] = 0.55f;
    pad_b.mix = 1.0f;

    setup_fx_pad_audio_context(a, pad_mem_a, &pad_a);
    setup_fx_pad_audio_context(b, pad_mem_b, &pad_b);
    render_fx_pad_audio_context(a, in_a, ref_la, ref_ra);
    render_fx_pad_audio_context(b, in_b, ref_lb, ref_rb);
    for (i = 0; i < FRAMES; i++) {
        float va = fabsf(ref_la[i]) + fabsf(ref_ra[i]);
        float vb = fabsf(ref_lb[i]) + fabsf(ref_rb[i]);
        if (va > peak_a) peak_a = va;
        if (vb > peak_b) peak_b = vb;
    }
    CHECK(peak_a > 0.01f && peak_b > 0.01f,
          "independent DRIVE and CRUNCH pad voices produce audio");

    a = brk_fx_context_init(mem_a, bytes);
    b = brk_fx_context_init(mem_b, bytes);
    setup_fx_pad_audio_context(a, pad_mem_a, &pad_a);
    setup_fx_pad_audio_context(b, pad_mem_b, &pad_b);
    for (i = 0; i < BLOCKS; i++) {
        brk_fx_process_ctx(a, in_a, 0, 0, 0, 0, alt_la + i * BLOCK, alt_ra + i * BLOCK, BLOCK, 0u);
        brk_fx_process_ctx(b, in_b, 0, 0, 0, 0, alt_lb + i * BLOCK, alt_rb + i * BLOCK, BLOCK, 0u);
    }
    for (i = 0; i < FRAMES; i++) {
        float d = fabsf(ref_la[i] - alt_la[i]);
        if (d > worst) worst = d;
        d = fabsf(ref_ra[i] - alt_ra[i]);
        if (d > worst) worst = d;
        d = fabsf(ref_lb[i] - alt_lb[i]);
        if (d > worst) worst = d;
        d = fabsf(ref_rb[i] - alt_rb[i]);
        if (d > worst) worst = d;
    }
    CHECK(worst < 1e-6f,
          "independent FX pad DSP and external state remain isolated when interleaved");

done:
    free(pad_mem_a);
    free(pad_mem_b);
    free(raw_a);
    free(raw_b);
}

static void test_fx_pad_buffer_context_isolation(void)
{
    const size_t bytes = brk_fx_context_size();
    const size_t pool_bytes = (size_t)BRK_FX_POOL_ST * BRK_PAD_ST_BYTES;
    void *raw_a = 0, *raw_b = 0;
    void *mem_a = aligned_storage(bytes, 8u, &raw_a);
    void *mem_b = aligned_storage(bytes, 8u, &raw_b);
    brk_fx_context_t *a, *b;
    uint8_t *pad_a = 0, *pad_b = 0, *snapshot_a = 0, *snapshot_b = 0;
    brk_fxslot_t pad;
    float in[BLOCK], left[BLOCK], right[BLOCK];
    uint32_t i;

    CHECK(mem_a && mem_b, "pad-isolation FX context storage allocated");
    if (!mem_a || !mem_b)
        goto done;
    a = brk_fx_context_init(mem_a, bytes);
    b = brk_fx_context_init(mem_b, bytes);
    CHECK(a && b, "pad-isolation FX contexts initialized");
    if (!a || !b)
        goto done;

    pad_a = (uint8_t *)malloc(pool_bytes);
    pad_b = (uint8_t *)malloc(pool_bytes);
    snapshot_a = (uint8_t *)malloc(pool_bytes);
    snapshot_b = (uint8_t *)malloc(pool_bytes);
    CHECK(pad_a && pad_b && snapshot_a && snapshot_b, "external pad state pools allocated");
    if (!pad_a || !pad_b || !snapshot_a || !snapshot_b)
        goto done;
    memset(pad_a, 0, pool_bytes);
    memset(pad_b, 0x5a, pool_bytes);
    brk_fx_pad_buffer_ctx(a, pad_a);
    brk_fx_pad_buffer_ctx(b, pad_b);
    memcpy(snapshot_a, pad_a, pool_bytes);
    memcpy(snapshot_b, pad_b, pool_bytes);

    brk_fx_slot_defaults(&pad, FXT_DRIVE);
    pad.on = 1u;
    pad.mix = 1.0f;
    brk_fx_set_pad_ctx(a, 0u, &pad, 1u);
    for (i = 0; i < BLOCK; i++)
        in[i] = (i & 1u) ? 0.35f : -0.25f;
    brk_fx_process_ctx(a, in, 0, 0, 0, 0, left, right, BLOCK, 0u);
    CHECK((brk_fx_pad_busy_ctx(a) & 1u) != 0u,
          "pad activation is owned by context A");
    CHECK((brk_fx_pad_busy_ctx(b) & 1u) == 0u,
          "pad activation does not leak into context B");
    CHECK(memcmp(pad_a, snapshot_a, pool_bytes) != 0,
          "context A's pad processing updates its bound external state");
    CHECK(memcmp(pad_b, snapshot_b, pool_bytes) == 0,
          "context A's pad processing leaves context B's external state untouched");

    memcpy(snapshot_a, pad_a, pool_bytes);
    brk_fx_set_pad_ctx(b, 0u, &pad, 1u);
    brk_fx_process_ctx(b, in, 0, 0, 0, 0, left, right, BLOCK, 0u);
    CHECK((brk_fx_pad_busy_ctx(b) & 1u) != 0u,
          "pad activation is independently owned by context B");
    CHECK(memcmp(pad_a, snapshot_a, pool_bytes) == 0,
          "context B's pad processing leaves context A's external state untouched");

done:
    free(pad_a);
    free(pad_b);
    free(snapshot_a);
    free(snapshot_b);
    free(raw_a);
    free(raw_b);
}

static void test_paired_playback_fx_contexts(void)
{
    const size_t play_bytes = brk_engine_context_size();
    const size_t play_align = brk_engine_context_alignment();
    const size_t fx_bytes = brk_fx_context_size();
    void *raw_pa = 0, *raw_pb = 0, *raw_fa = 0, *raw_fb = 0;
    void *mem_pa = aligned_storage(play_bytes, play_align, &raw_pa);
    void *mem_pb = aligned_storage(play_bytes, play_align, &raw_pb);
    void *mem_fa = aligned_storage(fx_bytes, 8u, &raw_fa);
    void *mem_fb = aligned_storage(fx_bytes, 8u, &raw_fb);
    brk_engine_context_t *pa, *pb;
    brk_fx_context_t *fa, *fb;
    brk_break_t break_a, break_b;
    int16_t *pcm_a = 0, *pcm_b = 0;
    uint32_t len_a = brk_synth_style_len(0u, RATE);
    uint32_t len_b = brk_synth_style_len(4u, RATE);
    float dry_a[BLOCK], dry_b[BLOCK];
    float echo_a[BLOCK], echo_b[BLOCK], verb_a[BLOCK], verb_b[BLOCK];
    float ref_la[FRAMES], ref_ra[FRAMES], ref_lb[FRAMES], ref_rb[FRAMES];
    float alt_la[FRAMES], alt_ra[FRAMES], alt_lb[FRAMES], alt_rb[FRAMES];
    brk_fx_t fx_settings;
    uint32_t i;
    float worst = 0.0f;

    CHECK(mem_pa && mem_pb && mem_fa && mem_fb, "paired playback/FX context storage allocated");
    if (!mem_pa || !mem_pb || !mem_fa || !mem_fb)
        goto done;
    pa = brk_engine_context_init(mem_pa, play_bytes);
    pb = brk_engine_context_init(mem_pb, play_bytes);
    fa = brk_fx_context_init(mem_fa, fx_bytes);
    fb = brk_fx_context_init(mem_fb, fx_bytes);
    CHECK(pa && pb && fa && fb, "two playback contexts and two FX contexts initialized");
    if (!pa || !pb || !fa || !fb)
        goto done;
    brk_fx_tempo_ctx(fa, 120.0f);
    brk_fx_tempo_ctx(fb, 174.0f);

    pcm_a = (int16_t *)malloc((size_t)len_a * sizeof(int16_t));
    pcm_b = (int16_t *)malloc((size_t)len_b * sizeof(int16_t));
    CHECK(pcm_a && pcm_b, "paired-context break fixtures allocated");
    if (!pcm_a || !pcm_b)
        goto done;
    brk_synth_style(pcm_a, RATE, 0u, &break_a);
    brk_synth_style(pcm_b, RATE, 4u, &break_b);
    configure(pa, &break_a, 120.0f, 0.0f, 0x1234u);
    configure(pb, &break_b, 174.0f, 5.0f, 0x9876u);
    brk_sends_ctx(pa, echo_a, verb_a);
    brk_sends_ctx(pb, echo_b, verb_b);

    brk_fx_defaults(&fx_settings);
    brk_fx_slot_defaults(&fx_settings.slot[0], FXT_DRIVE);
    fx_settings.slot[0].on = 1u;
    fx_settings.slot[0].p[0] = 1.0f;
    fx_settings.slot[0].mix = 1.0f;
    brk_fx_set_ctx(fa, &fx_settings);
    brk_fx_defaults(&fx_settings);
    brk_fx_slot_defaults(&fx_settings.slot[0], FXT_CRUNCH);
    fx_settings.slot[0].on = 1u;
    fx_settings.slot[0].p[0] = 0.8f;
    fx_settings.slot[0].p[1] = 0.7f;
    fx_settings.slot[0].mix = 1.0f;
    brk_fx_set_ctx(fb, &fx_settings);

    /* Isolated references: render the complete playback -> FX chain for A, then B. */
    for (i = 0; i < BLOCKS; i++)
        paired_render_block(pa, fa, dry_a, echo_a, verb_a,
                            ref_la + i * BLOCK, ref_ra + i * BLOCK);
    for (i = 0; i < BLOCKS; i++)
        paired_render_block(pb, fb, dry_b, echo_b, verb_b,
                            ref_lb + i * BLOCK, ref_rb + i * BLOCK);

    /* Reinitialize all four contexts and interleave their blocks. */
    pa = brk_engine_context_init(mem_pa, play_bytes);
    pb = brk_engine_context_init(mem_pb, play_bytes);
    fa = brk_fx_context_init(mem_fa, fx_bytes);
    fb = brk_fx_context_init(mem_fb, fx_bytes);
    brk_fx_tempo_ctx(fa, 120.0f);
    brk_fx_tempo_ctx(fb, 174.0f);
    configure(pa, &break_a, 120.0f, 0.0f, 0x1234u);
    configure(pb, &break_b, 174.0f, 5.0f, 0x9876u);
    brk_sends_ctx(pa, echo_a, verb_a);
    brk_sends_ctx(pb, echo_b, verb_b);
    brk_fx_defaults(&fx_settings);
    brk_fx_slot_defaults(&fx_settings.slot[0], FXT_DRIVE);
    fx_settings.slot[0].on = 1u;
    fx_settings.slot[0].p[0] = 1.0f;
    fx_settings.slot[0].mix = 1.0f;
    brk_fx_set_ctx(fa, &fx_settings);
    brk_fx_defaults(&fx_settings);
    brk_fx_slot_defaults(&fx_settings.slot[0], FXT_CRUNCH);
    fx_settings.slot[0].on = 1u;
    fx_settings.slot[0].p[0] = 0.8f;
    fx_settings.slot[0].p[1] = 0.7f;
    fx_settings.slot[0].mix = 1.0f;
    brk_fx_set_ctx(fb, &fx_settings);

    for (i = 0; i < BLOCKS; i++) {
        paired_render_block(pa, fa, dry_a, echo_a, verb_a,
                            alt_la + i * BLOCK, alt_ra + i * BLOCK);
        paired_render_block(pb, fb, dry_b, echo_b, verb_b,
                            alt_lb + i * BLOCK, alt_rb + i * BLOCK);
    }
    for (i = 0; i < FRAMES; i++) {
        float d = fabsf(ref_la[i] - alt_la[i]);
        if (d > worst) worst = d;
        d = fabsf(ref_ra[i] - alt_ra[i]);
        if (d > worst) worst = d;
        d = fabsf(ref_lb[i] - alt_lb[i]);
        if (d > worst) worst = d;
        d = fabsf(ref_rb[i] - alt_rb[i]);
        if (d > worst) worst = d;
    }
    CHECK(worst < 1e-6f, "paired playback+FX contexts remain isolated when interleaved");

done:
    free(pcm_a);
    free(pcm_b);
    free(raw_pa);
    free(raw_pb);
    free(raw_fa);
    free(raw_fb);
}

static void setup_layer_context(brk_engine_context_t *ctx, const brk_break_t *b,
                                  const uint8_t *adpcm, uint32_t seed,
                                  float tempo, float pitch)
{
    configure(ctx, b, tempo, pitch, seed);
    brk_overlay_on_ctx(ctx, 1);
    brk_ly_voices_ctx(ctx, 1u, 0u);
    brk_ly_gain_ctx(ctx, 1.0f, 1.0f);
    brk_ly_loop_ctx(ctx, 0u, adpcm, 2048u, 1u);
    brk_ly_loop_cfg_ctx(ctx, 0u, BRK_LY_LCFG(100u, 0, 0u, 16u, LYQ_NOW, 0u));
    brk_ly_want_ctx(ctx, 0u, 1, LYQ_NOW);
}

static void render_layer_block(brk_engine_context_t *ctx, float *dry,
                               float *overlay, float *shots)
{
    brk_overlay_out_ctx(ctx, overlay);
    brk_shots_out_ctx(ctx, shots);
    brk_engine_context_render(ctx, dry, BLOCK);
}

static void test_layer_context_isolation(void)
{
    const size_t bytes = brk_engine_context_size();
    const size_t alignment = brk_engine_context_alignment();
    void *raw_a = 0, *raw_b = 0;
    void *mem_a = aligned_storage(bytes, alignment, &raw_a);
    void *mem_b = aligned_storage(bytes, alignment, &raw_b);
    brk_engine_context_t *a, *b;
    brk_break_t break_a, break_b;
    int16_t *pcm_a = 0, *pcm_b = 0;
    uint8_t adpcm_a[1024], adpcm_b[1024];
    float dry_a[BLOCK], dry_b[BLOCK], overlay_a[BLOCK], overlay_b[BLOCK];
    float shots_a[BLOCK], shots_b[BLOCK];
    float ref_a[FRAMES], ref_b[FRAMES], alt_a[FRAMES], alt_b[FRAMES];
    float ref_shot_a[FRAMES], ref_shot_b[FRAMES], alt_shot_a[FRAMES], alt_shot_b[FRAMES];
    uint32_t len_a = brk_synth_style_len(0u, RATE);
    uint32_t len_b = brk_synth_style_len(4u, RATE);
    uint32_t i;
    float worst = 0.0f;
    brk_ly_status_t status_a, status_b;

    memset(adpcm_a, 0x77, sizeof(adpcm_a));
    memset(adpcm_b, 0x88, sizeof(adpcm_b));
    CHECK(mem_a && mem_b, "layer-isolation playback storage allocated");
    if (!mem_a || !mem_b)
        goto done;
    a = brk_engine_context_init(mem_a, bytes);
    b = brk_engine_context_init(mem_b, bytes);
    CHECK(a && b, "layer-isolation playback contexts initialized");
    if (!a || !b)
        goto done;
    pcm_a = (int16_t *)malloc((size_t)len_a * sizeof(int16_t));
    pcm_b = (int16_t *)malloc((size_t)len_b * sizeof(int16_t));
    CHECK(pcm_a && pcm_b, "layer-isolation break fixtures allocated");
    if (!pcm_a || !pcm_b)
        goto done;
    brk_synth_style(pcm_a, RATE, 0u, &break_a);
    brk_synth_style(pcm_b, RATE, 4u, &break_b);

    setup_layer_context(a, &break_a, adpcm_a, 0x1234u, 120.0f, 0.0f);
    setup_layer_context(b, &break_b, adpcm_b, 0x9876u, 174.0f, 5.0f);
    brk_ly_shot_ctx(a, 0u, adpcm_a, 2048u, BRK_SR, 0u);
    brk_ly_shot_cfg_ctx(a, 0u, BRK_LY_SCFG(100u, 0, 0u, SHM_ONE, 0u, SHQ_NOW, 0u));
    brk_ly_hit_ctx(a, 0u, 1);
    brk_ly_hit_ctx(a, 0u, 0);
    for (i = 0; i < BLOCKS; i++) {
        render_layer_block(a, dry_a, overlay_a, shots_a);
        memcpy(ref_a + i * BLOCK, overlay_a, sizeof(overlay_a));
        memcpy(ref_shot_a + i * BLOCK, shots_a, sizeof(shots_a));
        render_layer_block(b, dry_b, overlay_b, shots_b);
        memcpy(ref_b + i * BLOCK, overlay_b, sizeof(overlay_b));
        memcpy(ref_shot_b + i * BLOCK, shots_b, sizeof(shots_b));
        if (i == 0u) {
            brk_ly_status_ctx(a, &status_a);
            brk_ly_status_ctx(b, &status_b);
            CHECK(status_a.shots & 1u, "shot trigger stays with its playback context");
            CHECK(status_b.shots == 0u, "another context receives no shot trigger");
        }
    }
    brk_ly_status_ctx(a, &status_a);
    brk_ly_status_ctx(b, &status_b);
    CHECK((status_a.on & 1u) && (status_b.on & 1u), "each context starts its own layer loop");
    CHECK(peak(ref_shot_a) > 0.01f && peak(ref_shot_b) < 1e-6f,
          "only the context receiving the shot trigger produces shot output");

    a = brk_engine_context_init(mem_a, bytes);
    b = brk_engine_context_init(mem_b, bytes);
    setup_layer_context(a, &break_a, adpcm_a, 0x1234u, 120.0f, 0.0f);
    setup_layer_context(b, &break_b, adpcm_b, 0x9876u, 174.0f, 5.0f);
    brk_ly_shot_ctx(a, 0u, adpcm_a, 2048u, BRK_SR, 0u);
    brk_ly_shot_cfg_ctx(a, 0u, BRK_LY_SCFG(100u, 0, 0u, SHM_ONE, 0u, SHQ_NOW, 0u));
    brk_ly_hit_ctx(a, 0u, 1);
    brk_ly_hit_ctx(a, 0u, 0);
    for (i = 0; i < BLOCKS; i++) {
        render_layer_block(a, dry_a, overlay_a, shots_a);
        memcpy(alt_a + i * BLOCK, overlay_a, sizeof(overlay_a));
        memcpy(alt_shot_a + i * BLOCK, shots_a, sizeof(shots_a));
        render_layer_block(b, dry_b, overlay_b, shots_b);
        memcpy(alt_b + i * BLOCK, overlay_b, sizeof(overlay_b));
        memcpy(alt_shot_b + i * BLOCK, shots_b, sizeof(shots_b));
    }
    for (i = 0; i < FRAMES; i++) {
        float d = fabsf(ref_a[i] - alt_a[i]);
        if (d > worst) worst = d;
        d = fabsf(ref_b[i] - alt_b[i]);
        if (d > worst) worst = d;
        d = fabsf(ref_shot_a[i] - alt_shot_a[i]);
        if (d > worst) worst = d;
        d = fabsf(ref_shot_b[i] - alt_shot_b[i]);
        if (d > worst) worst = d;
    }
    CHECK(worst < 1e-6f, "layer loops and shots remain isolated under interleaved context rendering");

done:
    free(pcm_a);
    free(pcm_b);
    free(raw_a);
    free(raw_b);
}

int main(void)
{
    const size_t bytes = brk_engine_context_size();
    const size_t alignment = brk_engine_context_alignment();
    void *raw_a = 0, *raw_b = 0;
    void *mem_a, *mem_b;
    brk_engine_context_t *a, *b;
    brk_break_t break_a, break_b;
    int16_t *pcm_a = 0, *pcm_b = 0;
    uint32_t len_a = brk_synth_style_len(0u, RATE);
    uint32_t len_b = brk_synth_style_len(4u, RATE);
    float ref_a[FRAMES], ref_b[FRAMES], alt_a[FRAMES], alt_b[FRAMES];
    uint32_t i;
    float worst_a = 0.0f, worst_b = 0.0f;

    CHECK(bytes > 0u && alignment > 0u, "context size and alignment are nonzero");
    if (!bytes || !alignment)
        return 1;

    mem_a = aligned_storage(bytes, alignment, &raw_a);
    mem_b = aligned_storage(bytes, alignment, &raw_b);
    CHECK(mem_a && mem_b, "aligned context storage allocated");
    if (!mem_a || !mem_b)
        goto done;

    CHECK(brk_engine_context_init(mem_a, bytes - 1u) == 0, "undersized context rejected");
    if (alignment > 1u)
        CHECK(brk_engine_context_init((uint8_t *)mem_a + 1u, bytes) == 0, "misaligned context rejected");

    a = brk_engine_context_init(mem_a, bytes);
    b = brk_engine_context_init(mem_b, bytes);
    CHECK(a == mem_a && b == mem_b, "caller-owned contexts initialized");

    pcm_a = (int16_t *)malloc((size_t)len_a * sizeof(int16_t));
    pcm_b = (int16_t *)malloc((size_t)len_b * sizeof(int16_t));
    CHECK(pcm_a && pcm_b, "break fixture memory allocated");
    if (!pcm_a || !pcm_b)
        goto done;

    brk_synth_style(pcm_a, RATE, 0u, &break_a);
    brk_synth_style(pcm_b, RATE, 4u, &break_b);

    configure(a, &break_a, 120.0f, 0.0f, 0x1234u);
    configure(b, &break_b, 174.0f, 5.0f, 0x9876u);
    CHECK(brk_step_len_samples_ctx(a) != brk_step_len_samples_ctx(b),
          "step-length query reads the supplied context");

    render_all(a, ref_a);
    render_all(b, ref_b);
    CHECK(peak(ref_a) > 0.01f && peak(ref_b) > 0.01f, "both independent contexts render audio");

    /* Recreate both contexts, then interleave every block. Results must match isolated rendering. */
    a = brk_engine_context_init(mem_a, bytes);
    b = brk_engine_context_init(mem_b, bytes);
    configure(a, &break_a, 120.0f, 0.0f, 0x1234u);
    configure(b, &break_b, 174.0f, 5.0f, 0x9876u);
    for (i = 0; i < BLOCKS; i++) {
        brk_engine_context_render(a, alt_a + i * BLOCK, BLOCK);
        brk_engine_context_render(b, alt_b + i * BLOCK, BLOCK);
    }
    for (i = 0; i < FRAMES; i++) {
        float da = fabsf(ref_a[i] - alt_a[i]);
        float db = fabsf(ref_b[i] - alt_b[i]);
        if (da > worst_a) worst_a = da;
        if (db > worst_b) worst_b = db;
    }
    CHECK(worst_a < 1e-6f, "context A is unchanged by interleaved context B");
    CHECK(worst_b < 1e-6f, "context B is unchanged by interleaved context A");

    brk_engine_context_reset(a);
    configure(a, &break_a, 120.0f, 0.0f, 0x1234u);
    brk_engine_context_render(a, alt_a, BLOCK);
    CHECK(peak(alt_a) > 0.01f, "reset context remains renderable with its own voice pointers");

done:
    free(pcm_a);
    free(pcm_b);
    free(raw_a);
    free(raw_b);
    test_fresh_context_defaults();
    test_role_context_isolation();
    test_paired_playback_fx_contexts();
    test_layer_context_isolation();
    test_fx_dub_buffer_context_isolation();
    test_fx_dub_audio_context_isolation();
    test_fx_source_route_context_isolation();
    test_fx_pad_buffer_context_isolation();
    test_fx_pad_audio_context_isolation();
    if (failures)
        fprintf(stderr, "%d context test(s) failed\\n", failures);
    else
        puts("caller-owned playback contexts: independent interleaving and role isolation passed");
    return failures ? 1 : 0;
}
