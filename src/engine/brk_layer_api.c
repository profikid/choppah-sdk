/* SPDX-License-Identifier: MPL-2.0 */
/* Layer source registration, performance controls and output wiring. */
#include "choppah/engine/brk_context.h"
#include "choppah/engine/adpcm.h"
#include "internal/brk_internal.h"

void brk_ly_loop_ctx(brk_engine_context_t *ctx, uint32_t i, const uint8_t *adpcm, uint32_t len, uint32_t bars) {
    adpcm_state_t st = {0, 0, 0};
    int16_t tmp[OVB];
    uint32_t at, ck0 = 0u, k;
    if (i >= BRK_LY_LOOPS)
        return;
    ctx->layer.source[i].d = 0;                     /* (the render lets go first) */
    ctx->layer.generation++;
    for (k = 0; k < BRK_LY_LOOPS; k++)   /* its marks after the other loops' */
        if (k != i && ctx->layer.source[k].d)
            ck0 = ck0 > ctx->layer.source[k].ck0 + (ctx->layer.source[k].len + OV_CK - 1u) / OV_CK ? ck0
                  : ctx->layer.source[k].ck0 + (ctx->layer.source[k].len + OV_CK - 1u) / OV_CK;
    if (!adpcm || len < OVB || !bars || ck0 + (len + OV_CK - 1u) / OV_CK > LY_NCK)
        return;
    for (at = 0; at < len; at += OVB) {
        if (!(at % OV_CK))
            ctx->layer.checkpoints[ck0 + at / OV_CK] = st;
        adpcm_decode(&st, adpcm + at / 2u, tmp, len - at < OVB ? len - at : OVB);
    }
    ctx->layer.source[i].len = len;
    ctx->layer.source[i].bars = bars;
    ctx->layer.source[i].ck0 = ck0;
    ctx->layer.source[i].d = adpcm;
    ctx->layer.generation++;
}
void brk_ly_loop_cfg_ctx(brk_engine_context_t *ctx, uint32_t i, uint32_t cfg) { if (i < BRK_LY_LOOPS) ctx->layer.loop_config[i] = cfg; }
void brk_ly_want_ctx(brk_engine_context_t *ctx, uint32_t i, int on, uint32_t q) {
    if (i < BRK_LY_LOOPS)
        ctx->layer.loop_want[i] = ((ctx->layer.loop_want[i] >> 8) + 1u) << 8 | (q & 3u) << 1 | (on != 0);
}
void brk_ly_restart_ctx(brk_engine_context_t *ctx, uint32_t i) {
    if (i < BRK_LY_LOOPS)
        ctx->layer.loop_restart[i]++;
}
void brk_ly_shot_ctx(brk_engine_context_t *ctx, uint32_t i, const uint8_t *adpcm, uint32_t len, uint32_t rate, uint32_t bpm_x100) {
    if (i >= BRK_LY_SHOTS)
        return;
    ctx->layer.shot_sources[i].d = 0;
    ctx->layer.shot_sources[i].len = len;
    ctx->layer.shot_sources[i].rate = rate >= 4000u && rate <= 48000u ? rate : 22050u;
    ctx->layer.shot_sources[i].bpm_x100 = bpm_x100;
    if (adpcm && len >= 2u)
        ctx->layer.shot_sources[i].d = adpcm;
}
void brk_ly_shot_cfg_ctx(brk_engine_context_t *ctx, uint32_t i, uint32_t cfg) { if (i < BRK_LY_SHOTS) ctx->layer.shot_config[i] = cfg; }
void brk_ly_shot_instrument_ctx(brk_engine_context_t *ctx, uint32_t i, int chromatic, uint8_t root, uint8_t attack, uint8_t decay, uint8_t sustain, uint8_t release) {
    if (i >= BRK_LY_SHOTS) return;
    ctx->layer.instruments[i].chromatic = chromatic ? 1u : 0u; ctx->layer.instruments[i].root = root & 127u;
    ctx->layer.instruments[i].attack = attack & 127u; ctx->layer.instruments[i].decay = decay & 127u;
    ctx->layer.instruments[i].sustain = sustain & 127u; ctx->layer.instruments[i].release = release & 127u;
}
/* a queued key: the shot (bits 0-3), down (4), the note (5-11), 16 - velocity (12-15: 0 full) */
static void shot_key(brk_engine_context_t *ctx, uint32_t i, uint32_t note, int down, uint32_t vel) {
    if (i >= BRK_LY_SHOTS || ctx->layer.shot_queue_write - ctx->layer.shot_queue_read >= SQ_LEN)
        return;
    vel = vel < 1u ? 1u : vel > 16u ? 16u : vel;
    ctx->layer.shot_queue[ctx->layer.shot_queue_write % SQ_LEN] = (uint16_t)(i | (down ? 16u : 0u) | (note & 127u) << 5 | (16u - vel) << 12);
    ctx->layer.shot_queue_write++;
}
void brk_ly_note_vel_ctx(brk_engine_context_t *ctx, uint32_t i, uint8_t note, int down, uint32_t vel) { shot_key(ctx, i, note, down, vel); }
void brk_ly_note_ctx(brk_engine_context_t *ctx, uint32_t i, uint8_t note, int down) { shot_key(ctx, i, note, down, 16u); }
void brk_ly_hit_vel_ctx(brk_engine_context_t *ctx, uint32_t i, int down, uint32_t vel) { if (i < BRK_LY_SHOTS) shot_key(ctx, i, ctx->layer.instruments[i].root, down, vel); }
void brk_ly_hit_ctx(brk_engine_context_t *ctx, uint32_t i, int down) { brk_ly_hit_vel_ctx(ctx, i, down, 16u); }
void brk_ly_hit_at_ctx(brk_engine_context_t *ctx, uint32_t i, uint32_t at) { ctx->layer.timed = i < BRK_LY_SHOTS ? (at ? at : 1u) << 4 | i : 0u; }
void brk_ly_voices_ctx(brk_engine_context_t *ctx, uint32_t loops, uint32_t shots) {
    loops = loops < 1u ? 1u : loops > BRK_LY_LV ? BRK_LY_LV : loops;
    shots = shots < 1u ? 1u : shots > BRK_LY_SV ? BRK_LY_SV : shots;
    ctx->layer.voice_config = loops | shots << 4;
}
void brk_ly_gain_ctx(brk_engine_context_t *ctx, float loops, float shots) { ctx->layer.loop_gain = loops; ctx->layer.shot_gain = shots; }
void brk_ly_stop_ctx(brk_engine_context_t *ctx) { ctx->layer.stop = 1u; }
void brk_ly_clear_ctx(brk_engine_context_t *ctx) {
    uint32_t i;
    for (i = 0; i < BRK_LY_LOOPS; i++)
        ctx->layer.source[i].d = 0;
    for (i = 0; i < BRK_LY_SHOTS; i++)
        ctx->layer.shot_sources[i].d = 0;
    ctx->layer.generation++;
}
_Static_assert(sizeof(ly_stretch_t) <= BRK_STRETCH_LAYER_BYTES, "BRK_STRETCH_LAYER_BYTES holds the layer's grains");
void brk_stretch_layer_buffer_ctx(brk_engine_context_t *ctx, void *mem) {
    uint32_t v;
    ctx->layer.stretch = 0;
    if (!mem)
        return;
    for (v = 0; v < BRK_LY_LV; v++)
        ((ly_stretch_t *)mem)->loop[v].on = 0u;
    for (v = 0; v < BRK_LY_SV; v++)
        ((ly_stretch_t *)mem)->shot[v].on = 0u;
    ctx->layer.stretch = (ly_stretch_t *)mem;
}
void brk_ly_status_ctx(brk_engine_context_t *ctx, brk_ly_status_t *s) { *s = ctx->lifecycle.layer_status; }
void brk_overlay_ctx(brk_engine_context_t *ctx, const uint8_t *adpcm, uint32_t len, uint32_t bars) {
    brk_ly_loop_cfg_ctx(ctx, 0u, BRK_LY_LCFG(100u, 0, 0u, 16u, LYQ_NOW, 1u));
    brk_ly_loop_ctx(ctx, 0u, adpcm, len, bars);
    brk_ly_want_ctx(ctx, 0u, 1, LYQ_NOW);
}
void brk_overlay_on_ctx(brk_engine_context_t *ctx, int on) { ctx->lifecycle.overlay_enable = on != 0; }
void brk_overlay_out_ctx(brk_engine_context_t *ctx, float *o) { ctx->layer.overlay_output = o; }
void brk_shots_out_ctx(brk_engine_context_t *ctx, float *o) { ctx->layer.shot_output = o; }
