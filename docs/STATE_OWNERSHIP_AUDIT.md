# Engine State Ownership Audit

**Status:** implementation audit updated 2026-12-13  
**Audited revision:** SDK main after playback event-state PR #41 (2026-12-13)  
**Scope:** playback/transport in src/engine/brk.c and FX in src/engine/brk_fx.c.

## Executive finding

The FX subsystem now has an opaque caller-owned context. The break playback/transport engine remains process-global and single-instance. Therefore, the SDK as a complete instrument is **not yet multi-instance**.

The remaining migration is not a mechanical global-to-struct rewrite. It must preserve the existing main-thread control / audio-render handoff, queue semantics, musical timing and external sample ownership.

## Playback and transport state still in brk.c

| Ownership group | Representative state | Required treatment |
|---|---|---|
| Control mailboxes | p_tempo, p_pitch, p_swing, p_playing, p_reset, p_gen, p_ps, p_keys, p_slx, p_cut, p_half, p_rnd, p_glt, p_phrase, p_gate, p_snap, p_grain | Per-engine control state with explicit publication and block-boundary snapshot semantics. |
| Musical scheduler | pat, step, last_slice, to_next, sync_rate, tape, gate_amp, roll_*, rat_*, gate_pos, step_in_len, phrase counters | Per-engine render-owned timeline state. |
| Key and chromatic events | `event_state.keys`, `event_state.chromatic` and producer/consumer indices | **Grouped in private `brk_event_state_t` (PR #41).** Still one file-static instance; the queue remains single-producer and publication semantics are unchanged. |
| Clock/event output | `event_state.clock_*`, `step_*`, `role_*`, `block_sample`, `steps_total` | **Grouped in private `brk_event_state_t` (PR #41).** Still one file-static instance; output snapshots and consumers remain on the legacy singleton API. |
| Voices and lanes | v, lv, kl, cur and voice/decoder state | Per-engine playback voices and lane state; no cross-context pointers into another engine. |
| Performance state | scratch/jog, half-pitch, random, glitch, chromatic, split and roll state | Per-engine performance controls and DSP state. |
| Layer playback | ly_src, ly_ck, ly_l, ly_ld, ly_lv_loop, ly_s, p_sinst, sq, cut_shot_active | Per-engine source descriptors, decoder state, voice pools and pending events. Source PCM remains caller-owned. |
| Layer routing/handover | ly_cut, ly_lgain, ly_sgain, ov_out, sh_out, cut requests, role maps/hit counters | Per-engine routing and handover state. Output and source buffer lifetimes must be explicit. |
| Status | status, ly_st, n_renders, role_miss and related counters | Per-engine status snapshots with a defined consistency model. |

Immutable lookup tables and constants (for example ROLL_STEPS, GATE_STEPS, BRK_KEY_SLICES and BRK_KEY_ORDER) can remain shared read-only data. Stateless math, ADPCM and slice-role analysis helpers should continue to operate on explicit arguments and caller-owned memory.

## FX context: implemented

The FX subsystem in src/engine/brk_fx.c now stores its mutable graph and DSP state inside an opaque brk_fx_context_t. The context owns:

- control mailbox and tempo/wet state;
- slot configuration and per-slot DSP state, modulation, RNG and meters;
- pad state, gates, peaks and pending hit data;
- master limiter and DJ filter state;
- overload/load-shed state;
- reverb delay/history memory;
- DUB descriptors and per-instance parameters;
- source/layer pointers and routing state.

The per-call render view is non-owning. Reverb memory is embedded in the context. DUB delay memory and external pad-slot state are caller-provided and must be unique per context. Source/layer PCM remains caller-owned and must remain valid while referenced.

The public entry points are `brk_fx_context_size()`, `brk_fx_context_init()` and the `brk_fx_*_ctx` family. Existing `brk_fx_*` calls remain compatibility wrappers over the default static FX context. The implementation does not switch a global active-context pointer.

## Playback event state: first ownership extraction implemented

PR #41 groups the key/chromatic event queues and indices, MIDI clock offsets/phase, step and role event snapshots, block sample index, and total step counter into a private `brk_event_state_t` in `brk.c`. Render and control functions now address these fields through that owner. The static owner is initialized with the same initial chromatic sample and MIDI clock phase as the former globals; reset and queue publication behaviour are preserved. This is a state-ownership boundary only: it does not yet make playback state caller-owned or multi-instance.

A three-context regression now gives each context its own FX object, DUB delay buffer and pad-state workspace. It activates a pad and DRIVE chain in one context, verifies the other contexts' pad state remains untouched, and checks untouched contexts remain sample-identical when rendered with the same input. Host, ASan/UBSan and AArch64 CI pass. This is focused isolation coverage, not yet a complete long-run stress test for DUB tails, all route combinations or concurrent publication.

## Design constraints

1. **Do not mechanically wrap globals.** Control mailboxes and render-owned state have different writers and timing requirements. Preserve the existing control/render handoff.
2. **No allocation in render.** Context initialization may prepare storage, but the render callback must remain bounded and allocation-free.
3. **Keep immutable tables shared.** Do not duplicate constant lookup tables per context.
4. **Keep PCM ownership external.** Context reset/destruction must not free caller-owned break or layer PCM. Document the final-use point before buffers can be released.
5. **Make queues explicit.** The key-event queue currently assumes a single producer. Multiple UI/MIDI producers must be serialized by the adapter or the queue design must change deliberately.
6. **Do not treat volatile as synchronization.** It does not provide a portable C memory-model guarantee. Define the concurrency contract and use target-appropriate publication primitives.
7. **Preserve the legacy facade.** Existing FM1-facing calls should continue to address one default context until a separately reviewed migration changes that contract.

## Playback context migration sequence

1. Establish deterministic playback fixtures and baseline audio/status behaviour for transport, tempo/pitch, keys, rolls/ratchets, split, glitch, chromatic, layer loops/shots and handover.
2. Introduce a private playback_context aggregate. Keep it internal and pass it explicitly through helper call chains. Avoid a global active-context pointer.
3. Move cohesive groups incrementally: first control/scheduler state, then voices and queues, then layer playback and handover. Keep immutable tables file-scoped.
4. Add caller-owned size/alignment/init/reset semantics and define external sample ownership. Keep render allocation-free.
5. Retain existing brk_* functions as wrappers over one default playback context.
6. Integrate one FX context per playback context in a documented adapter boundary. Do not imply that FX context creation alone makes the instrument multi-instance.
7. Add alternating two-playback-context tests and long-run interleaving coverage, then extend sanitizers and AArch64 builds.

## Acceptance gates

- Legacy single-instance playback output and public status remain unchanged within a documented comparison tolerance.
- Two complete playback contexts can be initialized, controlled and rendered in alternating order without state bleed.
- Reset and partial-init semantics are deterministic; repeated start/stop and reinitialization are covered.
- No render-time allocation, blocking I/O or mutex acquisition.
- Control/render concurrency and queue producer constraints are documented and race-tested.
- Caller-owned PCM/source lifetime and all work-buffer sizes/alignment are explicit.
- Host regression, ASan/UBSan and AArch64 cross-build pass.

Until these gates pass, the complete SDK remains single-instance even though FX is context-capable. This audit does not authorize changes to the FM1 or Boy product repositories.
