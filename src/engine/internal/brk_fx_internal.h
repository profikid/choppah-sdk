/* SPDX-License-Identifier: MPL-2.0 */
#pragma once
#include "choppah/engine/brk_fx.h"
#include "choppah/engine/brk_math.h"

typedef struct { float ic1, ic2; } svf_t;  /* TPT state-variable filter runtime */
typedef struct { float a1, a2, a3, k; } svf_c; /* filter coefficients */
enum { BAND_LOWSHELF, BAND_BELL, BAND_HIGHSHELF };
svf_c brk_fx_svf_coef(float hz, float res);
void brk_fx_eq_band(svf_c *c, float *m, int kind, float hz, float q, float db);


/* Reverb state is owned by one FX context. Keep the delay-line layout private to the SDK. */
#define BRK_RV(n) ((uint32_t)(((uint32_t)(n) * 22050u + 14880u) / 29761u))
#define BRK_RV_EXC 12u
#define BRK_RV_NL 13u
#define BRK_RV_PRE 1324u
#define BRK_RV_MEM (BRK_RV_PRE + BRK_RV(142) + BRK_RV(107) + BRK_RV(379) + BRK_RV(277) + BRK_RV(672) + BRK_RV(4453) + BRK_RV(1800) + BRK_RV(3720) + BRK_RV(908) + BRK_RV(4217) + BRK_RV(2656) + BRK_RV(3163) + 2u * (BRK_RV_EXC + 2u))
typedef struct {
    int16_t mem[BRK_RV_MEM];
    uint16_t base[BRK_RV_NL], w[BRK_RV_NL];
    float damp_l, damp_r, last_l, last_r, ph, in_prev, y_l, y_r, yo_l, yo_r;
    uint8_t odd;
    float g1, g2, exc, lc, lcz, width;
} reverb_state_t;

void brk_fx_reverb_clear(reverb_state_t *state);
void brk_fx_reverb_tick(reverb_state_t *state, float input, float decay, float damp,
                        uint32_t pre_delay, float *left, float *right);

BRK_INL float soft(float x) { return x / (1.0f + brk_absf(x)); }
BRK_INL float svf_run(svf_t *s, const svf_c *c, float x, float *lp)
{
    float v3 = x - s->ic2;
    float v1 = c->a1 * s->ic1 + c->a2 * v3;
    float v2 = s->ic2 + c->a2 * s->ic1 + c->a3 * v3;
    s->ic1 = 2.0f * v1 - s->ic1;
    s->ic2 = 2.0f * v2 - s->ic2;
    *lp = v2;
    return x - c->k * v1 - v2;
}


/* Private FX state model. Shared by the engine dispatcher and extracted FX modules. */
#define FL_LEN 256u
#define FXC 16u                          /* the samples an effect runs through at a time (brk_fx_samples) */
typedef struct {
    volatile float bpm;
    volatile brk_fx_t settings;
    volatile float wet_override;
} fx_control_state_t;

typedef struct {
    float lp_l, lp_r;
    svf_t filter;
    float y_l, y_r, yo_l, yo_r, in_prev;
    float time_s, fb_s, tone_s, mix_s, input_s, output_s, drive_s, width_s, freeze_s, duck, phase, meter;
    uint32_t w, fill, quiet;             /* the next frame written; frames written since the line was placed; silent
                                          * frames written in a row */
    uint8_t odd;
} dl_state_t;
#define DL_MIN_FRAMES 2.205f              /* 0.1 ms; dl_read interpolates between delay-line samples */
#define DL_FILTER_RESONANCE 0.42f        /* linked to CUTOFF; Q is about 0.86 */

typedef struct {
    float limiter_gain, dj_position;
    svf_t dj_break, dj_echo, dj_reverb;
    svf_t dj_source[BRK_SRC - 1u];
} fx_master_state_t;

