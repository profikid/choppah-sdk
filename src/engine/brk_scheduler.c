/* SPDX-License-Identifier: MPL-2.0 */
/* Step-boundary transport state: no voice triggering or event consumption lives here. */
#include "choppah/engine/brk.h"
#include "choppah/engine/brk_math.h"
#include "internal/brk_internal.h"

static uint32_t scheduler_loop_steps(const brk_break_t *b)
{
    uint32_t n = (b ? b->bars : 1u) * BRK_STEPS_PER_BAR;
    return n < 1u ? 1u : n > BRK_MAX_STEPS ? BRK_MAX_STEPS : n;
}

void brk_scheduler_begin_step(brk_engine_context_t *ctx, const brk_break_t *b)
{
    uint32_t n = scheduler_loop_steps(b), half_steps = n / 2u;

    if (ctx->scheduler.step < 0)
        ctx->split.phrase_bar = 0u;
    ctx->scheduler.step = (int32_t)(((uint32_t)(ctx->scheduler.step + 1)) % n);

    if (half_steps && !((uint32_t)ctx->scheduler.step % half_steps)) {
        uint32_t phrase = ctx->control.phrase, phrase_length = phrase >> 16;
        ctx->split.active_half = b && b->split ? ctx->control.half_request : -1;
        if (b && b->split && ctx->split.active_half < 0 && phrase_length)
            ctx->split.active_half = (int)((phrase >> (ctx->split.phrase_bar % phrase_length)) & 1u);
        ctx->split.phrase_bar++;
        if (ctx->split.active_half >= 0 &&
            (uint32_t)ctx->scheduler.step / half_steps != (uint32_t)ctx->split.active_half)
            ctx->scheduler.step = (int32_t)((uint32_t)ctx->split.active_half * half_steps);
    }

    if (ctx->scheduler.step == (ctx->split.active_half > 0 ? (int32_t)half_steps : 0))
        ctx->scheduler.bar++;

    ctx->timing.step_age = 0.0f;
    ctx->repeat.ratchet_count = 0u;
    ctx->repeat.step_pitch = 0.0f;
    if (ctx->control.padset.gate_div != 0u || !(ctx->scheduler.step & 1))
        ctx->repeat.gate_pos = 0.0f;
}

/* Resolve the ordinary pattern event without touching voices. Special pad and drum-lane
 * precedence stays in brk.c; this function owns probability, slice choice, folding and ratchet state. */
int32_t brk_scheduler_pattern_hit(brk_engine_context_t *ctx, const brk_break_t *b,
                                  const brk_step_t *step, int *reverse)
{
    int32_t follow, slice;

    if (!step->on)
        return -1;
    if (step->prob < 100u &&
        brk_randf(&ctx->scheduler.rng) * 100.0f >= (float)step->prob)
        return -1;

    follow = brk_follow_slice(b, (uint32_t)ctx->scheduler.step);
    if (step->slice >= 0)
        slice = step->slice;
    else if (follow >= 0)
        slice = brk_generate_slice(ctx, b, follow);
    else
        return -1;

    slice = brk_fold_slice(ctx, b, slice);
    if (step->flags & STEP_REVERSE)
        *reverse ^= 1;
    ctx->repeat.step_pitch = (float)step->pitch;

    if (step->ratchet > 1u) {
        ctx->repeat.ratchet_count = step->ratchet - 1u;
        ctx->repeat.ratchet_len = (float)ctx->repeat.step_length / (float)step->ratchet;
        ctx->repeat.ratchet_left = ctx->repeat.ratchet_len;
        ctx->repeat.ratchet_slice = slice;
        ctx->repeat.ratchet_reverse = *reverse;
        ctx->repeat.ratchet_pitch = ctx->repeat.step_pitch;
    }
    return slice;
}
