# Engine State Ownership Audit

**Status:** implementation audit updated 2026-12-13  
**Audited revision:** SDK main after playback state PRs #41–#83  
**Scope:** playback/transport in `src/engine/brk.c` and FX in `src/engine/brk_fx.c`.

## Executive finding

The FX subsystem has an opaque caller-owned context. Playback/transport now has one private `brk_engine_context_t` aggregate, but it is still instantiated once as `default_context` and helper functions still access it globally. Therefore the complete instrument SDK is **not multi-instance**.

PRs #41 and #43–#71 create useful private ownership boundaries inside playback. PR #67 consolidates them into one aggregate, but that aggregate remains a static default instance. They do not yet provide caller-owned playback state, independent engines, or thread-safe concurrent control.

The remaining migration must preserve the main-thread control / audio-render handoff, queue semantics, musical timing, external sample ownership and legacy status/API behaviour. PRs #52, #54, #55, #57, #59, #61, #63 and #65 add private GLITCH, timing, role, voice-graph, lifecycle, scheduler, modifier and control-plane owners. PR #67 aggregates them into `default_context`; PRs #69–#71, #74, #77, #79 and #83 pass it through voice rendering, timing, trigger, key/lane, scheduler, RANDOM, pad transitions and internal layer rendering. PR #76 removes the remaining legacy lane-pointer fallback.

## Playback state ownership

The following groups are present in `brk.c`. “Grouped” means a private struct exists; it does not mean the state is caller-owned.

