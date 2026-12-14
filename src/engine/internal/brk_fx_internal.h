/* SPDX-License-Identifier: MPL-2.0 */
#pragma once
#include "choppah/engine/brk_fx.h"

typedef struct { float ic1, ic2; } svf_t;  /* TPT state-variable filter runtime */
typedef struct { float a1, a2, a3, k; } svf_c; /* filter coefficients */
enum { BAND_LOWSHELF, BAND_BELL, BAND_HIGHSHELF };
svf_c brk_fx_svf_coef(float hz, float res);
void brk_fx_eq_band(svf_c *c, float *m, int kind, float hz, float q, float db);

#ifndef CHOPPAH_NO_LEGACY_DEFAULT_CONTEXT
/* Read-only handle to the legacy default FX context, owned by the compatibility facade. */
extern brk_fx_context_t *const brk_fx_default_context_ptr;
#endif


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
