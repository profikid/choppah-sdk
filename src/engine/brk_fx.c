/* SPDX-License-Identifier: MPL-2.0 */
/* CHOPPAH's effects (brk_fx.h). */
#define BRK_ENGINE 1                     /* (slot_run runs from RAM on the FM-1: what it uses inlined, brk_math.h) */
#include "choppah/engine/brk_fx.h"
#include "choppah/engine/brk.h"
#include "choppah/engine/brk_math.h"
#include <string.h>

/* Block-rate maths has shared copies (brk_math.c); the per-sample helpers stay inline (BRK_INL) where practical. */
#define c_exp2 brk_exp2f_c
#define c_log2 brk_log2f_c
#define c_tan_pi brk_tan_pi_c
#define FL_LEN 256u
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

BRK_INL float soft(float x) { return x / (1.0f + brk_absf(x)); }
typedef struct {
    volatile float bpm;
    volatile brk_fx_t settings;
    volatile float wet_override;
} fx_control_state_t;

typedef struct { float ic1, ic2; } svf_t;  /* a TPT state-variable filter (Simper) */
typedef struct { float a1, a2, a3, k; } svf_c;
BRK_INL float svf_run(svf_t *s, const svf_c *c, float x, float *lp);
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

const char *const BRK_FXT_NAME[BRK_NFXT] = {"EMPTY", "FILTER", "CRUNCH", "DRIVE", "PUNCH", "FLANGER", "RING MOD",
                                            "TREMOLO", "REVERB", "DELAY", "EQ", "TAPE", "MB COMP", "CLIP",
                                            "BAND GATE"};
const char *const BRK_BG_PAT_NAME[BRK_BG_PATS] = {"1/4", "1/8", "1/16", "OFFBEAT", "OFF 16", "BACKBEAT", "TRESILLO",
                                                  "SKIP"};
const uint16_t BRK_BG_PAT[BRK_BG_PATS] = {0x1111u, 0x5555u, 0xFFFFu, 0x4444u, 0xAAAAu, 0x1010u, 0x4949u, 0x2D2Du};
const char *const BRK_BG_ROLE_NAME[BRK_BG_ROLES] = {"KICK", "SNARE", "HAT", "PERC", "KICK+SNR", "SNR+HAT", "ANY"};
const uint8_t BRK_BG_ROLE[BRK_BG_ROLES] = {1u, 2u, 4u, 8u, 3u, 6u, 15u};   /* (1 << ROLE_KICK ...) */
const char *const BRK_DLY_DIV_NAME[BRK_DLY_DIVS] = {"1/16", "1/8", "3/16", "1/4", "3/8", "1/2", "1/8T", "1/4T"};
static const float DLY_STEPS[BRK_DLY_DIVS] = {1.0f, 2.0f, 3.0f, 4.0f, 6.0f, 8.0f, 4.0f / 3.0f, 8.0f / 3.0f};
/* Tenths of a millisecond. Keep the first 18 entries stable: saved division IDs use their indices.
 * The new 0.1 ms choice is appended so existing presets retain their exact delay times. */
const uint16_t BRK_DUB_MS[BRK_DUB_MS_COUNT] = {10u, 20u, 30u, 40u, 50u, 60u, 80u, 100u, 120u,
                                                150u, 180u, 220u, 270u, 330u, 400u, 500u, 600u, 800u, 1u};
const char *const BRK_TREM_DIV_NAME[BRK_TREM_DIVS] = {"1/2", "1/4", "1/8", "1/16", "1/32", "1/8T"};
static const float TREM_STEPS[BRK_TREM_DIVS] = {8.0f, 4.0f, 2.0f, 1.0f, 0.5f, 4.0f / 3.0f};   /* 16ths a cycle */

/* a slot's own state: each slot has its own, so two of an effect never share (cleared when its effect changes) */
typedef struct {
    uint8_t type;                        /* the effect this state is for */
    svf_t f[2];                          /* FILTER */
    float hz_s;                          /* FILTER: the cutoff, smoothed */
    float ph, ph2;                       /* RING, FLANGER, TREMOLO: phases */
    float hold[2], hph;                  /* CRUNCH: held samples, the rate's phase */
    float lp[2];                         /* DRIVE: its tone */
    float env, gr;                       /* PUNCH: the level followed, the gain */
    float fl[2][FL_LEN];                 /* FLANGER; TAPE's wow */
    uint32_t w;
    svf_t eq[3][2];                      /* EQ: low, mid, high, left and right; TAPE: eq[0] its head bump;
                                          * MULTIBAND: eq[0] the high band's split (f: the low's) */
    float mb_env[3], mb_g[3];            /* MULTIBAND: each band's level followed, its gain */
    uint32_t mb_n;                       /* (its gains are worked out every fourth sample) */
    float hp[2];                         /* the extras' own: DRIVE's low cut (lp-subtracted), PUNCH's side-chain;
                                          * BAND GATE: f[] its key band (left, right), env the band's level, gr the
                                          * gate (0 closed .. 1 open), w its hold left, mb_n its next hit */
    uint32_t rng;                        /* CRUNCH's dither, TAPE's hiss */
} slot_st_t;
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
typedef char pad_st_fits[sizeof(slot_st_t) <= BRK_PAD_ST_BYTES ? 1 : -1];
/* the pads' voices (PRD B-55): their slots as set, which are on; the render's copies, each one's gate (eased), its
 * wet peak this block, which still sound; REVERB and DELAY gate their send (the tail rings on), the rest their wet */
/* each slot's extras (brk_fxx_t) as set, its modulator and its meters (kept across effect changes) */
#define SHED_BLOCKS 344u                 /* 2 s of blocks: a shed slot comes back after that, clear */
typedef struct {
    volatile uint32_t overload;          /* platform signal: a render ran over 90 % */
    uint32_t level, blocks_remaining;    /* slots shed from the chain's end; blocks till one comes back */
} fx_load_state_t;

/* Per-slot modulator state is part of fx_slot_state_pool_t. */
static const float MOD_STEPS[BRK_MOD_DIVS] = {64.0f, 32.0f, 16.0f, 8.0f, 4.0f, 2.0f, 1.0f, 8.0f / 3.0f, 4.0f / 3.0f};
const char *const BRK_MOD_DIV_NAME[BRK_MOD_DIVS] = {"4 BARS", "2 BARS", "1 BAR", "1/2", "1/4", "1/8", "1/16",
                                                    "1/4T", "1/8T"};
const char *const BRK_MOD_SHAPE_NAME[BRK_MOD_SHAPES] = {"SINE", "TRIANGLE", "SAW", "RAMP", "SQUARE", "S&H", "ENV"};
static const float FLSYNC_STEPS[BRK_FLSYNCS] = {0.0f, 64.0f, 32.0f, 16.0f, 8.0f, 4.0f};
const char *const BRK_FLSYNC_NAME[BRK_FLSYNCS] = {"OFF", "4 BARS", "2 BARS", "1 BAR", "1/2", "1/4"};
const float BRK_PUNCH_RATIO[BRK_PUNCH_RATIOS] = {1.5f, 2.0f, 3.0f, 4.0f, 6.0f, 8.0f, 12.0f, 20.0f};


BRK_COLD void brk_fxx_defaults(brk_fxx_t *x, int type)
{
    /* each effect's MORE page as it always sounded (see brk_fx.h), then the MOD page: 1 bar, none, sine, K1 */
    static const float D[BRK_NFXT][4] = {
        {0.0f, 0.0f, 0.0f, 0.0f},        /* EMPTY */
        {0.0f, 0.0f, 0.0f, 0.0f},        /* FILTER: no drive, 12 dB, no spread */
        {1.0f, 0.0f, 0.0f, 0.0f},        /* CRUNCH: no tone filter, no dither */
        {0.0f, 0.0f, 0.0f, 0.0f},        /* DRIVE: soft, no bias, no low cut */
        {3.0f / 7.0f, 0.0f, 0.0f, 0.0f}, /* PUNCH: 4:1, no make-up, no side-chain filter */
        {0.0f, 0.5f, 0.0f, 0.0f},        /* FLANGER: 0.2 ms, 90 degrees, free */
        {0.0f, 0.0f, 0.0f, 0.0f},        /* RING MOD: sine, ring */
        {0.0f, 0.0f, 0.0f, 0.0f},        /* TREMOLO: sine, sharp */
        {1.0f, 0.0f, 1.0f, 1.0f},        /* REVERB: wide, no low cut, the full wobble, full diffusion */
        {1.0f, 0.0f, 0.0f, 0.0f},        /* DELAY: full ping-pong, no low cut, no ducking */
        {0.47712f, 0.42413f, 2.0f / 3.0f, 0.5f},   /* EQ: 120 Hz, Q 0.9, 8 kHz, 0 dB */
        {0.1f, 0.50117f, 0.0f, 0.0f},        /* TAPE: a little flutter, wow at 0.55 Hz, no hiss */
        {0.0f, 0.0f, 0.0f, 0.0f},        /* MB COMP (its detail is brk_mbc_t) */
        {0.0f, 1.0f, 0.0f, 0.0f},        /* CLIP: no bias, 0 dB out */
        {0.2822f, 0.6f, 0.0f, 1.0f / 3.0f},   /* BAND GATE: 0.5 ms in, 120 ms out, LEVEL, the BAND alone */
    };
    uint32_t t = (uint32_t)type < BRK_NFXT ? (uint32_t)type : 0u, i;
    for (i = 0; i < 4u; i++)
        x->x[i] = D[t][i];
    x->x[FXX_RATE] = 2.0f / (float)(BRK_MOD_DIVS - 1u);
    x->x[FXX_DEPTH] = 0.5f;
    x->x[FXX_SHAPE] = 0.0f;
    x->x[FXX_TARGET] = 0.0f;
    x->type = (uint8_t)t;
    x->rsv[0] = x->rsv[1] = x->rsv[2] = 0u;
}

/* slot k's extras for its effect t this block: as set, or t's defaults when they are another effect's */
BRK_COLD static void fxx_get(fx_slot_state_pool_t *pool, uint32_t k, uint32_t t, brk_fxx_t *out)
{
    *out = *(const brk_fxx_t *)&pool->fxx[k];
    if (out->type != t)
        brk_fxx_defaults(out, (int)t);
}

/* ------------------------------------------------------------------- reverb --- */
/* a plate after Jon Dattorro, "Effect Design, Part 1" (JAES 45/9, 1997): a pre-delay, four input diffusers, then a
 * tank of two cross-fed halves (a modulated allpass, a delay, damping, an allpass, a delay each) read at fourteen taps
 * for left and right. It runs at 22.05 kHz (every other sample; the tail needs no more) on 16-bit lines, ~35 KB, its
 * lengths Dattorro's at 29.76 kHz scaled. One in the chain: the first REVERB slot has it */
#define RV(n) ((uint32_t)(((uint32_t)(n) * 22050u + 14880u) / 29761u))
#define RV_EXC 12u                       /* the tank's modulation: up to 12 samples */
#define RV_PRE 1324u                     /* 60 ms */
#define RV_Q 8192.0f                     /* a line's 1.0 (headroom to 4.0) */
enum { RV_LPRE, RV_LAP1, RV_LAP2, RV_LAP3, RV_LAP4, RV_LMAP1, RV_LDL1, RV_LAP5, RV_LDL2, RV_LMAP2, RV_LDL3, RV_LAP6,
       RV_LDL4, RV_NL };
static const uint16_t RV_LEN[RV_NL] = {RV_PRE, RV(142), RV(107), RV(379), RV(277), RV(672) + RV_EXC + 2u, RV(4453),
                                       RV(1800), RV(3720), RV(908) + RV_EXC + 2u, RV(4217), RV(2656), RV(3163)};
#define RV_MEM (RV_PRE + RV(142) + RV(107) + RV(379) + RV(277) + RV(672) + RV(4453) + RV(1800) + RV(3720) + \
                RV(908) + RV(4217) + RV(2656) + RV(3163) + 2u * (RV_EXC + 2u))
