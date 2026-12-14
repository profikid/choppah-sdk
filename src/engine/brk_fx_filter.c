/* SPDX-License-Identifier: MPL-2.0 */
/* Block-rate filter coefficient design; sample kernels remain inline in brk_fx.c. */
#define BRK_ENGINE 1
#include "choppah/engine/brk.h"
#include "choppah/engine/brk_fx.h"
#include "choppah/engine/brk_math.h"
#include "internal/brk_fx_internal.h"

#define c_exp2 brk_exp2f_c
#define c_tan_pi brk_tan_pi_c

BRK_COLD svf_c brk_fx_svf_coef(float hz, float res)
{
    svf_c c;
    float g = c_tan_pi(hz / (float)BRK_SR);
    c.k = 2.0f - 2.0f * brk_clampf(res, 0.0f, 0.95f);
    c.a1 = 1.0f / (1.0f + g * (g + c.k));
    c.a2 = g * c.a1;
    c.a3 = g * c.a2;
    return c;
}

/* Andrew Simper's state-variable EQ bands (SvfLinearTrapOptimised2). */
BRK_COLD void brk_fx_eq_band(svf_c *c, float *m, int kind, float hz, float q, float db)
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
