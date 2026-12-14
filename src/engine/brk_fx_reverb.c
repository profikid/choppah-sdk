/* SPDX-License-Identifier: MPL-2.0 */
/* Plate reverb DSP. The hot tick remains explicitly placed in audio RAM on PI32V2. */
#define BRK_ENGINE 1
#include "choppah/engine/brk.h"
#include "choppah/engine/brk_math.h"
#include "internal/brk_fx_internal.h"

#if defined(__PI32V2__)
#define BRK_AUDIO_RAM __attribute__((noinline, section(".app_ram")))
#else
#define BRK_AUDIO_RAM __attribute__((noinline))
#endif
#if defined(__clang__)
#define BRK_COLD __attribute__((noinline, minsize))
#else
#define BRK_COLD __attribute__((noinline, cold))
#endif

/* ------------------------------------------------------------------- reverb --- */
/* a plate after Jon Dattorro, "Effect Design, Part 1" (JAES 45/9, 1997): a pre-delay, four input diffusers, then a
 * tank of two cross-fed halves (a modulated allpass, a delay, damping, an allpass, a delay each) read at fourteen taps
 * for left and right. It runs at 22.05 kHz (every other sample; the tail needs no more) on 16-bit lines, ~35 KB, its
 * lengths Dattorro's at 29.76 kHz scaled. One in the chain: the first REVERB slot has it */
#define BRK_RV(n) ((uint32_t)(((uint32_t)(n) * 22050u + 14880u) / 29761u))
#define BRK_RV_EXC 12u                       /* the tank's modulation: up to 12 samples */
#define BRK_RV_PRE 1324u                     /* 60 ms */
#define RV_Q 8192.0f                     /* a line's 1.0 (headroom to 4.0) */
enum { RV_LPRE, RV_LAP1, RV_LAP2, RV_LAP3, RV_LAP4, RV_LMAP1, RV_LDL1, RV_LAP5, RV_LDL2, RV_LMAP2, RV_LDL3, RV_LAP6,
       RV_LDL4, RV_NL };
static const uint16_t RV_LEN[RV_NL] = {BRK_RV_PRE, BRK_RV(142), BRK_RV(107), BRK_RV(379), BRK_RV(277), BRK_RV(672) + BRK_RV_EXC + 2u, BRK_RV(4453),
                                       BRK_RV(1800), BRK_RV(3720), BRK_RV(908) + BRK_RV_EXC + 2u, BRK_RV(4217), BRK_RV(2656), BRK_RV(3163)};
#define BRK_RV_MEM (BRK_RV_PRE + BRK_RV(142) + BRK_RV(107) + BRK_RV(379) + BRK_RV(277) + BRK_RV(672) + BRK_RV(4453) + BRK_RV(1800) + BRK_RV(3720) + \
                BRK_RV(908) + BRK_RV(4217) + BRK_RV(2656) + BRK_RV(3163) + 2u * (BRK_RV_EXC + 2u))



BRK_COLD void brk_fx_reverb_clear(reverb_state_t *r)
{
    uint32_t i, b = 0u;
    for (i = 0; i < BRK_RV_MEM; i++)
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
BRK_AUDIO_RAM void brk_fx_reverb_tick(reverb_state_t *r, float x, float decay, float damp, uint32_t pre, float *yl, float *yr)
{
    float a, m1, m2;
    const float g1 = r->g1, g2 = r->g2, exc = r->exc;   /* (in registers: the lines' stores don't reload them) */
    if (r->lc > 0.0f) {                 /* the low cut into it: what a one-pole low-pass keeps, taken away */
        r->lcz += (x - r->lcz) * r->lc;
        x -= r->lcz;
    }
    rv_put(r, RV_LPRE, x);
    a = pre ? rv_tap(r, RV_LPRE, pre) : x;
    a = rv_ap(r, RV_LAP1, a, (float)BRK_RV(142), g1);
    a = rv_ap(r, RV_LAP2, a, (float)BRK_RV(107), g1);
    a = rv_ap(r, RV_LAP3, a, (float)BRK_RV(379), g2);
    a = rv_ap(r, RV_LAP4, a, (float)BRK_RV(277), g2);
    r->ph += 0.9f / 22050.0f;            /* the tank's slow wobble: no metallic ring */
    if (r->ph >= 1.0f)
        r->ph -= 1.0f;
    m1 = (float)BRK_RV(672) + 1.0f + exc * (0.5f + 0.5f * brk_sin_turns(r->ph));
    m2 = (float)BRK_RV(908) + 1.0f + exc * (0.5f + 0.5f * brk_sin_turns(r->ph + 0.5f));
    {                                    /* the left half, fed by the right's end */
        float t = rv_ap(r, RV_LMAP1, a + decay * r->last_r, m1, -0.7f), u;
        rv_put(r, RV_LDL1, t);
        u = rv_tap(r, RV_LDL1, BRK_RV(4453));
        r->damp_l += (u - r->damp_l) * (1.0f - damp);
        u = rv_ap(r, RV_LAP5, r->damp_l * decay, (float)BRK_RV(1800), 0.5f);
        rv_put(r, RV_LDL2, u);
        r->last_l = rv_tap(r, RV_LDL2, BRK_RV(3720));
    }
    {                                    /* the right half, fed by the left's end */
        float t = rv_ap(r, RV_LMAP2, a + decay * r->last_l, m2, -0.7f), u;
        rv_put(r, RV_LDL3, t);
        u = rv_tap(r, RV_LDL3, BRK_RV(4217));
        r->damp_r += (u - r->damp_r) * (1.0f - damp);
        u = rv_ap(r, RV_LAP6, r->damp_r * decay, (float)BRK_RV(2656), 0.5f);
        rv_put(r, RV_LDL4, u);
        r->last_r = rv_tap(r, RV_LDL4, BRK_RV(3163));
    }
    *yl = 0.6f * (rv_tap(r, RV_LDL3, BRK_RV(266)) + rv_tap(r, RV_LDL3, BRK_RV(2974)) - rv_tap(r, RV_LAP6, BRK_RV(1913)) +
                  rv_tap(r, RV_LDL4, BRK_RV(1996)) - rv_tap(r, RV_LDL1, BRK_RV(1990)) - rv_tap(r, RV_LAP5, BRK_RV(187)) -
                  rv_tap(r, RV_LDL2, BRK_RV(1066)));
    *yr = 0.6f * (rv_tap(r, RV_LDL1, BRK_RV(353)) + rv_tap(r, RV_LDL1, BRK_RV(3627)) - rv_tap(r, RV_LAP5, BRK_RV(1228)) +
                  rv_tap(r, RV_LDL2, BRK_RV(2673)) - rv_tap(r, RV_LDL3, BRK_RV(2111)) - rv_tap(r, RV_LAP6, BRK_RV(335)) -
                  rv_tap(r, RV_LDL4, BRK_RV(121)));
}typedef struct {
    float time, fb, tone, mix, input, output, drive, width, mod_rate, mod_depth, feedback_pan, duck;
    svf_c filter;
    uint8_t filter_mode, freeze, safe, capped;
} dl_c_t;