typedef struct {
    int16_t mem[RV_MEM];
    uint16_t base[RV_NL], w[RV_NL];
    float damp_l, damp_r, last_l, last_r, ph, in_prev, y_l, y_r, yo_l, yo_r;
    uint8_t odd;
    float g1, g2, exc, lc, lcz, width;
} reverb_state_t;


static void rv_clear(reverb_state_t *r)
{
    uint32_t i, b = 0u;
    for (i = 0; i < RV_MEM; i++)
        r->mem[i] = 0;
    for (i = 0; i < RV_NL; i++) {
        r->base[i] = (uint16_t)b;
        r->w[i] = 0u;
        b += RV_LEN[i];
    }
    r->damp_l = r->damp_r = r->last_l = r->last_r = r->in_prev = 0.0f;
    r->y_l = r->y_r = r->yo_l = r->yo_r = 0.0f;
    r->odd = 0u;
}

BRK_INL void rv_put(reverb_state_t *r, uint32_t l, float x)
{
    float v = x * RV_Q;
    r->mem[r->base[l] + r->w[l]] = (int16_t)(v > 32767.0f ? 32767.0f : v < -32767.0f ? -32767.0f : v);
    if (++r->w[l] >= RV_LEN[l])
        r->w[l] = 0u;
}

BRK_INL float rv_tap(reverb_state_t *r, uint32_t l, uint32_t d)   /* d samples back (1 .. its length) */
{
    int32_t i = (int32_t)r->w[l] - (int32_t)d;
    if (i < 0)
        i += RV_LEN[l];
    return (float)r->mem[r->base[l] + (uint32_t)i] * (1.0f / RV_Q);
}

BRK_INL float rv_tapf(reverb_state_t *r, uint32_t l, float d)  /* (linear between two: the modulated allpasses) */
{
    uint32_t i = (uint32_t)d;
    float t = d - (float)i;
    return rv_tap(r, l, i) * (1.0f - t) + rv_tap(r, l, i + 1u) * t;
}

/* an allpass on line l, d samples long, coefficient g */
BRK_INL float rv_ap(reverb_state_t *r, uint32_t l, float x, float d, float g)
{
    float z = d == (float)(uint32_t)d ? rv_tap(r, l, (uint32_t)d) : rv_tapf(r, l, d), v = x - g * z;
    rv_put(r, l, v);
    return z + g * v;
}

/* one 22.05 kHz sample: in mono, out the plate's left and right */
BRK_INL void rv_tick(reverb_state_t *r, float x, float decay, float damp, uint32_t pre, float *yl, float *yr)
{
    float a, m1, m2;
    const float g1 = r->g1, g2 = r->g2, exc = r->exc;   /* (in registers: the lines' stores don't reload them) */
    if (r->lc > 0.0f) {                 /* the low cut into it: what a one-pole low-pass keeps, taken away */
        r->lcz += (x - r->lcz) * r->lc;
        x -= r->lcz;
    }
    rv_put(r, RV_LPRE, x);
    a = pre ? rv_tap(r, RV_LPRE, pre) : x;
    a = rv_ap(r, RV_LAP1, a, (float)RV(142), g1);
    a = rv_ap(r, RV_LAP2, a, (float)RV(107), g1);
    a = rv_ap(r, RV_LAP3, a, (float)RV(379), g2);
    a = rv_ap(r, RV_LAP4, a, (float)RV(277), g2);
    r->ph += 0.9f / 22050.0f;            /* the tank's slow wobble: no metallic ring */
    if (r->ph >= 1.0f)
        r->ph -= 1.0f;
    m1 = (float)RV(672) + 1.0f + exc * (0.5f + 0.5f * brk_sin_turns(r->ph));
    m2 = (float)RV(908) + 1.0f + exc * (0.5f + 0.5f * brk_sin_turns(r->ph + 0.5f));
    {                                    /* the left half, fed by the right's end */
        float t = rv_ap(r, RV_LMAP1, a + decay * r->last_r, m1, -0.7f), u;
        rv_put(r, RV_LDL1, t);
        u = rv_tap(r, RV_LDL1, RV(4453));
        r->damp_l += (u - r->damp_l) * (1.0f - damp);
        u = rv_ap(r, RV_LAP5, r->damp_l * decay, (float)RV(1800), 0.5f);
        rv_put(r, RV_LDL2, u);
        r->last_l = rv_tap(r, RV_LDL2, RV(3720));
    }
    {                                    /* the right half, fed by the left's end */
        float t = rv_ap(r, RV_LMAP2, a + decay * r->last_l, m2, -0.7f), u;
        rv_put(r, RV_LDL3, t);
        u = rv_tap(r, RV_LDL3, RV(4217));
        r->damp_r += (u - r->damp_r) * (1.0f - damp);
        u = rv_ap(r, RV_LAP6, r->damp_r * decay, (float)RV(2656), 0.5f);
        rv_put(r, RV_LDL4, u);
        r->last_r = rv_tap(r, RV_LDL4, RV(3163));
    }
    *yl = 0.6f * (rv_tap(r, RV_LDL3, RV(266)) + rv_tap(r, RV_LDL3, RV(2974)) - rv_tap(r, RV_LAP6, RV(1913)) +
                  rv_tap(r, RV_LDL4, RV(1996)) - rv_tap(r, RV_LDL1, RV(1990)) - rv_tap(r, RV_LAP5, RV(187)) -
                  rv_tap(r, RV_LDL2, RV(1066)));
    *yr = 0.6f * (rv_tap(r, RV_LDL1, RV(353)) + rv_tap(r, RV_LDL1, RV(3627)) - rv_tap(r, RV_LAP5, RV(1228)) +
                  rv_tap(r, RV_LDL2, RV(2673)) - rv_tap(r, RV_LDL3, RV(2111)) - rv_tap(r, RV_LAP6, RV(335)) -
                  rv_tap(r, RV_LDL4, RV(121)));
}
/* DUB: two live instances, the chain's (its first DELAY slot) and the DUB pad's, each with its own parameters, history
 * and filters. The app's delay pool holds both: their state at its head, then a fixed half each (a time longer than its
 * half is capped: brk_fx_dub_capped_ms). DRIVE colours the loop without raising its small-signal gain. The throws (ROUTE's ECHO, the black keys'
 * DELAY) go into the chain's DUB when it plays, else into the pad's. */
const char *const BRK_DUB_DIV_NAME[BRK_DUB_DIVS] = {"1/8", "3/16", "1/4", "3/8"};
const char *const BRK_DUB_PRESET_NAME[BRK_DUB_PRESETS] = {
    "CLASSIC DUB", "TAPE ECHO", "SPRINGY", "AMEN THROW", "JUNGLE SPACE", "SUBTLE SLAP", "TRIPLE DROP",
    "DOTTED CHAOS", "GHOST TRAIL", "FEEDBACK RIDE", "FROZEN CLOUD", "BROKEN MACHINE"};
typedef struct { uint8_t division, filter_mode, freeze, safe, value[12]; } dub_preset_t;
#define DUB_Q(v) ((uint8_t)((v) * 255.0f + 0.5f))
#define DUB_P(div, fb, tone, mix, drive, width, input, output, rate, depth, pan, cutoff, duck, mode, freeze, safe) \
    {div, mode, freeze, safe, {DUB_Q(fb), DUB_Q(tone), DUB_Q(mix), DUB_Q(drive), DUB_Q(width), DUB_Q(input), \
                               DUB_Q(output), DUB_Q(rate), DUB_Q(depth), DUB_Q(pan), DUB_Q(cutoff), DUB_Q(duck)}}
static const dub_preset_t DUB_PRESET[BRK_DUB_PRESETS] = {
    DUB_P(2, 0.88f, 0.78f, 0.85f, 0.25f, 1.0f, 0.50f, 0.50f, 0.18f, 0.05f, 0.60f, 0.52f, 0.00f, 1, 0, 1),
    DUB_P(2, 0.76f, 0.40f, 0.82f, 0.72f, 0.86f, 0.50f, 0.50f, 0.26f, 0.16f, 0.68f, 0.38f, 0.05f, 1, 0, 1),
    DUB_P(1, 0.58f, 0.86f, 0.78f, 0.22f, 0.68f, 0.50f, 0.50f, 0.32f, 0.11f, 0.52f, 0.72f, 0.00f, 0, 0, 1),
    DUB_P(3, 0.84f, 0.74f, 0.87f, 0.32f, 1.00f, 0.50f, 0.50f, 0.12f, 0.04f, 0.62f, 0.50f, 0.10f, 1, 0, 1),
    DUB_P(4, 0.80f, 0.50f, 0.88f, 0.38f, 1.00f, 0.50f, 0.52f, 0.22f, 0.12f, 0.70f, 0.42f, 0.12f, 1, 0, 1),
    DUB_P(1, 0.30f, 0.82f, 0.38f, 0.12f, 0.58f, 0.42f, 0.48f, 0.08f, 0.00f, 0.50f, 0.68f, 0.18f, 1, 0, 1),
    DUB_P(6, 0.68f, 0.72f, 0.78f, 0.28f, 1.00f, 0.50f, 0.50f, 0.14f, 0.04f, 0.75f, 0.52f, 0.00f, 1, 0, 1),
    DUB_P(4, 0.90f, 0.66f, 0.84f, 0.58f, 0.92f, 0.50f, 0.50f, 0.62f, 0.34f, 0.92f, 0.48f, 0.08f, 1, 0, 1),
    DUB_P(3, 0.57f, 0.28f, 0.42f, 0.10f, 0.82f, 0.50f, 0.42f, 0.13f, 0.02f, 0.56f, 0.30f, 0.20f, 1, 0, 1),
    DUB_P(4, 0.94f, 0.76f, 0.88f, 0.35f, 1.00f, 0.50f, 0.50f, 0.20f, 0.08f, 0.78f, 0.55f, 0.04f, 1, 0, 1),
    DUB_P(4, 0.84f, 0.62f, 0.74f, 0.32f, 1.00f, 0.50f, 0.50f, 0.08f, 0.02f, 0.50f, 0.46f, 0.00f, 1, 0, 1),
    DUB_P(2, 0.82f, 0.68f, 0.82f, 0.82f, 0.90f, 0.54f, 0.50f, 0.48f, 0.62f, 0.88f, 0.50f, 0.02f, 1, 0, 1),
};
#undef DUB_P
#undef DUB_Q
typedef char dub_preset_fit[(sizeof(dub_preset_t) == 16u) ? 1 : -1];

void brk_fx_dub_preset(uint32_t id, brk_dub_params_t *out)
{
    if (out) {
        const dub_preset_t *p = &DUB_PRESET[id < BRK_DUB_PRESETS ? id : 0u];
        float *v = &out->feedback;
        uint32_t i;
        out->division = p->division;
        out->filter_mode = p->filter_mode;
        out->freeze = p->freeze;
        out->safe = p->safe;
        for (i = 0; i < 12u; i++)
            v[i] = (float)p->value[i] * (1.0f / 255.0f);
    }
}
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
    float pad_gate, vsend;
    volatile brk_dub_params_t settings[BRK_DUB_LIVE];
    uint32_t chain_slot;
} dub_pool_t;
typedef struct {
    const float *volatile layer;
    const float *volatile sources[BRK_SRC - 1u];
    volatile uint32_t positions, dj;
    volatile float wet[BRK_SRC], pads, out;
} fx_route_state_t;

typedef struct brk_fx_context {
    fx_control_state_t control;
    fx_slot_state_pool_t slots;
    fx_master_state_t master;
    fx_load_state_t load;
    reverb_state_t reverb;
    dub_pool_t dub;
    fx_route_state_t route;
} fx_engine_state_t;
static fx_engine_state_t fx_engine = {
    .control = {.bpm = 170.0f, .wet_override = -1.0f},
    .slots = {.watch = BRK_FX_ALL},
    .master = {.limiter_gain = 1.0f},
    .reverb = {.g1 = 0.75f, .g2 = 0.625f, .exc = (float)RV_EXC, .width = 1.0f},
    .dub = {.chain_slot = BRK_FX_SLOTS},
    .route = {.dj = 1u, .wet = {1.0f, 1.0f, 1.0f, 1.0f}, .pads = 1.0f, .out = 1.0f}
};