| Ownership group | Representative state | Current boundary |
|---|---|---|
| Control mailboxes | tempo, pitch, swing, play/reset, generator, pad/key/slice settings, gate/snap/grain, split/phrase, random/glitch, scratch/jog and half-mode controls; pattern storage | **Grouped in private `brk_control_state_t` (PR #65).** Volatile qualifications, defaults and packed single-word key/slice settings are preserved; still one static control owner. Overlay/layer and role/drum control mailboxes remain in their related owners. |
| Musical scheduler | pattern step/last-slice cursors, bar count, held-slice mask, reset observation, pad mask, PRNG, next-step timing, MIDI sync rate and gate envelope | **Grouped in private `brk_scheduler_state_t` (PR #61)** for scheduler cursors/counters/pad mask/PRNG; next-step timing, MIDI sync correction, gate envelope and step phase are in `brk_timing_state_t` (PR #54). PR #77 passes the context through scheduler decisions and DOUBLE/GLITCH/role helpers; PR #79 does so for RANDOM roll selection and pad transitions. Tape-stop and half-speed latch are in `brk_modifier_state_t` (PR #63). |
| Key/chromatic and clock/event queues | key and chromatic queues/indices, MIDI clock phase/offsets, step and role event snapshots, block sample and total-step counters | **Grouped in private `brk_event_state_t` (PR #41).** Still one static owner; legacy singleton API and queue producer assumptions remain. |
| Break voices and key lanes | primary/layer voices, active voice indices, key lanes and their windows | **Grouped in private `brk_voice_state_t` (PR #57).** PR #74 propagates the supplied context through key settings, lane start/release, chromatic start and lane selection; PR #76 fixes the final fallback to return lanes from that context. The render facade still supplies `default_context`. |
| Repeat/ratchet/gate-cycle | roll, ratchet and gate-cycle counters/timing/slice/pitch state | **Grouped in private `brk_repeat_state_t` (PR #45).** Still one static owner. Legacy status fields remain separately mapped and must not be renamed. |
| Layer playback | loop/shot sources, ADPCM checkpoints and decoders, loop and shot voices, instruments, queues, gains and render scratch | **Grouped in private `brk_layer_state_t` (PR #44).** PR #83 passes context through internal loop-window/bar, shot-start, block/step, sample and status helpers. PR #90 adds context-aware internal variants for the public `brk_ly_*`, overlay and output controls. Their public signatures remain compatibility wrappers over `default_context`; source PCM remains caller-owned. |
| Break handoff and sample guards | CUT requests/completion, guard publications/snapshots, window and rebase state | **Grouped in private `brk_handoff_state_t` (PR #43).** Publication order and render snapshot timing are part of the contract. |
| DOUBLE timing | arm/active flags, virtual step, remaining hits and hit timing | **Grouped in private `brk_double_state_t` (PR #47).** Still one static owner. |
| Scratch/tape-stop | jog origin, target/position filters, velocity, gain, record position, speed and mode | **Grouped in private `brk_scratch_state_t` (PR #48).** `p_jog` and `p_cut` remain control mailboxes. |
| Split/phrase | active half and phrase-bar cursor | **Grouped in private `brk_split_state_t` (PR #49).** `p_half` and `p_phrase` remain control mailboxes. |
| RANDOM | last-roll marker, grid/selected slices, pitch, previous slice and twist | **Grouped in private `brk_random_state_t` (PR #50).** `p_rnd` remains a control mailbox. |
| GLITCH/chromatic | stutter/bend/crush mode, age/length/repeat timing, held sample/position, slice, crush counter and chromatic-key runtime | **Grouped in private `brk_glitch_state_t` (PR #52).** `p_glt` remains the control mailbox; chromatic event queue ownership remains in `brk_event_state_t`. |
| Transport timing | next-step countdown, MIDI PLL correction, gate envelope, step-age phase and prior-playing transition | **Grouped in private `brk_timing_state_t` (PR #54).** Still one static owner; `brk_status_t` fields remain mapped separately. |
| Role/drum playback | Slice Map assignments, drum-lane settings, role-hit request/consumed counters and role-miss state | **Grouped in private `brk_role_state_t` (PR #55).** Volatile qualifiers and request/seen semantics are preserved; stateless role analysis remains in `sample_tools`. |
| Modifier runtime | tape-stop speed and HALF's latched DOUBLE mode | **Grouped in private `brk_modifier_state_t` (PR #63).** Stop/restart ramps and latch-at-pad-down behaviour are preserved; still one static owner. |

| Break lifecycle | current/pending break pointers, mute/change-break mailboxes and fade state, overlay enable, render count, playback/layer status snapshots | **Grouped in private `brk_lifecycle_state_t` (PR #59).** Control mailboxes retain their volatile qualifiers; status copy-out APIs are unchanged. Still one static owner. |



Immutable lookup tables and constants (for example roll/gate divisions and key slice maps) can remain shared read-only data. Stateless math, ADPCM and slice-role analysis helpers should continue to operate on explicit arguments and caller-owned memory.

## Implemented ownership boundaries

### FX context

The FX subsystem stores its mutable graph and DSP state inside an opaque `brk_fx_context_t`. The context owns:

- control mailbox and tempo/wet state;
- slot configuration and per-slot DSP state, modulation, RNG and meters;
- pad state, gates, peaks and pending hit data;
- master limiter and DJ filter state;
- overload/load-shed state;
- reverb delay/history memory;
- DUB descriptors and per-instance parameters;
- source/layer pointers and routing state.

The per-call render view is non-owning. Reverb memory is embedded in the context. DUB delay memory and external pad-slot state are caller-provided and must be unique per context. Source/layer PCM remains caller-owned.

Public entry points include `brk_fx_context_size()`, `brk_fx_context_init()` and the `brk_fx_*_ctx` family. Existing `brk_fx_*` calls remain compatibility wrappers over the default static FX context. No global active-context pointer is used.

### Playback state owners

- **PR #41 — `brk_event_state_t`:** key/chromatic event queues and indices, MIDI clock offsets/phase, step and role event snapshots, block sample index and total-step counter. Initial values and reset/publication behaviour are preserved.
- **PR #43 — `brk_handoff_state_t`:** CUT handoff request/active destination and completion state; guard and window publications/snapshots; sample-window rebase pointers. Publication order, render snapshot timing and legacy APIs are preserved.
- **PR #44 — `brk_layer_state_t`:** layer sources, ADPCM checkpoints, loop/shot configurations and runtime voices, decoder pools, instruments, pending shots, MIDI shot queue, gains and render scratch. Initial voice configuration, gains and voice-map defaults are preserved.
- **PR #45 — `brk_repeat_state_t`:** beat-repeat, ratchet and gate-cycle runtime state. Legacy public status fields remain unchanged; internal ownership is not exposed in public status structs.
- **PR #47 — `brk_double_state_t`:** DOUBLE arm/active state, virtual step, remaining-hit count and hit timing.
- **PR #48 — `brk_scratch_state_t`:** scratch/tape-stop render state. Jog and cut control mailboxes remain outside the owner; public `brk_status_t` fields are unchanged.
- **PR #49 — `brk_split_state_t`:** active split half and phrase-bar cursor. Split/phrase control mailboxes remain outside the owner.
- **PR #50 — `brk_random_state_t`:** RANDOM's runtime selection/twist state. The RANDOM configuration mailbox remains outside the owner.
- **PR #52 — `brk_glitch_state_t`:** GLITCH stutter/bend/crush runtime and chromatic-key owner state. The `p_glt` control mailbox remains outside; chromatic event queue ownership remains in `brk_event_state_t`.
- **PR #54 — `brk_timing_state_t`:** next-step countdown, MIDI PLL correction, gate envelope, step-age phase and prior-playing transition. Public `brk_status_t` fields remain separately mapped.
- **PR #55 — `brk_role_state_t`:** Slice Map role assignments, drum-lane mailboxes, requested/consumed role-hit counters and role-miss state. Stateless analysis remains in `sample_tools`.
- **PR #57 — `brk_voice_state_t`:** primary/layer voices, active voice indices, both key lanes and their internal pointers to the arrays/indices, plus echo/reverb send buffers. The pointer graph and legacy lane defaults are preserved.
- **PR #59 — `brk_lifecycle_state_t`:** current/pending break pointers, mute/change-lead mailboxes and fade state, playback/layer status snapshots, overlay enable and render counter. Public status copy-out APIs and mailbox volatility are preserved.
- **PR #61 — `brk_scheduler_state_t`:** pattern step/last-slice cursors, bar count, held-slice mask, reset observation, current pad mask and PRNG. The grain-local increment remains local; public status step/bar mappings and random-state `last_slice` remain separate.
- **PR #63 — `brk_modifier_state_t`:** tape-stop speed and HALF's latched DOUBLE mode. The `ly_sample` call keeps tape speed as an explicit per-call input; public `brk_status_t.tape` remains a copy-out field.
- **PR #65 — `brk_control_state_t`:** UI/control-thread mailboxes for tempo, pitch, swing, playing/reset/pads, generator, padset, pattern, key/slice settings, scratch/jog/cut, HALF controls, RANDOM/GLITCH config and split/phrase settings. Existing volatility and defaults are preserved.
- **PR #67 — `brk_engine_context_t`:** aggregates lifecycle, control, scheduler, modifier, timing, repeat, DOUBLE, scratch, RANDOM, GLITCH, voice, split, event, layer, handoff and role owners into one private `default_context`. The legacy `brk_*` API remains a facade over this static instance; no context parameter is propagated yet.

These are staging boundaries only. Each owner is still a single static instance in `brk.c`.

## Post-PR #71 context-propagation findings

### Explicit propagation completed

- **PR #69 — voice sample path:** `hermite`, `grain_at`, `voice_tick`, `scr_tick`, `read_span_of` and `read_span` accept `brk_engine_context_t *`. Guard/window snapshots, grain settings, scratch state, voice arrays and read-span inputs are read from that context. The legacy `brk_render()` passes `&default_context`.
- **PR #70 — step timing:** `step_len` and the key snap/press and scheduler helper path accept an explicit context. Public step-length and sync entry points remain default-context wrappers.
- **PR #71 — trigger path:** slice-effect lookup/setup, voice-start helpers, role-event recording and `trigger` accept an explicit context. Existing callers pass `&default_context`.

These changes are real parameter propagation, not caller-owned instances. `brk_render()` still selects `default_context`, and the remaining key-lane, layer, scheduler and control helper graph still contains direct default-instance dependencies.

A source-level declaration pass over `brk.c` confirms the next work is not another arbitrary state struct. The remaining high-risk boundaries are:

1. **Transport and scheduler:** PR #61 groups `step`, the playback `last_slice`, `bar`, `held_mask`, `reset_seen`, `pads_now` and `rng` into `brk_scheduler_state_t`. PR #54 groups next-step countdown, PLL correction, gate envelope, step-age phase and prior-playing transition. PR #63 groups tape-stop speed and the HALF latch into `brk_modifier_state_t`. PR #70 has begun passing context through step timing and snap/press helpers. Remaining scheduler callbacks still need explicit context.
2. **Voice graph:** PR #57 groups primary/layer voices, active indices, key lanes and their internal voice/index pointers, plus echo/reverb send buffers into `brk_voice_state_t`. PRs #69 and #71 pass context through voice sampling, scratch rendering, slice-effect setup and the trigger path. The public render entry point and most lane-management helpers still select the default instance.
3. **Role/drum playback:** PR #55 groups Slice Map assignments, drum-lane mailboxes, requested/consumed role-hit counters and role-miss state into `brk_role_state_t`. PR #71 makes role-event recording context-aware; stateless Slice Map analysis remains in `sample_tools`.
4. **Break lifecycle and status:** PR #59 groups current/pending break pointers, mute/change-lead mailboxes and fade state, overlay enable, status snapshots and render count into `brk_lifecycle_state_t`. The sample lifetime and last-render handoff contract remain critical to a future caller-owned context.
5. **Control plane:** PR #65 groups the UI/control-thread mailboxes and pattern/settings storage into `brk_control_state_t`. Overlay/layer and role/drum control mailboxes remain in their respective owners. The producer assumptions, publication ordering and queue contract still need to be formalized before context propagation.

The FX source has one default static compatibility context (`fx_engine`) plus context-parameterized internals. Its other `static` declarations are helper functions or function pointers, not additional mutable global DSP instances. Playback remains the larger singleton boundary.

## Design constraints

1. **Do not mechanically wrap globals.** Control mailboxes and render-owned state have different writers and timing requirements. Preserve the existing control/render handoff.
2. **No allocation in render.** Context initialization may prepare storage, but the render callback must remain bounded and allocation-free.
3. **Keep immutable tables shared.** Do not duplicate constant lookup tables per context.
4. **Keep PCM ownership external.** Context reset/destruction must not free caller-owned break or layer PCM. Document the final-use point before buffers can be released.
5. **Make queues explicit.** The key-event queue currently assumes a single producer. Multiple UI/MIDI producers must be serialized by the adapter or the queue design must change deliberately.
6. **Do not treat volatile as synchronization.** It does not provide a portable C memory-model guarantee. Define the concurrency contract and use target-appropriate publication primitives.
7. **Preserve the legacy facade.** Existing FM-1-facing calls should continue to address one default context until a separately reviewed migration changes that contract.
8. **Do not confuse state grouping with context support.** A struct containing globals is not independently instantiable while helpers still access hidden file-static state.

## Playback context migration sequence

1. **Completed:** inventory and group the mutable state owners (PRs #41–#65), then aggregate them into private `brk_engine_context_t` (PR #67). Explicit propagation has begun with PRs #69–#71. Remaining work is to eliminate direct `default_context` reads from all render and helper paths.
2. Establish deterministic playback fixtures and baseline audio/status behaviour for transport, tempo/pitch, keys, rolls/ratchets, split, glitch, chromatic, layer loops/shots and handover.
3. **Completed staging step — PR #67:** introduce a private playback-context aggregate.
4. **In progress — PRs #69–#71:** pass `brk_engine_context_t *ctx` explicitly through voice sampling, timing and trigger helpers. Continue through key/lane, scheduler, layer and lifecycle paths. Do not use a global active-context pointer.
5. Move cohesive groups incrementally, preserving pointer relationships and public status mappings. Prefer small mechanical changes with an explicit diff audit of public structs and status fields.
6. Add caller-owned size/alignment/init/reset semantics and define external sample ownership. Keep render allocation-free.
7. Retain existing `brk_*` functions as wrappers over one default playback context.
8. Integrate one FX context per playback context in a documented adapter boundary. Do not imply that FX context creation alone makes the instrument multi-instance.
9. Add alternating two-playback-context tests and long-run interleaving coverage, then extend sanitizers and AArch64 builds.

## Acceptance gates

- Legacy single-instance playback output and public status remain unchanged within a documented comparison tolerance.
- Two independent playback contexts can be initialized, controlled and rendered in alternating order without state bleed.
- Reset and partial-init semantics are deterministic; repeated start/stop and reinitialization are covered.
- No render-time allocation, blocking I/O or mutex acquisition.
- Control/render concurrency and queue producer constraints are documented and race-tested.
- Caller-owned PCM/source lifetime and all work-buffer sizes/alignment are explicit.
- Host regression, ASan/UBSan and AArch64 cross-build pass.

Until these gates pass, the complete SDK remains single-instance even though FX is context-capable. This audit does not authorize changes to the FM-1 or Boy product repositories.
