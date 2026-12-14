/* SPDX-License-Identifier: MPL-2.0 */
/* Layer decoding, scheduling and sample rendering. */
#include "choppah/engine/adpcm.h"
#include "choppah/engine/brk_math.h"
#include "internal/brk_internal.h"

static int16_t ly_at(ly_dec_t *v, const uint8_t *d, uint32_t len, uint32_t j, const adpcm_state_t *ck)
{
    uint32_t k, a;
    if (j - v->b0 < 2u * OVB && v->b0 != LY_NONE)
        return v->buf[j - v->b0];
    if (j >= len)
        return 0;
    if (v->b0 != LY_NONE && j - v->b0 < 3u * OVB) {   /* the next block: one decoded */
        for (k = 0; k < OVB; k++)
            v->buf[k] = v->buf[OVB + k];
        v->b0 += OVB;
        a = v->b0 + OVB;
    } else {                             /* a jump: from the mark (or the start), to j's block */
        a = j & ~(OVB - 1u);
        k = ck ? a / OV_CK : 0u;
        if (ck)
            v->st = ck[k];
        else
            v->st.pred = 0, v->st.index = 0;
        for (k *= OV_CK; ck && k < a; k += OVB) {
            int16_t tmp[OVB];
            adpcm_decode(&v->st, d + k / 2u, tmp, OVB);
        }
        if (!ck && a) {                  /* (a shot: decoded on from its start) */
            int16_t tmp[OVB];
            for (k = 0; k < a; k += OVB)
                adpcm_decode(&v->st, d + k / 2u, tmp, OVB);
        }
        v->b0 = a;
        for (k = 0; k < OVB; k++)
            v->buf[k] = 0;
        if (a < len)
            adpcm_decode(&v->st, d + a / 2u, v->buf, len - a < OVB ? len - a : OVB);
        a += OVB;
    }
    for (k = 0; k < OVB; k++)
        v->buf[OVB + k] = 0;
    if (a < len)
        adpcm_decode(&v->st, d + a / 2u, v->buf + OVB, len - a < OVB ? len - a : OVB);
    return v->buf[j - v->b0];
}
static uint32_t ly_win(brk_engine_context_t *ctx, uint32_t i, uint32_t *wl)
{
    uint32_t c = ctx->layer.loop_config[i], bars = ctx->layer.source[i].bars, ws = c >> 14 & 15u, w = (c >> 18 & 15u) + 1u;
    if (ws >= bars)
        ws = 0u;
    if (w > bars - ws)
        w = bars - ws;
    *wl = w;
    return ws;
}
static void ly_bar(brk_engine_context_t *ctx, uint32_t i, uint32_t bar_n)
{
    uint32_t wl, ws = ly_win(ctx, i, &wl);
    if (ctx->layer.source[i].d)
        ctx->layer.loops[i].pos = (float)(ws + bar_n % wl) * (float)ctx->layer.source[i].len / (float)ctx->layer.source[i].bars;
}
static ly_shot_t *ly_start_shot(brk_engine_context_t *ctx, uint32_t s, uint32_t note)
{
    uint32_t c = ctx->layer.shot_config[s], nv = ctx->layer.voice_config >> 4, v, best = 0u, ch = c >> 20 & 7u;
    ly_shot_t *o;
    float sec;
    if (!ctx->layer.shot_sources[s].d)
        return 0;
    best = nv < BRK_LY_SV ? nv : BRK_LY_SV;
    for (v = 0; v < nv && v < BRK_LY_SV; v++) {   /* a transition fill owns its voice until its last sample */
        ly_shot_t *x = &ctx->layer.shots[v];
        if (ctx->handoff.cut_active_shot >= 0 && x->shot == ctx->handoff.cut_active_shot)
            continue;
        if (x->shot >= 0 && ((x->shot == (int8_t)s && (!ctx->layer.instruments[s].chromatic || x->note == (uint8_t)note)) ||
            (ch && (ctx->layer.shot_config[x->shot] >> 20 & 7u) == ch)))
            x->rel = 1u;
    }
    for (v = 0; v < nv && v < BRK_LY_SV; v++) {   /* a free voice, else the oldest non-transition voice */
        if (ctx->handoff.cut_active_shot >= 0 && ctx->layer.shots[v].shot == ctx->handoff.cut_active_shot)
            continue;
        if (ctx->layer.shots[v].shot < 0) {
            best = v;
            break;
        }
        if (best >= BRK_LY_SV || (int32_t)(ctx->layer.shots[v].age - ctx->layer.shots[best].age) < 0)
            best = v;
    }
    if (best >= BRK_LY_SV)
        return 0;                         /* the fill is the only allowed shot voice */
    o = &ctx->layer.shots[best];
    ctx->lifecycle.layer_status.starts++;
    o->shot = (int8_t)s;
    o->pos = 0.0f;
    o->amp = 0.0f;
    o->chromatic = ctx->layer.instruments[s].chromatic ? 1u : 0u;
    o->root = ctx->layer.instruments[s].root & 127u;
    o->note = (uint8_t)(note & 127u);
    o->sustain = ctx->layer.instruments[s].sustain & 127u;
    o->env_stage = o->chromatic ? 1u : 0u;
    o->env = o->chromatic ? 0.0f : 1.0f;
    o->env_a = 1.0f / (float)((uint32_t)(1u + ctx->layer.instruments[s].attack * ctx->layer.instruments[s].attack * 2000u / 16129u) * BRK_SR / 1000u);
    o->env_d = (1.0f - (float)o->sustain / 127.0f) / (float)((uint32_t)(1u + ctx->layer.instruments[s].decay * ctx->layer.instruments[s].decay * 2000u / 16129u) * BRK_SR / 1000u);
    o->env_r = 1.0f / (float)((uint32_t)(5u + ctx->layer.instruments[s].release * ctx->layer.instruments[s].release * 3000u / 16129u) * BRK_SR / 1000u);
    o->held = 1u;
    o->rel = 0u;
    o->cut = (uint8_t)(c >> 25 & 1u);
    o->age = ctx->lifecycle.render_count;
    o->dec.b0 = LY_NONE;
    sec = (c >> 13 & 31u) ? 0.03f * brk_exp2f_c((float)(31u - (c >> 13 & 31u)) * 0.25f) : 0.0f;
    o->dk = sec > 0.0f ? brk_exp2f_c(-1.4427f / (sec * (float)BRK_SR)) : 1.0f;
    o->inc = (float)ctx->layer.shot_sources[s].rate / (float)BRK_SR * brk_exp2f_c((float)((int32_t)(c >> 7 & 63u) - 24 + (o->chromatic ? (int32_t)o->note - (int32_t)o->root : 0)) * (1.0f / 12.0f));
    if (ctx->layer.shot_sources[s].bpm_x100 >= 4000u)     /* a tempo: it follows the tempo (a fill) */
        o->inc *= ctx->control.tempo * 100.0f / (float)ctx->layer.shot_sources[s].bpm_x100;
    return o;
}

