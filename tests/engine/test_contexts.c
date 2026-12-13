/* SPDX-License-Identifier: MPL-2.0 */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include "choppah/engine/brk_context.h"
#include "brk_synth.h"

#define RATE 22050u
#define BLOCK 256u
#define BLOCKS 32u
#define FRAMES (BLOCK * BLOCKS)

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

int main(void)
{
    const size_t bytes = brk_engine_context_size();
    const size_t alignment = brk_engine_context_alignment();
    void *raw_a = 0, *raw_b = 0;
    void *mem_a, *mem_b;
    brk_engine_context_t *a, *b;
    brk_break_t break_a, break_b;
    int16_t *pcm_a = 0, *pcm_b = 0;
    uint32_t len_a = brk_synth_len(RATE, 120.0f, 1u);
    uint32_t len_b = brk_synth_len(RATE, 174.0f, 1u);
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

    pcm_a = (int16_t *)malloc(((size_t)len_a + 1u) * sizeof(int16_t));
    pcm_b = (int16_t *)malloc(((size_t)len_b + 1u) * sizeof(int16_t));
    CHECK(pcm_a && pcm_b, "break fixture memory allocated");
    if (!pcm_a || !pcm_b)
        goto done;

    brk_synth_break(pcm_a, RATE, 120.0f, 1u, &break_a);
    brk_synth_break(pcm_b, RATE, 174.0f, 1u, &break_b);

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
    if (failures)
        fprintf(stderr, "%d context test(s) failed\\n", failures);
    else
        puts("caller-owned playback contexts: independent interleaving passed");
    return failures ? 1 : 0;
}
