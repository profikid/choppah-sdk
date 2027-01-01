/* SPDX-License-Identifier: MPL-2.0 */
/* FX block orchestration: publish block configuration, assemble routing, then enter the audio-RAM renderer. */
#define BRK_ENGINE 1
#include "choppah/engine/brk.h"
#include "choppah/engine/brk_math.h"
#include "internal/brk_fx_internal.h"

#if defined(__clang__)
#define BRK_COLD __attribute__((noinline, minsize))
#else
#define BRK_COLD __attribute__((noinline, cold))
#endif

/* slot k's extras for its effect t this block: as set, or t's defaults when they are another effect's */
BRK_COLD static void fxx_get(fx_slot_state_pool_t *pool, uint32_t k, uint32_t t, brk_fxx_t *out)
{
    *out = *(const brk_fxx_t *)&pool->fxx[k];
    if (out->type != t)
        brk_fxx_defaults(out, (int)t);
}
/* a slot's modulator, once a block: its phase on the tempo, S&H's new value each cycle, ENV the slot's input followed
 * (-36 .. 0 dB as 0..1); the setting it targets moved by it (the render's copy of the slot: fresh each block); the
 * meters */
static brk_fxslot_t *slot_of(fx_slot_state_pool_t *pool, uint32_t k)
{
    return k < BRK_FX_SAVED ? &pool->render.slot[k] : k < BRK_FX_SLOTS ? &pool->ext_render[k - BRK_FX_SAVED] : &pool->pad_render[k - BRK_FX_SLOTS];
}


/* the block's samples and slots: app RAM on the FM-1; its audio helpers stay in RAM too */
/* (called through a pointer: the flash's code is out of a direct call's reach of the RAM's) */
static void (*volatile fx_samples_p)(const fx_q_t *, const float *, const float *, const float *, const float *,
                                     const float *, float *, float *, uint32_t) = brk_fx_samples;

/* the buses in an order that has each ready before what it feeds, with their slots; those nothing goes into left out */
BRK_COLD static void fx_order(fx_runtime_context_t *runtime, fx_q_t *q, int thru)
{
    const fx_slot_state_pool_t *pool = runtime->slots;
    const fx_route_state_t *route = runtime->route;
    brk_fx_buses_t b;
    uint32_t k, p, i, done = 0u, fed = thru ? 1u : 0u, out[BRK_BUSES + 1u];
    if (route->bused)
        b = route->buses;
    else {
        uint8_t at[BRK_SRC];
        for (k = 0; k < BRK_SRC; k++)
            at[k] = (uint8_t)(route->positions >> (k * 4u) & 7u);
        brk_fx_buses_from_route(&b, at);
    }
#define BUS_OF(v) ((uint32_t)(v) < BRK_BUSES ? (uint32_t)(v) : BRK_BUSES)
    for (k = 0; k < BRK_SRC; k++) {
        q->sb[k] = (uint8_t)BUS_OF(b.src[k]);
        q->st[k] = (uint8_t)BUS_OF(b.send_to[k]);
        q->sn[k] = q->st[k] < BRK_BUSES ? (float)route->send[k] * 0.01f : 0.0f;
        if (q->sp[k])
            fed |= 1u << q->sb[k] | (q->sn[k] > 0.0f ? 1u << q->st[k] : 0u);
    }
    for (k = 0; k < BRK_BUSES; k++) {
        q->into[k] = (uint8_t)BUS_OF(b.into[k]);
        q->bl[k] = (float)b.level[k] * 0.01f;
        q->bw[k] = (float)b.wet[k] * 0.01f;
        out[k] = 1u << q->into[k];
    }
    out[BRK_BUSES] = 0u;
    for (k = 0; k < BRK_FX_SLOTS; k++) {
        uint32_t t = pool->config[k].type, in = BUS_OF(b.slot[k] >> 4);
        q->to[k] = b.slot_to[k] <= BRK_BUSES + 1u ? b.slot_to[k] : 0u;
        q->nodry[k] = b.nodry >> k & 1u;
        q->apart[k] = q->to[k] || q->nodry[k];
        /* (DUB and REVERB come beside what went in; an EQ is all its own; the others by their MIX) */
        q->kd[k] = t == FXT_DELAY || t == FXT_REVERB ? 1.0f : t == FXT_EQ ? 0.0f : 1.0f - pool->config[k].mix;
        if (pool->config[k].on) {
            fed |= 1u << in;             /* (a tail rings on, a throw comes in) */
            if (q->to[k])
                out[in] |= 1u << (q->to[k] - 1u);
        }
    }
    q->nseq = 0u;
    for (i = 0; i <= BRK_BUSES; i++) {
        uint32_t n = BRK_BUSES, a;
        for (k = BRK_BUSES; k-- > 0u;) { /* the first bus left that no other one left feeds (a ring: the last looked at) */
            uint32_t waits = 0u;
            if (done >> k & 1u)
                continue;
            for (a = 0; a < BRK_BUSES; a++)
                waits |= a != k && !(done >> a & 1u) ? out[a] >> k & 1u : 0u;
            if (!waits || n == BRK_BUSES)
                n = k;
        }
        done |= 1u << n;
        if (n < BRK_BUSES && !(fed >> n & 1u))
            continue;
        fed |= out[n];
        q->seq[q->nseq++] = (uint8_t)(FXO_BUS + n);
        for (p = 0; p < 8u; p++)
            for (k = 0; k < BRK_FX_SLOTS; k++)
                if (BUS_OF(b.slot[k] >> 4) == n && (b.slot[k] & 7u) == p) {
                    if (pool->config[k].on)
                        q->seq[q->nseq++] = (uint8_t)k;
                    else if (q->nodry[k] && q->kd[k] == 1.0f && pool->config[k].type)   /* DUB, REVERB bypassed: no tail */
                        q->seq[q->nseq++] = FXO_MUTE;
                }
        if (n < BRK_BUSES)
            q->seq[q->nseq++] = (uint8_t)(FXO_END + n);
    }
    q->seq[q->nseq++] = FXO_POST;
    for (k = BRK_FX_SLOTS; k < BRK_FX_ALL; k++)
        if (pool->config[k].on)
            q->seq[q->nseq++] = (uint8_t)k;
}

