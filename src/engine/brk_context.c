/* SPDX-License-Identifier: MPL-2.0 */
/* Playback context storage layout, defaults, binding and lifecycle sizing. */
#include "choppah/engine/brk.h"
#include "choppah/engine/brk_context.h"
#include "choppah/engine/brk_math.h"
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
    ctx->control.stretch = 1.0f;
    ctx->control.stretch_steps = 0.0f;
    ctx->control.stretch_release = 0.0f;
    brk_cyclic_ctx(ctx, 2.0f, 500u, 12u);
    ctx->modifier.cyclic = 0u;
    ctx->modifier.stretch_x = 1.0f;
    ctx->modifier.stretch_at = 0.0f;
    ctx->slow.held = ctx->slow.on = ctx->slow.now = 0u;
    ctx->slow.x = 1.0f;
    ctx->slow.back = 0u;
    ctx->control.random_config = RND_SHUFFLE | 2u << 8 | 50u << 16;
    ctx->control.glitch_config = 1u | 0u << 8 | 60u << 16 | 1u << 24;
    ctx->control.half_request = -1;
    ctx->scheduler.step = -1;
    ctx->scheduler.last_slice = -1;
    ctx->scheduler.rng = 0x1234567u;
    ctx->modifier.tape_speed = 1.0f;
    ctx->timing.sync_rate = 1.0f;
    ctx->timing.gate_amp = 1.0f;
    ctx->timing.choke_amp = 1.0f;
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

BRK_COLD static void pattern_defaults(brk_engine_context_t *ctx)
{
    uint32_t i;
    for (i = 0; i < BRK_MAX_STEPS; i++) {
        ctx->control.pattern[i].slice = BRK_NO_SLICE;
        ctx->control.pattern[i].on = 1u;
        ctx->control.pattern[i].pitch = 0;
        ctx->control.pattern[i].flags = 0u;
        ctx->control.pattern[i].ratchet = 1u;
        ctx->control.pattern[i].prob = 100u;
    }
}

