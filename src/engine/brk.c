/* SPDX-License-Identifier: MPL-2.0 */
/* CHOPPAH's break engine (brk.h): the sequencer, the generator, the pads and two crossfading slice voices. */
#include "choppah/engine/brk.h"
#include "choppah/engine/brk_context.h"
#include <stddef.h>
#include <string.h>
#include "choppah/engine/adpcm.h"
#include "choppah/engine/brk_math.h"
#include "internal/brk_internal.h"


/* ---------------------------------------------------------------- shared --- */
const char *const BRK_SLX_NAME[BRK_SLX] = {"OFF", "LO-PASS", "HI-PASS", "CRUNCH", "DRIVE", "RING MOD", "ECHO", "VERB"};

/* Keep the first eight IDs: settings and CHPK packs already store them. New rates are appended. */
const char *const BRK_ROLL_DIV_NAME[BRK_ROLL_DIVS] = {"1/4", "1/8", "1/16", "1/32", "1/64", "1/8T", "1/16T", "1/32T",
                                                       "3/16", "3/8", "1/2", "1/4T"};
const char *const BRK_GATE_DIV_NAME[BRK_GATE_DIVS] = {"1/8", "1/16", "1/32"};
const float BRK_KEY_SLICES[BRK_KEY_LENS] = {0.125f, 0.25f, 0.5f, 1.0f, 2.0f, 4.0f, 8.0f, 16.0f, 1.5f, 3.0f};
const uint8_t BRK_KEY_ORDER[BRK_KEY_LENS] = {0u, 1u, 2u, 3u, 8u, 4u, 9u, 5u, 6u, 7u};
const char *const BRK_KEY_MODE_NAME[BRK_KEY_MODES] = {"LOOP", "PING-PONG", "REVERSE", "ONE SHOT"};   /* vel: 1..16 (16 full) */
/* HALF SPEED's MODE (1.10): DOUBLE lives there. default_context.control.half_mode as set; default_context.modifier.half_latched as it was when the pad went down */
/* MIDI clock */
/* the layer (docs/PRD_LAYER.md): the loops (the overlay is loop 0) and the one-shots, read from the flash as they
 * play. Each voice decodes two blocks of OVB ahead (ly_dec_t), so a sample and the next are always in hand; a loop's
 * jump starts from the mark before it (every OV_CK, all the loops' marks in default_context.layer.checkpoints) */



typedef struct { char prefix; brk_engine_context_t context; } brk_context_alignment_probe_t;/* GLITCH: nothing else owns the voice (a roll, TAPE STOP, DOUBLE, a key looping or waiting) */
/* pads pressed and let go since the last render */



BRK_COLD void brk_set_break_ctx(brk_engine_context_t *ctx, const brk_break_t *b)
{
    ctx->lifecycle.current_break = b;
    ctx->handoff.cut_request = 0u;
    ctx->handoff.cut_request_dest = 0;
    ctx->handoff.cut_active_dest = 0;
    ctx->handoff.cut_active_shot = -1;
    ctx->handoff.cut_complete = 0u;
}/* the render: the break waiting takes over, its voices start clean and it sounds again */