#if BRK_FX_SHED_BY_COST
/* the overload guard: which slots are off this block, and which fade out (still run) or in */
BRK_COLD static void fx_guard(fx_runtime_context_t *runtime, fx_q_t *q)
{
    /* an effect's cost against the others' (instructions a sample / 8, measured on the host) */
    static const uint8_t COST[BRK_NFXT] = {0, 12, 5, 12, 7, 20, 17, 14, 48, 33, 26, 0, 35, 12, 18, 14};
    fx_slot_state_pool_t *pool = runtime->slots;
    fx_load_state_t *g = runtime->load;
    uint32_t k, i, want = 0u, off = 0u, was = g->off;
    for (k = 0; k < BRK_FX_ALL; k++)
        if (pool->config[k].on)
            want += COST[pool->config[k].type];
    if (g->armed)
        g->armed--;
    if (g->overload) {
        g->overload = 0u;
        if (!g->armed)
            g->armed = SHED_ARMED;       /* (one late block alone: a page drawn, the flash read) */
        else if (g->armed <= SHED_ARMED) {
            g->armed = SHED_ARMED + 4u;
            if (g->level < BRK_FX_ALL)
                g->level++;
            g->hold = g->hold ? g->hold < 16u * SHED_BLOCKS ? 2u * g->hold : g->hold : SHED_BLOCKS;
            g->blocks_remaining = g->hold;
            g->cost = want;
        }
    } else if (g->hold) {
        if (want < g->cost)              /* (something taken off: try them all) */
            g->blocks_remaining = 1u;
        if (!--g->blocks_remaining) {
            g->blocks_remaining = g->hold;
            if (g->level)
                g->level--;
            else
                g->hold = 0u;
        }
    }
    for (i = g->level; i; i--) {
        uint32_t top = 0u, at = 0u;
        for (k = 0; k < BRK_FX_ALL; k++)
            if (pool->config[k].on && !(off >> k & 1u) && COST[pool->config[k].type] >= top) {
                top = COST[pool->config[k].type];
                at = 1u << k;            /* (as heavy: the later one, a pad before a slot) */
            }
        off |= at;
    }
    for (k = 0; k < BRK_FX_ALL; k++) {
        slot_c_t *c = &pool->config[k];
        if (!(off >> k & 1u) || !(was >> k & 1u))
            continue;                    /* (on, or fading out: it runs) */
        c->on = 0u;
        slot_state(pool, k)->type = 0xFFu;   /* (back from nothing, not with the tail it had) */
        if (k >= BRK_FX_SLOTS)
            pool->pad_gate[k - BRK_FX_SLOTS] = 0.0f;   /* (let go meanwhile: it is quiet already) */
        if (k < BRK_FX_SLOTS && c->type == FXT_DELAY)
            runtime->dub->lines[BRK_DUB_CHAIN].s = (dl_state_t){0};
    }
    q->fade_out = off & ~was;
    q->fade_in = was & ~off;
    g->off = off;
}
#endif

