/* SPDX-License-Identifier: MPL-2.0 */
/* Legacy single-instance playback API facade. Context APIs own the implementation. */
#include "choppah/engine/brk.h"
#include "choppah/engine/brk_context.h"
#include "choppah/engine/brk_math.h"
#include "internal/brk_internal.h"

const brk_break_t *brk_get_break(void) { return brk_get_break_ctx(brk_default_context_ptr); }

BRK_COLD void brk_ly_loop(uint32_t i, const uint8_t *adpcm, uint32_t len, uint32_t bars) { brk_ly_loop_ctx(brk_default_context_ptr, i, adpcm, len, bars); }
BRK_COLD void brk_ly_loop_cfg(uint32_t i, uint32_t cfg) { brk_ly_loop_cfg_ctx(brk_default_context_ptr, i, cfg); }
void brk_ly_want(uint32_t i, int on, uint32_t q) { brk_ly_want_ctx(brk_default_context_ptr, i, on, q); }
void brk_ly_restart(uint32_t i) { brk_ly_restart_ctx(brk_default_context_ptr, i); }
BRK_COLD void brk_ly_shot(uint32_t i, const uint8_t *adpcm, uint32_t len, uint32_t rate, uint32_t bpm_x100) { brk_ly_shot_ctx(brk_default_context_ptr, i, adpcm, len, rate, bpm_x100); }
BRK_COLD void brk_ly_shot_cfg(uint32_t i, uint32_t cfg) { brk_ly_shot_cfg_ctx(brk_default_context_ptr, i, cfg); }
BRK_COLD void brk_ly_shot_instrument(uint32_t i, int chromatic, uint8_t root, uint8_t attack, uint8_t decay, uint8_t sustain, uint8_t release) { brk_ly_shot_instrument_ctx(brk_default_context_ptr, i, chromatic, root, attack, decay, sustain, release); }
void brk_ly_note(uint32_t i, uint8_t note, int down) { brk_ly_note_ctx(brk_default_context_ptr, i, note, down); }
void brk_ly_hit(uint32_t i, int down) { brk_ly_hit_ctx(brk_default_context_ptr, i, down); }
BRK_COLD void brk_ly_voices(uint32_t loops, uint32_t shots) { brk_ly_voices_ctx(brk_default_context_ptr, loops, shots); }
BRK_COLD void brk_ly_gain(float loops, float shots) { brk_ly_gain_ctx(brk_default_context_ptr, loops, shots); }
BRK_COLD void brk_ly_stop() { brk_ly_stop_ctx(brk_default_context_ptr); }
BRK_COLD void brk_ly_clear() { brk_ly_clear_ctx(brk_default_context_ptr); }
void brk_ly_status(brk_ly_status_t *s) { brk_ly_status_ctx(brk_default_context_ptr, s); }
BRK_COLD void brk_overlay(const uint8_t *adpcm, uint32_t len, uint32_t bars) { brk_overlay_ctx(brk_default_context_ptr, adpcm, len, bars); }
void brk_overlay_on(int on) { brk_overlay_on_ctx(brk_default_context_ptr, on); }
void brk_overlay_out(float *o) { brk_overlay_out_ctx(brk_default_context_ptr, o); }
void brk_shots_out(float *o) { brk_shots_out_ctx(brk_default_context_ptr, o); }
void brk_render(float *out, uint32_t n)
{
    brk_engine_context_render(brk_default_context_ptr, out, n);
}
void brk_init(void)
{
    brk_engine_context_reset(brk_default_context_ptr);
}
BRK_COLD void brk_padset(const brk_padset_t *p) { brk_padset_ctx(brk_default_context_ptr, p); }
BRK_COLD void brk_slicefx(uint32_t slice, const brk_slicefx_t *f) { brk_slicefx_ctx(brk_default_context_ptr, slice, f); }
void brk_sends(float *echo, float *verb) { brk_sends_ctx(brk_default_context_ptr, echo, verb); }
BRK_COLD void brk_keyset(uint32_t key, const brk_keyset_t *k) { brk_keyset_ctx(brk_default_context_ptr, key, k); }
BRK_COLD void brk_set_break(const brk_break_t *b) { brk_set_break_ctx(brk_default_context_ptr, b); }
BRK_COLD void brk_mute(int on) { brk_mute_ctx(brk_default_context_ptr, on); }
BRK_COLD void brk_change_lead(uint32_t samples) { brk_change_lead_ctx(brk_default_context_ptr, samples); }
BRK_COLD void brk_window(const brk_break_t *b, uint32_t lo, uint32_t hi, const brk_break_t *head) { brk_window_ctx(brk_default_context_ptr, b, lo, hi, head); }
BRK_COLD void brk_rebase(const brk_break_t *from, const brk_break_t *to) { brk_rebase_ctx(brk_default_context_ptr, from, to); }
BRK_COLD void brk_guard(uint32_t k, const brk_break_t *b, uint32_t lo, uint32_t hi) { brk_guard_ctx(brk_default_context_ptr, k, b, lo, hi); }
BRK_COLD void brk_swap_break(const brk_break_t *b) { brk_swap_break_ctx(brk_default_context_ptr, b); }
BRK_COLD int brk_cut_swap(uint32_t shot, const brk_break_t *b) { return brk_cut_swap_ctx(brk_default_context_ptr, shot, b); }
int brk_cut_busy(void) { return brk_cut_busy_ctx(brk_default_context_ptr); }
BRK_COLD void brk_play(int on) { brk_play_ctx(brk_default_context_ptr, on); }
BRK_COLD void brk_reset(void) { brk_reset_ctx(brk_default_context_ptr); }
BRK_COLD void brk_tempo(float bpm) { brk_tempo_ctx(brk_default_context_ptr, bpm); }
float brk_get_tempo(void) { return brk_get_tempo_ctx(brk_default_context_ptr); }
BRK_COLD void brk_pitch(float st) { brk_pitch_ctx(brk_default_context_ptr, st); }
BRK_COLD void brk_pitch_mode(int keep_length, float grain_ms) { brk_pitch_mode_ctx(brk_default_context_ptr, keep_length, grain_ms); }
BRK_COLD void brk_half(int h) { brk_half_ctx(brk_default_context_ptr, h); }
BRK_COLD void brk_phrase(uint32_t bits, uint32_t n) { brk_phrase_ctx(brk_default_context_ptr, bits, n); }
int brk_get_half(void) { return brk_get_half_ctx(brk_default_context_ptr); }
BRK_COLD void brk_swing(float s) { brk_swing_ctx(brk_default_context_ptr, s); }
BRK_COLD void brk_gate(float g) { brk_gate_ctx(brk_default_context_ptr, g); }
BRK_COLD void brk_snap(float slices) { brk_snap_ctx(brk_default_context_ptr, slices); }
BRK_COLD void brk_gen(const brk_gen_t *g) { brk_gen_ctx(brk_default_context_ptr, g); }
BRK_COLD void brk_seed(uint32_t seed) { brk_seed_ctx(brk_default_context_ptr, seed); }
BRK_COLD void brk_step_set(uint32_t i, const brk_step_t *s) { brk_step_set_ctx(brk_default_context_ptr, i, s); }
BRK_COLD void brk_step_get(uint32_t i, brk_step_t *s) { brk_step_get_ctx(brk_default_context_ptr, i, s); }
BRK_COLD void brk_key(int slice, int down) { brk_key_ctx(brk_default_context_ptr, slice, down); }
BRK_COLD void brk_key_vel(int slice, int down, uint32_t vel) { brk_key_vel_ctx(brk_default_context_ptr, slice, down, vel); }
BRK_COLD void brk_pad(int pad, int down) { brk_pad_ctx(brk_default_context_ptr, pad, down); }
BRK_COLD void brk_jog(int32_t detents) { brk_jog_ctx(brk_default_context_ptr, detents); }
BRK_COLD void brk_half_mode(int dbl) { brk_half_mode_ctx(brk_default_context_ptr, dbl); }
BRK_COLD void brk_half_pitch(int pitch) { brk_half_pitch_ctx(brk_default_context_ptr, pitch); }
BRK_COLD void brk_glitch(uint32_t word) { brk_glitch_ctx(brk_default_context_ptr, word); }
BRK_COLD void brk_chromatic_sample(int slice) { brk_chromatic_sample_ctx(brk_default_context_ptr, slice); }
BRK_COLD void brk_chromatic_key(int key, int pitch, int down) { brk_chromatic_key_ctx(brk_default_context_ptr, key, pitch, down); }
BRK_COLD void brk_random(uint32_t word) { brk_random_ctx(brk_default_context_ptr, word); }
BRK_COLD void brk_randomize(void) { brk_randomize_ctx(brk_default_context_ptr); }
void brk_status(brk_status_t *st) { brk_status_ctx(brk_default_context_ptr, st); }
BRK_COLD void brk_roles(const uint8_t *roles, uint32_t n) { brk_roles_ctx(brk_default_context_ptr, roles, n); }
BRK_COLD void brk_drum_lanes(uint16_t kick, uint16_t snare, uint16_t hat)
{
    brk_drum_lanes_ctx(brk_default_context_ptr, kick, snare, hat);
}
BRK_COLD void brk_role_hit(uint32_t role) { brk_role_hit_ctx(brk_default_context_ptr, role); }
uint32_t brk_renders(void) { return brk_renders_ctx(brk_default_context_ptr); }
uint32_t brk_clock_ticks(uint16_t *off, uint32_t max) { return brk_clock_ticks_ctx(brk_default_context_ptr, off, max); }
uint32_t brk_step_events(uint16_t *off, uint8_t *idx, uint32_t max) { return brk_step_events_ctx(brk_default_context_ptr, off, idx, max); }
uint32_t brk_role_events(uint16_t *off, uint8_t *bits, uint32_t max) { return brk_role_events_ctx(brk_default_context_ptr, off, bits, max); }
void brk_sync(uint32_t n24, float age) { brk_sync_ctx(brk_default_context_ptr, n24, age); }
uint32_t brk_step_len_samples(void) { return brk_step_len_samples_ctx(brk_default_context_ptr); }