/* a slot's own state: each slot has its own, so two of an effect never share (cleared when its effect changes) */
typedef struct {
    uint8_t type;                        /* the effect this state is for */
    float ph, ph2;                       /* RING, FLANGER, TREMOLO: phases shared across these modulators */
    union {
        struct {                         /* FILTER: two stages can run in cascade */
            svf_t f[2], eq[2];
            float hz_s;
        } filter;
        struct { float hph, hold[2], lp[2]; uint32_t rng; } crunch;
        struct { float lp[2], hp[2]; } drive;
        struct { float env, gr, hp[2]; } punch;
        struct { float fl[2][FL_LEN]; uint32_t w; } flanger;
        struct { svf_t eq[3][2]; } eq;
        struct {
            svf_t f[2], eq[2];
            float mb_env[3], mb_g[3];
            uint32_t mb_n;
        } mbcomp;
        struct { svf_t f[2]; float env, gr; uint32_t w, mb_n; } bgate;
        struct { float lp[2]; } tremolo;
        struct { float hp, env, front, tail, want, gain, rate; uint32_t n; } shaper;
    } fx;
} slot_st_t;
typedef char slot_state_matches_public_stride[sizeof(slot_st_t) == BRK_PAD_ST_BYTES ? 1 : -1];
/* Per-slot modulator state. */
typedef struct {
    float ph, sh, env, mod;
    float in, out, pk_in, pk_out;
    float p[4];
    uint32_t rng;
    uint32_t track;
} fx_mod_state_t;
/* Per-slot state and its block-rate configuration. */
#define BG_HITS 12u
typedef struct {
    uint8_t on, type;
    float mix;
    svf_c c;
    uint8_t mode;
    float a, b, g;
    svf_c e[3];
    float m[3][3];
    float mb_att[3], mb_rel[3], mb_w;
    uint8_t mb_solo;
    uint8_t qi;
    float q[4];
    uint8_t ntg;
    uint16_t tg[BG_HITS];
} slot_c_t;
/* Pending trigger input copied into the render block before slot setup. */
typedef struct {
    uint16_t step_offset[BG_HITS], role_offset[BG_HITS];
    uint8_t step_index[BG_HITS], role_bits[BG_HITS];
    uint8_t step_count, role_count;
} fx_hit_state_t;
typedef struct {
    slot_st_t chain[BRK_FX_SAVED];
    slot_st_t *external[BRK_FX_ALL - BRK_FX_SAVED]; /* slots 5/6 and pads: caller-owned storage */
    fx_mod_state_t mod[BRK_FX_ALL];
    slot_c_t config[BRK_FX_ALL];
    volatile brk_fxslot_t ext_settings[BRK_FX_SLOTS - BRK_FX_SAVED];
    brk_fxslot_t ext_render[BRK_FX_SLOTS - BRK_FX_SAVED];
    brk_fx_t render;                     /* the block's stable copy of the published FX settings */
    volatile brk_fxslot_t pad_settings[BRK_PAD_V];
    volatile uint32_t pad_on;
    brk_fxslot_t pad_render[BRK_PAD_V];
    float pad_gate[BRK_PAD_V], pad_peak[BRK_PAD_V];
    uint32_t pad_busy;
    volatile brk_fxx_t fxx[BRK_FX_ALL];
    volatile brk_mbc_t mbc[BRK_FX_SLOTS];
    fx_hit_state_t pending_hits;
    volatile uint32_t watch;
} fx_slot_state_pool_t;

BRK_INL slot_st_t *slot_state(fx_slot_state_pool_t *pool, uint32_t k)
{
    return k < BRK_FX_SAVED ? &pool->chain[k] : pool->external[k - BRK_FX_SAVED];
}
typedef char pad_st_exact[sizeof(slot_st_t) == BRK_PAD_ST_BYTES ? 1 : -1];
/* the pads' voices (PRD B-55): their slots as set, which are on; the render's copies, each one's gate (eased), its
 * wet peak this block, which still sound; REVERB and DELAY gate their send (the tail rings on), the rest their wet */
/* each slot's extras (brk_fxx_t) as set, its modulator and its meters (kept across effect changes) */
#define SHED_BLOCKS 344u                 /* 2 s of blocks: a shed slot comes back after that, clear */
typedef struct {
    volatile uint32_t overload;          /* platform signal: a render ran over 90 % */
    uint32_t level, blocks_remaining;    /* slots shed (the guard without BRK_FX_SHED_BY_COST: from the chain's end);
                                          * blocks till one comes back */
    uint32_t hold, armed, cost, off;     /* how long the next one stays off; a late block seen (> SHED_ARMED: just shed,
                                          * its effect on the load not in yet); what was on when it was too much; which
                                          * slots are off */
} fx_load_state_t;
#define SHED_ARMED 32u                   /* 0.2 s: a second late block within that sheds */