void brk_fx_overload_ctx(brk_fx_context_t *ctx){
    fx_engine_state_t *state = (fx_engine_state_t *)ctx; state->load.overload = 1u; }

void brk_fx_overload(void){
    brk_fx_overload_ctx((brk_fx_context_t *)&fx_engine);
}
uint32_t brk_fx_shed_ctx(brk_fx_context_t *ctx){
    fx_engine_state_t *state = (fx_engine_state_t *)ctx; return state->load.level; }

uint32_t brk_fx_shed(void){
    return brk_fx_shed_ctx((brk_fx_context_t *)&fx_engine);
}
void brk_fx_watch_ctx(brk_fx_context_t *ctx, uint32_t slot){
    fx_engine_state_t *state = (fx_engine_state_t *)ctx; state->slots.watch = slot; }

void brk_fx_watch(uint32_t slot){
    brk_fx_watch_ctx((brk_fx_context_t *)&fx_engine, slot);
}

void brk_fx_set_fxx_ctx(brk_fx_context_t *ctx, uint32_t slot, const brk_fxx_t *x){
    fx_engine_state_t *state = (fx_engine_state_t *)ctx;
    if (slot < BRK_FX_ALL)
        *(brk_fxx_t *)&state->slots.fxx[slot] = *x;
}

void brk_fx_set_fxx(uint32_t slot, const brk_fxx_t *x){
    brk_fx_set_fxx_ctx((brk_fx_context_t *)&fx_engine, slot, x);
}

BRK_COLD void brk_fx_meter_ctx(brk_fx_context_t *ctx, uint32_t slot, brk_fx_meter_t *m){
    fx_engine_state_t *state = (fx_engine_state_t *)ctx;
    uint32_t i, live = slot < BRK_FX_ALL;
    m->in = live ? state->slots.mod[slot].in : 0.0f;
    m->out = live ? state->slots.mod[slot].out : 0.0f;
    m->mod = live ? state->slots.mod[slot].mod : 0.0f;
    m->ph = live ? state->slots.mod[slot].ph : 0.0f;
    for (i = 0; i < 4u; i++)
        m->p[i] = live ? state->slots.mod[slot].p[i] : 0.0f;
}

BRK_COLD void brk_fx_meter(uint32_t slot, brk_fx_meter_t *m){
    brk_fx_meter_ctx((brk_fx_context_t *)&fx_engine, slot, m);
}

typedef struct {
    fx_control_state_t *control;
    fx_slot_state_pool_t *slots;
    fx_master_state_t *master;
    reverb_state_t *reverb;
    dub_pool_t *dub;
    fx_load_state_t *load;
    fx_route_state_t *route;
} fx_runtime_context_t;

BRK_INL float dl_read(const int16_t *buf, uint32_t n, const dl_state_t *s, uint32_t ch, float d)
{
    float r = (float)s->w - d, t;
    uint32_t i;
    if (d + 1.0f > (float)s->fill)       /* (not written since the line was placed: silence) */
        return 0.0f;
    if (r < 0.0f)
        r += (float)n;
    i = (uint32_t)r;
    t = r - (float)i;
    return ((float)buf[2u * (i % n) + ch] * (1.0f - t) + (float)buf[2u * ((i + 1u) % n) + ch] * t) * (1.0f / 32000.0f);
}

/* the loop's saturation: soft(x * drive) * makeup blended in by w (a quarter of DRIVE at most) over the clean x: its
 * small-signal gain 1, never above |x|, a loud repeat losing a few dB at most; frozen (f 1) the loop passes untouched */
BRK_INL float dl_sat(float x, float drive, float makeup, float w, float f)
{
    float y = x + (soft(x * drive) * makeup - x) * w;
    return brk_clampf(y + (x - y) * f, -1.0f, 1.0f);
}

BRK_INL void dl_tick(const dl_c_t *c, dl_state_t *s, int16_t *buf, uint32_t n, float x, float *yl, float *yr)
{
    float ol, or_, mid, side, fb, pan, drive, makeup, input, rl, rr, fr, lp;
    if (!buf || n < 64u) {
        *yl = *yr = 0.0f;
        return;
    }
    s->time_s += (c->time - s->time_s) * 0.0005f;
    s->fb_s += (c->fb - s->fb_s) * 0.0015f;
    s->tone_s += (c->tone - s->tone_s) * 0.0015f;
    s->drive_s += (c->drive - s->drive_s) * 0.0015f;
    s->width_s += (c->width - s->width_s) * 0.0015f;
    s->freeze_s += ((float)c->freeze - s->freeze_s) * 0.0015f;
    ol = dl_read(buf, n, s, 0u, brk_clampf(s->time_s + brk_sin_turns(s->phase) * c->time * c->mod_depth * 0.08f,
                                          DL_MIN_FRAMES, (float)(n - 4u)));
    or_ = dl_read(buf, n, s, 1u, brk_clampf(s->time_s + brk_sin_turns(s->phase) * c->time * c->mod_depth * 0.08f,
                                          DL_MIN_FRAMES, (float)(n - 4u)));
    s->phase += c->mod_rate / 22050.0f;
    if (s->phase >= 1.0f)
        s->phase -= (float)(int32_t)s->phase;
    mid = 0.5f * (ol + or_);
    side = 0.5f * (ol - or_) * s->width_s;
    ol = rl = mid + side;
    or_ = rr = mid - side;
    s->lp_l += (ol - s->lp_l) * s->tone_s;
    s->lp_r += (or_ - s->lp_r) * s->tone_s;
    ol = s->lp_l + (rl - s->lp_l) * s->freeze_s;   /* (frozen: the loop as it was caught, its colour no longer taking
                                                     * from it) */
    or_ = s->lp_r + (rr - s->lp_r) * s->freeze_s;
    fr = or_;                            /* the filter in the feedback (right into left): each round darker or thinner */
    if (c->filter_mode) {
        float hp = svf_run(&s->filter, &c->filter, or_, &lp);
        fr = c->filter_mode == 1u ? lp : hp;
        fr += (or_ - fr) * s->freeze_s;
    } else
        s->filter = (svf_t){0};
    fb = s->fb_s + (0.9992f - s->fb_s) * s->freeze_s;
    if (c->safe && s->freeze_s < 0.5f && fb > 0.95f)
        fb = 0.95f;
    pan = (2.0f * c->feedback_pan - 1.0f) * 0.45f + brk_sin_turns(s->phase) * c->mod_depth * 0.25f;
    drive = 1.0f + 6.0f * s->drive_s;
    makeup = 1.0f / drive;
    input = x * (1.0f - s->freeze_s);
    buf[2u * s->w] = (int16_t)(dl_sat(input + dl_sat(fr * fb * (1.0f - pan), drive, makeup, 0.25f * s->drive_s,
                                             s->freeze_s), 1.0f, 1.0f, 1.0f, s->freeze_s) * 32000.0f);
    buf[2u * s->w + 1u] = (int16_t)(dl_sat(dl_sat(ol * fb * (1.0f + pan), drive, makeup, 0.25f * s->drive_s, s->freeze_s),
                                           1.0f, 1.0f, 1.0f, s->freeze_s) * 32000.0f);
    if (buf[2u * s->w] | buf[2u * s->w + 1u])
        s->quiet = 0u;
    else if (s->quiet < n)
        s->quiet++;
    s->w = (s->w + 1u) % n;
    if (s->fill < n)
        s->fill++;
    if (brk_absf(ol) > s->meter)
        s->meter = brk_absf(ol);
    if (brk_absf(or_) > s->meter)
        s->meter = brk_absf(or_);
    *yl = ol;
    *yr = or_;
}

BRK_AUDIO_RAM BRK_SIZE_OPT static void dl_run(const dl_c_t *c, dl_state_t *s, int16_t *buf, uint32_t n, float x, float *yl,
                                                 float *yr)
{
    float in, out_l, out_r, duck = 1.0f;
    s->mix_s += (c->mix - s->mix_s) * 0.002f;
    s->input_s += (c->input - s->input_s) * 0.002f;
    s->output_s += (c->output - s->output_s) * 0.002f;
    in = x * s->input_s;
    if (c->duck > 0.0f) {
        float a = brk_absf(x);
        s->duck += (a - s->duck) * (a > s->duck ? 0.01f : 0.0003f);
        duck = 1.0f - c->duck * brk_clampf(s->duck * 4.0f, 0.0f, 1.0f);
    }
    if (s->odd) {
        s->yo_l = s->y_l;
        s->yo_r = s->y_r;
        dl_tick(c, s, buf, n, 0.5f * (in + s->in_prev), &s->y_l, &s->y_r);
        out_l = 0.5f * (s->yo_l + s->y_l);
        out_r = 0.5f * (s->yo_r + s->y_r);
    } else {
        out_l = s->y_l;
        out_r = s->y_r;
    }
    s->in_prev = in;
    s->odd ^= 1u;
    *yl = out_l * s->output_s * duck;
    *yr = out_r * s->output_s * duck;
}

BRK_COLD static float dub_want(const brk_dub_params_t *p, float bpm)   /* the time asked for, frames at 22.05 kHz */
{
    if (p->division >= BRK_DLY_DIVS)
        return p->division < BRK_DUB_DIV_CHOICES ? (float)BRK_DUB_MS[p->division - BRK_DLY_DIVS] * 2.205f :
               22050.0f * 60.0f / (bpm * 4.0f);
    return DLY_STEPS[p->division] * 22050.0f * 60.0f / (bpm * 4.0f);
}
BRK_COLD static void dl_settings(dl_c_t *c, const brk_dub_params_t *p, uint32_t n, float bpm)
{
    float want = dub_want(p, bpm), tone = brk_clampf(p->tone, 0.0f, 1.0f);
    float cutoff = 40.0f * c_exp2(brk_clampf(p->cutoff, 0.0f, 1.0f) * 7.6439f);
    c->time = brk_clampf(want, DL_MIN_FRAMES, n > 36u ? (float)(n - 4u) : 32.0f);
    c->capped = (uint8_t)(want > c->time + 1.0f);
    c->fb = brk_clampf(p->feedback, 0.0f, 0.98f);
    c->tone = 0.08f + 0.9f * tone * tone;
    c->mix = brk_clampf(p->mix, 0.0f, 1.0f);
    c->input = 2.0f * brk_clampf(p->input, 0.0f, 1.0f);
    c->output = 2.0f * brk_clampf(p->output, 0.0f, 1.0f);
    c->drive = brk_clampf(p->drive, 0.0f, 1.0f);
    c->width = brk_clampf(p->width, 0.0f, 1.0f);
    {
        float g = c_tan_pi(brk_clampf(cutoff, 40.0f, 10000.0f) / 22050.0f);
        c->filter.k = 2.0f - 2.0f * DL_FILTER_RESONANCE;
        c->filter.a1 = 1.0f / (1.0f + g * (g + c->filter.k));
        c->filter.a2 = g * c->filter.a1;
        c->filter.a3 = g * c->filter.a2;
    }
    c->mod_rate = 0.05f * c_exp2(brk_clampf(p->mod_rate, 0.0f, 1.0f) * 7.3219f);
    c->mod_depth = brk_clampf(p->mod_depth, 0.0f, 1.0f);
    c->feedback_pan = brk_clampf(p->feedback_pan, 0.0f, 1.0f);
    c->duck = brk_clampf(p->duck, 0.0f, 1.0f);
    c->filter_mode = p->filter_mode <= 2u ? p->filter_mode : 0u;
    c->freeze = p->freeze ? 1u : 0u;
    c->safe = p->safe ? 1u : 0u;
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
}

void brk_fx_delay_buffer(int16_t *buf, uint32_t n){
    brk_fx_delay_buffer_ctx((brk_fx_context_t *)&fx_engine, buf, n);
}
void brk_fx_set_dub_ctx(brk_fx_context_t *ctx, uint32_t instance, const brk_dub_params_t *params){
    fx_engine_state_t *state = (fx_engine_state_t *)ctx;
    if (instance < BRK_DUB_LIVE && params)
        *(brk_dub_params_t *)&state->dub.settings[instance] = *params;
}

