# Engine State Ownership Audit

**Status:** implementation audit updated 2026-12-13  
**Audited revision:** SDK main after playback state PRs #41–#50  
**Scope:** playback/transport in `src/engine/brk.c` and FX in `src/engine/brk_fx.c`.

## Executive finding

The FX subsystem has an opaque caller-owned context. Playback/transport still has one file-static engine instance. Therefore the complete instrument SDK is **not multi-instance**.

PRs #41 and #43–#50 create useful private ownership boundaries inside playback, but those owners are still static instances. They do not provide caller-owned playback state, independent engines, or thread-safe concurrent control.

The remaining migration must preserve the main-thread control / audio-render handoff, queue semantics, musical timing, external sample ownership and legacy status/API behaviour.

## Playback state ownership

The following groups are present in `brk.c`. “Grouped” means a private struct exists; it does not mean the state is caller-owned.

| Ownership group | Representative state | Current boundary |
|---|---|---|
| Control mailboxes | tempo, pitch, swing, play/reset, generator, pad/key/slice settings, gate/snap/grain, split/phrase, random/glitch, scratch/jog, half-mode, overlay and layer controls | Still file-static control globals. Must retain publication semantics and distinguish control-written mailboxes from render-owned state. |
| Musical scheduler | pattern, step/bar counters, next-step timing, MIDI sync rate, tape/gate envelopes | Mostly file-static render-owned state; DOUBLE timing is grouped in `brk_double_state_t`, and split/phrase position is grouped in `brk_split_state_t`. |
| Key/chromatic and clock/event queues | key and chromatic queues/indices, MIDI clock phase/offsets, step and role event snapshots, block sample and total-step counters | **Grouped in private `brk_event_state_t` (PR #41).** Still one static owner; legacy singleton API and queue producer assumptions remain. |
| Break voices and key lanes | primary/layer voices, active voice indices, key lanes and their windows | Still file-static playback state. Contains pointers between lanes and voice arrays that must remain within one engine context. |
| Repeat/ratchet/gate-cycle | roll, ratchet and gate-cycle counters/timing/slice/pitch state | **Grouped in private `brk_repeat_state_t` (PR #45).** Still one static owner. Legacy status fields remain separately mapped and must not be renamed. |
| Layer playback | loop/shot sources, ADPCM checkpoints and decoders, loop and shot voices, instruments, queues, gains and render scratch | **Grouped in private `brk_layer_state_t` (PR #44).** Source PCM remains caller-owned; decoder/voice state is still static through the owner. |
| Break handoff and sample guards | CUT requests/completion, guard publications/snapshots, window and rebase state | **Grouped in private `brk_handoff_state_t` (PR #43).** Publication order and render snapshot timing are part of the contract. |
| DOUBLE timing | arm/active flags, virtual step, remaining hits and hit timing | **Grouped in private `brk_double_state_t` (PR #47).** Still one static owner. |
| Scratch/tape-stop | jog origin, target/position filters, velocity, gain, record position, speed and mode | **Grouped in private `brk_scratch_state_t` (PR #48).** `p_jog` and `p_cut` remain control mailboxes. |
| Split/phrase | active half and phrase-bar cursor | **Grouped in private `brk_split_state_t` (PR #49).** `p_half` and `p_phrase` remain control mailboxes. |
| RANDOM | last-roll marker, grid/selected slices, pitch, previous slice and twist | **Grouped in private `brk_random_state_t` (PR #50).** `p_rnd` remains a control mailbox. |
| Remaining modifiers | half-speed latch, GLITCH/chromatic state, role/drum-lane state, tape/gate envelopes and other scheduler state | Still file-static; must be inventoried by writer/thread and reset semantics before moving. |
| Status and lifecycle | playback status, layer status, render count, role misses, playing transition | Still file-static. Needs per-context status snapshots and a defined consistency model. |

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

These are staging boundaries only. Each owner is still a single static instance in `brk.c`.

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

1. Finish the ownership inventory for every remaining mutable playback global, including all readers/writers and whether it is control-thread, render-thread or shared. The newly grouped owners are still file-static and do not complete this inventory.
2. Establish deterministic playback fixtures and baseline audio/status behaviour for transport, tempo/pitch, keys, rolls/ratchets, split, glitch, chromatic, layer loops/shots and handover.
3. Introduce a private playback-context aggregate. Keep it internal and pass it explicitly through helper call chains. Avoid a global active-context pointer.
4. Move cohesive groups incrementally, preserving pointer relationships and public status mappings. Prefer small mechanical changes with an explicit diff audit of public structs and status fields.
5. Add caller-owned size/alignment/init/reset semantics and define external sample ownership. Keep render allocation-free.
6. Retain existing `brk_*` functions as wrappers over one default playback context.
7. Integrate one FX context per playback context in a documented adapter boundary. Do not imply that FX context creation alone makes the instrument multi-instance.
8. Add alternating two-playback-context tests and long-run interleaving coverage, then extend sanitizers and AArch64 builds.

## Acceptance gates

- Legacy single-instance playback output and public status remain unchanged within a documented comparison tolerance.
- Two independent playback contexts can be initialized, controlled and rendered in alternating order without state bleed.
- Reset and partial-init semantics are deterministic; repeated start/stop and reinitialization are covered.
- No render-time allocation, blocking I/O or mutex acquisition.
- Control/render concurrency and queue producer constraints are documented and race-tested.
- Caller-owned PCM/source lifetime and all work-buffer sizes/alignment are explicit.
- Host regression, ASan/UBSan and AArch64 cross-build pass.

Until these gates pass, the complete SDK remains single-instance even though FX is context-capable. This audit does not authorize changes to the FM-1 or Boy product repositories.
