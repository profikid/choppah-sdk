/* SPDX-License-Identifier: MPL-2.0 */
/* CHOPPAH's effects (brk_fx.h). */
#define BRK_ENGINE 1                     /* (slot_run runs from RAM on the FM-1: what it uses inlined, brk_math.h) */
#include "choppah/engine/brk_fx.h"
#include "choppah/engine/brk.h"
#include "choppah/engine/brk_math.h"
#include "internal/brk_fx_internal.h"
#include <string.h>

/* Block-rate maths has shared copies (brk_math.c); the per-sample helpers stay inline (BRK_INL) where practical. */
/* Block-rate settings and defaults favour size; the app's DSP units use -Os to fit the firmware image. */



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
const float BRK_PUNCH_RATIO[BRK_PUNCH_RATIOS] = {1.5f, 2.0f, 3.0f, 4.0f, 6.0f, 8.0f, 12.0f, 20.0f};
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





void brk_fx_process_ctx(brk_fx_context_t *ctx, const float *in, const float *thru, const float *echo,
                        const float *verb, const float *post, float *l, float *r, uint32_t n, uint32_t pads)
{
    brk_fx_process_state((fx_engine_state_t *)ctx, in, thru, echo, verb, post, l, r, n, pads);
}

size_t brk_fx_context_size(void) { return sizeof(fx_engine_state_t); }
size_t brk_fx_context_alignment(void) { return 8u; }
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