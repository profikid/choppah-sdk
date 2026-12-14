/* SPDX-License-Identifier: MPL-2.0 */
/* Playback context storage layout, defaults, binding and lifecycle sizing. */
#include "choppah/engine/brk.h"
#include "choppah/engine/brk_context.h"
#include "internal/brk_internal.h"
#include <stddef.h>
#include <string.h>

typedef struct { char prefix; brk_engine_context_t context; } brk_context_alignment_probe_t;

void brk_context_bind(brk_engine_context_t *ctx)
{
    ctx->voice.lanes[0].pv = ctx->voice.voices;
    ctx->voice.lanes[0].pc = &ctx->voice.current;
    ctx->voice.lanes[1].pv = ctx->voice.layer_voices;
    ctx->voice.lanes[1].pc = &ctx->voice.layer_current;
}
void brk_context_defaults(brk_engine_context_t *ctx)
{
    memset(ctx, 0, sizeof(*ctx));
    ctx->lifecycle.mute_gain = 1.0f;
    ctx->control.tempo = 136.9f;
    ctx->control.swing = 0.5f;
    ctx->control.gate = 1.0f;
    ctx->control.snap = 0.5f;
    ctx->control.grain = 1323.0f;
    ctx->control.random_config = RND_SHUFFLE | 2u << 8 | 50u << 16;
    ctx->control.glitch_config = 1u | 0u << 8 | 60u << 16 | 1u << 24;
    ctx->control.half_request = -1;
    ctx->scheduler.step = -1;
    ctx->scheduler.last_slice = -1;
    ctx->scheduler.rng = 0x1234567u;
    ctx->modifier.tape_speed = 1.0f;
    ctx->timing.sync_rate = 1.0f;
    ctx->timing.gate_amp = 1.0f;
    ctx->repeat.roll_slice = -1;
    ctx->repeat.roll_pad = -1;
    ctx->repeat.roll_gain = 1.0f;
    ctx->random.last_slice = -1;
    ctx->glitch.chromatic_key = -1;
    ctx->voice.lanes[0].slice = -1;
    ctx->voice.lanes[0].pending = BRK_NO_SLICE;
    ctx->voice.lanes[0].pending_wait = -1.0f;
    ctx->voice.lanes[0].set = (brk_keyset_t){3u, 0u, 0u, 0u};
    ctx->voice.lanes[0].vel = 1.0f;
    ctx->voice.lanes[1].slice = -1;
    ctx->voice.lanes[1].pending = BRK_NO_SLICE;
    ctx->voice.lanes[1].pending_wait = -1.0f;
    ctx->voice.lanes[1].set = (brk_keyset_t){3u, 0u, 0u, 0u};
    ctx->voice.lanes[1].vel = 1.0f;
    ctx->split.active_half = -1;
    ctx->event.chromatic_sample = -1;
    ctx->event.clock_phase = 12u;
    ctx->layer.voice_config = 1u | 3u << 4;
    ctx->layer.loop_gain = 1.0f;
    ctx->layer.shot_gain = 1.0f;
    ctx->layer.loop_voice_map[0] = -1;
    ctx->layer.loop_voice_map[1] = -1;
    ctx->layer.cut = 1.0f;
    ctx->layer.loop_level = 1.0f;
    ctx->layer.shot_level = 1.0f;
    ctx->handoff.cut_active_shot = -1;
    brk_context_bind(ctx);
}
size_t brk_engine_context_size(void) { return sizeof(brk_engine_context_t); }
size_t brk_engine_context_alignment(void) { return offsetof(brk_context_alignment_probe_t, context); }
