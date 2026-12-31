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
    if (!ctx->slow.on)                   /* (STRETCH's steps have theirs) */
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

    if (step->ratchet > 1u && ctx->control.gate > 0.0f) {   /* (nothing to repeat in a silent break) */
        ctx->repeat.ratchet_count = step->ratchet - 1u;
        ctx->repeat.ratchet_len = (float)ctx->repeat.step_length / (float)step->ratchet;
        ctx->repeat.ratchet_left = ctx->repeat.ratchet_len;
        ctx->repeat.ratchet_slice = slice;
        ctx->repeat.ratchet_reverse = *reverse;
        ctx->repeat.ratchet_pitch = ctx->repeat.step_pitch;
    }
    return slice;
}


/* the loop's slice at scheduler.step, whoever picks it: the drum lanes (at: the bar's place), RANDOM, the pattern and
 * the generator */
static void sound_step(brk_engine_context_t *ctx, const brk_break_t *b, uint32_t at)
{
    const brk_step_t *p = &ctx->control.pattern[ctx->scheduler.step];
    int32_t s;
    int rev = (ctx->scheduler.pads_now >> PAD_REVERSE) & 1u;
    if (brk_voice_rings(ctx)) {          /* a silent break: the hit played over it keeps the voice, and its pitch */
        if (ctx->repeat.roll_arm)
            brk_voice_roll_begin(ctx, b);
        return;
    }
    if ((s = brk_pad_drum_slice(ctx, b, at & 15u)) >= 0) {   /* the pattern's drum lanes: their slice in the loop's place */
        ctx->repeat.step_pitch = 0.0f;
    } else if (((ctx->scheduler.pads_now >> PAD_RANDOM) & 1u) && brk_randf(&ctx->scheduler.rng) < ctx->control.padset.rnd_amount) {
        s = brk_modifier_random_roll(ctx, b, &rev);           /* a random slice (by the MODE), a random pitch for it */
    } else {
        s = brk_scheduler_pattern_hit(ctx, b, p, &rev);
        if (s < 0)
            return;
    }
    ctx->voice.lanes[0].pitch = 0.0f;                    /* the loop's own sound now, not a key's */
    {
        float keep = ctx->repeat.step_pitch;         /* (brk_voice_trigger leaves it; the random ctx->scheduler.step set its own) */
        brk_voice_trigger(ctx, b, s, rev);
        ctx->repeat.step_pitch = keep;
    }
    if (ctx->repeat.roll_arm)
        brk_voice_roll_begin(ctx, b);
}

/* STRETCH's next step: the loop's, a half latched staying in it, as the transport's go; sounding as any step does */
void brk_scheduler_slow_step(brk_engine_context_t *ctx, const brk_break_t *b, float sl, float sw)
{
    uint32_t n = scheduler_loop_steps(b), half = n / 2u, total = ctx->event.steps_total, bar = ctx->scheduler.bar;
    int32_t v = (int32_t)(((uint32_t)(ctx->slow.step + 1)) % n), step = ctx->scheduler.step;
    if (half && !((uint32_t)v % half) && ctx->split.active_half >= 0 && (uint32_t)v / half != (uint32_t)ctx->split.active_half)
        v = (int32_t)((uint32_t)ctx->split.active_half * half);
    ctx->slow.step = v;
    if (v == (ctx->split.active_half > 0 ? (int32_t)half : 0))
        ctx->slow.bar++;
    ctx->slow.left += 2.0f * sl * ((v & 1) ? 1.0f - sw : sw);
    ctx->repeat.ratchet_count = 0u;
    if (brk_voice_suppressed(ctx) || ctx->voice.lanes[0].slice >= 0)
        return;                          /* (a roll, the tape or a key has the voice) */
    ctx->scheduler.step = v;
    ctx->scheduler.bar = ctx->slow.bar;
    ctx->event.steps_total = (uint32_t)v;
    ctx->slow.now = 1u;
    sound_step(ctx, b, (uint32_t)v);
    ctx->slow.now = 0u;
    ctx->scheduler.step = step;
    ctx->scheduler.bar = bar;
    ctx->event.steps_total = total;
    ctx->repeat.ratchet_len *= ctx->slow.x;
    ctx->repeat.ratchet_left *= ctx->slow.x;
}

void brk_scheduler_on_step(brk_engine_context_t *ctx, const brk_break_t *b)
{
    brk_scheduler_begin_step(ctx, b);
    if (ctx->voice.lanes[1].pending != BRK_NO_SLICE && ctx->voice.lanes[1].pending_wait < 0.0f && ctx->event.steps_total >= ctx->voice.lanes[1].pending_at)
        brk_voice_key_snapped(ctx, &ctx->voice.lanes[1], b);              /* the layer's snap point (the pads leave it alone) */
    if ((ctx->dbl.arm || ctx->dbl.on) && DBL_HELD(ctx) && brk_pad_double_free(ctx)) {   /* DOUBLE: R hits a ctx->scheduler.step */
        uint32_t r = brk_dbl_hits(ctx);
        ctx->dbl.arm = 0u;
        ctx->dbl.on = 1u;
        ctx->dbl.virtual_step = (uint32_t)ctx->scheduler.step * r;
        ctx->dbl.remaining = r - 1u;
        ctx->dbl.hit_length = (float)ctx->repeat.step_length / (float)r;
        ctx->dbl.hit_left = ctx->dbl.hit_length;
        ctx->repeat.ratchet_count = 0u;
        brk_pad_double_hit(ctx, b);
        return;
    }
    ctx->dbl.remaining = 0u;
    if (((ctx->scheduler.pads_now >> PAD_GLITCH) & 1u) && !(ctx->control.glitch_config & BRK_GLT_MODE_CHROMATIC) && brk_modifier_glitch_free(ctx)) { /* GLITCH: a part on the grid */
        uint32_t w = ctx->control.glitch_config, gs = 1u << ((w & 255u) % BRK_GLT_GRIDS);
        if (!(ctx->event.steps_total % gs))
            brk_modifier_glitch_start(ctx, b, w, gs);
        if (ctx->glitch.on && ctx->glitch.kind != GK_CLEAN && ctx->glitch.kind != GK_CRUSH)
            return;                      /* the part owns the voice */
    } else
        ctx->glitch.on = 0u;
    if (brk_voice_suppressed(ctx))
        return;
    if (ctx->voice.lanes[0].pending != BRK_NO_SLICE && ctx->voice.lanes[0].pending_wait < 0.0f && ctx->event.steps_total >= ctx->voice.lanes[0].pending_at) {   /* the snap */
        brk_voice_key_snapped(ctx, &ctx->voice.lanes[0], b);
        if (ctx->repeat.roll_arm)
            brk_voice_roll_begin(ctx, b);
        return;
    }
    if (ctx->voice.lanes[0].slice >= 0) {                /* a key looping owns the voice: the sequencer counts on, quiet */
        if (ctx->repeat.roll_arm)
            brk_voice_roll_begin(ctx, b);
        return;
    }
    if (ctx->slow.on) {                  /* STRETCH (held, or on its way back): the loop goes by its own steps (brk_scheduler_slow_step) */
        if (ctx->repeat.roll_arm)
            brk_voice_roll_begin(ctx, b);
        return;
    }
    sound_step(ctx, b, ctx->event.steps_total);
}
