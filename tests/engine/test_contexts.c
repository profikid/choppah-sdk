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
    test_role_context_isolation();
    if (failures)
        fprintf(stderr, "%d context test(s) failed\\n", failures);
    else
        puts("caller-owned playback contexts: independent interleaving and role isolation passed");
    return failures ? 1 : 0;
}
