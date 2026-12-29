/* SPDX-License-Identifier: MPL-2.0 */
/* Break-range publication, read guards and atomic break handoff controls. */
#include "choppah/engine/brk_context.h"
#include "internal/brk_internal.h"

static void read_span_of(brk_engine_context_t *ctx, const voice_t *o, float ahead, float *lo, float *hi)
{
    float x = o->pos, y, g = 2.0f * ctx->control.grain;
    int cyc = o->cyc;
    if (cyc && g < 2.0f * ctx->modifier.cyc_len)
        g = 2.0f * ctx->modifier.cyc_len;   /* (CYCLIC's heads: a cycle and its splice from pos at most) */
    if (!o->active)
        return;
    if ((o->loop || o->dir < 0.0f) && o->lo < x)
        x = o->lo;                       /* (it turns back to its window's start) */
    if (ctx->control.keep || cyc) {            /* KEEP LENGTH / RESAMPLE grains lag the voice by a grain at most; left further
                                          * behind they're idle (no pitch: the voice reads at pos) */
        if (o->g_pos[0] < x && o->g_pos[0] > o->pos - g)
            x = o->g_pos[0];
        if (o->g_pos[1] < x && o->g_pos[1] > o->pos - g)
            x = o->g_pos[1];
    }
    y = o->loop || o->dir < 0.0f ? o->hi : o->pos + ahead + g;
    if (x < *lo)
        *lo = x;
    if (y > *hi)
        *hi = y;
}
void brk_handoff_read_span(brk_engine_context_t *ctx, const brk_break_t *b, uint32_t *lo, uint32_t *hi)
{
    float l, h, ahead;
    *lo = *hi = b ? b->len : 0u;
    if (!b || !b->len)
        return;
    l = (float)b->len;
    h = 0.0f;
    ahead = (float)b->len / 16.0f;       /* (two of its 16ths: the rest of this one at any tempo, and some) */
    read_span_of(ctx, &ctx->voice.voices[0], ahead, &l, &h);
    read_span_of(ctx, &ctx->voice.voices[1], ahead, &l, &h);
    read_span_of(ctx, &ctx->voice.layer_voices[0], ahead, &l, &h);
    read_span_of(ctx, &ctx->voice.layer_voices[1], ahead, &l, &h);
    if (h <= 0.0f)
        return;                          /* (none) */
    l -= 4.0f;                           /* (Hermite's reach) */
    h += 4.0f;
    *lo = l > 0.0f ? (uint32_t)l : 0u;
    *hi = h < (float)b->len ? (uint32_t)h : b->len;
}
void brk_guard_ctx(brk_engine_context_t *ctx, uint32_t k, const brk_break_t *b, uint32_t lo, uint32_t hi)
{
    if (k >= 2u)
        return;
    ctx->handoff.guard_break[k] = 0;                       /* (the range first, the break last: never half of it) */
    ctx->handoff.guard_lo[k] = lo;
    ctx->handoff.guard_hi[k] = hi;
    ctx->handoff.guard_break[k] = b;
}
void brk_window_ctx(brk_engine_context_t *ctx, const brk_break_t *b, uint32_t lo, uint32_t hi, const brk_break_t *head)
{
    ctx->handoff.window_break = 0;
    ctx->handoff.window_lo = lo;
    ctx->handoff.window_hi = hi;
    ctx->handoff.window_head = head;
    ctx->handoff.window_break = b;
}
void brk_rebase_ctx(brk_engine_context_t *ctx, const brk_break_t *from, const brk_break_t *to)
{
    ctx->handoff.rebase_to = to;
    ctx->handoff.rebase_from = from;                    /* (last: the render takes both) */
}
void brk_swap_break_ctx(brk_engine_context_t *ctx, const brk_break_t *b)
{
    ctx->handoff.cut_request = 0u;
    ctx->handoff.cut_request_dest = 0;
    ctx->handoff.cut_active_dest = 0;
    ctx->handoff.cut_active_shot = -1;
    ctx->handoff.cut_complete = 0u;
    ctx->lifecycle.pending_swap = b;
}
int brk_cut_swap_ctx(brk_engine_context_t *ctx, uint32_t shot, const brk_break_t *b)
{
    if (!b || shot >= BRK_LY_SHOTS || !ctx->layer.shot_sources[shot].d || ctx->layer.shot_sources[shot].len < 2u ||
        !(ctx->layer.shot_config[shot] >> 25 & 1u) || ((ctx->layer.shot_config[shot] >> 18 & 3u) != SHM_ONE) || ctx->handoff.cut_request || ctx->handoff.cut_active_dest)
        return 0;
    ctx->handoff.cut_request_dest = b;
    ctx->handoff.cut_request = shot + 1u;               /* publish last: the render sees the pointer and request together */
    return 1;
}
int brk_cut_busy_ctx(brk_engine_context_t *ctx) { return ctx->handoff.cut_request != 0u || ctx->handoff.cut_active_dest != 0; }
void brk_change_lead_ctx(brk_engine_context_t *ctx, uint32_t samples) { ctx->lifecycle.change_lead = samples; }
void brk_mute_ctx(brk_engine_context_t *ctx, int on) { ctx->lifecycle.mute_request = on; }
