/* SPDX-License-Identifier: MPL-2.0 */
/* CHOPPAH's effects (brk_fx.h). */
#define BRK_ENGINE 1                     /* (slot_run runs from RAM on the FM-1: what it uses inlined, brk_math.h) */
#include "choppah/engine/brk_fx.h"
#include "choppah/engine/brk.h"
#include "choppah/engine/brk_math.h"
#include "internal/brk_fx_internal.h"
#include <string.h>

/* Block-rate maths has shared copies (brk_math.c); the per-sample helpers stay inline (BRK_INL) where practical. */
#define c_exp2 brk_exp2f_c
#define c_log2 brk_log2f_c
#define c_tan_pi brk_tan_pi_c
#if defined(__PI32V2__)
#define BRK_AUDIO_RAM __attribute__((noinline, section(".app_ram")))
#else
#define BRK_AUDIO_RAM __attribute__((noinline))
#endif
#if defined(__clang__)
#define BRK_SIZE_OPT __attribute__((minsize))
#else
#define BRK_SIZE_OPT
#endif
/* Block-rate settings and defaults favour size; the app's DSP units use -Os to fit the firmware image. */
#if defined(__clang__)
#define BRK_COLD __attribute__((noinline, minsize))
#else
#define BRK_COLD __attribute__((noinline, cold))
#endif                      /* a flanger's line: 5.8 ms (it reaches 230 samples back) */



const char *const BRK_FXT_NAME[BRK_NFXT] = {"EMPTY", "FILTER", "CRUNCH", "DRIVE", "PUNCH", "FLANGER", "RING MOD",
                                            "TREMOLO", "REVERB", "DELAY", "EQ", "RESERVED", "MB COMP", "CLIP",
                                            "BAND GATE"};
const char *const BRK_BG_PAT_NAME[BRK_BG_PATS] = {"1/4", "1/8", "1/16", "OFFBEAT", "OFF 16", "BACKBEAT", "TRESILLO",
                                                  "SKIP"};
const uint16_t BRK_BG_PAT[BRK_BG_PATS] = {0x1111u, 0x5555u, 0xFFFFu, 0x4444u, 0xAAAAu, 0x1010u, 0x4949u, 0x2D2Du};
const char *const BRK_BG_ROLE_NAME[BRK_BG_ROLES] = {"KICK", "SNARE", "HAT", "PERC", "KICK+SNR", "SNR+HAT", "ANY"};
const uint8_t BRK_BG_ROLE[BRK_BG_ROLES] = {1u, 2u, 4u, 8u, 3u, 6u, 15u};   /* (1 << ROLE_KICK ...) */
const char *const BRK_DLY_DIV_NAME[BRK_DLY_DIVS] = {"1/16", "1/8", "3/16", "1/4", "3/8", "1/2", "1/8T", "1/4T"};
/* Tenths of a millisecond. Keep the first 18 entries stable: saved division IDs use their indices.
 * The new 0.1 ms choice is appended so existing presets retain their exact delay times. */
const uint16_t BRK_DUB_MS[BRK_DUB_MS_COUNT] = {10u, 20u, 30u, 40u, 50u, 60u, 80u, 100u, 120u,
                                                150u, 180u, 220u, 270u, 330u, 400u, 500u, 600u, 800u, 1u};
const char *const BRK_TREM_DIV_NAME[BRK_TREM_DIVS] = {"1/2", "1/4", "1/8", "1/16", "1/32", "1/8T"};


/* Per-slot modulator state is part of fx_slot_state_pool_t. */
const char *const BRK_MOD_DIV_NAME[BRK_MOD_DIVS] = {"4 BARS", "2 BARS", "1 BAR", "1/2", "1/4", "1/8", "1/16",
                                                    "1/4T", "1/8T"};