static int16_t ly_at(ly_dec_t *v, const uint8_t *d, uint32_t len, uint32_t j, const adpcm_state_t *ck)
{
    uint32_t k, a;
    if (j - v->b0 < 2u * OVB && v->b0 != LY_NONE)
        return v->buf[j - v->b0];
    if (j >= len)
        return 0;
    if (v->b0 != LY_NONE && j - v->b0 < 3u * OVB) {   /* the next block: one decoded */
        for (k = 0; k < OVB; k++)
            v->buf[k] = v->buf[OVB + k];
        v->b0 += OVB;
        a = v->b0 + OVB;
    } else {                             /* a jump: from the mark (or the start), to j's block */
        a = j & ~(OVB - 1u);
        k = ck ? a / OV_CK : 0u;
        if (ck)
            v->st = ck[k];
        else
            v->st.pred = 0, v->st.index = 0;
        for (k *= OV_CK; ck && k < a; k += OVB) {
            int16_t tmp[OVB];
            adpcm_decode(&v->st, d + k / 2u, tmp, OVB);
        }
        if (!ck && a) {                  /* (a shot: decoded on from its start) */
            int16_t tmp[OVB];
            for (k = 0; k < a; k += OVB)
                adpcm_decode(&v->st, d + k / 2u, tmp, OVB);
        }
        v->b0 = a;
        for (k = 0; k < OVB; k++)
            v->buf[k] = 0;
        if (a < len)
            adpcm_decode(&v->st, d + a / 2u, v->buf, len - a < OVB ? len - a : OVB);
        a += OVB;
    }
    for (k = 0; k < OVB; k++)
        v->buf[OVB + k] = 0;
    if (a < len)
        adpcm_decode(&v->st, d + a / 2u, v->buf + OVB, len - a < OVB ? len - a : OVB);
    return v->buf[j - v->b0];
}
static uint32_t ly_win(brk_engine_context_t *ctx, uint32_t i, uint32_t *wl)
{
    uint32_t c = ctx->layer.loop_config[i], bars = ctx->layer.source[i].bars, ws = c >> 14 & 15u, w = (c >> 18 & 15u) + 1u;
    if (ws >= bars)
        ws = 0u;
    if (w > bars - ws)
        w = bars - ws;
    *wl = w;
    return ws;
}
static void ly_bar(brk_engine_context_t *ctx, uint32_t i, uint32_t bar_n)
{
    uint32_t wl, ws = ly_win(ctx, i, &wl);
    if (ctx->layer.source[i].d)
        ctx->layer.loops[i].pos = (float)(ws + bar_n % wl) * (float)ctx->layer.source[i].len / (float)ctx->layer.source[i].bars;
}
static ly_shot_t *ly_start_shot(brk_engine_context_t *ctx, uint32_t s, uint32_t note)
{
    uint32_t c = ctx->layer.shot_config[s], nv = ctx->layer.voice_config >> 4, v, best = 0u, ch = c >> 20 & 7u;
    ly_shot_t *o;
    float sec;
    if (!ctx->layer.shot_sources[s].d)
        return 0;
    best = nv < BRK_LY_SV ? nv : BRK_LY_SV;
    for (v = 0; v < nv && v < BRK_LY_SV; v++) {   /* a transition fill owns its voice until its last sample */
        ly_shot_t *x = &ctx->layer.shots[v];
        if (ctx->handoff.cut_active_shot >= 0 && x->shot == ctx->handoff.cut_active_shot)
            continue;
        if (x->shot >= 0 && ((x->shot == (int8_t)s && (!ctx->layer.instruments[s].chromatic || x->note == (uint8_t)note)) ||
            (ch && (ctx->layer.shot_config[x->shot] >> 20 & 7u) == ch)))
            x->rel = 1u;
    }
    for (v = 0; v < nv && v < BRK_LY_SV; v++) {   /* a free voice, else the oldest non-transition voice */
        if (ctx->handoff.cut_active_shot >= 0 && ctx->layer.shots[v].shot == ctx->handoff.cut_active_shot)
            continue;
        if (ctx->layer.shots[v].shot < 0) {
            best = v;
            break;
        }
        if (best >= BRK_LY_SV || (int32_t)(ctx->layer.shots[v].age - ctx->layer.shots[best].age) < 0)
            best = v;
    }
    if (best >= BRK_LY_SV)
        return 0;                         /* the fill is the only allowed shot voice */
    o = &ctx->layer.shots[best];
    ctx->lifecycle.layer_status.starts++;
    o->shot = (int8_t)s;
    o->pos = 0.0f;
    o->amp = 0.0f;
    o->chromatic = ctx->layer.instruments[s].chromatic ? 1u : 0u;
    o->root = ctx->layer.instruments[s].root & 127u;
    o->note = (uint8_t)(note & 127u);
    o->sustain = ctx->layer.instruments[s].sustain & 127u;
    o->env_stage = o->chromatic ? 1u : 0u;
    o->env = o->chromatic ? 0.0f : 1.0f;
    o->env_a = 1.0f / (float)((uint32_t)(1u + ctx->layer.instruments[s].attack * ctx->layer.instruments[s].attack * 2000u / 16129u) * BRK_SR / 1000u);
    o->env_d = (1.0f - (float)o->sustain / 127.0f) / (float)((uint32_t)(1u + ctx->layer.instruments[s].decay * ctx->layer.instruments[s].decay * 2000u / 16129u) * BRK_SR / 1000u);
    o->env_r = 1.0f / (float)((uint32_t)(5u + ctx->layer.instruments[s].release * ctx->layer.instruments[s].release * 3000u / 16129u) * BRK_SR / 1000u);
    o->held = 1u;
    o->rel = 0u;
    o->cut = (uint8_t)(c >> 25 & 1u);
    o->age = ctx->lifecycle.render_count;
    o->dec.b0 = LY_NONE;
    sec = (c >> 13 & 31u) ? 0.03f * brk_exp2f_c((float)(31u - (c >> 13 & 31u)) * 0.25f) : 0.0f;
    o->dk = sec > 0.0f ? brk_exp2f_c(-1.4427f / (sec * (float)BRK_SR)) : 1.0f;
    o->inc = (float)ctx->layer.shot_sources[s].rate / (float)BRK_SR * brk_exp2f_c((float)((int32_t)(c >> 7 & 63u) - 24 + (o->chromatic ? (int32_t)o->note - (int32_t)o->root : 0)) * (1.0f / 12.0f));
    if (ctx->layer.shot_sources[s].bpm_x100 >= 4000u)     /* a tempo: it follows the tempo (a fill) */
        o->inc *= ctx->control.tempo * 100.0f / (float)ctx->layer.shot_sources[s].bpm_x100;
    return o;
}
void brk_layer_block(brk_engine_context_t *ctx, int playing)
{
    uint32_t i, v, nlv = ctx->layer.voice_config & 15u, nsv = ctx->layer.voice_config >> 4;
    if (ctx->layer.stop) {                      /* flash write requested: stop new triggers, then let the render fade */
        ctx->layer.stop = 0u;
        ctx->layer.shot_queue_read = ctx->layer.shot_queue_write;
        for (i = 0; i < BRK_LY_LOOPS; i++) {
            ctx->layer.loops[i].on = ctx->layer.loops[i].pon = ctx->layer.loops[i].pend = 0u;
        }
        for (v = 0; v < BRK_LY_SV; v++) {
            ctx->layer.pending_shots[v].shot = -1;
            if (ctx->layer.shots[v].shot >= 0) {
                ctx->layer.shots[v].held = 0u;
                ctx->layer.shots[v].rel = 1u;
            }
        }
    }
    if (ctx->layer.generation != ctx->layer.generation_seen) {       /* new sources: every voice from its mark again */
        ctx->layer.generation_seen = ctx->layer.generation;
        for (v = 0; v < BRK_LY_LV; v++)
            ctx->layer.loop_decoders[v].b0 = LY_NONE;
        for (i = 0; i < BRK_LY_LOOPS; i++)
            ly_bar(ctx, i, ctx->event.steps_total ? (ctx->event.steps_total - 1u) >> 4 : 0u);
        for (v = 0; v < BRK_LY_SV; v++)
            if (ctx->layer.shots[v].shot >= 0 && (!ctx->layer.shot_sources[ctx->layer.shots[v].shot].d || ctx->layer.shots[v].shot == ctx->handoff.cut_active_shot)) {
                if (ctx->layer.shots[v].shot == ctx->handoff.cut_active_shot)
                    ctx->handoff.cut_complete = 1u;        /* a pack/source refresh completes the handoff instead of stranding it */
                ctx->layer.shots[v].shot = -1;
            }
    }
    for (i = 0; i < BRK_LY_LOOPS; i++) { /* the main loop's wants: at once, or at their point (stopped: at once) */
        uint32_t w = ctx->layer.loop_want[i];
        if (w >> 8 != ctx->layer.loop_want_seen[i]) {
            uint32_t j, q;
            ctx->layer.loop_want_seen[i] = w >> 8;
            ctx->layer.loops[i].pon = (uint8_t)(w & 1u);
            ctx->layer.loops[i].pq = (uint8_t)(w >> 1 & 3u);
            ctx->layer.loops[i].pend = 1u;
            if (ctx->layer.loops[i].pon) {
                uint32_t group = ctx->layer.loop_config[i] >> 26 & 3u;
                for (j = 0; j < BRK_LY_LOOPS; j++) {
                    if (j == i || (ctx->layer.loop_config[j] >> 26 & 3u) != group ||
                        (!ctx->layer.loops[j].on && !(ctx->layer.loops[j].pend && ctx->layer.loops[j].pon)))
                        continue;
                    q = ctx->layer.loops[i].pq;
                    if (!playing || !q)
                        ctx->layer.loops[j].on = ctx->layer.loops[j].pon = ctx->layer.loops[j].pend = 0u;
                    else {
                        ctx->layer.loops[j].pon = 0u;
                        ctx->layer.loops[j].pq = (uint8_t)q;
                        ctx->layer.loops[j].pend = 1u;
                    }
                }
            }
            if (!playing || !ctx->layer.loops[i].pq || ctx->layer.loops[i].pon == ctx->layer.loops[i].on) {
                ctx->layer.loops[i].pend = 0u;
                if (ctx->layer.loops[i].pon && !ctx->layer.loops[i].on)
                    ctx->layer.loops[i].age = ctx->lifecycle.render_count;
                ctx->layer.loops[i].on = ctx->layer.loops[i].pon;
            }
        }
        if (ctx->layer.loop_restart[i] != ctx->layer.loop_restart_seen[i]) {
            ctx->layer.loop_restart_seen[i] = ctx->layer.loop_restart[i];
            ctx->layer.loops[i].pon = 1u;
            ctx->layer.loops[i].pq = LYQ_BAR;
            ctx->layer.loops[i].pend = (uint8_t)playing;
            ctx->layer.loops[i].restart = 1u;
            if (!playing) {
                ctx->layer.loops[i].on = 1u;
                ctx->layer.loops[i].restart = 0u;
                ly_bar(ctx, i, 0u);
            }
        }
    }
    for (v = 0; v < BRK_LY_LV; v++)      /* a voice quiet whose loop is off (or beyond the voices allowed): free */
        if (ctx->layer.loop_voice_map[v] >= 0) {
            ly_loop_t *l = &ctx->layer.loops[ctx->layer.loop_voice_map[v]];
            if ((!l->on || !ctx->layer.source[ctx->layer.loop_voice_map[v]].d || v >= nlv) && l->amp <= 0.0f) {
                l->vox = -1;
                ctx->layer.loop_voice_map[v] = -1;
            } else if (v >= nlv)
                l->on = 0u;
        }
    for (i = 0; i < BRK_LY_LOOPS; i++) { /* a loop on without a voice: a free one, else the oldest gives its up */
        ly_loop_t *l = &ctx->layer.loops[i];
        int32_t old = -1;
        if (!l->on || l->vox >= 0 || !ctx->layer.source[i].d)
            continue;
        for (v = 0; v < nlv; v++)
            if (ctx->layer.loop_voice_map[v] < 0)
                break;
        if (v < nlv) {
            ctx->layer.loop_voice_map[v] = (int8_t)i;
            l->vox = (int8_t)v;
            l->amp = 0.0f;
            ctx->layer.loop_decoders[v].b0 = LY_NONE;
            continue;
        }
        for (v = 0; v < nlv; v++)
            if (ctx->layer.loops[ctx->layer.loop_voice_map[v]].on &&
                (old < 0 || (int32_t)(ctx->layer.loops[ctx->layer.loop_voice_map[v]].age - ctx->layer.loops[ctx->layer.loop_voice_map[old]].age) < 0))
                old = (int32_t)v;
        if (old >= 0 && (int32_t)(ctx->layer.loops[ctx->layer.loop_voice_map[old]].age - l->age) < 0)
            ctx->layer.loops[ctx->layer.loop_voice_map[old]].on = 0u;   /* (it fades, then its voice is this one's) */
    }
    while (ctx->layer.shot_queue_read != ctx->layer.shot_queue_write) {               /* the shots' keys */
        uint32_t e = ctx->layer.shot_queue[ctx->layer.shot_queue_read % SQ_LEN], s = e & 15u, note = e >> 5 & 127u, q = ctx->layer.shot_config[s] >> 23 & 3u, md = ctx->layer.shot_config[s] >> 18 & 3u;
        ctx->layer.shot_queue_read++;
        if (e & 16u) {
            if (!playing || q == SHQ_NOW)
                ly_start_shot(ctx, s, note);
            else {
                for (v = 0; v < BRK_LY_SV; v++)
                    if (ctx->layer.pending_shots[v].shot < 0 || (ctx->layer.pending_shots[v].shot == (int8_t)s && ctx->layer.pending_shots[v].note == (uint8_t)note))
                        break;
                if (v < BRK_LY_SV) {
                    ctx->layer.pending_shots[v].shot = (int8_t)s;
                    ctx->layer.pending_shots[v].q = (uint8_t)q;
                    ctx->layer.pending_shots[v].note = (uint8_t)note;
                }
            }
        } else {
            for (v = 0; v < BRK_LY_SV; v++) {
                if (ctx->layer.shots[v].shot == (int8_t)s && (!ctx->layer.shots[v].chromatic || ctx->layer.shots[v].note == (uint8_t)note))
                    ctx->layer.shots[v].held = 0u;
                if (ctx->layer.pending_shots[v].shot == (int8_t)s && ctx->layer.pending_shots[v].note == (uint8_t)note && (md != SHM_ONE || ctx->layer.instruments[s].chromatic))
                    ctx->layer.pending_shots[v].shot = -1;   /* (let go before its point: never heard) */
            }
        }
    }
    for (v = nsv; v < BRK_LY_SV; v++)    /* the voices beyond those allowed: quiet */
        if (ctx->layer.shots[v].shot >= 0)
            ctx->layer.shots[v].rel = 1u;
}
void brk_layer_step(brk_engine_context_t *ctx, uint32_t st)
{
    uint32_t i, wl, e = ctx->scheduler.step >= 0 && ctx->scheduler.step < (int32_t)BRK_MAX_STEPS ? ctx->control.pattern[ctx->scheduler.step].rsv[0] : 0u;
    for (i = 0; i < BRK_LY_SV; i++)      /* the pattern's last hit (GATE, LOOP): a ctx->scheduler.step long */
        if (ctx->layer.shots[i].held == 2u)
            ctx->layer.shots[i].held = 0u;
    if (e > BRK_EV_SHOT0 + BRK_LY_SHOTS && e <= BRK_EV_OFF0 + BRK_LY_LOOPS) {   /* a loop on (its group's others
                                          * off) or off, here: the ctx->scheduler.step is its point */
        uint32_t j = (e - BRK_EV_SHOT0 - BRK_LY_SHOTS - 1u) % BRK_LY_LOOPS, on = e <= BRK_EV_ON0 + BRK_LY_LOOPS,
                 g = ctx->layer.loop_config[j] >> 26 & 3u;
        if (on)
            for (i = 0; i < BRK_LY_LOOPS; i++)
                if (i != j && (ctx->layer.loop_config[i] >> 26 & 3u) == g)
                    ctx->layer.loops[i].on = ctx->layer.loops[i].pon = ctx->layer.loops[i].pend = 0u;
        if (on && !ctx->layer.loops[j].on)
            ctx->layer.loops[j].age = ctx->lifecycle.render_count;
        ctx->layer.loops[j].on = ctx->layer.loops[j].pon = (uint8_t)on;
        ctx->layer.loops[j].pend = 0u;
    }
    for (i = 0; i < BRK_LY_LOOPS; i++) {
        ly_loop_t *l = &ctx->layer.loops[i];
        if (l->pend) {
            uint32_t q = l->pq;
            ly_win(ctx, i, &wl);
            if ((q == LYQ_BEAT && !(st & 3u)) || (q == LYQ_BAR && !(st & 15u)) ||
                (q == LYQ_LOOP && !(st % (16u * (ctx->layer.source[i].d ? wl : 1u))))) {
                l->pend = 0u;
                if (l->pon && !l->on)
                    l->age = ctx->lifecycle.render_count;
                l->on = l->pon;
            }
        }
        if (!(st & 15u)) {
            if (l->on && l->restart) {
                ly_bar(ctx, i, 0u);
                l->restart = 0u;
            } else
                ly_bar(ctx, i, st >> 4);
        }
    }
    for (i = 0; i < BRK_LY_SV; i++)
        if (ctx->layer.pending_shots[i].shot >= 0 && (ctx->layer.pending_shots[i].q == SHQ_16 || !(st & 3u))) {
            ly_start_shot(ctx, (uint32_t)ctx->layer.pending_shots[i].shot, ctx->layer.pending_shots[i].note);
            ctx->layer.pending_shots[i].shot = -1;
        }
    if (e > BRK_EV_SHOT0 && e <= BRK_EV_SHOT0 + BRK_LY_SHOTS) {   /* the pattern's shot: at once (the ctx->scheduler.step is its
                                          * point), let go at the next ctx->scheduler.step */
        ly_shot_t *o = ly_start_shot(ctx, e - BRK_EV_SHOT0 - 1u, ctx->layer.instruments[e - BRK_EV_SHOT0 - 1u].root);
        if (o)
            o->held = 2u;
    }
}
float brk_layer_sample(brk_engine_context_t *ctx, int playing, float sl, float half, float tape_speed)
{
    float y = 0.0f, ys = 0.0f, cut = 1.0f;
    uint32_t i, v, nsv = ctx->layer.voice_config >> 4;
    for (i = 0; i < BRK_LY_LOOPS; i++) {
        ly_loop_t *l = &ctx->layer.loops[i];
        const uint8_t *d = ctx->layer.source[i].d;
        uint32_t c = ctx->layer.loop_config[i];
        if (!d)
            continue;
        if (l->vox >= 0) {
            float want = l->on && playing && ctx->lifecycle.overlay_enable ? (float)(c & 127u) * 0.01f : 0.0f, x;
            int32_t f = (int32_t)(c >> 7 & 127u) - 50;
            uint32_t len = ctx->layer.source[i].len, ip;
            l->amp += l->amp < want ? LY_FADE : l->amp > want ? -LY_FADE : 0.0f;
            if (l->amp < 0.0f || (want <= 0.0f && l->amp < LY_FADE))
                l->amp = l->amp < 0.0f || want <= 0.0f ? 0.0f : l->amp;
            if (l->amp > 0.0f) {
                ly_dec_t *dv = &ctx->layer.loop_decoders[l->vox];
                const adpcm_state_t *ck = ctx->layer.checkpoints + ctx->layer.source[i].ck0;
                float fr;
                if (l->pos >= (float)len || l->pos < 0.0f)
                    l->pos = 0.0f;
                ip = (uint32_t)l->pos;
                fr = l->pos - (float)ip;
                x = (float)ly_at(dv, d, len, ip, ck);
                if (ip + 1u < len)
                    x += ((float)ly_at(dv, d, len, ip + 1u, ck) - x) * fr;
                if (f) {                 /* its filter: one pole, low-pass 16 kHz .. 90 Hz, high-pass 30 Hz .. 5 kHz */
                    float a = (f < 0 ? 16000.0f : 30.0f) * brk_exp2f((float)f * 0.15f) * 1.4247e-4f;
                    l->lp += (x - l->lp) * (a < 1.0f ? a : 1.0f);
                    x = f < 0 ? l->lp : x - l->lp;
                }
                y += x * l->amp;
            }
        }
        if (playing)                     /* on the bars, with the tempo, HALF and the tape */
            l->pos += (float)ctx->layer.source[i].len / ((float)ctx->layer.source[i].bars * 16.0f * sl) * half * tape_speed;
    }
    for (v = 0; v < BRK_LY_SV; v++) {
        ly_shot_t *o = &ctx->layer.shots[v];
        if (v >= nsv && o->shot != ctx->handoff.cut_active_shot)
            continue;                /* keep a transition fill alive if the user lowers the shot voice count */
        uint32_t c, len, ip, md;
        const uint8_t *d;
        float x, fr;
        if (o->shot < 0)
            continue;
        c = ctx->layer.shot_config[o->shot];
        d = ctx->layer.shot_sources[o->shot].d;
        len = ctx->layer.shot_sources[o->shot].len;
        md = c >> 18 & 3u;
        if (!d) {
            if (ctx->handoff.cut_active_shot == o->shot)
                ctx->handoff.cut_complete = 1u;            /* pack removal cannot strand a muted break transition */
            o->shot = -1;
            continue;
        }
        if (o->shot == ctx->handoff.cut_active_shot)
            o->rel = 0u;                  /* a queued break handoff must not be stranded by STOP / choke */
        if (o->chromatic) {
            if ((o->rel || !o->held) && o->env_stage != 3u) {
                uint32_t rs = (uint32_t)(5u + ctx->layer.instruments[(uint32_t)o->shot].release * ctx->layer.instruments[(uint32_t)o->shot].release * 3000u / 16129u) * BRK_SR / 1000u;
                o->env_stage = 3u; o->env_r = o->env / (float)(rs ? rs : 1u);
            }
            if (o->env_stage == 1u) { o->env += o->env_a; if (o->env >= 1.0f) { o->env = 1.0f; o->env_stage = 2u; } }
            else if (o->env_stage == 2u) { o->env -= o->env_d; if (o->env <= (float)o->sustain / 127.0f) { o->env = (float)o->sustain / 127.0f; o->env_stage = 0u; } }
            else if (o->env_stage == 3u) { o->env -= o->env_r; if (o->env <= 0.0f) { o->env = 0.0f; if (ctx->handoff.cut_active_shot == o->shot) ctx->handoff.cut_complete = 1u; o->shot = -1; continue; } }
            if (o->amp < 1.0f) o->amp = o->amp + 0.05f > 1.0f ? 1.0f : o->amp + 0.05f;
        } else if (o->rel || (!o->held && md != SHM_ONE)) {
            o->amp -= LY_FADE;
            if (o->amp <= 0.0f) {
                if (ctx->handoff.cut_active_shot == o->shot)
                    ctx->handoff.cut_complete = 1u;
                o->shot = -1;
                continue;
            }
        } else if (o->amp < 1.0f)
            o->amp = o->amp + 0.05f > 1.0f ? 1.0f : o->amp + 0.05f;
        if (o->cut && !o->rel && (o->held || md == SHM_ONE))
            cut = 0.0f;
        ip = (uint32_t)o->pos;
        fr = o->pos - (float)ip;
        x = (float)ly_at(&o->dec, d, len, ip, 0);
        if (ip + 1u < len)
            x += ((float)ly_at(&o->dec, d, len, ip + 1u, 0) - x) * fr;
        ys += x * o->amp * o->env * (float)(c & 127u) * 0.01f;
        if (!o->chromatic) o->env *= o->dk;
        o->pos += o->inc * ctx->modifier.tape_speed * (ctx->layer.shot_sources[o->shot].bpm_x100 >= 4000u ? half : 1.0f);
        if (o->pos >= (float)len) {
            if (md == SHM_LOOP && (o->held || (o->chromatic && o->env_stage == 3u)) && !o->rel) {
                o->pos -= (float)len;
                o->dec.b0 = LY_NONE;
                if (!o->chromatic) o->env = 1.0f;
                else if (o->env_stage == 0u) o->env = (float)o->sustain / 127.0f;
            } else {
                if (ctx->handoff.cut_active_shot == o->shot)
                    ctx->handoff.cut_complete = 1u;
                o->shot = -1;
            }
        }
    }
    ctx->layer.cut += cut > ctx->layer.cut ? LY_FADE : cut < ctx->layer.cut ? -LY_FADE : 0.0f;
    if (ctx->layer.cut < 0.0f)
        ctx->layer.cut = 0.0f;
    if (ctx->layer.cut > 1.0f)
        ctx->layer.cut = 1.0f;
    ctx->layer.loop_level += (ctx->layer.loop_gain - ctx->layer.loop_level) * 0.002f;
    ctx->layer.shot_level += (ctx->layer.shot_gain - ctx->layer.shot_level) * 0.002f;
    ctx->layer.overlay_sample = ys * ctx->layer.shot_level;               /* (the shots alone, for brk_shots_out) */
    return y * ctx->layer.loop_level + ctx->layer.overlay_sample;
}
void brk_layer_status(brk_engine_context_t *ctx)
{
    uint32_t i, wl, v;
    ctx->lifecycle.layer_status.on = ctx->lifecycle.layer_status.pend = ctx->lifecycle.layer_status.busy = 0u;
    for (i = 0; i < BRK_LY_LOOPS; i++) {
        uint32_t ws = ly_win(ctx, i, &wl);
        float a = ctx->layer.source[i].d ? (float)ctx->layer.source[i].len / (float)ctx->layer.source[i].bars : 1.0f;
        ctx->lifecycle.layer_status.on |= (uint8_t)((ctx->layer.loops[i].on && ctx->layer.source[i].d) << i);
        ctx->lifecycle.layer_status.pend |= (uint8_t)(ctx->layer.loops[i].pend << i);
        if (ctx->layer.loops[i].amp > 0.0001f)
            ctx->lifecycle.layer_status.busy = 1u;
        ctx->lifecycle.layer_status.ph[i] = (uint8_t)brk_clampf((ctx->layer.loops[i].pos / a - (float)ws) / (float)wl * 256.0f, 0.0f, 255.0f);
    }
    ctx->lifecycle.layer_status.shots = 0u;
    for (v = 0; v < BRK_LY_SV; v++)
        if (ctx->layer.shots[v].shot >= 0) {
            ctx->lifecycle.layer_status.shots |= (uint16_t)(1u << ctx->layer.shots[v].shot);
            ctx->lifecycle.layer_status.busy = 1u;
        }
    ctx->lifecycle.layer_status.cut = ctx->layer.cut < 0.5f;
}

int brk_layer_start_shot(brk_engine_context_t *ctx, uint32_t s, uint32_t note)
{
    return ly_start_shot(ctx, s, note) != 0;
}
