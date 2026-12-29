/* SPDX-License-Identifier: MPL-2.0 */
/* Sample interpolation, per-voice effects and playback voice advancement. */
#include "choppah/engine/brk_math.h"
#include "internal/brk_internal.h"

#define FADE_IN 44.0f
#define GATE_FADE 132.0f

static float pcm_at(const brk_break_t *b, int32_t i)
{
    if (i < 0)
        i = 0;
    else if ((uint32_t)i >= b->len)
        i = (int32_t)b->len - 1;
    return (float)b->pcm[i];
}
float brk_hermite(brk_engine_context_t *ctx, const brk_break_t *b, float pos)
{
    int32_t i = (int32_t)pos;
    float t = pos - (float)i;
    if ((b == ctx->handoff.guard_snapshot_break[0] && i + 2 >= ctx->handoff.guard_snapshot_lo[0] && i - 1 < ctx->handoff.guard_snapshot_hi[0]) ||
        (b == ctx->handoff.guard_snapshot_break[1] && i + 2 >= ctx->handoff.guard_snapshot_lo[1] && i - 1 < ctx->handoff.guard_snapshot_hi[1]))
        return 0.0f;
    if (b == ctx->handoff.window_snapshot_break && (i - 1 < ctx->handoff.window_snapshot_lo || i + 2 >= ctx->handoff.window_snapshot_hi)) {
        if (!ctx->handoff.window_snapshot_head || i + 2 >= (int32_t)ctx->handoff.window_snapshot_head->len)
            return 0.0f;
        b = ctx->handoff.window_snapshot_head;                       /* (round the loop's end: its head, from beside the window) */
    }
    float xm1 = pcm_at(b, i - 1), x0 = pcm_at(b, i), x1 = pcm_at(b, i + 1), x2 = pcm_at(b, i + 2);
    float c1 = 0.5f * (x1 - xm1);
    float c2 = xm1 - 2.5f * x0 + 2.0f * x1 - 0.5f * x2;
    float c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
    return ((c3 * t + c2) * t + c1) * t + x0;
}
static float grain_at(brk_engine_context_t *ctx, const brk_break_t *b, float p)   /* (round the break: a loop's grains run on) */
{
    float n = (float)b->len;
    if (p >= n)
        p -= n;
    else if (p < 0.0f)
        p += n;
    return brk_hermite(ctx, b, p);
}
/* CYCLIC, a sample: one head (g_pos[0]) reads at the break's own speed while pos goes by at the ratio. A cycle apart, it
 * goes back (under 1x: on) to pos, the head it was (g_pos[1]) fading out: a cycle played again, or one left out. The first
 * cycle of a slice is the hit itself. inc: a head's step; rate: pos's own step without the stretch */