const char *const BRK_MOD_SHAPE_NAME[BRK_MOD_SHAPES] = {"SINE", "TRIANGLE", "SAW", "RAMP", "SQUARE", "S&H", "ENV"};
const char *const BRK_FLSYNC_NAME[BRK_FLSYNCS] = {"OFF", "4 BARS", "2 BARS", "1 BAR", "1/2", "1/4"};
const float BRK_PUNCH_RATIO[BRK_PUNCH_RATIOS] = {1.5f, 2.0f, 3.0f, 4.0f, 6.0f, 8.0f, 12.0f, 20.0f};/* slot k's extras for its effect t this block: as set, or t's defaults when they are another effect's */
BRK_COLD static void fxx_get(fx_slot_state_pool_t *pool, uint32_t k, uint32_t t, brk_fxx_t *out)
{
    *out = *(const brk_fxx_t *)&pool->fxx[k];
    if (out->type != t)
        brk_fxx_defaults(out, (int)t);
}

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
}/* Andrew Simper's state-variable EQ bands (SvfLinearTrapOptimised2): g from the frequency, k the damping, and the
 * mix of the input, band and low outputs. A = 10^(dB/40) = 2^(dB * 0.0830), sqrt(A) = 2^(dB * 0.0415) */
/* MB COMP's detail: per slot, set from the main loop */
const float BRK_MB_RATIO[BRK_MB_RATIOS] = {1.0f, 1.2f, 1.5f, 2.0f, 2.5f, 3.0f, 4.0f, 5.0f, 6.0f, 8.0f, 10.0f, 12.0f,
                                           16.0f, 20.0f, 1000.0f};void brk_fx_set_mbc_ctx(brk_fx_context_t *ctx, uint32_t slot, const brk_mbc_t *m){
    fx_engine_state_t *state = (fx_engine_state_t *)ctx;
    if (slot < BRK_FX_SLOTS)
        *(brk_mbc_t *)&state->slots.mbc[slot] = *m;   /* (whole, as brk_fx_set: the render copies it per block) */
}

/* a slot's modulator, once a block: its phase on the tempo, S&H's new value each cycle, ENV the slot's input followed
 * (-36 .. 0 dB as 0..1); the setting it targets moved by it (the render's copy of the slot: fresh each block); the
 * meters */
static brk_fxslot_t *slot_of(fx_slot_state_pool_t *pool, uint32_t k)
{
    return k < BRK_FX_SAVED ? &pool->render.slot[k] : k < BRK_FX_SLOTS ? &pool->ext_render[k - BRK_FX_SAVED] : &pool->pad_render[k - BRK_FX_SLOTS];
}


BRK_COLD void brk_fx_mb_meter_ctx(brk_fx_context_t *ctx, uint32_t slot, float *gr, float *lvl){
    fx_engine_state_t *state = (fx_engine_state_t *)ctx;
    uint32_t b, live = slot < BRK_FX_SLOTS && slot_state(&state->slots, slot) && state->slots.config[slot].on && state->slots.config[slot].type == FXT_MBCOMP &&
                       slot_state(&state->slots, slot)->type == FXT_MBCOMP;
    for (b = 0; b < MB_BANDS; b++) {     /* (single words, read from the main loop) */
        gr[b] = live ? slot_state(&state->slots, slot)->mb_g[b] : 1.0f;
        lvl[b] = live ? slot_state(&state->slots, slot)->mb_env[b] : 0.0f;
    }
}/* the block's samples and slots: app RAM on the FM-1; its audio helpers stay in RAM too */
/* (called through a pointer: the flash's code is out of a direct call's reach of the RAM's) */
static void (*volatile fx_samples_p)(const fx_q_t *, const float *, const float *, const float *, const float *,
                                     const float *, float *, float *, uint32_t) = brk_fx_samples;


