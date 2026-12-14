/* SPDX-License-Identifier: MPL-2.0 */
/* Slice selection and procedural generation for the playback sequencer. */
#include "choppah/engine/brk.h"
#include "choppah/engine/brk_math.h"
#include "internal/brk_internal.h"

/* The half in force keeps the loop's own slices in it: one of the other half folds over. */
int32_t brk_fold_slice(brk_engine_context_t *ctx, const brk_break_t *b, int32_t s)
{
    uint32_t lo = ctx->split.active_half ? b->split : 0u, hi = ctx->split.active_half ? b->nslices : b->split;
    if (ctx->split.active_half < 0 || s < 0 || hi <= lo || b->split >= b->nslices)
        return s;
    return (uint32_t)s >= lo && (uint32_t)s < hi ? s : (int32_t)(lo + (uint32_t)s % (hi - lo));
}

/* The slice the loop itself plays at step i, or -1 when no slice starts there. */
int32_t brk_follow_slice(const brk_break_t *b, uint32_t i)
{
    uint32_t steps = b->bars * BRK_STEPS_PER_BAR, p = i % steps;
    int32_t f = (int32_t)(p * b->nslices / steps);
    int32_t prev = p ? (int32_t)((p - 1u) * b->nslices / steps) : -1;
    return f != prev ? f : -1;
}

/* Procedural generator: f is the loop's own slice at this step. */
int32_t brk_generate_slice(brk_engine_context_t *ctx, const brk_break_t *b, int32_t f)
{
    brk_gen_t g = ctx->control.generator;
    float cx = g.complexity;
    uint32_t in_bar = (uint32_t)ctx->scheduler.step % BRK_STEPS_PER_BAR;
    if (g.phrase_bars && ctx->scheduler.bar % g.phrase_bars == g.phrase_bars - 1u)
        cx += g.fill * (1.0f - cx);
    if (cx <= 0.0f)
        return f;
    if ((in_bar == 0u || in_bar == 8u || in_bar == 4u || in_bar == 12u) && brk_randf(&ctx->scheduler.rng) < g.anchor)
        return f;
    if (brk_randf(&ctx->scheduler.rng) >= cx)
        return f;
    if (ctx->scheduler.last_slice >= 0 && brk_randf(&ctx->scheduler.rng) < g.roll) {
        float r = brk_randf(&ctx->scheduler.rng);
        int32_t s = r < 0.5f ? ctx->scheduler.last_slice : ctx->scheduler.last_slice + (r < 0.75f ? -1 : 1);
        return s < 0 ? 0 : (uint32_t)s >= b->nslices ? (int32_t)b->nslices - 1 : s;
    }
    return (int32_t)(brk_rand(&ctx->scheduler.rng) % b->nslices);
}
