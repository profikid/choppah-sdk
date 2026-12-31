/* SPDX-License-Identifier: MPL-2.0 */
/* Block-rate FX slot configuration and per-effect state transitions. */
#define BRK_ENGINE 1
#include "choppah/engine/brk.h"
#include "choppah/engine/brk_math.h"
#include "internal/brk_fx_internal.h"

#define c_exp2 brk_exp2f_c
#define c_tan_pi brk_tan_pi_c
#if defined(__clang__)
#define BRK_COLD __attribute__((noinline, minsize))
#else
#define BRK_COLD __attribute__((noinline, cold))
#endif

static const float TREM_STEPS[BRK_TREM_DIVS] = {8.0f, 4.0f, 2.0f, 1.0f, 0.5f, 4.0f / 3.0f};
static const float FLSYNC_STEPS[BRK_FLSYNCS] = {0.0f, 64.0f, 32.0f, 16.0f, 8.0f, 4.0f};

BRK_COLD void brk_fx_slot_config_block(fx_runtime_context_t *runtime, fx_block_state_t *block, uint32_t k, const float *x, const brk_fxslot_t *f)
{
    fx_slot_state_pool_t *pool = runtime->slots;
    reverb_state_t *r = runtime->reverb;
    dub_pool_t *dub = runtime->dub;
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
        if (t == FXT_FILTER)
            s->fx.filter.hz_s = 30.0f * c_exp2(p0 * 9.06f);
        if (t == FXT_PUNCH)
            s->fx.punch.gr = 1.0f;
        if (t == FXT_BGATE)
            s->fx.bgate.gr = 1.0f;
        if (t == FXT_SHAPER)
            s->fx.shaper.want = s->fx.shaper.gain = 1.0f;
        if (t == FXT_REVERB && !block->reverb_taken)
            brk_fx_reverb_clear(r);                  /* a reverb put in: its tail from silence (not one that is in use) */
    }
    c->type = (uint8_t)t;
    c->on = (uint8_t)(f->on && t != FXT_EMPTY);
    c->mix = brk_clampf(f->mix, 0.0f, 1.0f);
    switch (t) {
    case FXT_FILTER:                     /* the cutoff glides (no zipper noise, PRD A-41) */
        s->fx.filter.hz_s += (30.0f * c_exp2(p0 * 9.06f) - s->fx.filter.hz_s) * 0.3f;
        c->c = brk_fx_svf_coef(brk_clampf(s->fx.filter.hz_s, 20.0f, 18000.0f), p1 * 0.95f);
        c->mode = (uint8_t)(p2 < 0.33f ? 0u : p2 < 0.67f ? 1u : 2u);
        /* extras: q[0] the drive (1: none), q[1] its make-up (a 0.7 peak stays 0.7), qi 24 dB; e[0] the right's */
        c->q[0] = 1.0f + 7.0f * x0 * x0;
        c->q[1] = 0.7f / soft(0.7f * c->q[0]);
        c->qi = (uint8_t)(x1 >= 0.5f);
        c->e[0] = x2 > 0.005f ? brk_fx_svf_coef(brk_clampf(s->fx.filter.hz_s * c_exp2(2.0f * x2), 20.0f, 18000.0f), p1 * 0.95f) : c->c;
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
        c->g = (float)(uint32_t)(p2 * (float)(BRK_RV_PRE - 2u));
        r->width = x0;                  /* the extras straight into the plate (there is one) */
        r->lc = x1 > 0.005f ? brk_clampf(6.2832f * 20.0f * c_exp2(x1 * 4.907f) / 22050.0f, 0.0f, 0.5f) : 0.0f;
        r->exc = (float)BRK_RV_EXC * x2;
        r->g1 = 0.75f * (0.4f + 0.6f * x3);
        r->g2 = 0.625f * (0.4f + 0.6f * x3);
        break;
    case FXT_DELAY:                      /* the chain's DUB (its settings: brk_fx_process); a black key's: mix its send */
        if (k < BRK_FX_SLOTS && (k != dub->chain_slot || (!runtime->dub->lines || runtime->dub->lines[BRK_DUB_CHAIN].n < 64u)))
            c->on = 0u;                  /* (one DUB in the chain: a second passes the sound on) */
        break;
    case FXT_EQ:                         /* three bands; mix is the mid's frequency */
        brk_fx_eq_band(&c->e[0], c->m[0], BAND_LOWSHELF, 40.0f * c_exp2(x0 * 3.3219f), 0.707f, (p0 - 0.5f) * 24.0f);
        brk_fx_eq_band(&c->e[1], c->m[1], BAND_BELL, 200.0f * c_exp2(c->mix * 4.64f), 0.3f * c_exp2(x1 * 3.737f),
                (p1 - 0.5f) * 24.0f);
        brk_fx_eq_band(&c->e[2], c->m[2], BAND_HIGHSHELF, 2000.0f * c_exp2(x2 * 3.0f), 0.707f, (p2 - 0.5f) * 24.0f);
        c->q[0] = c_exp2((x3 - 0.5f) * 24.0f * 0.16610f);   /* the level */
        break;
    case FXT_TAPE:                      /* reserved legacy ID: tape was removed */
        c->on = 0u;
        break;
    case FXT_MBCOMP: {                   /* c: the low's split, e[0] the high's; per band m[b]: log2 of the threshold,
                                          * the slope (1 - 1/ratio), the level after (the make-up, its gain, the
                                          * output); each the band's amount of brk_mbc_t's threshold and ratio */
        const float amt[3] = {p0, p1, p2};
        const brk_mbc_t *m = (const brk_mbc_t *)&pool->mbc[k];
        float out = c_exp2(brk_mb_db24(m->out) * 0.16610f);
        uint32_t b;
        c->c = brk_fx_svf_coef(brk_mb_xlo_hz(m->xlo), 0.0f);
        c->e[0] = brk_fx_svf_coef(brk_mb_xhi_hz(m->xhi), 0.0f);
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
        c->c = brk_fx_svf_coef(40.0f * c_exp2(p1 * 8.6439f), 0.5f);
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
        s->fx.bgate.mb_n = 0u;
        break;
    }
    case FXT_SHAPER:                     /* a: the front, b: the tail (-1..1), g: how fast the front is over (per
                                          * sample); q[0] the side-chain's high-pass, q[1] the output, qi the soft clip */
        c->a = 2.0f * p0 - 1.0f;
        c->b = 2.0f * p1 - 1.0f;
        c->g = 1.0f / (1.0f + 0.7f * 2.0f * c_exp2(p2 * 4.9069f) * 44.1f);
        c->q[0] = x0 > 0.005f ? 6.2832f * 20.0f * c_exp2(x0 * 3.907f) / (float)BRK_SR : 0.0f;
        c->q[1] = c_exp2((x1 - 0.5f) * 24.0f * 0.16610f);
        c->qi = (uint8_t)(x2 >= 0.5f);
        break;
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