typedef struct {
    float time, fb, tone, mix, input, output, drive, width, mod_rate, mod_depth, feedback_pan, duck;
    svf_c filter;
    uint8_t filter_mode, freeze, safe, capped;
} dl_c_t;

typedef struct { dl_state_t s; dl_c_t c; int16_t *buf; uint32_t n; } dub_t;   /* n: the line's frames of two */
typedef struct {
    dub_t *lines;
    int16_t *mem;
    uint32_t total;
    float pad_gate, vsend[FXC];         /* what the black keys' DELAY threw, for the next FXC samples */
    volatile brk_dub_params_t settings[BRK_DUB_LIVE];
    uint32_t chain_slot;
} dub_pool_t;
typedef struct {
    const float *volatile layer;
    const float *volatile sources[BRK_SRC - 1u];
    volatile uint32_t positions, dj;
    volatile uint32_t bused;             /* BUSES given: buses and send below hold, not positions */
    brk_fx_buses_t buses;
    uint8_t send[BRK_SRC];
    volatile float wet[BRK_SRC], pads, out;
} fx_route_state_t;


typedef struct {
    fx_control_state_t *control;
    fx_slot_state_pool_t *slots;
    fx_master_state_t *master;
    reverb_state_t *reverb;
    dub_pool_t *dub;
    fx_load_state_t *load;
    fx_route_state_t *route;
} fx_runtime_context_t;


typedef struct brk_fx_context {
    fx_control_state_t control;
    fx_slot_state_pool_t slots;
    fx_master_state_t master;
    fx_load_state_t load;
    reverb_state_t reverb;
    dub_pool_t dub;
    fx_route_state_t route;
} fx_engine_state_t;

void brk_fx_delay_run(const dl_c_t *config, dl_state_t *state, int16_t *buffer,
                      uint32_t frames, float input, float *left, float *right);
void brk_fx_delay_settings(dl_c_t *config, const brk_dub_params_t *params,
                           uint32_t frames, float bpm);

void brk_fx_modulation_block(fx_runtime_context_t *runtime, uint32_t slot, uint32_t frames,
                               const float *settings, brk_fxslot_t *render_slot);

typedef struct {
    fx_hit_state_t hits;
    uint8_t reverb_taken;
} fx_block_state_t;

void brk_fx_slot_config_block(fx_runtime_context_t *runtime, fx_block_state_t *block,
                              uint32_t slot, const float *extra, const brk_fxslot_t *render_slot);

typedef struct { fx_runtime_context_t *runtime; fx_block_state_t *block; svf_c djc; float wet; int dj_hp, dub_on, dub_chain; float pad_on[BRK_PAD_V]; uint8_t pad_send[BRK_PAD_V];
                 uint8_t pad_to[BRK_PAD_V]; const float *lay;
                 /* ROUTE: the sources (0: not given): samples, bus, share through, DJ filter's state (0: none), the bus
                  * it is sent to and how much */
                 const float *sp[BRK_SRC]; uint8_t sb[BRK_SRC], st[BRK_SRC], djb; float sw[BRK_SRC], sn[BRK_SRC], pads, out;
                 svf_t *sf[BRK_SRC];
                 /* the block's work in order (FXO_*, else a slot); each bus's level, wet and where it goes; each slot's
                  * own sound: apart from what went in or not, its bus + 1, how much of what went in is in what comes out */
                 uint8_t seq[BRK_BUSES * 2u + 2u + BRK_FX_ALL], nseq, into[BRK_BUSES], apart[BRK_FX_SLOTS], to[BRK_FX_SLOTS],
                         nodry[BRK_FX_SLOTS];
                 float bl[BRK_BUSES], bw[BRK_BUSES], kd[BRK_FX_SLOTS];
                 uint32_t fade_in, fade_out; } fx_q_t;   /* slots the overload guard brings back or takes off this block */
enum { FXO_BUS = 16, FXO_END = 32, FXO_MUTE = 48, FXO_POST = 49 };   /* + the bus: it starts, it ends; silence; after MASTER */
void brk_fx_samples(const fx_q_t *q, const float *in, const float *thru, const float *echo,
                    const float *verb, const float *post, float *left, float *right, uint32_t frames);

void brk_fx_process_state(fx_engine_state_t *context, const float *input, const float *thru,
                          const float *echo, const float *verb, const float *post,
                          float *left, float *right, uint32_t frames, uint32_t pads);
