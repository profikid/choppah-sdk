/* SPDX-License-Identifier: MPL-2.0 */
/* Manual slice triggers, role/drum events and DOUBLE pad actions. */
#include "choppah/engine/brk.h"
#include "choppah/engine/brk_context.h"
#include "choppah/engine/brk_math.h"
#include "internal/brk_internal.h"

void brk_pad_chop_hit(brk_engine_context_t *ctx, const brk_break_t *b, int32_t s, float gain, int rev, uint32_t gate, float pitch)
{
    voice_t *n;
    if (s < 0 || (uint32_t)s >= b->nslices || ctx->voice.lanes[0].slice >= 0 || brk_voice_suppressed(ctx))
        return;
    brk_voice_role_event(ctx, s);
    brk_voice_start(ctx, b, s, rev, -1.0f, gain);
    n = &ctx->voice.voices[ctx->voice.current];
    if (!ctx->control.playing) {  /* (dry: to the slice's end) */
        n->hi = (float)b->slice[s + 1];
        n->wrap = 0u;
    }
    {                                    /* the hit's gate times HOME's GATE (the loop's): this much, then a fade */
        float gl = (gate < 100u ? (float)gate * 0.01f : 1.0f) * ctx->control.gate;
        if (gl < 0.999f)
            n->gate_left = gl * (float)(b->slice[s + 1] - b->slice[s]);
    }
    ctx->voice.lanes[0].pitch = 0.0f;
    ctx->repeat.step_pitch = pitch;
}

/* a role's first slice (MIDI's drum notes): on the break's voice, at once */
static int32_t role_first(brk_engine_context_t *ctx, const brk_break_t *b, uint32_t role)
{
    uint8_t list[BRK_MAX_SLICES];
    uint32_t n = role_slices(ctx->role.roles, b->nslices, role, list);
    if (!n) {
        ctx->role.miss |= (uint8_t)(1u << role);
        return -1;
    }
    ctx->role.miss &= (uint8_t)~(1u << role);
    return list[0];
}
void brk_pad_role_hit(brk_engine_context_t *ctx, const brk_break_t *b, uint32_t role)
{
    brk_pad_chop_hit(ctx, b, role_first(ctx, b, role), 1.0f, 0, 100u, 0.0f);
}
/* the pattern's drum lanes at this default_context.scheduler.step (bit at, the default_context.scheduler.bar's 16th): the slice they put in the loop's place, -1 none.
 * One voice, so one wins: the snare, then the kick, then the hat */
static int32_t brk_pad_drum_slice(brk_engine_context_t *ctx, const brk_break_t *b, uint32_t at)
{
    static const uint8_t ORDER[3] = {1u, 0u, 2u};
    uint32_t k;
    for (k = 0; k < 3u; k++)
        if (ctx->role.drum_lanes[ORDER[k]] >> at & 1u) {
            int32_t s = role_first(ctx, b, ORDER[k]);
            if (s >= 0)
                return s;
        }
    return -1;
}

/* DOUBLE: nothing else owns the loop's voice (a roll, TAPE STOP, a key looping or waiting) */
int brk_pad_double_free(brk_engine_context_t *ctx)
{
    return !(ctx->scheduler.pads_now & (1u << PAD_ROLL8 | 1u << PAD_ROLL16 | 1u << PAD_ROLL32 | 1u << PAD_TAPESTOP)) &&
           ctx->voice.lanes[0].slice < 0 && ctx->voice.lanes[0].pending == BRK_NO_SLICE;
}

/* DOUBLE's hit at the virtual default_context.scheduler.step `dbl_vs`: the pattern's slice there, or the loop's own when one starts there (else
 * the voice runs on); the generator and the drum lanes keep to the real steps */
void brk_pad_double_hit(brk_engine_context_t *ctx, const brk_break_t *b)
{
    uint32_t vs = ctx->dbl.virtual_step % brk_voice_loop_steps(b);
    const brk_step_t *p = &ctx->control.pattern[vs];
    int rev = (ctx->scheduler.pads_now >> PAD_REVERSE) & 1u;
    int32_t s;
    if (!p->on)
        return;
    s = p->slice >= 0 ? p->slice : brk_follow_slice(b, vs);
    if (s < 0)
        return;
    if (p->flags & STEP_REVERSE)
        rev ^= 1;
    ctx->repeat.step_pitch = (float)p->pitch;
    ctx->voice.lanes[0].pitch = 0.0f;
    brk_voice_trigger(ctx, b, brk_fold_slice(ctx, b, s), rev);
    ctx->repeat.step_pitch = (float)p->pitch;
}