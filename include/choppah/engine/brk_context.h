/* SPDX-License-Identifier: MPL-2.0 */
#pragma once

#include <stddef.h>
#include <stdint.h>
#include "choppah/engine/brk.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Opaque, caller-owned playback state. New integrations use this context and the brk_*_ctx API exclusively. */
typedef struct brk_engine_context brk_engine_context_t;

/* Allocate at least size bytes with the reported alignment. Init returns NULL on bad size/alignment.
 * No heap allocation is performed by init, reset or render. */
size_t brk_engine_context_size(void);
size_t brk_engine_context_alignment(void);
brk_engine_context_t *brk_engine_context_init(void *memory, size_t bytes);

/* Reset while the audio render is stopped. Mirrors brk_init(): clears playback/layer runtime and restores
 * defaults; caller-owned PCM/source memory is never freed. Layer sources must be registered again. */
void brk_engine_context_reset(brk_engine_context_t *ctx);

/* Audio callback entry for this context. Mono float output, allocation-free and non-blocking. */
void brk_engine_context_render(brk_engine_context_t *ctx, float *out, uint32_t n);

/* Context-specific counterparts to the legacy brk_* functions. Use one context consistently for all calls.
 * Break PCM and layer ADPCM data remain caller-owned and must outlive their last render/handoff. Use one FX
 * context per playback context. The control API keeps the existing single-producer/main-loop contract. */
void brk_ly_loop_ctx(brk_engine_context_t *ctx, uint32_t i, const uint8_t *adpcm, uint32_t len, uint32_t bars);
void brk_ly_loop_cfg_ctx(brk_engine_context_t *ctx, uint32_t i, uint32_t cfg);
void brk_ly_want_ctx(brk_engine_context_t *ctx, uint32_t i, int on, uint32_t q);
void brk_ly_restart_ctx(brk_engine_context_t *ctx, uint32_t i);
void brk_ly_shot_ctx(brk_engine_context_t *ctx, uint32_t i, const uint8_t *adpcm, uint32_t len, uint32_t rate, uint32_t bpm_x100);
void brk_ly_shot_cfg_ctx(brk_engine_context_t *ctx, uint32_t i, uint32_t cfg);
void brk_ly_shot_instrument_ctx(brk_engine_context_t *ctx, uint32_t i, int chromatic, uint8_t root, uint8_t attack, uint8_t decay, uint8_t sustain, uint8_t release);
void brk_ly_note_ctx(brk_engine_context_t *ctx, uint32_t i, uint8_t note, int down);
void brk_ly_hit_ctx(brk_engine_context_t *ctx, uint32_t i, int down);
/* The same two at a velocity, 1..16 (16 full, what the calls above play; its level is the square, as brk_key_vel_ctx's:
 * 8 is -12 dB). An up ignores it. */
void brk_ly_note_vel_ctx(brk_engine_context_t *ctx, uint32_t i, uint8_t note, int down, uint32_t vel);
void brk_ly_hit_vel_ctx(brk_engine_context_t *ctx, uint32_t i, int down, uint32_t vel);
/* A shot's down at its own time while playing, whatever its quantise: at as brk_key_at_ctx takes it. One waits at a time:
 * another takes its place, i >= BRK_LY_SHOTS takes it back. Its up is brk_ly_hit_ctx's. Stopped, it is dropped. */