const brk_break_t *brk_get_break_ctx(brk_engine_context_t *ctx) { return ctx->lifecycle.current_break; }
BRK_COLD void brk_play_ctx(brk_engine_context_t *ctx, int on)
{
    if (on && !ctx->control.playing)
        ctx->control.reset++;                       /* play starts at the pattern's first ctx->scheduler.step */
    ctx->control.playing = on ? 1 : 0;
}BRK_COLD void brk_reset_ctx(brk_engine_context_t *ctx) { ctx->control.reset++; }BRK_COLD void brk_tempo_ctx(brk_engine_context_t *ctx, float bpm) { ctx->control.tempo = brk_clampf(bpm, 40.0f, 300.0f); }float brk_get_tempo_ctx(brk_engine_context_t *ctx) { return ctx->control.tempo; }BRK_COLD void brk_pitch_ctx(brk_engine_context_t *ctx, float st) { ctx->control.pitch = brk_clampf(st, -24.0f, 24.0f); }BRK_COLD void brk_pitch_mode_ctx(brk_engine_context_t *ctx, int mode, float grain_ms)
{
    ctx->control.grain = brk_clampf(grain_ms, 10.0f, 80.0f) * ((float)BRK_SR / 1000.0f);
    ctx->control.keep = mode != 0;                  /* 1 KEEP LENGTH, 2 RESAMPLE: granular pitch (length kept) */
    ctx->control.resample = mode == 2;              /* RESAMPLE also keeps the break's pitch at any tempo */
}BRK_COLD void brk_stretch_ctx(brk_engine_context_t *ctx, float ratio)
{
    ctx->control.stretch = brk_clampf(ratio, 1.0f, 32.0f);
}
BRK_COLD void brk_stretch_time_ctx(brk_engine_context_t *ctx, float steps)
{
    ctx->control.stretch_steps = brk_clampf(steps, 0.0f, 64.0f);
}
BRK_COLD void brk_cyclic_ctx(brk_engine_context_t *ctx, float ratio, uint32_t cycle, uint32_t width)
{
    ctx->control.cyc_ratio = brk_clampf(ratio, 0.25f, 20.0f);
    ctx->control.cyc_len = brk_clampf((float)cycle, 20.0f, 2000.0f);
    ctx->control.cyc_width = brk_clampf((float)width * 0.01f, 0.0f, 1.0f);
}
BRK_COLD void brk_stretch_release_ctx(brk_engine_context_t *ctx, float steps)
{
    ctx->control.stretch_release = brk_clampf(steps, 0.0f, 64.0f);
}
BRK_COLD void brk_half_ctx(brk_engine_context_t *ctx, int h) { ctx->control.half_request = h < 0 || h > 1 ? -1 : h; }BRK_COLD void brk_phrase_ctx(brk_engine_context_t *ctx, uint32_t bits, uint32_t n) { ctx->control.phrase = n && n <= 16u ? (bits & 0xFFFFu) | n << 16 : 0u; }int brk_get_half_ctx(brk_engine_context_t *ctx) { return ctx->control.half_request; }BRK_COLD void brk_swing_ctx(brk_engine_context_t *ctx, float s) { ctx->control.swing = brk_clampf(s, 0.5f, 0.75f); }BRK_COLD void brk_gate_ctx(brk_engine_context_t *ctx, float g) { ctx->control.gate = g < 0.0f ? 0.0f : g > 1.0f ? 1.0f : g; }BRK_COLD void brk_snap_ctx(brk_engine_context_t *ctx, float slices) { ctx->control.snap = brk_clampf(slices, 0.0f, 16.0f); }BRK_COLD void brk_gen_ctx(brk_engine_context_t *ctx, const brk_gen_t *g) { ctx->control.generator = *g; }BRK_COLD void brk_seed_ctx(brk_engine_context_t *ctx, uint32_t seed) { ctx->scheduler.rng = seed ? seed : 1u; }BRK_COLD void brk_step_set_ctx(brk_engine_context_t *ctx, uint32_t i, const brk_step_t *s)
{
    if (i < BRK_MAX_STEPS)
        ctx->control.pattern[i] = *s;
}BRK_COLD void brk_step_get_ctx(brk_engine_context_t *ctx, uint32_t i, brk_step_t *s)
{
    if (i < BRK_MAX_STEPS)
        *s = ctx->control.pattern[i];
}void brk_key_vel_ctx(brk_engine_context_t *ctx, int slice, int down, uint32_t vel);
BRK_COLD void brk_key_ctx(brk_engine_context_t *ctx, int slice, int down) { brk_key_vel_ctx(ctx, slice, down, 16u); }BRK_COLD int brk_key_at_ctx(brk_engine_context_t *ctx, int slice, int down, uint32_t vel, uint32_t at)
{
    tkev_t *e;
    if (ctx->event.timed_write - ctx->event.timed_read >= TQLEN)
        return 0;                        /* full: the caller sends it again on its next pass */
    e = &ctx->event.timed[ctx->event.timed_write % TQLEN];
    e->slice = (int8_t)(slice < 0 ? -1 : slice);
    e->down = (uint8_t)(down != 0);
    e->vel = (uint8_t)(vel < 1u ? 1u : vel > 16u ? 16u : vel);
    e->rsv = 0u;
    e->at = at;
    __asm__ volatile("" ::: "memory");   /* the event before its index */
    ctx->event.timed_write++;
    return 1;
}BRK_COLD void brk_key_vel_ctx(brk_engine_context_t *ctx, int slice, int down, uint32_t vel)
{
    if (ctx->event.key_write - ctx->event.key_read >= QLEN)
        return;                          /* full: the press is dropped rather than a queue overrun */
    ctx->event.keys[ctx->event.key_write % QLEN].slice = (int8_t)slice;
    ctx->event.keys[ctx->event.key_write % QLEN].down = (uint8_t)(down != 0);
    ctx->event.keys[ctx->event.key_write % QLEN].vel = (uint8_t)(vel < 1u ? 1u : vel > 16u ? 16u : vel);
    __asm__ volatile("" ::: "memory");   /* the event before its index */
    ctx->event.key_write++;
}BRK_COLD void brk_pad_ctx(brk_engine_context_t *ctx, int pad, int down)
{
    if (pad < 0 || pad >= BRK_NPADS)
        return;
    if (pad == PAD_TAPESTOP && down)
        ctx->control.cut = 0u;
    if (pad != PAD_TAPESTOP && down && (ctx->control.pads >> PAD_TAPESTOP) & 1u && ctx->control.padset.stop_mode == STOP_SCRATCH) {
        ctx->control.cut |= 1u << pad;              /* SCRATCH held: the other black keys are the fader */
        return;
    }
    if (!down && (ctx->control.cut >> pad) & 1u) {
        ctx->control.cut &= ~(1u << pad);
        return;
    }
    if (down)
        ctx->control.pads |= 1u << pad;
    else
        ctx->control.pads &= ~(1u << pad);
}BRK_COLD void brk_jog_ctx(brk_engine_context_t *ctx, int32_t detents) { ctx->control.jog += detents; }BRK_COLD void brk_half_mode_ctx(brk_engine_context_t *ctx, int mode)
{
    uint8_t old = ctx->control.half_mode;
    ctx->control.half_mode = (uint8_t)(mode < 0 ? 0 : mode > 3 ? 3 : mode);
    if (ctx->control.pads & (1u << PAD_HALF)) {
        if (old != ctx->control.half_mode) {
            ctx->modifier.half_latched = (uint8_t)ctx->control.half_mode;
            ctx->dbl.arm = (uint8_t)(ctx->control.half_mode == 1u && ctx->control.playing);
            if (ctx->control.half_mode != 1u)
                ctx->dbl.on = ctx->dbl.remaining = 0u;
        }
    }
}BRK_COLD void brk_half_pitch_ctx(brk_engine_context_t *ctx, int pitch) { ctx->control.half_pitch = (int8_t)(pitch < -12 ? -12 : pitch > 12 ? 12 : pitch); }BRK_COLD void brk_glitch_ctx(brk_engine_context_t *ctx, uint32_t word) { ctx->control.glitch_config = word; }BRK_COLD void brk_chromatic_sample_ctx(brk_engine_context_t *ctx, int slice) { ctx->event.chromatic_sample = slice >= 0 && slice < (int)BRK_MAX_SLICES ? slice : -1; }BRK_COLD void brk_chromatic_key_ctx(brk_engine_context_t *ctx, int key, int pitch, int down)
{
    chrom_ev_t *e;
    if (key < 0 || key >= 27 || ctx->event.chromatic_write - ctx->event.chromatic_read >= QLEN)
        return;
    e = &ctx->event.chromatic[ctx->event.chromatic_write % QLEN];
    e->key = (uint8_t)key;
    e->pitch = (int8_t)(pitch < -48 ? -48 : pitch > 48 ? 48 : pitch);
    e->down = (uint8_t)(down != 0);
    __asm__ volatile("" ::: "memory");
    ctx->event.chromatic_write++;
}BRK_COLD void brk_random_ctx(brk_engine_context_t *ctx, uint32_t word) { ctx->control.random_config = word; }BRK_COLD void brk_randomize_ctx(brk_engine_context_t *ctx)
{
    const brk_break_t *b = ctx->lifecycle.current_break;
    uint32_t i, n;
    if (!b)
        return;
    n = brk_voice_loop_steps(b);
    for (i = 0; i < n; i++) {
        uint32_t in_bar = i % BRK_STEPS_PER_BAR;
        int32_t f = brk_follow_slice(b, i);
        if (in_bar % 4u == 0u)           /* the beats keep the loop's own slices */
            ctx->control.pattern[i].slice = (int8_t)(f >= 0 ? f : BRK_NO_SLICE);
        else
            ctx->control.pattern[i].slice = (int8_t)(brk_rand(&ctx->scheduler.rng) % b->nslices);
        ctx->control.pattern[i].on = 1u;
    }
}void brk_status_ctx(brk_engine_context_t *ctx, brk_status_t *st) { *st = ctx->lifecycle.status; }/* the Slice Map, heard (MM-SM): the first 60 ms of each slice's hit through three bands, a low one (under ~120 Hz:
 * a kick's body), a middle one (~250 Hz .. 4 kHz: a snare's body and crack) and a high one (over ~7 kHz: hats and
 * cymbals). A slice loud in the low band is a KICK, loud in the middle (and less so low) a SNARE, a quiet one mostly
 * high a HAT; other hits with something in them PERC. Each of KICK, SNARE and HAT gets its likeliest slice at the
 * least, so a break with hits in it always has all three. The same audio gives the same map (every load, every
 * boot): nothing to set by hand */
