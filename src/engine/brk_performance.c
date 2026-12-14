/* SPDX-License-Identifier: MPL-2.0 */
/* Grid-step orchestration and black-key transition state. */
#include "choppah/engine/brk.h"
#include "choppah/engine/brk_context.h"
#include "choppah/engine/brk_math.h"
#include "internal/brk_internal.h"

const float BRK_ROLL_STEPS[BRK_ROLL_DIVS] = {4.0f, 2.0f, 1.0f, 0.5f, 0.25f, 4.0f / 3.0f, 2.0f / 3.0f, 1.0f / 3.0f,
                                             3.0f, 6.0f, 8.0f, 8.0f / 3.0f};

void brk_on_step(brk_engine_context_t *ctx, const brk_break_t *b)
{
    const brk_step_t *p;
    int32_t s = BRK_NO_SLICE;
    int rev = (ctx->scheduler.pads_now >> PAD_REVERSE) & 1u;
    brk_scheduler_begin_step(ctx, b);
    if (ctx->voice.lanes[1].pending != BRK_NO_SLICE && ctx->voice.lanes[1].pending_wait < 0.0f && ctx->event.steps_total >= ctx->voice.lanes[1].pending_at)
        brk_voice_key_snapped(ctx, &ctx->voice.lanes[1], b);              /* the layer's snap point (the pads leave it alone) */
    if ((ctx->dbl.arm || ctx->dbl.on) && DBL_HELD(ctx) && brk_pad_double_free(ctx)) {   /* DOUBLE: R hits a ctx->scheduler.step */
        uint32_t r = 2u + ctx->control.padset.dbl_rate % BRK_DBL_RATES;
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
    p = &ctx->control.pattern[ctx->scheduler.step];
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
    if ((s = brk_pad_drum_slice(ctx, b, ctx->event.steps_total & 15u)) >= 0) {   /* the pattern's drum lanes: their slice in the loop's place */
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

/* pads pressed and let go since the last render */
void brk_pads_changed(brk_engine_context_t *ctx, const brk_break_t *b, uint32_t now, float sl)
{
    uint32_t on = now & ~ctx->scheduler.pads_now, off = ctx->scheduler.pads_now & ~now;
    voice_t *c = &ctx->voice.voices[ctx->voice.current];
    uint32_t rolls = now & (1u << PAD_ROLL8 | 1u << PAD_ROLL16 | 1u << PAD_ROLL32), k;
    ctx->scheduler.pads_now = now;
    for (k = 0; k < 3u; k++)             /* the roll pad pressed last sets the rate */
        if ((on >> k) & 1u)
            ctx->repeat.roll_pad = (int32_t)k;
    if (ctx->repeat.roll_pad < 0 || !((rolls >> ctx->repeat.roll_pad) & 1u))
        for (ctx->repeat.roll_pad = -1, k = 0; k < 3u; k++)
            if ((rolls >> k) & 1u)
                ctx->repeat.roll_pad = (int32_t)k;
    if (rolls) {
        ctx->repeat.roll_len = BRK_ROLL_STEPS[ctx->control.padset.roll_div[ctx->repeat.roll_pad] % BRK_ROLL_DIVS] * sl;
        if (ctx->repeat.roll_slice < 0 && !ctx->repeat.roll_arm) {
            if (ctx->control.playing)
                ctx->repeat.roll_arm = 1u;           /* on the grid: from the next ctx->scheduler.step */
            else if (c->active) {        /* free play: from the slice's start, now */
                brk_voice_roll_begin(ctx, b);
                ctx->repeat.roll_left = 0.0f;
            }
        }
    } else {
        ctx->repeat.roll_slice = -1;
        ctx->repeat.roll_arm = 0u;
    }
    if (on & 1u << PAD_REVERSE && c->active) {   /* reverse flips the voice playing now */
        c->dir = -1.0f;
        c->lo = (float)b->slice[c->slice];
    }
    if (off & 1u << PAD_REVERSE && c->active) {
        c->dir = 1.0f;
        c->hi = (float)b->len;
    }
    if (on & 1u << PAD_HALF) {           /* HALF SPEED: HALF, or DOUBLE on the grid from the next ctx->scheduler.step (stopped: SPEED's
                                          * speed alone) */
        ctx->modifier.half_double_latched = (uint8_t)(ctx->control.half_mode != 0);
        ctx->dbl.arm = (uint8_t)(ctx->modifier.half_double_latched && ctx->control.playing);
    }
    if (off & 1u << PAD_HALF)
        ctx->dbl.arm = ctx->dbl.on = 0u, ctx->dbl.remaining = 0u;
    if (off & 1u << PAD_GLITCH)          /* GLITCH let go: the loop's from the next ctx->scheduler.step (it counted on) */
        ctx->glitch.on = 0u;
    if (on & 1u << PAD_TAPESTOP && ctx->control.padset.stop_mode == STOP_SCRATCH) {   /* SCRATCH: the hand on the record */
        if (!c->active && b->nslices) {  /* (nothing sounding: the record where the break last was) */
            brk_voice_start(ctx, b, ctx->scheduler.last_slice >= 0 && (uint32_t)ctx->scheduler.last_slice < b->nslices ? ctx->scheduler.last_slice : 0, 0, -1.0f, 1.0f);
            c = &ctx->voice.voices[ctx->voice.current];
        }
        c->lo = 0.0f;
        c->hi = (float)b->len;
        c->dir = 1.0f;
        c->loop = 0;
        c->wrap = 1u;
        c->gate_left = -1.0f;
        ctx->scratch.on = 1u;
        ctx->scratch.initializing = 1u;
        ctx->scratch.jog_origin = ctx->control.jog;
        ctx->scratch.target = ctx->scratch.position = ctx->scratch.record_position = 0.0f;
        ctx->modifier.tape_speed = 1.0f;
    }
    if (off & 1u << PAD_TAPESTOP && ctx->scratch.on) {   /* let go: it spins back up; stopped, it fades away */
        ctx->scratch.on = 2u;
        if (!ctx->control.playing && c->active) {
            c->amp_to = 0.0f;
            c->amp_step = c->amp / FADE_OUT + 1e-6f;
        }
    }
}