static float cyclic_at(brk_engine_context_t *ctx, const brk_break_t *b, voice_t *o, float step, float rate)
{
    float x, d = brk_absf(step) * ctx->modifier.cyc_len, n = (float)b->len;
    if (!o->cyc) {                       /* from the voice itself, or from STRETCH's grains: those fade out */
        o->cyc = 1u;
        o->drift = 0.0f;
        o->fade = 0.0f;
        if (o->grain_on) {
            o->fade = 1.0f;
            if (o->g_age * 2.0f > ctx->control.grain * 0.5f && o->g_age * 2.0f < ctx->control.grain * 1.5f)
                o->g_pos[1] = o->g_pos[0];   /* (the louder of the two) */
        }
        o->g_pos[0] = o->pos;
        o->grain_on = 0u;
    }
    x = grain_at(ctx, b, o->g_pos[0]);
    if (o->fade > 0.0f) {
        x += (grain_at(ctx, b, o->g_pos[1]) - x) * o->fade;
        o->fade -= ctx->modifier.cyc_fade;
        o->g_pos[1] += step;
    }
    o->g_pos[0] += step;
    if (o->g_pos[0] >= n)                /* (round the break) */
        o->g_pos[0] -= n;
    else if (o->g_pos[0] < 0.0f)
        o->g_pos[0] += n;
    o->drift += step - rate / o->stretch;
    if (o->fade <= 0.0f && (brk_absf(o->drift) > d || (!o->stretch_on && o->drift != 0.0f))) {
        o->g_pos[1] = o->g_pos[0];
        o->g_pos[0] = o->pos + rate / o->stretch;
        o->drift = 0.0f;
        o->fade = 1.0f;
    }
    return x;
}
static float voice_fx_run(voice_t *o, float x)
{
    switch (o->fxt) {
    case SLX_LOPASS:
    case SLX_HIPASS: {
        float v3 = x - o->f2, v1 = o->fa1 * o->f1 + o->fa2 * v3, v2 = o->f2 + o->fa2 * o->f1 + o->fa3 * v3;
        o->f1 = 2.0f * v1 - o->f1;
        o->f2 = 2.0f * v2 - o->f2;
        x = o->fxt == SLX_LOPASS ? v2 : x - o->fk * v1 - v2;
        break;
    }
    case SLX_CRUNCH:                     /* (x in the PCM's units, +-32768) */
        o->fph += o->fstep;
        if (o->fph >= 1.0f) {
            o->fph -= 1.0f;
            o->fhold = (float)(int32_t)(x * (1.0f / 32768.0f) * o->fq) / o->fq * 32768.0f;
        }
        x = o->fhold;
        break;
    case SLX_DRIVE: {
        float y = x * (1.0f / 32768.0f) * o->fg;
        x = y / (1.0f + brk_absf(y)) * 32768.0f * (1.0f + 0.15f * o->fg / 25.0f);
        break;
    }
    case SLX_RING:
        x = x * (1.0f - o->fq) + x * brk_sin_turns(o->fph) * o->fq;
        o->fph += o->fstep;
        if (o->fph >= 1.0f)
            o->fph -= 1.0f;
        break;
    default:
        break;
    }
    x *= o->lvl;
    return x;
}
void brk_voice_tick(brk_engine_context_t *ctx, const brk_break_t *b, voice_t *o, float inc, float pf, int resample, float *acc, float *ea, float *va)
{
    float x;
    if (!o->active)
        return;
    {
        float target = brk_stretch_now(ctx);
        int stretching;
        if (o->stretch < 0.25f)
            o->stretch = 1.0f;             /* layer voices may be born outside voice_start_in */
        o->stretch += (target - o->stretch) * 0.005f;  /* ease the ratio: no zipper when it moves live */
        if (brk_absf(target - o->stretch) < 0.001f)
            o->stretch = target;
        stretching = BRK_STRETCHED(o->stretch);
        if (stretching && !o->stretch_on) {            /* entering Stretch: seed both grains at the current read head */
            o->g_pos[0] = o->g_pos[1] = o->pos;
            o->g_age = 0.0f;
        }
        o->stretch_on = (uint8_t)stretching;
        if (o->stretch > 1.05f || o->stretch < 0.95f)
            o->late = 1u;
        float corr = 1.0f;                 /* RESAMPLE: the tempo moves the anchor, not the pitch */
        if (resample && b->bpm_x100 > 0u && ctx->control.tempo > 0.01f)
            corr = (float)b->bpm_x100 / (ctx->control.tempo * 100.0f);
        if (ctx->modifier.cyclic ? stretching || (o->cyc && (o->drift != 0.0f || o->fade > 0.0f)) : 0)
            x = cyclic_at(ctx, b, o, inc * pf * corr * o->dir, inc * o->dir);
        else if (o->cyc = 0u, !stretching && pf > 0.9999f && pf < 1.0001f && corr > 0.9999f && corr < 1.0001f) {
            o->grain_on = 0u;
            x = brk_hermite(ctx, b, o->pos);
        } else {
        float g = ctx->control.grain, half = 0.5f * g, ph0, ph1;
        if (!o->grain_on) {              /* leaving direct playback: start the grains at the current sample */
            o->g_pos[0] = o->g_pos[1] = o->pos;
            o->g_age = 0.0f;
            o->grain_on = 1u;
        }
        ph0 = o->g_age / g;
        ph1 = ph0 + 0.5f;
        /* Stretch decouples the source-anchor advance from grain read speed. Each grain
         * reads at the normal rate (stable pitch) while the anchor advances 1/N as fast;
         * RESAMPLE's corr takes the tempo's repitch out of the grains' read rate the same way. */
        float grain_step = inc * (stretching ? 1.0f : pf) * corr * o->dir;
        float w0, w1, age;
        if (ph1 >= 1.0f)
            ph1 -= 1.0f;
        w0 = 1.0f - (ph0 > 0.5f ? 2.0f * ph0 - 1.0f : 1.0f - 2.0f * ph0);
        w1 = 1.0f - (ph1 > 0.5f ? 2.0f * ph1 - 1.0f : 1.0f - 2.0f * ph1);
        x = grain_at(ctx, b, o->g_pos[0]) * w0 + grain_at(ctx, b, o->g_pos[1]) * w1;
        o->g_pos[0] += grain_step;
        o->g_pos[1] += grain_step;
        age = o->g_age + 1.0f;
        if (o->g_age < half && age >= half)
            o->g_pos[1] = o->pos;        /* grain 1 at its foot: again from the voice */
        if (age >= g) {
            age -= g;
            o->g_pos[0] = o->pos;        /* grain 0 at its foot */
        }
        o->g_age = age;
        }
    }
    x = voice_fx_run(o, x) * o->amp;     /* the slice's own effect and level, then the voice's fade */
    if (!o->choke_bypass)
        x *= ctx->timing.choke_amp;
    *acc += x;
    *ea += x * o->echo;
    *va += x * o->verb;
    o->pos += inc * o->dir / o->stretch;
    if (o->gate_left >= 0.0f) {          /* gated: once it has played its share, it fades */
        o->gate_left -= inc / o->stretch;
        if (o->gate_left < 0.0f && o->amp_to > 0.0f) {
            o->amp_to = 0.0f;
            o->amp_step = o->amp / GATE_FADE;
            if (o->amp_step <= 0.0f)
                o->amp_step = 1.0f / GATE_FADE;
        }
    }
    if (o->dir > 0.0f ? o->pos >= o->hi : o->pos < o->lo) {
        if (o->wrap && !o->loop && o->dir > 0.0f && o->hi >= (float)b->len)
            o->pos -= (float)b->len;     /* a loop player: round again */
        else if (o->loop && o->hi > o->lo + 1.0f)
            o->pos += (o->dir > 0.0f ? -1.0f : 1.0f) * (o->hi - o->lo);
        else {
            o->pos = o->dir > 0.0f ? o->hi - 1.0f : o->lo;
            if (o->amp_to > 0.0f) {      /* the end: a short fade instead of a click */
                o->amp_to = 0.0f;
                o->amp_step = o->amp / FADE_IN;
            }
        }
    }
    if (o->amp < o->amp_to) {
        o->amp += o->amp_step;
        if (o->amp > o->amp_to)
            o->amp = o->amp_to;
    } else if (o->amp > o->amp_to) {
        o->amp -= o->amp_step;
        if (o->amp <= 0.0f) {
            o->amp = 0.0f;
            o->active = 0;
        }
    }
}