void brk_ly_hit_at_ctx(brk_engine_context_t *ctx, uint32_t i, uint32_t at);
void brk_ly_voices_ctx(brk_engine_context_t *ctx, uint32_t loops, uint32_t shots);
void brk_ly_gain_ctx(brk_engine_context_t *ctx, float loops, float shots);
void brk_ly_stop_ctx(brk_engine_context_t *ctx);
void brk_ly_clear_ctx(brk_engine_context_t *ctx);
void brk_ly_status_ctx(brk_engine_context_t *ctx, brk_ly_status_t *s);
void brk_overlay_ctx(brk_engine_context_t *ctx, const uint8_t *adpcm, uint32_t len, uint32_t bars);
void brk_overlay_on_ctx(brk_engine_context_t *ctx, int on);
void brk_overlay_out_ctx(brk_engine_context_t *ctx, float *o);
void brk_shots_out_ctx(brk_engine_context_t *ctx, float *o);
void brk_padset_ctx(brk_engine_context_t *ctx, const brk_padset_t *p);
void brk_slicefx_ctx(brk_engine_context_t *ctx, uint32_t slice, const brk_slicefx_t *f);
void brk_sends_ctx(brk_engine_context_t *ctx, float *echo, float *verb);
void brk_keyset_ctx(brk_engine_context_t *ctx, uint32_t key, const brk_keyset_t *k);
void brk_set_break_ctx(brk_engine_context_t *ctx, const brk_break_t *b);
void brk_mute_ctx(brk_engine_context_t *ctx, int on);
void brk_change_lead_ctx(brk_engine_context_t *ctx, uint32_t samples);
void brk_window_ctx(brk_engine_context_t *ctx, const brk_break_t *b, uint32_t lo, uint32_t hi, const brk_break_t *head);
void brk_rebase_ctx(brk_engine_context_t *ctx, const brk_break_t *from, const brk_break_t *to);
void brk_guard_ctx(brk_engine_context_t *ctx, uint32_t k, const brk_break_t *b, uint32_t lo, uint32_t hi);
void brk_swap_break_ctx(brk_engine_context_t *ctx, const brk_break_t *b);
int brk_cut_swap_ctx(brk_engine_context_t *ctx, uint32_t shot, const brk_break_t *b);
int brk_cut_busy_ctx(brk_engine_context_t *ctx);
const brk_break_t *brk_get_break_ctx(brk_engine_context_t *ctx);
void brk_play_ctx(brk_engine_context_t *ctx, int on);
void brk_reset_ctx(brk_engine_context_t *ctx);
void brk_tempo_ctx(brk_engine_context_t *ctx, float bpm);
float brk_get_tempo_ctx(brk_engine_context_t *ctx);
void brk_pitch_ctx(brk_engine_context_t *ctx, float st);
/* how pitch sounds (brk.h): mode 0 SPEED (repitch; the tempo repitches too), 1 KEEP LENGTH (granular: semitone
 * pitches keep their length; the tempo still repitches), 2 RESAMPLE (as KEEP LENGTH, and the tempo no longer changes
 * the pitch: the break is stretched to the BPM with its own pitch kept); grain_ms 10..80 */
void brk_pitch_mode_ctx(brk_engine_context_t *ctx, int mode, float grain_ms);
/* STRETCH's ratio, 2x..32x: how much longer the break lasts, its pitch kept, while HALF SPEED is held in STRETCH
 * (brk_half_mode_ctx 2). A setting like the pad's others: never heard without the pad, so there is nothing to switch
 * off. At 1x (as a reset leaves it) the pad plays its own rate, 2x..8x (brk_padset_t.dbl_rate). */
void brk_stretch_ctx(brk_engine_context_t *ctx, float ratio);
/* How long STRETCH takes from the press to its ratio, in 16ths at the tempo (32: two bars); 0, as a reset leaves it:
 * there at once. Every doubling takes as long as the one before. brk_status_t.stretch says how far it has got. */
void brk_stretch_time_ctx(brk_engine_context_t *ctx, float steps);
/* How long STRETCH takes to come back once the pad is let go, in 16ths at the tempo (up to 64: four bars); 0, as a
 * reset leaves it: off at once. It falls from the ratio it had to the break's own speed and bounces there twice, each
 * lower than the last (a quarter of its doublings, then a sixteenth), in time again at the end. Pressed again on the
 * way, it goes on from where it is. brk_status_t.stretch stays over 1 until it is back. */
void brk_stretch_release_ctx(brk_engine_context_t *ctx, float steps);
/* STRETCH takes the layer with it: the loops (the overlay) and the one-shots go by as slowly as the break, their pitch
 * kept, and the loops are on their bars again once it is over. It needs the caller's memory (it outlives the context, or
 * until 0 is given); 0, as brk_engine_context_init leaves it: the layer keeps the tempo. A shot that lands a break
 * change (brk_cut_swap_ctx) is never slowed. Give it while nothing renders. */
#define BRK_STRETCH_LAYER_BYTES 3336u
void brk_stretch_layer_buffer_ctx(brk_engine_context_t *ctx, void *mem);   /* BRK_STRETCH_LAYER_BYTES, 4-byte aligned */
/* CYCLIC (brk_half_mode_ctx 3): the old Akai samplers' time stretch, beside STRETCH and with none of its settings. The
 * break is read at its own speed and pitch; every time that has got a cycle ahead of the slowed break, the cycle is
 * played again (under 1x: one is left out), spliced with a fade. ratio 0.25..20: how much longer it lasts; cycle
 * 20..2000: D-TIME, in samples at 44.1 kHz; width 0..100: how much of a cycle a splice fades over, in percent (short:
 * hard and metallic, long: smoother). Heard only while HALF SPEED is held in it; it slows the same things STRETCH does,
 * the layer too with brk_stretch_layer_buffer_ctx's memory. It starts and stops at once: STRETCH's times aren't its. */
