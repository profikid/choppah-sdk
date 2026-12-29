/* SPDX-License-Identifier: MPL-2.0 */
/* GLITCH and RANDOM playback modifiers. */
#include "choppah/engine/brk.h"
#include "choppah/engine/brk_context.h"
#include "choppah/engine/brk_math.h"
#include "internal/brk_internal.h"

#if defined(__clang__)
#define BRK_COLD __attribute__((noinline, minsize))
#else
#define BRK_COLD __attribute__((noinline, cold))
#endif

int brk_modifier_glitch_free(brk_engine_context_t *ctx)
{
    return !(ctx->scheduler.pads_now & (1u << PAD_ROLL8 | 1u << PAD_ROLL16 | 1u << PAD_ROLL32 | 1u << PAD_TAPESTOP)) &&
           !DBL_HELD(ctx) && !STR_HELD(ctx) && !CYC_HELD(ctx) && ctx->voice.lanes[0].slice < 0 && ctx->voice.lanes[0].pending == BRK_NO_SLICE;
}


/* RANDOM's roll (the default_context.scheduler.step's): the slice by the MODE, its pitch, TWIST's twist; what it did kept for the screen */
BRK_COLD int32_t brk_modifier_random_roll(brk_engine_context_t *ctx, const brk_break_t *b, int *rev)
{
    uint32_t w = ctx->control.random_config, mode = (w & 255u) % BRK_RND_MODES, n = b->nslices ? b->nslices : 1u;
    int32_t g = brk_follow_slice(b, (uint32_t)ctx->scheduler.step), s;
    if (g < 0)                           /* (between the loop's own slices: the one sounding) */
        g = (int32_t)((uint32_t)ctx->scheduler.step * n / brk_voice_loop_steps(b));
    if (mode == RND_DRIFT) {             /* +-1 .. +-RANGE slices from the loop's, round the break */
        uint32_t r = (w >> 8) & 255u, o;
        r = r < 1u ? 1u : r > BRK_RND_RANGE ? BRK_RND_RANGE : r;
        uint32_t lo = 0u, m = n;
        if (ctx->split.active_half >= 0 && b->split && b->split < b->nslices) {   /* (one half in force: round that half) */
            lo = ctx->split.active_half ? b->split : 0u;
            m = ctx->split.active_half ? b->nslices - b->split : b->split;
        }
        g = brk_fold_slice(ctx, b, g);
        o = 1u + brk_rand(&ctx->scheduler.rng) % r;
        o = o < m ? o : m > 1u ? m - 1u : 0u;
        s = (int32_t)(lo + ((uint32_t)g - lo + m * BRK_RND_RANGE + ((brk_rand(&ctx->scheduler.rng) & 1u) ? o : m - o)) % m);
    } else
        s = (int32_t)(brk_rand(&ctx->scheduler.rng) % n);
    ctx->repeat.step_pitch = (float)(int32_t)((brk_randf(&ctx->scheduler.rng) * 2.0f - 1.0f) * ctx->control.padset.rnd_pitch);
    ctx->random.twist = RT_NONE;
    if (mode == RND_TWIST && brk_randf(&ctx->scheduler.rng) * 100.0f < (float)((w >> 16) & 255u)) {
        uint32_t k = brk_rand(&ctx->scheduler.rng) % 3u;
        if (k == 1u && ctx->random.last_slice < 0)
            k = 0u;
        if (k == 0u) {                   /* reversed */
            *rev ^= 1;
            ctx->random.twist = RT_REV;
        } else if (k == 1u) {            /* the last rolled slice again, a stutter */
            s = ctx->random.last_slice;
            ctx->random.twist = RT_RPT;
        } else
            ctx->random.twist = RT_RAT;
    }
    s = brk_fold_slice(ctx, b, s);
    if (ctx->random.twist == RT_RAT) {              /* two hits in the ctx->scheduler.step (as a ctx->scheduler.step's ratchet) */
        ctx->repeat.ratchet_count = 1u;
        ctx->repeat.ratchet_len = (float)ctx->repeat.step_length * 0.5f;
        ctx->repeat.ratchet_left = ctx->repeat.ratchet_len;
        ctx->repeat.ratchet_slice = s;
        ctx->repeat.ratchet_reverse = *rev;
        ctx->repeat.ratchet_pitch = ctx->repeat.step_pitch;
    }
    ctx->random.last_roll = ctx->event.steps_total + 1u;           /* (counted up after the ctx->scheduler.step: ctx->lifecycle.status.steps then) */
    ctx->random.grid_slice = (int8_t)brk_fold_slice(ctx, b, g);
    ctx->random.selected_slice = (int8_t)s;
    ctx->random.last_slice = (int8_t)s;
    ctx->random.pitch = (int8_t)ctx->repeat.step_pitch;
    return s;
}

/* GLITCH: a part begins (gs steps of the grid): its treatment, and what it does to the voice now */
void brk_modifier_glitch_start(brk_engine_context_t *ctx, const brk_break_t *b, uint32_t w, uint32_t gs)
{
    uint32_t n = brk_voice_loop_steps(b), at = (uint32_t)ctx->scheduler.step % n, ps = brk_glitch_parts(w) * gs;
    float gp = (float)b->len * (float)at / (float)n;
    int32_t sl0 = brk_fold_slice(ctx, b, (int32_t)(at * b->nslices / n));
    ctx->glitch.on = 1u;
    ctx->glitch.part = (uint8_t)((ctx->event.steps_total % ps) / gs);
    ctx->glitch.kind = (uint8_t)brk_glitch_kind(w, ctx->glitch.part);
    ctx->glitch.age = 0.0f;
    ctx->glitch.length = (float)ctx->repeat.step_length * (float)gs;
    ctx->voice.lanes[0].pitch = 0.0f;
    ctx->repeat.step_pitch = 0.0f;
    switch (ctx->glitch.kind) {
    case GK_STUTTER:                     /* the part's first 1/32 (or 1/64), again and again */
    case GK_STUTTER2:
        ctx->glitch.repeat_interval = (float)ctx->repeat.step_length * (ctx->glitch.kind == GK_STUTTER ? 0.5f : 0.25f);
        ctx->glitch.repeat_left = ctx->glitch.repeat_interval;
        ctx->glitch.position = gp;
        ctx->glitch.slice = sl0;
        brk_voice_start(ctx, b, sl0, 0, gp, 1.0f);
        break;
    case GK_REVERSE: {                   /* the part played backwards, from its end to its start */
        float ge = (float)b->len * (float)(at + gs > n ? n : at + gs) / (float)n;
        int32_t se = (int32_t)(((at + gs > n ? n : at + gs) * b->nslices + n - 1u) / n) - 1;
        brk_voice_start(ctx, b, brk_fold_slice(ctx, b, se < 0 ? 0 : se), 1, ge - 1.0f, 1.0f);
        ctx->voice.voices[ctx->voice.current].lo = gp;
        break;
    }
    case GK_BEND_DOWN:                   /* from where the loop is, the pitch bent across the part */
    case GK_BEND_UP:
        brk_voice_trigger(ctx, b, sl0, 0);
        break;
    default: break;                      /* CLEAN, CRUSH: the loop as it plays */
    }
}