static void brk_init_ctx(brk_engine_context_t *ctx)
{
    brk_context_bind(ctx);
    uint32_t j;
    pattern_defaults(ctx);
    for (j = 0; j < BRK_LY_LOOPS; j++) { /* the layer: nothing on, nothing sounding */
        ctx->layer.loops[j].vox = -1;
        ctx->layer.loops[j].on = ctx->layer.loops[j].pend = 0u;
        ctx->layer.source[j].d = 0;
        ctx->layer.loop_want_seen[j] = ctx->layer.loop_want[j] >> 8;
    }
    for (j = 0; j < BRK_LY_LV; j++)
        ctx->layer.loop_voice_map[j] = -1;
    for (j = 0; j < BRK_LY_SV; j++) {
        ctx->layer.shots[j].shot = -1;
        ctx->layer.pending_shots[j].shot = -1;
    }
    for (j = 0; j < BRK_LY_SHOTS; j++)
        ctx->layer.shot_sources[j].d = 0;
    ctx->layer.shot_queue_read = ctx->layer.shot_queue_write;
    ctx->layer.timed = ctx->layer.timed_in = 0u;
    ctx->layer.cut = 1.0f;
    ctx->voice.voices[0].active = ctx->voice.voices[1].active = ctx->voice.layer_voices[0].active = ctx->voice.layer_voices[1].active = 0u;
    ctx->voice.voices[0].loop = ctx->voice.voices[1].loop = ctx->voice.layer_voices[0].loop = ctx->voice.layer_voices[1].loop = 0u;
    {
        uint32_t l;
        for (l = 0; l < BRK_MAX_SLICES; l++)
            ctx->role.roles[l] = 0u;
        ctx->role.drum_lanes[0] = ctx->role.drum_lanes[1] = ctx->role.drum_lanes[2] = 0u;
        ctx->role.miss = 0u;
        for (l = 0; l < N_ROLES; l++)
            ctx->role.hit_seen[l] = ctx->role.hit_requests[l];
    }
    ctx->scheduler.step = -1;
    ctx->scheduler.last_slice = -1;
    {
        uint32_t j;
        for (j = 0; j < 2u; j++) {
            ctx->voice.lanes[j].slice = -1;
            ctx->voice.lanes[j].pending = BRK_NO_SLICE;
            ctx->voice.lanes[j].pending_wait = -1.0f;
            ctx->voice.lanes[j].pitch = 0.0f;
            ctx->voice.lanes[j].n = 0u;
        }
    }
    ctx->control.stretch = 1.0f;          /* brk_engine_context_reset must leave Stretch bypassed */
    ctx->control.stretch_steps = 0.0f;
    ctx->control.stretch_release = 0.0f;
    brk_cyclic_ctx(ctx, 2.0f, 500u, 12u);
    ctx->modifier.cyclic = 0u;
    ctx->modifier.stretch_x = 1.0f;
    ctx->modifier.stretch_at = 0.0f;
    ctx->slow.held = ctx->slow.on = ctx->slow.now = 0u;
    ctx->slow.x = 1.0f;
    ctx->slow.back = 0u;
    ctx->control.half_mode = 0u;
    ctx->control.half_pitch = 0;
    ctx->control.half_request = ctx->split.active_half = -1;
    ctx->scheduler.bar = ctx->scheduler.held_mask = ctx->scheduler.pads_now = ctx->control.pads = 0u;
    ctx->control.playing = 0;
    ctx->timing.to_next = 0.0f;
    ctx->modifier.tape_speed = ctx->timing.gate_amp = ctx->timing.choke_amp = 1.0f;
    ctx->repeat.roll_slice = -1;
    ctx->repeat.roll_arm = 0u;
    ctx->repeat.roll_pad = -1;
    ctx->repeat.roll_count = 0u;
    ctx->repeat.roll_gain = 1.0f;
    ctx->repeat.gate_pos = 0.0f;
    ctx->repeat.ratchet_count = 0u;
    ctx->repeat.step_pitch = 0.0f;
    ctx->event.steps_total = 0u;
    ctx->random.last_roll = 0u;
    ctx->random.last_slice = -1;
    ctx->timing.was_playing = 0;
    ctx->event.clock_count = 0u;
    ctx->event.clock_phase = 12u;
    ctx->event.step_count = 0u;
    ctx->event.role_count = 0u;
    {
        brk_keyset_t d;
        uint32_t k;
        keyword_t ku;
        brk_keyset_defaults(&d);
        ku.k = d;
        brk_slicefx_t f;
        for (k = 0; k < BRK_KEYS; k++)
            ctx->control.keys[k] = ku.w;
        brk_slicefx_defaults(&f);
        slxword_t fu;
        fu.f = f;
        for (k = 0; k < BRK_KEYS; k++)
            ctx->control.slice_fx[k] = fu.w;
    }
    ctx->event.key_read = ctx->event.key_write;
    ctx->event.timed_read = ctx->event.timed_write;
    ctx->event.chromatic_read = ctx->event.chromatic_write;
    ctx->event.chromatic_sample = -1;
    ctx->glitch.chromatic_active = 0u;
    ctx->glitch.chromatic_key = -1;
    ctx->control.generator.complexity = 0.0f;
    ctx->control.generator.anchor = 0.7f;
    ctx->control.generator.roll = 0.3f;
    ctx->control.generator.fill = 0.5f;
    ctx->control.generator.phrase_bars = 4u;
    brk_padset_defaults(&ctx->control.padset);
}

brk_engine_context_t *brk_engine_context_init(void *memory, size_t bytes)
{
    brk_engine_context_t *ctx;
    size_t alignment = brk_engine_context_alignment();
    if (!memory || bytes < sizeof(brk_engine_context_t) || !alignment || (uintptr_t)memory % alignment)
        return 0;
    ctx = (brk_engine_context_t *)memory;
    brk_context_defaults(ctx);
    brk_init_ctx(ctx);
    return ctx;
}

void brk_engine_context_reset(brk_engine_context_t *ctx)
{
    if (ctx)
        brk_init_ctx(ctx);
}
