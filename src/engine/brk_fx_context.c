/* SPDX-License-Identifier: MPL-2.0 */
/* Caller-owned FX context lifecycle and control API. */
#include "choppah/engine/brk_fx.h"
#include "choppah/engine/brk.h"
#include "choppah/engine/brk_math.h"
#include "internal/brk_fx_internal.h"
#include <string.h>

#if defined(__clang__)
#define BRK_COLD __attribute__((noinline, minsize))
#else
#define BRK_COLD __attribute__((noinline, cold))
#endif

#ifndef CHOPPAH_NO_LEGACY_DEFAULT_CONTEXT
/* Default compatibility FX state. Context-only consumers omit this second full FX engine. */
static fx_engine_state_t fx_engine = {
    .control = {.bpm = 170.0f, .wet_override = -1.0f},
    .slots = {.watch = BRK_FX_ALL},
    .master = {.limiter_gain = 1.0f},
    .reverb = {.g1 = 0.75f, .g2 = 0.625f, .exc = (float)BRK_RV_EXC, .width = 1.0f},
    .dub = {.chain_slot = BRK_FX_SLOTS},
    .route = {.dj = 1u, .wet = {1.0f, 1.0f, 1.0f, 1.0f}, .pads = 1.0f, .out = 1.0f}
};

/* Internal, read-only handle used by the legacy compatibility facade. */
brk_fx_context_t *const brk_fx_default_context_ptr = (brk_fx_context_t *)&fx_engine;
#endif /* !CHOPPAH_NO_LEGACY_DEFAULT_CONTEXT */

void brk_fx_overload_ctx(brk_fx_context_t *ctx){
    fx_engine_state_t *state = (fx_engine_state_t *)ctx; state->load.overload = 1u; }uint32_t brk_fx_shed_ctx(brk_fx_context_t *ctx){
    fx_engine_state_t *state = (fx_engine_state_t *)ctx; return state->load.level; }void brk_fx_watch_ctx(brk_fx_context_t *ctx, uint32_t slot){
    fx_engine_state_t *state = (fx_engine_state_t *)ctx; state->slots.watch = slot; }void brk_fx_set_fxx_ctx(brk_fx_context_t *ctx, uint32_t slot, const brk_fxx_t *x){
    fx_engine_state_t *state = (fx_engine_state_t *)ctx;
    if (slot < BRK_FX_ALL)
        *(brk_fxx_t *)&state->slots.fxx[slot] = *x;
}BRK_COLD void brk_fx_meter_ctx(brk_fx_context_t *ctx, uint32_t slot, brk_fx_meter_t *m){
    fx_engine_state_t *state = (fx_engine_state_t *)ctx;
    uint32_t i, live = slot < BRK_FX_ALL;
    m->in = live ? state->slots.mod[slot].in : 0.0f;
    m->out = live ? state->slots.mod[slot].out : 0.0f;
    m->mod = live ? state->slots.mod[slot].mod : 0.0f;
    m->ph = live ? state->slots.mod[slot].ph : 0.0f;
    for (i = 0; i < 4u; i++)
        m->p[i] = live ? state->slots.mod[slot].p[i] : 0.0f;
}

