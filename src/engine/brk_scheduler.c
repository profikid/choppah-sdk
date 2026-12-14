/* SPDX-License-Identifier: MPL-2.0 */
/* Step-boundary transport state: no voice triggering or event consumption lives here. */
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