void brk_fx_set_dub(uint32_t instance, const brk_dub_params_t *params){
    brk_fx_set_dub_ctx((brk_fx_context_t *)&fx_engine, instance, params);
}
int brk_fx_dub_available_ctx(brk_fx_context_t *ctx, uint32_t instance){
    fx_engine_state_t *state = (fx_engine_state_t *)ctx;
    return state->dub.lines && instance < BRK_DUB_LIVE && state->dub.lines[instance].n >= 64u;
}

int brk_fx_dub_available(uint32_t instance){
    return brk_fx_dub_available_ctx((brk_fx_context_t *)&fx_engine, instance);
}
float brk_fx_dub_level_ctx(brk_fx_context_t *ctx, uint32_t instance){
    fx_engine_state_t *state = (fx_engine_state_t *)ctx;
    return brk_fx_dub_available_ctx(ctx, instance) ? state->dub.lines[instance].s.meter : 0.0f;
}

float brk_fx_dub_level(uint32_t instance){
    return brk_fx_dub_level_ctx((brk_fx_context_t *)&fx_engine, instance);
}
float brk_fx_dub_capped_ms_ctx(brk_fx_context_t *ctx, uint32_t instance){
    fx_engine_state_t *state = (fx_engine_state_t *)ctx;
    return brk_fx_dub_available_ctx(ctx, instance) && state->dub.lines[instance].c.capped ? state->dub.lines[instance].c.time * (1000.0f / 22050.0f) : 0.0f;
}

float brk_fx_dub_capped_ms(uint32_t instance){
    return brk_fx_dub_capped_ms_ctx((brk_fx_context_t *)&fx_engine, instance);
}

BRK_COLD static svf_c svf_coef(float hz, float res)
{
    svf_c c;
    float g = c_tan_pi(hz / (float)BRK_SR);
    c.k = 2.0f - 2.0f * brk_clampf(res, 0.0f, 0.95f);
    c.a1 = 1.0f / (1.0f + g * (g + c.k));
    c.a2 = g * c.a1;
    c.a3 = g * c.a2;
    return c;
}

/* one sample; *lp gets the low-pass, the return is the high-pass */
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

BRK_INL float fl_read(const float *buf, uint32_t w, float d)   /* d samples back from w, linear */
{
    float r = (float)w - d;
    int32_t i;
    float t;
    while (r < 0.0f)
        r += (float)FL_LEN;
    i = (int32_t)r;
    t = r - (float)i;
    return buf[(uint32_t)i % FL_LEN] * (1.0f - t) + buf[(uint32_t)(i + 1) % FL_LEN] * t;
}

/* clean below 0.8, then a soft knee that never passes 1 */
BRK_INL float knee(float x)
{
    float a = brk_absf(x);
    if (a <= 0.8f)
        return x;
    a = 0.8f + 0.2f * soft((a - 0.8f) * 5.0f);
    return x < 0.0f ? -a : a;
}

BRK_COLD void brk_fx_slot_defaults(brk_fxslot_t *s, int type)
{
    /* each effect's starting point: p[0..2], mix */
    static const float D[BRK_NFXT][4] = {
        {0.0f, 0.0f, 0.0f, 1.0f},        /* EMPTY */
        {0.55f, 0.3f, 0.0f, 1.0f},       /* FILTER: low-pass 1 kHz, a little resonance */
        {0.57f, 0.4f, 0.2f, 1.0f},       /* CRUNCH: 8 bits, 11 kHz */
        {0.35f, 0.6f, 0.7f, 1.0f},       /* DRIVE */
        {0.5f, 0.3f, 0.3f, 1.0f},        /* PUNCH */
        {0.4f, 0.6f, 0.75f, 0.5f},       /* FLANGER: 0.25 Hz, feedback +0.45 */
        {0.35f, 0.0f, 0.0f, 0.5f},       /* RING MOD: 100 Hz */
        {0.6f, 0.7f, 0.0f, 1.0f},        /* TREMOLO: 1/16 */
        {0.6f, 0.4f, 0.25f, 0.3f},       /* REVERB: a medium plate, 15 ms ahead */
        {2.0f / 7.0f, 0.88f, 0.78f, 0.85f}, /* DUB: 3/16, confident feedback, tone and return */
        {0.5f, 0.5f, 0.5f, 0.5f},        /* EQ: flat, the mid at 1 kHz */
        {0.4f, 0.5f, 0.15f, 1.0f},       /* TAPE: 10 dB of drive, a little wow */
        {0.5f, 0.35f, 0.45f, 1.0f},      /* MULTIBAND: the low held down, the rest lighter */
        {0.4f, 0.5f, 0.06f, 1.0f},       /* CLIP: +10 dB in, a middling knee, -0.7 dB */
        {1.0f / 3.0f, 0.2508f, 2.0f / 3.0f, 1.0f},   /* BAND GATE: -40 dB, keyed at 180 Hz, -40 dB closed */
    };
    uint32_t t = (uint32_t)type < BRK_NFXT ? (uint32_t)type : 0u;
    s->type = (uint8_t)t;
    s->on = 0u;
    s->rsv[0] = s->rsv[1] = 0u;
    s->p[0] = D[t][0];
    s->p[1] = D[t][1];
    s->p[2] = D[t][2];
    s->mix = D[t][3];
}

void brk_fx_defaults(brk_fx_t *p)
{
    uint32_t i;
    for (i = 0; i < BRK_FX_SAVED; i++)
        brk_fx_slot_defaults(&p->slot[i], FXT_EMPTY);
    p->wet = 1.0f;
    p->dj = 0.0f;
    p->flt_target = -0.92f;
    p->flt_res = 0.35f;
    p->flt_speed = 0.5f;
    p->dub_div = 1u;                     /* 3/16: the dub classic */
    p->rsv[0] = p->rsv[1] = p->rsv[2] = 0u;
    p->dub_fb = 0.88f;                    /* a confident, long dub tail straight out of the box */
    p->dub_tone = 0.78f;                  /* keep the first repeats present before they darken */
    p->dub_mix = 0.85f;                   /* the throw should be unmistakable */
}

void brk_fx_tempo_ctx(brk_fx_context_t *ctx, float bpm){
    fx_engine_state_t *state = (fx_engine_state_t *)ctx; state->control.bpm = brk_clampf(bpm, 40.0f, 300.0f); }

void brk_fx_tempo(float bpm){
    brk_fx_tempo_ctx((brk_fx_context_t *)&fx_engine, bpm);
}
float brk_fx_dj_now_ctx(brk_fx_context_t *ctx){
    fx_engine_state_t *state = (fx_engine_state_t *)ctx; return state->master.dj_position; }

float brk_fx_dj_now(void){
    return brk_fx_dj_now_ctx((brk_fx_context_t *)&fx_engine);
}

BRK_COLD void brk_fx_init_ctx(brk_fx_context_t *ctx){
    fx_engine_state_t *state = (fx_engine_state_t *)ctx;
    state->control.wet_override = -1.0f;
    rv_clear(&state->reverb);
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
}

BRK_COLD void brk_fx_init(void){
    brk_fx_init_ctx((brk_fx_context_t *)&fx_engine);
}

void brk_fx_set_ctx(brk_fx_context_t *ctx, const brk_fx_t *p){
    fx_engine_state_t *state = (fx_engine_state_t *)ctx;
    *(brk_fx_t *)&state->control.settings = *p;             /* written whole from the main loop; the render copies it per block */
}

void brk_fx_set(const brk_fx_t *p){
    brk_fx_set_ctx((brk_fx_context_t *)&fx_engine, p);
}

void brk_fx_set_wet_override_ctx(brk_fx_context_t *ctx, float wet){
    fx_engine_state_t *state = (fx_engine_state_t *)ctx;
    state->control.wet_override = wet < 0.0f ? -1.0f : brk_clampf(wet, 0.0f, 1.0f);
}

void brk_fx_set_wet_override(float wet){
    brk_fx_set_wet_override_ctx((brk_fx_context_t *)&fx_engine, wet);
}

void brk_fx_set_ext_ctx(brk_fx_context_t *ctx, uint32_t k, const brk_fxslot_t *s){
    fx_engine_state_t *state = (fx_engine_state_t *)ctx;
    if (k >= BRK_FX_SAVED && k < BRK_FX_SLOTS)
        *(brk_fxslot_t *)&state->slots.ext_settings[k - BRK_FX_SAVED] = *s;
}

void brk_fx_set_ext(uint32_t k, const brk_fxslot_t *s){
    brk_fx_set_ext_ctx((brk_fx_context_t *)&fx_engine, k, s);
}
void brk_fx_hits_ctx(brk_fx_context_t *ctx, const uint16_t *soff, const uint8_t *sidx, uint32_t ns, const uint16_t *roff, const uint8_t *rbits,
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
}

void brk_fx_hits(const uint16_t *soff, const uint8_t *sidx, uint32_t ns, const uint16_t *roff, const uint8_t *rbits,
                 uint32_t nr){
    brk_fx_hits_ctx((brk_fx_context_t *)&fx_engine, soff, sidx, ns, roff, rbits, nr);
}

void brk_fx_pad_buffer_ctx(brk_fx_context_t *ctx, void *mem){
    fx_engine_state_t *state = (fx_engine_state_t *)ctx;
    uint32_t v;
    state->slots.pad_on = 0u;
    for (v = BRK_FX_SAVED; v < BRK_FX_ALL; v++) {
        state->slots.external[v - BRK_FX_SAVED] = mem ? (slot_st_t *)((uint8_t *)mem + (v - BRK_FX_SAVED) * BRK_PAD_ST_BYTES) : 0;
        if (slot_state(&state->slots, v))
            slot_state(&state->slots, v)->type = 0xFFu;         /* (its state from nothing when it first plays) */
    }
}

void brk_fx_pad_buffer(void *mem){
    brk_fx_pad_buffer_ctx((brk_fx_context_t *)&fx_engine, mem);
}
void brk_fx_set_pad_ctx(brk_fx_context_t *ctx, uint32_t v, const brk_fxslot_t *s, uint32_t on){
    fx_engine_state_t *state = (fx_engine_state_t *)ctx;
    brk_fxslot_t c = *s;
    if (v >= BRK_PAD_V)
        return;
    if (c.type >= BRK_NFXT || c.type == FXT_MBCOMP)
        c.type = FXT_EMPTY;              /* (no MB COMP on a pad: its detail is the chain's) */
    *(brk_fxslot_t *)&state->slots.pad_settings[v] = c;
    state->slots.pad_on = on ? state->slots.pad_on | 1u << v : state->slots.pad_on & ~(1u << v);
}

void brk_fx_set_pad(uint32_t v, const brk_fxslot_t *s, uint32_t on){
    brk_fx_set_pad_ctx((brk_fx_context_t *)&fx_engine, v, s, on);
}
uint32_t brk_fx_pad_busy_ctx(brk_fx_context_t *ctx){
    fx_engine_state_t *state = (fx_engine_state_t *)ctx; return state->slots.pad_busy | state->slots.pad_on; }

uint32_t brk_fx_pad_busy(void){
    return brk_fx_pad_busy_ctx((brk_fx_context_t *)&fx_engine);
}
/* ROUTE and layer inputs published by the main loop, consumed at the next render block. */
void brk_fx_layer_ctx(brk_fx_context_t *ctx, const float *lay){
    fx_engine_state_t *state = (fx_engine_state_t *)ctx; state->route.layer = lay; }

void brk_fx_layer(const float *lay){
    brk_fx_layer_ctx((brk_fx_context_t *)&fx_engine, lay);
}
BRK_COLD void brk_fx_sources_ctx(brk_fx_context_t *ctx, const float *fills, const float *loops, const float *shots){
    fx_engine_state_t *state = (fx_engine_state_t *)ctx;
    state->route.sources[0] = fills;
    state->route.sources[1] = loops;
    state->route.sources[2] = shots;
}