BRK_COLD void brk_roles_ctx(brk_engine_context_t *ctx, const uint8_t *roles, uint32_t n)
{
    uint32_t i;
    for (i = 0; i < BRK_MAX_SLICES; i++)
        ctx->role.roles[i] = i < n ? roles[i] : 0u;
}BRK_COLD void brk_drum_lanes_ctx(brk_engine_context_t *ctx, uint16_t kick, uint16_t snare, uint16_t hat)
{
    ctx->role.drum_lanes[0] = kick;
    ctx->role.drum_lanes[1] = snare;
    ctx->role.drum_lanes[2] = hat;
}BRK_COLD void brk_role_hit_vel_ctx(brk_engine_context_t *ctx, uint32_t role, uint32_t vel)
{
    if (role < N_ROLES) {
        ctx->role.hit_vel[role] = (uint8_t)(vel < 1u ? 1u : vel > 16u ? 16u : vel);
        ctx->role.hit_requests[role]++;
    }
}BRK_COLD void brk_role_hit_ctx(brk_engine_context_t *ctx, uint32_t role) { brk_role_hit_vel_ctx(ctx, role, 16u); }uint32_t brk_renders_ctx(brk_engine_context_t *ctx) { return ctx->lifecycle.render_count; }uint32_t brk_clock_ticks_ctx(brk_engine_context_t *ctx, uint16_t *off, uint32_t max)
{
    uint32_t i, n = ctx->event.clock_count < max ? ctx->event.clock_count : max;
    for (i = 0; i < n; i++)
        off[i] = ctx->event.clock_offsets[i];
    return n;
}uint32_t brk_step_events_ctx(brk_engine_context_t *ctx, uint16_t *off, uint8_t *idx, uint32_t max)
{
    uint32_t i, n = ctx->event.step_count < max ? ctx->event.step_count : max;
    for (i = 0; i < n; i++) {
        off[i] = ctx->event.step_offsets[i];
        idx[i] = ctx->event.step_indices[i];
    }
    return n;
}uint32_t brk_role_events_ctx(brk_engine_context_t *ctx, uint16_t *off, uint8_t *bits, uint32_t max)
{
    uint32_t i, n = ctx->event.role_count < max ? ctx->event.role_count : max;
    for (i = 0; i < n; i++) {
        off[i] = ctx->event.role_offsets[i];
        bits[i] = ctx->event.role_bits[i];
    }
    return n;
}
void brk_sync_ctx(brk_engine_context_t *ctx, uint32_t n24, float age)
{
    float sl = brk_voice_step_len(ctx), len, pos, err;
    if (!ctx->control.playing || !ctx->event.steps_total || !ctx->repeat.step_length)
        return;
    len = (float)ctx->repeat.step_length;
    pos = (len - ctx->timing.to_next) / len;
    {                                    /* the clock's 16ths are straight: a swung pair measured on its straight grid */
        float sw = brk_clampf(ctx->control.swing, 0.5f, 0.75f);
        pos = (ctx->scheduler.step & 1) ? 2.0f * sw - 1.0f + pos * (2.0f - 2.0f * sw) : pos * 2.0f * sw;
    }
    pos += (float)(ctx->event.steps_total - 1u);         /* local position in 16ths */
    err = pos - ((float)n24 * (1.0f / 6.0f) + age / sl);       /* > 0: follower is ahead */
    if (err > 1.5f || err < -1.5f) {
        uint32_t n = brk_voice_loop_steps(ctx->lifecycle.current_break);
        uint32_t want = (uint32_t)((float)n24 * (1.0f / 6.0f) + (age > 0.0f ? age / sl : 0.0f)) + 1u;
        ctx->scheduler.step = (int32_t)((want + n - 1u) % n);
        if (ctx->split.active_half >= 0)
            ctx->scheduler.step = (int32_t)((uint32_t)ctx->split.active_half * (n / 2u) + ((uint32_t)ctx->scheduler.step + 1u) % (n / 2u) + n - 1u) % (int32_t)n;
        ctx->event.steps_total = want;
        pos = (float)want - ((float)n24 * (1.0f / 6.0f) + age / sl);   /* (what is left of the 16th it is in) */
        ctx->timing.to_next = pos > 0.0f ? pos * sl + 1.0f : 1.0f;
        ctx->repeat.step_length = (uint32_t)sl;
        ctx->event.clock_phase = 12u;
        ctx->timing.sync_rate = 1.0f;
        return;
    }

    /* Second-order digital PLL: proportional phase correction plus a bounded frequency
     * integrator. Each incoming MIDI clock edge updates the loop; corrections remain
     * continuous (no sample-position jump) and the integrator removes steady drift. */
    ctx->timing.to_next += err * sl * 0.30f;
    ctx->timing.sync_rate += err * 0.0015f;
    if (ctx->timing.sync_rate < 0.985f) ctx->timing.sync_rate = 0.985f;
    if (ctx->timing.sync_rate > 1.015f) ctx->timing.sync_rate = 1.015f;
    if (ctx->timing.to_next < 1.0f)
        ctx->timing.to_next = 1.0f;
}uint32_t brk_step_len_samples_ctx(brk_engine_context_t *ctx) { return (uint32_t)brk_voice_step_len(ctx); }