static void fx_process_state(fx_engine_state_t *ctx, const float *in, const float *thru, const float *echo, const float *verb, const float *post,
                              float *l, float *r, uint32_t n, uint32_t pads)
{
    uint32_t k, i;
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
    dj_hz = dj_hp ? 20.0f * brk_exp2f(runtime.master->dj_position * 8.2f) : 18000.0f * brk_exp2f(runtime.master->dj_position * 7.8f);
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
    {
        fx_q_t q;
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
        {                                /* ROUTE: the sources given (the break, LOOPS, SHOTS), sorted by slot */
            uint32_t dj = runtime.master->dj_position < -0.01f || runtime.master->dj_position > 0.01f ? runtime.route->dj : 0u, j;   /* (the DJ filter only while it filters) */
            q.ns = q.lay_m = 0u;
            q.djb = (uint8_t)(dj & 1u);
            for (k = 0; k < BRK_SRC; k++) {
                const float *sp = k ? runtime.route->sources[k - 1u] : in;
                uint8_t at = (uint8_t)(runtime.route->positions >> (k * 4u) & 7u);
                if (!sp)
                    continue;
                for (j = q.ns; j && q.sa[j - 1u] > at; j--) {   /* (insertion: a slot's sources keep their order) */
                    q.sp[j] = q.sp[j - 1u];
                    q.sa[j] = q.sa[j - 1u];
                    q.sw[j] = q.sw[j - 1u];
                    q.sd[j] = q.sd[j - 1u];
                    q.sf[j] = q.sf[j - 1u];
                }
                q.lay_m = (uint8_t)(((q.lay_m & ((1u << j) - 1u)) | (q.lay_m >> j << (j + 1u))) | (k >= 2u ? 1u << j : 0u));
                q.sp[j] = sp;
                q.sa[j] = at;
                q.sw[j] = runtime.route->wet[k];
                q.sd[j] = 1.0f - runtime.route->wet[k];
                q.sf[j] = dj >> k & 1u ? (k ? &runtime.master->dj_source[k - 1u] : &runtime.master->dj_break) : 0;
                q.ns++;
            }
        }
        q.pads = runtime.route->pads;
        q.out = runtime.route->out;
        fx_samples_p(&q, in, thru, echo, verb, post, l, r, n);
    }
    for (k = 0; k < BRK_PAD_V; k++)      /* a pad let go still sounds while it fades, or its tail rings */
        if (!(pads_on >> k & 1u) && pool->pad_gate[k] < 0.0003f && pool->pad_peak[k] < 0.0003f)
            pool->pad_busy &= ~(1u << k);
}


void brk_fx_process_ctx(brk_fx_context_t *ctx, const float *in, const float *thru, const float *echo,
                        const float *verb, const float *post, float *l, float *r, uint32_t n, uint32_t pads)
{
    fx_process_state((fx_engine_state_t *)ctx, in, thru, echo, verb, post, l, r, n, pads);
}

size_t brk_fx_context_size(void) { return sizeof(fx_engine_state_t); }
brk_fx_context_t *brk_fx_context_init(void *memory, size_t bytes)
{
    fx_engine_state_t *state;
    uint32_t i;
    if (!memory || bytes < sizeof(fx_engine_state_t) || ((uintptr_t)memory & 7u))
        return 0;
    state = (fx_engine_state_t *)memory;
    memset(state, 0, sizeof(*state));
    state->control.bpm = 170.0f;
    state->control.wet_override = -1.0f;
    state->slots.watch = BRK_FX_ALL;
    state->master.limiter_gain = 1.0f;
    state->reverb.g1 = 0.75f;
    state->reverb.g2 = 0.625f;
    state->reverb.exc = (float)BRK_RV_EXC;
    state->reverb.width = 1.0f;
    state->dub.chain_slot = BRK_FX_SLOTS;
    state->route.dj = 1u;
    for (i = 0; i < BRK_SRC; i++)
        state->route.wet[i] = 1.0f;
    state->route.pads = 1.0f;
    state->route.out = 1.0f;
    brk_fx_init_ctx((brk_fx_context_t *)state);
    return (brk_fx_context_t *)state;
}