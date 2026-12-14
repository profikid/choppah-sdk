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