void brk_fx_delay_buffer_ctx(brk_fx_context_t *ctx, int16_t *buf, uint32_t n){
    fx_engine_state_t *state = (fx_engine_state_t *)ctx;
    uintptr_t a = ((uintptr_t)buf + 3u) & ~(uintptr_t)3u, head = (sizeof(dub_t) * BRK_DUB_LIVE + 3u) & ~3u;
    uint32_t i;
    state->dub.lines = 0;
    state->dub.mem = 0;
    state->dub.total = 0u;
    state->dub.pad_gate = state->dub.vsend = 0.0f;
    if (!buf || (uint32_t)(a - (uintptr_t)buf) + head + 4u * 64u > 2u * n)
        return;
    for (i = 0; i < n; i++)
        buf[i] = 0;
    state->dub.mem = (int16_t *)(a + head);
    state->dub.total = (n - (uint32_t)((uintptr_t)state->dub.mem - (uintptr_t)buf) / 2u) / 2u;
    state->dub.lines = (dub_t *)a;                    /* fixed halves: the chain's from the head, the pad's to the tail */
    state->dub.lines[BRK_DUB_CHAIN] = (dub_t){.s = {0}, .c = {0}, .buf = 0, .n = 0u};
    state->dub.lines[BRK_DUB_PAD] = (dub_t){.s = {0}, .c = {0}, .buf = 0, .n = 0u};
    state->dub.lines[BRK_DUB_CHAIN].buf = state->dub.mem;
    state->dub.lines[BRK_DUB_PAD].buf = state->dub.mem + 2u * (state->dub.total / 2u);
    state->dub.lines[BRK_DUB_CHAIN].n = state->dub.lines[BRK_DUB_PAD].n = state->dub.total / 2u;
}void brk_fx_set_dub_ctx(brk_fx_context_t *ctx, uint32_t instance, const brk_dub_params_t *params){
    fx_engine_state_t *state = (fx_engine_state_t *)ctx;
    if (instance < BRK_DUB_LIVE && params)
        *(brk_dub_params_t *)&state->dub.settings[instance] = *params;
}int brk_fx_dub_available_ctx(brk_fx_context_t *ctx, uint32_t instance){
    fx_engine_state_t *state = (fx_engine_state_t *)ctx;
    return state->dub.lines && instance < BRK_DUB_LIVE && state->dub.lines[instance].n >= 64u;
}float brk_fx_dub_level_ctx(brk_fx_context_t *ctx, uint32_t instance){
    fx_engine_state_t *state = (fx_engine_state_t *)ctx;
    return brk_fx_dub_available_ctx(ctx, instance) ? state->dub.lines[instance].s.meter : 0.0f;
}float brk_fx_dub_capped_ms_ctx(brk_fx_context_t *ctx, uint32_t instance){
    fx_engine_state_t *state = (fx_engine_state_t *)ctx;
    return brk_fx_dub_available_ctx(ctx, instance) && state->dub.lines[instance].c.capped ? state->dub.lines[instance].c.time * (1000.0f / 22050.0f) : 0.0f;
}
void brk_fx_tempo_ctx(brk_fx_context_t *ctx, float bpm){
    fx_engine_state_t *state = (fx_engine_state_t *)ctx; state->control.bpm = brk_clampf(bpm, 40.0f, 300.0f); }float brk_fx_dj_now_ctx(brk_fx_context_t *ctx){
    fx_engine_state_t *state = (fx_engine_state_t *)ctx; return state->master.dj_position; }BRK_COLD void brk_fx_init_ctx(brk_fx_context_t *ctx){
    fx_engine_state_t *state = (fx_engine_state_t *)ctx;
    state->control.wet_override = -1.0f;
    brk_fx_reverb_clear(&state->reverb);
    brk_fx_t d;
    brk_mbc_t m;
    uint32_t k;
    brk_fx_defaults(&d);
    brk_fx_set_ctx(ctx, &d);
    for (k = 0; k < BRK_DUB_LIVE; k++) {
        brk_dub_params_t dp;
        brk_fx_dub_preset(0u, &dp);
        brk_fx_set_dub_ctx(ctx, k, &dp);
    }
    brk_mbc_defaults(&m);
    for (k = 0; k < BRK_FX_SLOTS; k++) {
        brk_fxx_t x;
        brk_fxslot_t e;
        if (k >= BRK_FX_SAVED) {         /* 5 and 6: empty */
            brk_fx_slot_defaults(&e, FXT_EMPTY);
            brk_fx_set_ext_ctx(ctx, k, &e);
        }
        brk_fxx_defaults(&x, k < BRK_FX_SAVED ? d.slot[k].type : FXT_EMPTY);
        brk_fx_set_mbc_ctx(ctx, k, &m);
        brk_fx_set_fxx_ctx(ctx, k, &x);
    }
}void brk_fx_set_ctx(brk_fx_context_t *ctx, const brk_fx_t *p){
    fx_engine_state_t *state = (fx_engine_state_t *)ctx;
    *(brk_fx_t *)&state->control.settings = *p;             /* written whole from the main loop; the render copies it per block */
}void brk_fx_set_wet_override_ctx(brk_fx_context_t *ctx, float wet){
    fx_engine_state_t *state = (fx_engine_state_t *)ctx;
    state->control.wet_override = wet < 0.0f ? -1.0f : brk_clampf(wet, 0.0f, 1.0f);
}void brk_fx_set_ext_ctx(brk_fx_context_t *ctx, uint32_t k, const brk_fxslot_t *s){
    fx_engine_state_t *state = (fx_engine_state_t *)ctx;
    if (k >= BRK_FX_SAVED && k < BRK_FX_SLOTS)
        *(brk_fxslot_t *)&state->slots.ext_settings[k - BRK_FX_SAVED] = *s;
}void brk_fx_hits_ctx(brk_fx_context_t *ctx, const uint16_t *soff, const uint8_t *sidx, uint32_t ns, const uint16_t *roff, const uint8_t *rbits,
                 uint32_t nr){
    fx_engine_state_t *state = (fx_engine_state_t *)ctx;
    uint32_t i;
    state->slots.pending_hits.step_count = (uint8_t)(ns < BG_HITS ? ns : BG_HITS);
    state->slots.pending_hits.role_count = (uint8_t)(nr < BG_HITS ? nr : BG_HITS);
    for (i = 0; i < state->slots.pending_hits.step_count; i++) {
        state->slots.pending_hits.step_offset[i] = soff[i];
        state->slots.pending_hits.step_index[i] = sidx[i];
    }
    for (i = 0; i < state->slots.pending_hits.role_count; i++) {
        state->slots.pending_hits.role_offset[i] = roff[i];
        state->slots.pending_hits.role_bits[i] = rbits[i];
    }
}void brk_fx_pad_buffer_ctx(brk_fx_context_t *ctx, void *mem){
    fx_engine_state_t *state = (fx_engine_state_t *)ctx;
    uint32_t v;
    state->slots.pad_on = 0u;
    for (v = BRK_FX_SAVED; v < BRK_FX_ALL; v++) {
        state->slots.external[v - BRK_FX_SAVED] = mem ? (slot_st_t *)((uint8_t *)mem + (v - BRK_FX_SAVED) * BRK_PAD_ST_BYTES) : 0;
        if (slot_state(&state->slots, v))
            slot_state(&state->slots, v)->type = 0xFFu;         /* (its state from nothing when it first plays) */
    }
}void brk_fx_set_pad_ctx(brk_fx_context_t *ctx, uint32_t v, const brk_fxslot_t *s, uint32_t on){
    fx_engine_state_t *state = (fx_engine_state_t *)ctx;
    brk_fxslot_t c = *s;
    if (v >= BRK_PAD_V)
        return;
    if (c.type >= BRK_NFXT || c.type == FXT_MBCOMP)
        c.type = FXT_EMPTY;              /* (no MB COMP on a pad: its detail is the chain's) */
    *(brk_fxslot_t *)&state->slots.pad_settings[v] = c;
    state->slots.pad_on = on ? state->slots.pad_on | 1u << v : state->slots.pad_on & ~(1u << v);
}uint32_t brk_fx_pad_busy_ctx(brk_fx_context_t *ctx){
    fx_engine_state_t *state = (fx_engine_state_t *)ctx; return state->slots.pad_busy | state->slots.pad_on; }/* ROUTE and layer inputs published by the main loop, consumed at the next render block. */
