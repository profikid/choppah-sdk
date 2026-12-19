/* SPDX-License-Identifier: MPL-2.0 */
/* Scratch/tapestop record motion and its two-voice render. */
#include "choppah/engine/brk.h"
#include "choppah/engine/brk_math.h"
#include "internal/brk_internal.h"

void brk_scratch_tick(brk_engine_context_t *ctx, const brk_break_t *b, float norm, float sl, float *acc, float *ea, float *va)
{
    const float A = 1.0f / (0.008f * (float)BRK_SR), STOP = 1.0f - 1.0f / (0.025f * (float)BRK_SR);
    int held = (int)((ctx->scheduler.pads_now >> PAD_TAPESTOP) & 1u);
    float T = (float)(ctx->control.jog - ctx->scratch.jog_origin) * norm * sl * 0.5f;   /* a detent: half a 16th of the record */
    float dxf, dx, a = 0.0f, e = 0.0f, w = 0.0f, sp, gt, n = (float)b->len;
    uint32_t k;
    if (ctx->scratch.initializing) {                      /* the record's own spin when the hand came down */
        ctx->scratch.initializing = 0u;
        ctx->scratch.velocity = norm * ctx->modifier.tape_speed;
        ctx->scratch.gain = 1.0f;
    }
    ctx->scratch.target += (T - ctx->scratch.target) * A;
    dxf = (ctx->scratch.target - ctx->scratch.position) * A;
    ctx->scratch.position += dxf;
    if (held && ctx->scratch.on == 1u)
        ctx->scratch.velocity *= STOP;                  /* the hand stops the record */
    else {                               /* let go: back to its speed in the SPIN UP setting's time */
        float k2 = 3.0f / (brk_clampf(ctx->control.padset.spin_steps, 0.25f, 8.0f) * sl);
        ctx->scratch.velocity += (norm - ctx->scratch.velocity) * (k2 > 1.0f ? 1.0f : k2);
    }
    dx = dxf + ctx->scratch.velocity;
    for (k = 0; k < 2u; k++) {
        voice_t *o = &ctx->voice.voices[k];
        brk_voice_tick(ctx, b, o, dx, 1.0f, 0, &a, &e, &w);   /* SCRATCH stays a speed effect */
        while (o->pos < 0.0f)            /* round the break, either way */
            o->pos += n;
        while (o->pos >= n)
            o->pos -= n;
    }
    sp = brk_absf(dx) / (norm > 1e-6f ? norm : 1e-6f);
    gt = (sp - 0.04f) * 4.5f;            /* quiet as it crawls, silent nearly stopped; the fader */
    gt = held && ctx->control.cut ? 0.0f : gt < 0.0f ? 0.0f : gt > 1.0f ? 1.0f : gt;
    ctx->scratch.gain += (gt - ctx->scratch.gain) * 0.02f;
    *acc += a * ctx->scratch.gain;
    *ea += e * ctx->scratch.gain;
    *va += w * ctx->scratch.gain;
    ctx->scratch.record_position += dx;
    ctx->scratch.speed = dx / (norm > 1e-6f ? norm : 1e-6f);
    if (!held && brk_absf(T - ctx->scratch.position) < 1.0f && brk_absf(ctx->scratch.velocity - norm) < 0.002f * norm)
        ctx->scratch.on = 0u;                     /* back at speed: the sequencer has it again (it counted on) */
}
