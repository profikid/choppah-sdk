/* SPDX-License-Identifier: MPL-2.0 */
/* Per-slot modulation: one block-rate update for each FX slot. */
#define BRK_ENGINE 1
#include "choppah/engine/brk.h"
#include "choppah/engine/brk_math.h"
#include "internal/brk_fx_internal.h"

#define c_log2 brk_log2f_c
#if defined(__clang__)
#define BRK_COLD __attribute__((noinline, minsize))
#else
#define BRK_COLD __attribute__((noinline, cold))
#endif

static const float MOD_STEPS[BRK_MOD_DIVS] = {64.0f, 32.0f, 16.0f, 8.0f, 4.0f, 2.0f, 1.0f, 8.0f / 3.0f, 4.0f / 3.0f};

BRK_COLD void brk_fx_modulation_block(fx_runtime_context_t *runtime, uint32_t k, uint32_t n, const float *x, brk_fxslot_t *f)
{
    fx_slot_state_pool_t *pool = runtime->slots;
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