void brk_fx_layer_ctx(brk_fx_context_t *ctx, const float *lay){
    fx_engine_state_t *state = (fx_engine_state_t *)ctx; state->route.layer = lay; }BRK_COLD void brk_fx_sources_ctx(brk_fx_context_t *ctx, const float *fills, const float *loops, const float *shots){
    fx_engine_state_t *state = (fx_engine_state_t *)ctx;
    state->route.sources[0] = fills;
    state->route.sources[1] = loops;
    state->route.sources[2] = shots;
}BRK_COLD void brk_fx_route_ctx(brk_fx_context_t *ctx, const uint8_t *at, const float *wet, uint32_t dj, float pads, float out){
    fx_engine_state_t *state = (fx_engine_state_t *)ctx;
    uint32_t s, a = 0u;
    for (s = 0; s < BRK_SRC; s++) {
        a |= (uint32_t)(at[s] < BRK_FX_SLOTS ? at[s] : BRK_FX_SLOTS - 1u) << (s * 4u);
        state->route.wet[s] = brk_clampf(wet[s], 0.0f, 1.0f);
    }
    state->route.positions = a;
    state->route.dj = dj;
    state->route.pads = brk_clampf(pads, 0.0f, 1.0f);
    state->route.out = brk_clampf(out, 0.0f, 4.0f);
}

BRK_COLD void brk_fx_mb_meter_ctx(brk_fx_context_t *ctx, uint32_t slot, float *gr, float *lvl){
    fx_engine_state_t *state = (fx_engine_state_t *)ctx;
    uint32_t b, live = slot < BRK_FX_SLOTS && slot_state(&state->slots, slot) && state->slots.config[slot].on && state->slots.config[slot].type == FXT_MBCOMP &&
                       slot_state(&state->slots, slot)->type == FXT_MBCOMP;
    for (b = 0; b < MB_BANDS; b++) {     /* (single words, read from the main loop) */
        gr[b] = live ? slot_state(&state->slots, slot)->mb_g[b] : 1.0f;
        lvl[b] = live ? slot_state(&state->slots, slot)->mb_env[b] : 0.0f;
    }
}