BRK_COLD void brk_fx_process_state(fx_engine_state_t *ctx, const float *in, const float *thru, const float *echo, const float *verb, const float *post,
                              float *l, float *r, uint32_t n, uint32_t pads)
{
    uint32_t k;
    fx_block_state_t block = {0};
    fx_runtime_context_t runtime = {&ctx->control, &ctx->slots, &ctx->master, &ctx->reverb, &ctx->dub, &ctx->load, &ctx->route};
    fx_slot_state_pool_t *pool = runtime.slots;
    dub_pool_t *dub = runtime.dub;
    svf_c djc;
    float dj, dj_hz, wet;
    int dj_hp, throw = (pads >> PAD_FILTER) & 1u, dub_on = (pads >> PAD_DUB) & 1u;
    uint32_t pads_on;
    block.hits = pool->pending_hits;
    runtime.slots->render = *(const brk_fx_t *)&runtime.control->settings;
    for (k = 0; k < BRK_FX_SLOTS - BRK_FX_SAVED; k++)
        pool->ext_render[k] = *(const brk_fxslot_t *)&pool->ext_settings[k];
    for (dub->chain_slot = 0; dub->chain_slot < BRK_FX_SLOTS && slot_of(pool, dub->chain_slot)->type != FXT_DELAY; dub->chain_slot++)
        ;
    if (dub->lines) {                           /* the two DUBs' settings (their lines fixed halves) */
        brk_dub_params_t pc = *(const brk_dub_params_t *)&dub->settings[BRK_DUB_CHAIN];
        brk_dub_params_t pp = *(const brk_dub_params_t *)&dub->settings[BRK_DUB_PAD];
        if (dub->chain_slot >= BRK_FX_SLOTS && dub->lines[BRK_DUB_CHAIN].s.fill)
            dub->lines[BRK_DUB_CHAIN].s = (dl_state_t){0};
        for (k = 0; k < BRK_DUB_LIVE; k++) {
            dub_t *d = &dub->lines[k];
            brk_fx_delay_settings(&d->c, k == BRK_DUB_CHAIN ? &pc : &pp, d->n, runtime.control->bpm);
            if (d->s.time_s <= 0.0f)
                d->s.time_s = d->c.time;
            d->s.meter *= 0.84f;
        }
    }
    wet = runtime.control->wet_override < 0.0f ? brk_clampf(runtime.slots->render.wet, 0.0f, 1.0f) : brk_clampf(runtime.control->wet_override, 0.0f, 1.0f);
    /* the FILTER pad throws the DJ filter to its target at its speed, with its resonance */
    dj = throw ? brk_clampf(runtime.slots->render.flt_target, -1.0f, 1.0f) : brk_clampf(runtime.slots->render.dj, -1.0f, 1.0f);
    runtime.master->dj_position += (dj - runtime.master->dj_position) * (throw ? 0.01f + 0.3f * brk_clampf(runtime.slots->render.flt_speed, 0.0f, 1.0f) : 0.3f);
    dj_hp = runtime.master->dj_position > 0.0f;
    /* -1 .. 0: low-pass 18 kHz down to 80 Hz; 0 .. 1: high-pass 20 Hz up to 6 kHz (exponential sweeps) */
    dj_hz = dj_hp ? 20.0f * brk_exp2f_c(runtime.master->dj_position * 8.2f) : 18000.0f * brk_exp2f_c(runtime.master->dj_position * 7.8f);
    djc = brk_fx_svf_coef(dj_hz, throw ? brk_clampf(runtime.slots->render.flt_res, 0.0f, 0.95f) : 0.35f);
    block.reverb_taken = 0;
    pads_on = pool->pad_on;
    for (k = 0; k < BRK_FX_ALL; k++) {   /* the chain's settings, then the pads', once a block (each modulated first) */
        brk_fxx_t xx;
        brk_fxslot_t *f;
        if (!slot_state(pool, k)) {                    /* (no state given: it passes the sound on) */
            pool->config[k].on = 0u;
            continue;
        }
        if (k >= BRK_FX_SLOTS) {         /* a pad's voice: off and silent, nothing to do */
            uint32_t v = k - BRK_FX_SLOTS, on = pads_on >> v & 1u;
            pool->pad_render[v] = *(const brk_fxslot_t *)&pool->pad_settings[v];
            if (!on && !(pool->pad_busy >> v & 1u)) {
                pool->config[k].on = 0u;
                pool->pad_gate[v] = 0.0f;
                pool->pad_busy &= ~(1u << v);
                continue;
            }
            if (!(pool->pad_busy >> v & 1u))
                slot_state(pool, k)->type = 0xFFu;     /* (sounding again from silence: its state from nothing) */
            pool->pad_busy |= 1u << v;
            pool->pad_render[v].on = 1u;
        }
        f = slot_of(pool, k);
        fxx_get(pool, k, f->type < BRK_NFXT ? f->type : FXT_EMPTY, &xx);
        brk_fx_modulation_block(&runtime, k, n, xx.x, f);
        brk_fx_slot_config_block(&runtime, &block, k, xx.x, f);
    }
#if !BRK_FX_SHED_BY_COST
    uint32_t i;
    if (runtime.load->overload && (!runtime.load->level || runtime.load->blocks_remaining < SHED_BLOCKS - 32u)) {   /* over: one more slot off (not twice in 0.2 s) */
        if (runtime.load->level < BRK_FX_ALL)
            runtime.load->level++;
        runtime.load->blocks_remaining = SHED_BLOCKS;
    } else if (runtime.load->level && !--runtime.load->blocks_remaining) {   /* 2 s clear: one back */
        runtime.load->level--;
        runtime.load->blocks_remaining = SHED_BLOCKS;
    }
    runtime.load->overload = 0u;
    for (k = BRK_FX_ALL, i = runtime.load->level; k-- > 0u && i;)   /* the last ones on, bypassed (the pads first) */
        if (pool->config[k].on) {
            pool->config[k].on = 0u;
            i--;
        }
#endif
    {
        fx_q_t q;
        q.fade_in = q.fade_out = 0u;
#if BRK_FX_SHED_BY_COST
        fx_guard(&runtime, &q);
#endif
        q.runtime = &runtime;
        q.block = &block;
        q.djc = djc;
        q.dub_chain = dub->chain_slot < BRK_FX_SLOTS && pool->config[dub->chain_slot].on;
        q.wet = wet;
        q.dj_hp = dj_hp;
        q.dub_on = dub_on;
        for (k = 0; k < BRK_PAD_V; k++) {
            q.pad_on[k] = (float)(pads_on >> k & 1u);
            q.pad_send[k] = (uint8_t)(pool->config[BRK_FX_SLOTS + k].type == FXT_REVERB || pool->config[BRK_FX_SLOTS + k].type == FXT_DELAY);
            q.pad_to[k] = (uint8_t)(pool->pad_render[k].rsv[0] < 3u ? pool->pad_render[k].rsv[0] : 0u);   /* its TARGET (LY-035) */
            pool->pad_peak[k] = 0.0f;
        }
        q.lay = runtime.route->layer;
        {                                /* ROUTE: the sources given (the break, the bass, LOOPS, SHOTS) */
            uint32_t dj = runtime.master->dj_position < -0.01f || runtime.master->dj_position > 0.01f ? runtime.route->dj : 0u;   /* (the DJ filter only while it filters) */
            q.djb = (uint8_t)(dj & 1u);
            for (k = 0; k < BRK_SRC; k++) {
                q.sp[k] = k ? runtime.route->sources[k - 1u] : in;
                q.sw[k] = runtime.route->wet[k];
                q.sf[k] = dj >> k & 1u ? (k ? &runtime.master->dj_source[k - 1u] : &runtime.master->dj_break) : 0;
            }
        }
        fx_order(&runtime, &q, thru != 0);
        q.pads = runtime.route->pads;
        q.out = runtime.route->out;
        fx_samples_p(&q, in, thru, echo, verb, post, l, r, n);
    }
    for (k = 0; k < BRK_PAD_V; k++)      /* a pad let go still sounds while it fades, or its tail rings */
        if (!(pads_on >> k & 1u) && pool->pad_gate[k] < 0.0003f && pool->pad_peak[k] < 0.0003f)
            pool->pad_busy &= ~(1u << k);
}