void brk_cyclic_ctx(brk_engine_context_t *ctx, float ratio, uint32_t cycle, uint32_t width);
/* AUTO-D: the cycle that suits the break on now at this tempo, for brk_cyclic_ctx: its strongest period. It reads the
 * break's samples, ~250,000 multiplies: from the main loop, when the break or the tempo changes; 500 without a break. */
uint32_t brk_cyclic_auto_ctx(brk_engine_context_t *ctx);
void brk_half_ctx(brk_engine_context_t *ctx, int h);
void brk_phrase_ctx(brk_engine_context_t *ctx, uint32_t bits, uint32_t n);
int brk_get_half_ctx(brk_engine_context_t *ctx);
void brk_swing_ctx(brk_engine_context_t *ctx, float s);
void brk_gate_ctx(brk_engine_context_t *ctx, float g);
void brk_snap_ctx(brk_engine_context_t *ctx, float slices);
void brk_gen_ctx(brk_engine_context_t *ctx, const brk_gen_t *g);
void brk_seed_ctx(brk_engine_context_t *ctx, uint32_t seed);
void brk_step_set_ctx(brk_engine_context_t *ctx, uint32_t i, const brk_step_t *s);
void brk_step_get_ctx(brk_engine_context_t *ctx, uint32_t i, brk_step_t *s);
void brk_key_vel_ctx(brk_engine_context_t *ctx, int slice, int down, uint32_t vel);
void brk_key_ctx(brk_engine_context_t *ctx, int slice, int down);
/* A key at its own time, for a sequence played back (a recorder's events): not snapped (brk_snap_ctx is for hands),
 * each down its own hit even when several fall in one snap or one step. at is the transport's place in
 * BRK_KEY_TPS ticks a 16th, as brk_status_t counts it: (steps - 1) * BRK_KEY_TPS + phase * BRK_KEY_TPS. Send it a
 * little ahead and the down begins on its sample in the block it falls in; at or behind now, at the next block. Keys
 * go in time order; slice < 0 drops the downs still waiting (a seek: their ups are applied), stopped or not begun
 * the downs are dropped and the ups applied. 0: the queue is full (TQLEN, a few), send it again on a later pass. */
#define BRK_KEY_TPS 120u
int brk_key_at_ctx(brk_engine_context_t *ctx, int slice, int down, uint32_t vel, uint32_t at);
void brk_pad_ctx(brk_engine_context_t *ctx, int pad, int down);
void brk_jog_ctx(brk_engine_context_t *ctx, int32_t detents);
/* HALF SPEED pad mode: 0 HALF, 1 DOUBLE, 2 STRETCH, 3 CYCLIC. */
void brk_half_mode_ctx(brk_engine_context_t *ctx, int mode);
void brk_half_pitch_ctx(brk_engine_context_t *ctx, int pitch);
void brk_glitch_ctx(brk_engine_context_t *ctx, uint32_t word);
void brk_chromatic_sample_ctx(brk_engine_context_t *ctx, int slice);
void brk_chromatic_key_ctx(brk_engine_context_t *ctx, int key, int pitch, int down);
void brk_random_ctx(brk_engine_context_t *ctx, uint32_t word);
void brk_randomize_ctx(brk_engine_context_t *ctx);
void brk_status_ctx(brk_engine_context_t *ctx, brk_status_t *st);
uint32_t brk_renders_ctx(brk_engine_context_t *ctx);
uint32_t brk_clock_ticks_ctx(brk_engine_context_t *ctx, uint16_t *off, uint32_t max);
uint32_t brk_step_events_ctx(brk_engine_context_t *ctx, uint16_t *off, uint8_t *idx, uint32_t max);
uint32_t brk_role_events_ctx(brk_engine_context_t *ctx, uint16_t *off, uint8_t *bits, uint32_t max);
void brk_roles_ctx(brk_engine_context_t *ctx, const uint8_t *roles, uint32_t n);
void brk_drum_lanes_ctx(brk_engine_context_t *ctx, uint16_t kick, uint16_t snare, uint16_t hat);
void brk_role_hit_ctx(brk_engine_context_t *ctx, uint32_t role);
void brk_role_hit_vel_ctx(brk_engine_context_t *ctx, uint32_t role, uint32_t vel);   /* at a velocity, 1..16 (16 full) */
void brk_sync_ctx(brk_engine_context_t *ctx, uint32_t n24, float age);
uint32_t brk_step_len_samples_ctx(brk_engine_context_t *ctx);

#ifdef __cplusplus
}
#endif