BRK_COLD void brk_fx_sources(const float *fills, const float *loops, const float *shots){
    brk_fx_sources_ctx((brk_fx_context_t *)&fx_engine, fills, loops, shots);
}
BRK_COLD void brk_fx_route_ctx(brk_fx_context_t *ctx, const uint8_t *at, const float *wet, uint32_t dj, float pads, float out){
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

BRK_COLD void brk_fx_route(const uint8_t *at, const float *wet, uint32_t dj, float pads, float out){
    brk_fx_route_ctx((brk_fx_context_t *)&fx_engine, at, wet, dj, pads, out);
}

/* Andrew Simper's state-variable EQ bands (SvfLinearTrapOptimised2): g from the frequency, k the damping, and the
 * mix of the input, band and low outputs. A = 10^(dB/40) = 2^(dB * 0.0830), sqrt(A) = 2^(dB * 0.0415) */
enum { BAND_LOWSHELF, BAND_BELL, BAND_HIGHSHELF };
BRK_COLD static void eq_band(svf_c *c, float *m, int kind, float hz, float q, float db)
{
    float A = c_exp2(db * 0.08304f), sA = c_exp2(db * 0.04152f), g = c_tan_pi(hz / (float)BRK_SR);
    if (kind == BAND_LOWSHELF)
        g /= sA;
    else if (kind == BAND_HIGHSHELF)
        g *= sA;
    c->k = kind == BAND_BELL ? 1.0f / (q * A) : 1.0f / q;
    c->a1 = 1.0f / (1.0f + g * (g + c->k));
    c->a2 = g * c->a1;
    c->a3 = g * c->a2;
    if (kind == BAND_LOWSHELF) {
        m[0] = 1.0f;
        m[1] = c->k * (A - 1.0f);
        m[2] = A * A - 1.0f;
    } else if (kind == BAND_BELL) {
        m[0] = 1.0f;
        m[1] = c->k * (A * A - 1.0f);
        m[2] = 0.0f;
    } else {
        m[0] = A * A;
        m[1] = c->k * (1.0f - A) * A;
        m[2] = 1.0f - A * A;
    }
}

BRK_INL float eq_run(svf_t *s, const svf_c *c, const float *m, float x)
{
    float v3 = x - s->ic2, v1 = c->a1 * s->ic1 + c->a2 * v3, v2 = s->ic2 + c->a2 * s->ic1 + c->a3 * v3;
    s->ic1 = 2.0f * v1 - s->ic1;
    s->ic2 = 2.0f * v2 - s->ic2;
    return m[0] * x + m[1] * v1 + m[2] * v2;
}



/* MB COMP's detail: per slot, set from the main loop */
const float BRK_MB_RATIO[BRK_MB_RATIOS] = {1.0f, 1.2f, 1.5f, 2.0f, 2.5f, 3.0f, 4.0f, 5.0f, 6.0f, 8.0f, 10.0f, 12.0f,
                                           16.0f, 20.0f, 1000.0f};

BRK_COLD void brk_mbc_defaults(brk_mbc_t *m)
{
    /* what MB COMP always was: -30 dB and 8:1 at full amount, the low slow (10 ms in, 150 out), the mid 5 / 100, the
     * high fast (2 / 60), split at 200 Hz and 2.5 kHz, a hard knee, nothing added after */
    static const float ATT[3] = {0.6667f, 0.5661f, 0.4337f}, REL[3] = {0.5878f, 0.5f, 0.3890f};
    uint32_t b;
    for (b = 0; b < MB_BANDS; b++) {
        m->thr[b] = 0.375f;
        m->ratio[b] = 9.0f / (float)(BRK_MB_RATIOS - 1u);
        m->att[b] = ATT[b];
        m->rel[b] = REL[b];
        m->gain[b] = 0.5f;
    }
    m->xlo = 0.5372f;
    m->xhi = 0.3686f;
    m->knee = 0.0f;
    m->out = 0.5f;
    m->solo = 0u;
    m->rsv[0] = m->rsv[1] = m->rsv[2] = 0u;
}

void brk_fx_set_mbc_ctx(brk_fx_context_t *ctx, uint32_t slot, const brk_mbc_t *m){
    fx_engine_state_t *state = (fx_engine_state_t *)ctx;
    if (slot < BRK_FX_SLOTS)
        *(brk_mbc_t *)&state->slots.mbc[slot] = *m;   /* (whole, as brk_fx_set: the render copies it per block) */
}

void brk_fx_set_mbc(uint32_t slot, const brk_mbc_t *m){
    brk_fx_set_mbc_ctx((brk_fx_context_t *)&fx_engine, slot, m);
}
typedef struct {
    fx_hit_state_t hits;
    uint32_t sample_index;
    uint8_t reverb_taken;
    float cur_throw, cur_verb;
} fx_block_state_t;


/* a slot's modulator, once a block: its phase on the tempo, S&H's new value each cycle, ENV the slot's input followed
 * (-36 .. 0 dB as 0..1); the setting it targets moved by it (the render's copy of the slot: fresh each block); the
 * meters */
static brk_fxslot_t *slot_of(fx_slot_state_pool_t *pool, uint32_t k)
{
    return k < BRK_FX_SAVED ? &pool->render.slot[k] : k < BRK_FX_SLOTS ? &pool->ext_render[k - BRK_FX_SAVED] : &pool->pad_render[k - BRK_FX_SLOTS];
}
BRK_COLD static void mod_block(fx_runtime_context_t *runtime, uint32_t k, uint32_t n, const float *x)
{
    fx_slot_state_pool_t *pool = runtime->slots;
    brk_fxslot_t *f = slot_of(pool, k);
    fx_mod_state_t *state = &pool->mod[k];
    float depth = (brk_clampf(x[FXX_DEPTH], 0.0f, 1.0f) - 0.5f) * 2.0f, m, *t;
    uint32_t shape = brk_idx(x[FXX_SHAPE], BRK_MOD_SHAPES), i;
    float steps = MOD_STEPS[brk_idx(x[FXX_RATE], BRK_MOD_DIVS)];
    state->ph += (float)n / (steps * (float)BRK_SR * 60.0f / (runtime->control->bpm * 4.0f));
    if (state->ph >= 1.0f) {
        state->ph -= (float)(int32_t)state->ph;
        state->sh = 2.0f * brk_randf(&state->rng) - 1.0f;
    }
    state->env += (state->pk_in - state->env) * (state->pk_in > state->env ? 0.6f : 0.08f);
    if (shape == MOD_ENV)
        m = state->env > 0.0001f ? brk_clampf((6.0206f * c_log2(state->env) + 36.0f) * (1.0f / 36.0f), 0.0f, 1.0f) : 0.0f;
    else
        m = shape == MOD_SH ? state->sh : brk_mod_wave(shape, state->ph);
    state->mod = m;
    state->in = state->pk_in > state->in * 0.94f ? state->pk_in : state->in * 0.94f;
    state->out = state->pk_out > state->out * 0.94f ? state->pk_out : state->out * 0.94f;
    state->pk_in = state->pk_out = 0.0f;
    state->track = k == runtime->slots->watch || (shape == MOD_ENV && (depth < -0.01f || depth > 0.01f));
    if (depth < -0.01f || depth > 0.01f) {
        i = brk_idx(x[FXX_TARGET], 4u);
        t = i < 3u ? &f->p[i] : &f->mix;
        *t = brk_clampf(*t + 0.5f * depth * m, 0.0f, 1.0f);
    }
    for (i = 0; i < 3u; i++)
        state->p[i] = f->p[i];
    state->p[3] = f->mix;
}

BRK_COLD static void slot_block(fx_runtime_context_t *runtime, fx_block_state_t *block, uint32_t k, const float *x)
{
    fx_slot_state_pool_t *pool = runtime->slots;
    reverb_state_t *r = runtime->reverb;
    dub_pool_t *dub = runtime->dub;
    const brk_fxslot_t *f = slot_of(pool, k);
    slot_st_t *s = slot_state(pool, k);
    slot_c_t *c = &pool->config[k];
    float p0 = brk_clampf(f->p[0], 0.0f, 1.0f), p1 = brk_clampf(f->p[1], 0.0f, 1.0f), p2 = brk_clampf(f->p[2], 0.0f, 1.0f);
    float x0 = brk_clampf(x[0], 0.0f, 1.0f), x1 = brk_clampf(x[1], 0.0f, 1.0f), x2 = brk_clampf(x[2], 0.0f, 1.0f);
    float x3 = brk_clampf(x[3], 0.0f, 1.0f);
    uint32_t t = f->type < BRK_NFXT ? f->type : FXT_EMPTY;
    if (s->type != t) {                  /* a new effect here: its state from nothing */
        uint8_t *z = (uint8_t *)s;
        uint32_t i;
        for (i = 0; i < sizeof *s; i++)
            z[i] = 0u;
        s->type = (uint8_t)t;
        s->hz_s = 30.0f * c_exp2(p0 * 9.06f);
        s->gr = 1.0f;
        if (t == FXT_REVERB && !block->reverb_taken)
            rv_clear(r);                  /* a reverb put in: its tail from silence (not one that is in use) */
    }
    c->type = (uint8_t)t;
    c->on = (uint8_t)(f->on && t != FXT_EMPTY);
    c->mix = brk_clampf(f->mix, 0.0f, 1.0f);
    switch (t) {
    case FXT_FILTER:                     /* the cutoff glides (no zipper noise, PRD A-41) */
        s->hz_s += (30.0f * c_exp2(p0 * 9.06f) - s->hz_s) * 0.3f;
        c->c = svf_coef(brk_clampf(s->hz_s, 20.0f, 18000.0f), p1 * 0.95f);
        c->mode = (uint8_t)(p2 < 0.33f ? 0u : p2 < 0.67f ? 1u : 2u);
        /* extras: q[0] the drive (1: none), q[1] its make-up (a 0.7 peak stays 0.7), qi 24 dB; e[0] the right's */
        c->q[0] = 1.0f + 7.0f * x0 * x0;
        c->q[1] = 0.7f / soft(0.7f * c->q[0]);
        c->qi = (uint8_t)(x1 >= 0.5f);
        c->e[0] = x2 > 0.005f ? svf_coef(brk_clampf(s->hz_s * c_exp2(2.0f * x2), 20.0f, 18000.0f), p1 * 0.95f) : c->c;
        break;
    case FXT_CRUNCH:                     /* a: the levels (2^(bits-1)), b: the rate's step, g: the drive */
        c->a = c_exp2(16.0f - 14.0f * p0 - 1.0f);
        c->b = c_exp2(-p1 * 5.46f);
        c->g = 1.0f + 8.0f * p2;
        /* extras: q[0] the tone's coefficient (1: off), q[1] the dither (in steps) */
        c->q[0] = x0 > 0.99f ? 1.0f
                  : brk_clampf(c_tan_pi((1000.0f * c_exp2(x0 * 4.32f)) / (float)BRK_SR) * 2.0f, 0.02f, 1.0f);
        c->q[1] = x1;
        break;
    case FXT_DRIVE:                      /* g: the gain, b: the tone's coefficient, a: the level after */
        c->g = 1.0f + 29.0f * p0 * p0;
        c->b = brk_clampf(c_tan_pi((800.0f * c_exp2(p1 * 4.3f)) / (float)BRK_SR) * 2.0f, 0.02f, 1.0f);
        c->a = (0.25f + 0.75f * p2) * (1.0f + 0.3f * p0);
        /* extras: qi the shape, q[0] the bias, q[1] the low cut's coefficient (0: off) */
        c->qi = (uint8_t)brk_idx(x0, 4u);
        c->q[0] = 0.6f * x1;
        c->q[1] = x2 > 0.005f ? brk_clampf(6.2832f * 20.0f * c_exp2(x2 * 5.32f) / (float)BRK_SR, 0.0f, 0.5f) : 0.0f;
        break;
    case FXT_PUNCH:                      /* a: the threshold, b: attack, g: release (per-sample coefficients) */
        c->a = c_exp2(-p0 * 5.0f);    /* 1 .. 1/32: the more, the lower */
        c->b = 1.0f / (1.0f + (0.1f + 29.9f * p1 * p1) * 44.1f);
        c->g = 1.0f / (1.0f + (20.0f + 480.0f * p2) * 44.1f);
        /* extras: q[0] 1/ratio, q[1] the make-up (to full scale, and more), q[2] the side-chain's high-pass */
        c->q[0] = 1.0f / BRK_PUNCH_RATIO[brk_idx(x0, BRK_PUNCH_RATIOS)];
        c->q[1] = c_exp2(x1 * 12.0f * 0.16610f) / (c->a + (1.0f - c->a) * c->q[0]);
        c->q[2] = x2 > 0.005f ? 6.2832f * 20.0f * c_exp2(x2 * 3.907f) / (float)BRK_SR : 0.0f;
        break;
    case FXT_FLANGER:                    /* a: the rate's step, b: the depth's span (samples), g: feedback */
        c->a = 0.02f * c_exp2(p0 * 9.0f) / (float)BRK_SR;
        c->b = (0.2f + 4.8f * p1) * 44.1f;
        c->g = (2.0f * p2 - 1.0f) * 0.9f;
        /* extras: q[0] where the sweep starts (samples), q[1] the right's phase behind, the rate on the tempo */
        c->q[0] = 9.0f + 111.0f * x0;
        if (c->q[0] + c->b > 250.0f)
            c->b = 250.0f - c->q[0];
        c->q[1] = 0.5f * x1;
        if (brk_idx(x2, BRK_FLSYNCS))
            c->a = 1.0f / (FLSYNC_STEPS[brk_idx(x2, BRK_FLSYNCS)] * (float)BRK_SR * 60.0f / (runtime->control->bpm * 4.0f));
        break;
    case FXT_RING:                       /* a: left's step, b: right's */
        c->a = 20.0f * c_exp2(p0 * 6.64f) / (float)BRK_SR;
        c->b = c->a * (1.0f + p1);
        c->qi = (uint8_t)(brk_idx(x0, 3u) | (x1 >= 0.5f ? 4u : 0u));   /* the wave (SINE TRI SQUARE), 4: AM */
        break;
    case FXT_REVERB:                     /* a: decay, b: damping, g: pre-delay (22.05 kHz samples) */
        if (block->reverb_taken || !c->on) {        /* (one reverb: a second passes the sound on) */
            c->on = 0u;
            break;
        }
        block->reverb_taken = 1;
        c->a = 0.25f + 0.72f * p0;
        c->b = 0.0005f + 0.7f * p1;
        c->g = (float)(uint32_t)(p2 * (float)(RV_PRE - 2u));
        r->width = x0;                  /* the extras straight into the plate (there is one) */
        r->lc = x1 > 0.005f ? brk_clampf(6.2832f * 20.0f * c_exp2(x1 * 4.907f) / 22050.0f, 0.0f, 0.5f) : 0.0f;
        r->exc = (float)RV_EXC * x2;
        r->g1 = 0.75f * (0.4f + 0.6f * x3);
        r->g2 = 0.625f * (0.4f + 0.6f * x3);
        break;
    case FXT_DELAY:                      /* the chain's DUB (its settings: brk_fx_process); a black key's: mix its send */
        if (k < BRK_FX_SLOTS && (k != dub->chain_slot || (!runtime->dub->lines || runtime->dub->lines[BRK_DUB_CHAIN].n < 64u)))
            c->on = 0u;                  /* (one DUB in the chain: a second passes the sound on) */
        break;
    case FXT_EQ:                         /* three bands; mix is the mid's frequency */
        eq_band(&c->e[0], c->m[0], BAND_LOWSHELF, 40.0f * c_exp2(x0 * 3.3219f), 0.707f, (p0 - 0.5f) * 24.0f);
        eq_band(&c->e[1], c->m[1], BAND_BELL, 200.0f * c_exp2(c->mix * 4.64f), 0.3f * c_exp2(x1 * 3.737f),
                (p1 - 0.5f) * 24.0f);
        eq_band(&c->e[2], c->m[2], BAND_HIGHSHELF, 2000.0f * c_exp2(x2 * 3.0f), 0.707f, (p2 - 0.5f) * 24.0f);
        c->q[0] = c_exp2((x3 - 0.5f) * 24.0f * 0.16610f);   /* the level */
        break;
    case FXT_TAPE: {                     /* g: drive, a: make-up, b: top roll-off, e[0]: head bump;
                                          * q[3]: character (VINTAGE/WARM/CRUNCH/DUST), m[1][0]: wow depth */
        float d = p0 * 24.0f;            /* 0 dB: barely bent (0.3 into the curve); 24 dB: deep into it. The make-up
                                          * keeps a peak of 0.9 at 0.9, so the drive packs the quiet parts in */
        c->g = 0.3f * c_exp2(d * 0.1661f);
        c->q[3] = (float)brk_idx(x3, 4u);
        {
            float mode = c->q[3], bias = mode < 0.5f ? 0.12f : mode < 1.5f ? 0.26f :
                         mode < 2.5f ? 0.04f : 0.08f;
            float drive = c->g * (mode >= 1.5f && mode < 2.5f ? 1.55f : mode >= 2.5f ? 1.2f : 1.0f);
            c->a = 0.9f / (soft(drive * 0.9f + bias) - soft(bias));
        }
        c->b = brk_clampf(c_tan_pi((18000.0f * c_exp2(-p1 * 1.85f)) / (float)BRK_SR) * 2.0f, 0.05f, 1.0f);
        eq_band(&c->e[0], c->m[0], BAND_BELL, 90.0f, 1.2f, p1 * 4.0f);
        c->m[1][0] = p2 * 66.0f * 0.8f;  /* wow depth remains on MAIN for saved-setting compatibility */
        c->m[1][1] = x0 * 66.0f * 0.3f;
        c->m[1][2] = 0.1f * c_exp2(x1 * 4.907f) / (float)BRK_SR;
        c->q[0] = x2 * x2 * 0.02f;
        break;
    }
    case FXT_MBCOMP: {                   /* c: the low's split, e[0] the high's; per band m[b]: log2 of the threshold,
                                          * the slope (1 - 1/ratio), the level after (the make-up, its gain, the
                                          * output); each the band's amount of brk_mbc_t's threshold and ratio */
        const float amt[3] = {p0, p1, p2};
        const brk_mbc_t *m = (const brk_mbc_t *)&pool->mbc[k];
        float out = c_exp2(brk_mb_db24(m->out) * 0.16610f);
        uint32_t b;
        c->c = svf_coef(brk_mb_xlo_hz(m->xlo), 0.0f);
        c->e[0] = svf_coef(brk_mb_xhi_hz(m->xhi), 0.0f);
        c->mb_w = brk_mb_knee_db(m->knee) * 0.16610f;   /* (dB to octaves of level: / 6.02) */
        c->mb_solo = (uint8_t)(m->solo <= MB_BANDS ? m->solo : 0u);
        for (b = 0; b < MB_BANDS; b++) {
            float th = brk_mb_thr_db(m->thr[b]) * 0.16610f * amt[b];
            float ratio = 1.0f + (brk_mb_ratio(m->ratio[b]) - 1.0f) * amt[b], slope = 1.0f - 1.0f / ratio;
            c->m[b][0] = th;
            c->m[b][1] = slope;
            /* half the reduction a full-scale band gets, the band's gain, the output */
            c->m[b][2] = c_exp2(0.5f * brk_mb_reduce(-th, slope, c->mb_w) +
                                   brk_mb_db24(m->gain[b]) * 0.16610f) * out;
            c->mb_att[b] = 1.0f / (1.0f + brk_mb_att_ms(m->att[b]) * 44.1f);
            c->mb_rel[b] = 1.0f / (1.0f + brk_mb_rel_ms(m->rel[b]) * 44.1f);
        }
        break;
    }
    case FXT_CLIP:                       /* g: the drive (over the ceiling), a: the ceiling, b: how hard */
        c->a = c_exp2(-p2 * 12.0f * 0.1661f);
        c->g = c_exp2(p0 * 24.0f * 0.1661f) / c->a;
        c->b = p1;
        c->q[0] = 0.5f * x0;             /* the bias; the output; the bias's own place on the curve (taken off) */
        c->q[1] = c_exp2((x1 - 1.0f) * 12.0f * 0.16610f);
        c->q[2] = brk_clip_curve(c->q[0], c->b);
        break;
    case FXT_BGATE: {                    /* c: the key band (an octave wide: k 1); a: the threshold, g: where it closes
                                          * again (-3 dB under it), b: the floor (its range); q[0] attack, q[1] release
                                          * (per sample); qi the trigger | what it gates << 2; tg: the hits opening it */
        uint32_t trig = brk_idx(x2, BG_TRIGS), j;
        c->c = svf_coef(40.0f * c_exp2(p1 * 8.6439f), 0.5f);
        c->a = c_exp2((60.0f * p0 - 60.0f) * 0.16610f);
        c->g = c->a * 0.7079f;
        c->b = c_exp2(-60.0f * p2 * 0.16610f);
        c->q[0] = 1.0f / (1.0f + 0.1f * c_exp2(x0 * 8.2288f) * 44.1f);
        c->q[1] = 1.0f / (1.0f + 5.0f * c_exp2(x1 * 7.6439f) * 44.1f);
        c->qi = (uint8_t)(trig | brk_idx(x3, BG_SCOPES) << 2);
        c->ntg = 0u;
        if (trig == BG_STEP) {           /* the pattern's 16ths of the bar */
            uint32_t pat = BRK_BG_PAT[brk_idx(p0, BRK_BG_PATS)];
            for (j = 0; j < block->hits.step_count; j++)
                if (pat >> (block->hits.step_index[j] & 15u) & 1u)
                    c->tg[c->ntg++] = block->hits.step_offset[j];
        } else if (trig == BG_SLICE) {   /* the slices of its role (the Slice Map's) */
            uint32_t m = BRK_BG_ROLE[brk_idx(p0, BRK_BG_ROLES)];
            for (j = 0; j < block->hits.role_count; j++)
                if (block->hits.role_bits[j] & m)
                    c->tg[c->ntg++] = block->hits.role_offset[j];
        }
        s->mb_n = 0u;
        break;
    }
    case FXT_TREMOLO: {                  /* a: the cycle's step (on the tempo), b: depth, g: pan */
        uint32_t d = (uint32_t)(p0 * (float)(BRK_TREM_DIVS - 1u) + 0.5f);
        c->a = 1.0f / (TREM_STEPS[d < BRK_TREM_DIVS ? d : 0u] * (float)BRK_SR * 60.0f / (runtime->control->bpm * 4.0f));
        c->b = p1;
        c->g = p2;
        c->qi = (uint8_t)brk_idx(x0, 4u);   /* the shape (SINE TRI SQUARE SAW), q[0] the smoothing's coefficient */
        c->q[0] = 1.0f / (1.0f + x1 * x1 * 400.0f);
        break;
    }
    default:
        break;
    }
}

BRK_INL void slot_run(fx_runtime_context_t *runtime, fx_block_state_t *block, uint32_t k, float *xl, float *xr)
{
    fx_slot_state_pool_t *pool = runtime->slots;
    reverb_state_t *r = runtime->reverb;
    dub_pool_t *dub = runtime->dub;
    slot_st_t *s = slot_state(pool, k);
    const slot_c_t *c = &pool->config[k];
    float yl = *xl, yr = *xr, lp;
    uint32_t i;
    switch (c->type) {
    case FXT_FILTER: {                   /* (the drive into it; 24 dB: the same again) */
        uint32_t j, n2 = c->qi ? 2u : 1u;
        if (c->q[0] > 1.001f) {
            yl = soft(yl * c->q[0]) * c->q[1];
            yr = soft(yr * c->q[0]) * c->q[1];
        }
        for (j = 0; j < n2; j++) {
            svf_t *fs = j ? s->eq[0] : s->f;
            float il = yl, ir = yr;
            float hl = svf_run(&fs[0], &c->c, il, &lp), lpl = lp;
            float hr = svf_run(&fs[1], &c->e[0], ir, &lp), lpr = lp;
            if (c->mode == 0u) {
                yl = lpl;
                yr = lpr;
            } else if (c->mode == 2u) {
                yl = hl;
                yr = hr;
            } else {                     /* band-pass: what is neither */
                yl = il - hl - lpl;
                yr = ir - hr - lpr;
            }
        }
        break;
    }
    case FXT_CRUNCH:                     /* sample and hold at the lower rate, then fewer bits */
        s->hph += c->b;
        if (s->hph >= 1.0f) {
            float dz = c->q[1] > 0.0f ? c->q[1] * (brk_randf(&s->rng) - 0.5f) : 0.0f;   /* (the dither, in steps) */
            s->hph -= 1.0f;
            s->hold[0] = (float)(int32_t)(soft(yl * c->g) * c->a + dz) / c->a;
            s->hold[1] = (float)(int32_t)(soft(yr * c->g) * c->a + dz) / c->a;
        }
        yl = s->hold[0];
        yr = s->hold[1];
        if (c->q[0] < 1.0f) {            /* the tone: the steps' edges rounded */
            s->lp[0] += (yl - s->lp[0]) * c->q[0];
            s->lp[1] += (yr - s->lp[1]) * c->q[0];
            yl = s->lp[0];
            yr = s->lp[1];
        }
        break;
    case FXT_DRIVE:                      /* (the low cut,) gain into its curve, a tone filter, the level */
        if (c->q[1] > 0.0f) {
            s->hp[0] += (yl - s->hp[0]) * c->q[1];
            s->hp[1] += (yr - s->hp[1]) * c->q[1];
            yl -= s->hp[0];
            yr -= s->hp[1];
        }
        s->lp[0] += (brk_drive_curve(c->qi, yl * c->g, c->q[0]) - s->lp[0]) * c->b;
        s->lp[1] += (brk_drive_curve(c->qi, yr * c->g, c->q[0]) - s->lp[1]) * c->b;
        yl = s->lp[0] * c->a;
        yr = s->lp[1] * c->a;
        break;
    case FXT_PUNCH: {                    /* a peak compressor (its ratio above the threshold), made up to full scale;
                                          * the level it follows through the side-chain's high-pass */
        float pk, want, dl_ = yl, dr = yr;
        if (c->q[2] > 0.0f) {
            s->hp[0] += (0.5f * (yl + yr) - s->hp[0]) * c->q[2];
            dl_ = dr = 0.5f * (yl + yr) - s->hp[0];
        }
        pk = brk_absf(dl_) > brk_absf(dr) ? brk_absf(dl_) : brk_absf(dr);
        s->env += (pk - s->env) * (pk > s->env ? c->b : c->g);
        want = s->env > c->a ? (c->a + (s->env - c->a) * c->q[0]) / s->env : 1.0f;
        s->gr += (want - s->gr) * 0.02f;
        yl *= s->gr * c->q[1];
        yr *= s->gr * c->q[1];
        break;
    }
    case FXT_FLANGER: {                  /* 9 samples + the depth's sweep, the right a quarter turn behind */
        float dl = c->q[0] + c->b * (0.5f + 0.5f * brk_sin_turns(s->ph));
        float dr = c->q[0] + c->b * (0.5f + 0.5f * brk_sin_turns(s->ph + c->q[1]));
        float rl = fl_read(s->fl[0], s->w, dl), rr = fl_read(s->fl[1], s->w, dr);
        s->fl[0][s->w] = yl + rl * c->g;
        s->fl[1][s->w] = yr + rr * c->g;
        s->w = (s->w + 1u) % FL_LEN;
        yl = 0.5f * (yl + rl);
        yr = 0.5f * (yr + rr);
        s->ph += c->a;
        if (s->ph >= 1.0f)
            s->ph -= 1.0f;
        break;
    }
    case FXT_RING: {                     /* the carrier's wave; AM: lifted to 0..1 */
        float cl = c->qi & 3u ? brk_mod_wave((c->qi & 3u) == 1u ? MOD_TRI : MOD_SQUARE, s->ph) : brk_sin_turns(s->ph);
        float cr = c->qi & 3u ? brk_mod_wave((c->qi & 3u) == 1u ? MOD_TRI : MOD_SQUARE, s->ph2) : brk_sin_turns(s->ph2);
        if (c->qi & 4u) {
            cl = 0.5f + 0.5f * cl;
            cr = 0.5f + 0.5f * cr;
        }
        yl *= cl;
        yr *= cr;
        s->ph += c->a;
        s->ph2 += c->b;
        if (s->ph >= 1.0f)
            s->ph -= 1.0f;
        if (s->ph2 >= 1.0f)
            s->ph2 -= 1.0f;
        break;
    }
    case FXT_EQ:                         /* (no mix: the bands are the sound) */
        for (i = 0; i < 3u; i++) {
            yl = eq_run(&s->eq[i][0], &c->e[i], c->m[i], yl);
            yr = eq_run(&s->eq[i][1], &c->e[i], c->m[i], yr);
        }
        *xl = yl * c->q[0];
        *xr = yr * c->q[0];
        return;
    case FXT_TAPE: {                     /* the wow first (a short line read wandering), then the drive into a curve
                                          * leaning one way (even harmonics), the bump, the top rolled off */
        float d, rl, rr, bias, drive = c->g, mode = c->q[3];
        s->ph += c->m[1][2];             /* wow */
        if (s->ph >= 1.0f)
            s->ph -= 1.0f;
        s->ph2 += 6.3f / (float)BRK_SR;  /* flutter */
        if (s->ph2 >= 1.0f)
            s->ph2 -= 1.0f;
        d = 80.0f + c->m[1][0] * brk_sin_turns(s->ph) + c->m[1][1] * brk_sin_turns(s->ph2);
        s->fl[0][s->w] = yl;
        s->fl[1][s->w] = yr;
        rl = c->m[1][0] + c->m[1][1] > 0.5f ? fl_read(s->fl[0], s->w, d) : yl;
        rr = c->m[1][0] + c->m[1][1] > 0.5f ? fl_read(s->fl[1], s->w, d) : yr;
        s->w = (s->w + 1u) % FL_LEN;
        /* Four deliberately different tape flavours. These are lightweight character curves, not four
         * separate processors: VINTAGE is the original balanced tape curve; WARM leans into even harmonics;
         * CRUNCH pushes a firmer knee; DUST is darker and slightly more driven. */
        bias = mode < 0.5f ? 0.12f : mode < 1.5f ? 0.26f : mode < 2.5f ? 0.04f : 0.08f;
        if (mode >= 1.5f && mode < 2.5f)
            drive *= 1.55f;
        else if (mode >= 2.5f)
            drive *= 1.2f;
        rl = (soft(rl * drive + bias) - soft(bias)) * c->a;
        rr = (soft(rr * drive + bias) - soft(bias)) * c->a;
        if (mode >= 1.5f && mode < 2.5f) {
            rl = knee(rl * 1.35f);
            rr = knee(rr * 1.35f);
        }
        if (c->q[0] > 0.0f) {            /* hiss */
            rl += c->q[0] * (brk_randf(&s->rng) - 0.5f);
            rr += c->q[0] * (brk_randf(&s->rng) - 0.5f);
        }
        rl = eq_run(&s->eq[0][0], &c->e[0], c->m[0], rl);
        rr = eq_run(&s->eq[0][1], &c->e[0], c->m[0], rr);
        s->lp[0] += (rl - s->lp[0]) * (mode >= 2.5f ? c->b * 0.62f : c->b);
        s->lp[1] += (rr - s->lp[1]) * (mode >= 2.5f ? c->b * 0.62f : c->b);
        yl = s->lp[0];
        yr = s->lp[1];
        break;
    }
    case FXT_MBCOMP: {                   /* split (low and high by their filters, mid what is left), each band's level
                                          * followed (left and right together), pressed, made up, summed */
        float bl[3], br[3], hp, lpl, lpr;
        uint32_t b;
        svf_run(&s->f[0], &c->c, yl, &lpl);
        svf_run(&s->f[1], &c->c, yr, &lpr);
        bl[0] = lpl;
        br[0] = lpr;
        bl[2] = svf_run(&s->eq[0][0], &c->e[0], yl, &hp);
        br[2] = svf_run(&s->eq[0][1], &c->e[0], yr, &hp);
        bl[1] = yl - bl[0] - bl[2];
        br[1] = yr - br[0] - br[2];
        yl = yr = 0.0f;
        for (b = 0; b < 3u; b++) {
            float pk = brk_absf(bl[b]) > brk_absf(br[b]) ? brk_absf(bl[b]) : brk_absf(br[b]);
            s->mb_env[b] += (pk - s->mb_env[b]) * (pk > s->mb_env[b] ? c->mb_att[b] : c->mb_rel[b]);
            if (!(s->mb_n & 3u)) {       /* the gain: the reduction over the threshold through the knee, in octaves */
                float over = s->mb_env[b] > 1e-6f ? brk_log2f(s->mb_env[b]) - c->m[b][0] : -20.0f;
                float red = c->m[b][1] > 0.0f ? brk_mb_reduce(over, c->m[b][1], c->mb_w) : 0.0f;
                s->mb_g[b] = red > 0.0f ? brk_exp2f(-red) : 1.0f;
            }
            if (c->mb_solo && c->mb_solo != b + 1u)
                continue;                /* (soloed: that band alone) */
            yl += bl[b] * s->mb_g[b] * c->m[b][2];
            yr += br[b] * s->mb_g[b] * c->m[b][2];
        }
        s->mb_n++;
        if (c->mb_solo) {                /* a band alone: heard as it is, no dry under it */
            *xl = yl;
            *xr = yr;
            return;
        }
        break;
    }
    case FXT_CLIP: {                     /* a cubic's soft curve (flat at 1.5) and a hard edge at 1, blended by the
                                          * knee; both start at a slope of 1: below the edge the drive is the gain */
        float u[2];
        uint32_t j;
        u[0] = yl * c->g + c->q[0];
        u[1] = yr * c->g + c->q[0];
        for (j = 0; j < 2u; j++)         /* (the bias taken back off: no offset left) */
            u[j] = (brk_clip_curve(u[j], c->b) - c->q[2]) * c->a * c->q[1];
        yl = u[0];
        yr = u[1];
        break;
    }
    case FXT_DELAY: {                    /* the chain's DUB: its SEND into its own history, the throws in, the echoes
                                          * back at full over the untouched sound */
        dub_t *d = &dub->lines[BRK_DUB_CHAIN];
        float el, er;
        dl_run(&d->c, &d->s, d->buf, d->n, 0.5f * (yl + yr) * d->s.mix_s + block->cur_throw, &el, &er);
        *xl = yl + el;
        *xr = yr + er;
        return;
    }
    case FXT_REVERB: {                   /* the plate at half the rate: a new pair of outputs every other sample */
        float in = 0.5f * (yl + yr) + block->cur_verb, ol, or_;
        if (r->odd) {
            r->yo_l = r->y_l;
            r->yo_r = r->y_r;
            rv_tick(r, 0.5f * (in + r->in_prev), c->a, c->b, (uint32_t)c->g, &r->y_l, &r->y_r);
            ol = 0.5f * (r->yo_l + r->y_l);
            or_ = 0.5f * (r->yo_r + r->y_r);
        } else {
            ol = r->y_l;
            or_ = r->y_r;
        }
        r->in_prev = in;
        r->odd ^= 1u;
        if (r->width < 0.995f) {        /* width: the plate's sides toward the middle */
            float m = 0.5f * (ol + or_);
            ol = m + (ol - m) * r->width;
            or_ = m + (or_ - m) * r->width;
        }
        yl += ol;                        /* the dry sound and the plate: MIX is the plate's level */
        yr += or_;
        break;
    }
    case FXT_TREMOLO: {                  /* its shape on the tempo: both sides together, or across (pan), the edges
                                          * smoothed */
        static const uint8_t SH[4] = {MOD_SINE, MOD_TRI, MOD_SQUARE, MOD_SAW};
        float m = 0.5f + 0.5f * brk_mod_wave(SH[c->qi & 3u], s->ph), gl, gr;
        gl = 1.0f - c->b * m;
        gr = 1.0f - c->b * (c->g * (1.0f - m) + (1.0f - c->g) * m);
        s->lp[0] += (gl - s->lp[0]) * c->q[0];
        s->lp[1] += (gr - s->lp[1]) * c->q[0];
        yl *= s->lp[0];
        yr *= s->lp[1];
        s->ph += c->a;
        if (s->ph >= 1.0f)
            s->ph -= 1.0f;
        break;
    }
    case FXT_BGATE: {                    /* split at the key band (hp + band + lp = the sound, Simper's SVF), the band
                                          * heard; the gate opens and closes on it (or on the hits), smoothly, and
                                          * closes what it gates down to its floor */
        float ll, lr, hl = svf_run(&s->f[0], &c->c, yl, &ll), hr = svf_run(&s->f[1], &c->c, yr, &lr);
        float bl = yl - hl - ll, br = yr - hr - lr, want, g;
        uint32_t trig = c->qi & 3u;
        if (trig < BG_STEP) {            /* LEVEL, DUCK: the band's peak followed (~15 ms back); open over the
                                          * threshold, held 10 ms past it, shut once it is 3 dB under */
            float pk = brk_absf(bl) > brk_absf(br) ? brk_absf(bl) : brk_absf(br);
            s->env += (pk - s->env) * (pk > s->env ? 0.5f : 0.0015f);
            if (s->env > c->a)
                s->w = 441u;
            else if (s->w && s->env < c->g)
                s->w--;
            want = s->w ? 1.0f : 0.0f;
            if (trig == BG_DUCK)
                want = 1.0f - want;
        } else {                         /* STEP, SLICE: each hit opens it for 5 ms, then it lets go */
            while (s->mb_n < c->ntg && c->tg[s->mb_n] <= block->sample_index) {
                s->mb_n++;
                s->w = 221u;
            }
            want = s->w ? 1.0f : 0.0f;
            if (s->w)
                s->w--;
        }
        s->gr += (want - s->gr) * (want > s->gr ? c->q[0] : c->q[1]);
        if (s->gr < 1e-5f)               /* (shut: no denormals creeping into the sum, they are slow) */
            s->gr = 0.0f;
        if (s->env < 1e-6f)
            s->env = 0.0f;
        g = c->b + (1.0f - c->b) * s->gr * s->gr;   /* (the square: it eases into the floor, no click at the end) */
        switch (c->qi >> 2) {
        case BG_ALL: yl *= g; yr *= g; break;
        case BG_BAND: yl = hl + ll + bl * g; yr = hr + lr + br * g; break;
        case BG_BELOW: yl = hl + bl + ll * g; yr = hr + br + lr * g; break;
        default: yl = ll + bl + hl * g; yr = lr + br + hr * g; break;
        }
        break;
    }
    default:
        return;
    }
    *xl += (yl - *xl) * c->mix;
    *xr += (yr - *xr) * c->mix;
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

BRK_COLD void brk_fx_mb_meter(uint32_t slot, float *gr, float *lvl){
    brk_fx_mb_meter_ctx((brk_fx_context_t *)&fx_engine, slot, gr, lvl);
}

/* the block's samples and slots: app RAM on the FM-1; its audio helpers stay in RAM too */
typedef struct { fx_runtime_context_t *runtime; fx_block_state_t *block; svf_c djc; float wet; int dj_hp, dub_on, dub_chain; float pad_on[BRK_PAD_V]; uint8_t pad_send[BRK_PAD_V];
                 uint8_t pad_to[BRK_PAD_V]; const float *lay;
                 /* ROUTE: the sources given, sorted by their slot: samples, slot, share through, DJ filter's state
                  * (0: none), LOOPS or SHOTS (a pad's LAYER) */
                 const float *sp[BRK_SRC]; uint8_t sa[BRK_SRC], ns, lay_m, djb; float sw[BRK_SRC], sd[BRK_SRC], pads, out;
                 svf_t *sf[BRK_SRC]; } fx_q_t;
BRK_AUDIO_RAM static void fx_samples(const fx_q_t *q, const float *in, const float *thru, const float *echo, const float *verb,
                               const float *post, float *l, float *r, uint32_t n)
{
    uint32_t i, k;
    for (i = 0; i < n; i++) {
        float x = thru ? thru[i] : 0.0f, xl, xr, lp, ec = echo ? echo[i] : 0.0f, vb = verb ? verb[i] : 0.0f, ev[BRK_SRC],
              dry = 0.0f, lys = 0.0f;
        uint32_t s, sn = 0u;
        (void)in;                        /* (the break comes in as ROUTE's first source) */
        q->block->sample_index = i;
        xl = xr = x;
        for (s = 0; s < q->ns; s++) {    /* ROUTE: each source's share through (ev, in at its slot), the rest around */
            float v = q->sp[s][i];
            lys += v * (float)(q->lay_m >> s & 1u);   /* (LOOPS + SHOTS: a pad's LAYER) */
            if (q->sf[s]) {              /* the DJ filter, on the sources that take it */
                float h = svf_run(q->sf[s], &q->djc, v, &lp);
                v = q->dj_hp ? h : lp;
            }
            ev[s] = v * q->sw[s];
            x += ev[s];                  /* (all that goes in: the dry sound the chain's wet is set against) */
            dry += v * q->sd[s];
        }
        if (q->djb) {                    /* (the break's throws with it) */
            float h = svf_run(&q->runtime->master->dj_echo, &q->djc, ec, &lp);
            ec = q->dj_hp ? h : lp;
            h = svf_run(&q->runtime->master->dj_reverb, &q->djc, vb, &lp);
            vb = q->dj_hp ? h : lp;
        }
        q->block->cur_throw = ec + q->runtime->dub->vsend;      /* the throws: ECHO, and the black keys' DELAY (from the sample before) */
        q->runtime->dub->vsend = 0.0f;
        q->block->cur_verb = vb;
        for (k = 0; k < BRK_FX_ALL; k++) {   /* the chain, slot by slot; then the pads' voices on the whole mix */
            float dl0 = 0.0f, dr0 = 0.0f, ul = 0.0f, ur = 0.0f, gw = 1.0f;
            uint32_t tr;
            while (sn < q->ns && q->sa[sn] <= k) {   /* ROUTE: the sources that go in here (sorted by slot) */
                xl += ev[sn];
                xr += ev[sn];
                sn++;
            }
            if (k == BRK_FX_SLOTS) {
                if (q->wet < 0.999f) {      /* the MIXER's FX: the chain against the dry sound */
                    xl = x + (xl - x) * q->wet;
                    xr = x + (xr - x) * q->wet;
                }
                xl += dry;               /* ROUTE: each source's share around the chain */
                xr += dry;
                if (post) {                  /* the drums around the chain join here, clean */
                    xl += post[i];
                    xr += post[i];
                }
                if (q->runtime->dub->lines) {               /* the DUB pad's own line after the chain: its send, the throws without a
                                          * chain DUB */
                    dub_t *d = &q->runtime->dub->lines[BRK_DUB_PAD];
                    float el, er, gate = q->runtime->dub->pad_gate += ((q->dub_on ? 1.0f : 0.0f) - q->runtime->dub->pad_gate) * 0.002f;
                    float send;
                    if (gate < 1e-6f)
                        gate = q->runtime->dub->pad_gate = 0.0f;
                    send = x * gate + (q->dub_chain ? 0.0f : q->block->cur_throw);
                    if (send != 0.0f || d->s.quiet < d->n) {   /* (nothing in, its whole line silent: idle) */
                        dl_run(&d->c, &d->s, d->buf, d->n, send, &el, &er);
                        xl += el * d->s.mix_s;
                        xr += er * d->s.mix_s;
                    }
                }
            }
            if (!q->runtime->slots->config[k].on)
                continue;
            if (k >= BRK_FX_SLOTS) {     /* a pad: its gate eased (~5 ms); REVERB and DELAY gate what goes in */
                uint32_t v = k - BRK_FX_SLOTS;
                float g = q->runtime->slots->pad_gate[v] += (q->pad_on[v] - q->runtime->slots->pad_gate[v]) * 0.005f, ly = q->lay ? q->lay[i] : lys;
                dl0 = xl;
                dr0 = xr;
                if (q->pad_to[v] == 1u)  /* its TARGET (LY-035): the layer alone, or all but the layer; what it adds
                                          * (or takes) joins the whole mix below */
                    xl = xr = ly;
                else if (q->pad_to[v] == 2u) {
                    xl -= ly;
                    xr -= ly;
                }
                if (q->pad_send[v]) {
                    xl *= g;
                    xr *= g;
                } else
                    gw = g;
                ul = xl;
                ur = xr;
                if (q->runtime->slots->config[k].type == FXT_DELAY) {   /* a black key's DELAY: what it lets in, thrown into the DUB */
                    q->runtime->dub->vsend += 0.5f * (xl + xr) * q->runtime->slots->config[k].mix * q->pads;
                    xl = dl0;
                    xr = dr0;
                    continue;
                }
            }
            tr = q->runtime->slots->mod[k].track && !(i & 3u);   /* (its peaks: the screen's slot, every 4th sample) */
            if (tr) {
                float a = brk_absf(xl) > brk_absf(xr) ? brk_absf(xl) : brk_absf(xr);
                if (a > q->runtime->slots->mod[k].pk_in)
                    q->runtime->slots->mod[k].pk_in = a;
            }
            slot_run(q->runtime, q->block, k, &xl, &xr);
            if (k >= BRK_FX_SLOTS) {     /* the dry sound and what the pad adds (its wet, followed for its tail) */
                float wl = (xl - ul) * gw * q->pads, wr = (xr - ur) * gw * q->pads, a = brk_absf(wl) + brk_absf(wr);
                uint32_t v = k - BRK_FX_SLOTS;
                if (a > q->runtime->slots->pad_peak[v])
                    q->runtime->slots->pad_peak[v] = a;
                xl = dl0 + wl;
                xr = dr0 + wr;
            }
            if (tr) {
                float a = brk_absf(xl) > brk_absf(xr) ? brk_absf(xl) : brk_absf(xr);
                if (a > q->runtime->slots->mod[k].pk_out)
                    q->runtime->slots->mod[k].pk_out = a;
            }
        }
        if (q->out != 1.0f) {            /* (ROUTE's OUT: a trim into it) */
            xl *= q->out;
            xr *= q->out;
        }
        {   /* the limiter: a fast attack, a slow release, then a soft clip for what gets past */
            float pk = brk_absf(xl) > brk_absf(xr) ? brk_absf(xl) : brk_absf(xr);
            float want = pk * q->runtime->master->limiter_gain > 0.95f ? 0.95f / pk : 1.0f;
            q->runtime->master->limiter_gain += (want - q->runtime->master->limiter_gain) * (want < q->runtime->master->limiter_gain ? 0.5f : 0.0002f);
            l[i] = knee(xl * q->runtime->master->limiter_gain);
            r[i] = knee(xr * q->runtime->master->limiter_gain);
        }
    }
}
/* (called through a pointer: the flash's code is out of a direct call's reach of the RAM's) */
static void (*volatile fx_samples_p)(const fx_q_t *, const float *, const float *, const float *, const float *,
                                     const float *, float *, float *, uint32_t) = fx_samples;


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
            dl_settings(&d->c, k == BRK_DUB_CHAIN ? &pc : &pp, d->n, runtime.control->bpm);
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
    djc = svf_coef(dj_hz, throw ? brk_clampf(runtime.slots->render.flt_res, 0.0f, 0.95f) : 0.35f);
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
        mod_block(&runtime, k, n, xx.x);
        slot_block(&runtime, &block, k, xx.x);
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
    state->reverb.exc = (float)RV_EXC;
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

void brk_fx_process(const float *in, const float *thru, const float *echo, const float *verb, const float *post,
                    float *l, float *r, uint32_t n, uint32_t pads)
{
    brk_fx_process_ctx((brk_fx_context_t *)&fx_engine, in, thru, echo, verb, post, l, r, n, pads);
}
