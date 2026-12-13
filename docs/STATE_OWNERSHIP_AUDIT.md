# Engine State Ownership Audit

**Status:** implementation audit updated 2026-12-13  
**Audited revision:** SDK main after paired playback/FX and layer-isolation regressions PRs #98, #102 and #105  
**Scope:** playback/transport in `src/engine/brk.c` and FX in `src/engine/brk_fx.c`.

## Executive finding

Playback now exposes a public opaque, caller-owned `brk_engine_context_t` API: callers query size/alignment, provide storage, initialize/reset a context, render it, and use context-specific control/event/layer entry points. The legacy `brk_*` API remains a compatibility facade over `default_context`. The FX subsystem separately exposes its own caller-owned context API.

The SDK therefore has **independent playback contexts**, with a two-context interleaving regression. That is not the same as a fully integrated multi-instance instrument: each playback context still needs its own FX context, send/output buffers and adapter-owned sample lifetimes. Full combined playback+FX isolation and target-device acceptance remain integration gates.

The remaining work is now integration and coverage rather than introducing the first context API: preserve the main-thread control/audio-render handoff, queue semantics, musical timing, external sample ownership and legacy status/API behaviour. PRs #52, #54, #55, #57, #59, #61, #63 and #65 establish private state owners; PR #67 aggregates them. PRs #69–#85 propagate context through rendering and initialization; PR #88 adds context-aware controls; PR #90 adds context-aware layer controls; PR #93 adds context-aware event/MIDI sync APIs; PR #96 closes a remaining Slice Map role-hit singleton leak and exposes role/drum controls per context.

## Playback state ownership

The following groups are present in `brk.c`. “Grouped” means a private struct exists; it does not mean the state is caller-owned.

| Ownership group | Representative state | Current boundary |
|---|---|---|
| Control mailboxes | tempo, pitch, swing, play/reset, generator, pad/key/slice settings, gate/snap/grain, split/phrase, random/glitch, scratch/jog and half-mode controls; pattern storage | **Grouped in private `brk_control_state_t` (PR #65).** Stored per playback context; volatile qualifications, defaults and packed single-word key/slice settings are preserved. Overlay/layer and role/drum control mailboxes remain in their related owners. |
| Musical scheduler | pattern step/last-slice cursors, bar count, held-slice mask, reset observation, pad mask, PRNG, next-step timing, MIDI sync rate and gate envelope | **Grouped in private `brk_scheduler_state_t` (PR #61)** for scheduler cursors/counters/pad mask/PRNG; next-step timing, MIDI sync correction, gate envelope and step phase are in `brk_timing_state_t` (PR #54). PR #77 passes the context through scheduler decisions and DOUBLE/GLITCH/role helpers; PR #79 does so for RANDOM roll selection and pad transitions. Tape-stop and half-speed latch are in `brk_modifier_state_t` (PR #63). |
| Key/chromatic and clock/event queues | key and chromatic queues/indices, MIDI clock phase/offsets, step and role event snapshots, block sample and total-step counters | **Grouped in private `brk_event_state_t` (PR #41).** Event readers and MIDI sync have context-specific APIs (PR #93); the legacy API reads the default context. Queue producer assumptions remain. |
| Break voices and key lanes | primary/layer voices, active voice indices, key lanes and their windows | **Grouped in private `brk_voice_state_t` (PR #57).** PR #74 propagates the supplied context through key settings, lane start/release, chromatic start and lane selection; PR #76 fixes the final fallback to return lanes from that context. The legacy render facade supplies `default_context`; `brk_engine_context_render()` renders the caller-supplied context. |
| Repeat/ratchet/gate-cycle | roll, ratchet and gate-cycle counters/timing/slice/pitch state | **Grouped in private `brk_repeat_state_t` (PR #45).** Still one static owner. Legacy status fields remain separately mapped and must not be renamed. |
| Layer playback | loop/shot sources, ADPCM checkpoints and decoders, loop and shot voices, instruments, queues, gains and render scratch | **Grouped in private `brk_layer_state_t` (PR #44).** PR #83 passes context through internal loop-window/bar, shot-start, block/step, sample and status helpers. PR #90 exposes context-specific layer source/config/queue/gain/stop/clear/status/output functions; legacy wrappers still target `default_context`. Layer ADPCM remains caller-owned. |
| Break handoff and sample guards | CUT requests/completion, guard publications/snapshots, window and rebase state | **Grouped in private `brk_handoff_state_t` (PR #43).** Publication order and render snapshot timing are part of the contract. |
| DOUBLE timing | arm/active flags, virtual step, remaining hits and hit timing | **Grouped in private `brk_double_state_t` (PR #47).** Still one static owner. |
| Scratch/tape-stop | jog origin, target/position filters, velocity, gain, record position, speed and mode | **Grouped in private `brk_scratch_state_t` (PR #48).** `p_jog` and `p_cut` remain control mailboxes. |
| Split/phrase | active half and phrase-bar cursor | **Grouped in private `brk_split_state_t` (PR #49).** `p_half` and `p_phrase` remain control mailboxes. |
| RANDOM | last-roll marker, grid/selected slices, pitch, previous slice and twist | **Grouped in private `brk_random_state_t` (PR #50).** `p_rnd` remains a control mailbox. |
| GLITCH/chromatic | stutter/bend/crush mode, age/length/repeat timing, held sample/position, slice, crush counter and chromatic-key runtime | **Grouped in private `brk_glitch_state_t` (PR #52).** `p_glt` remains the control mailbox; chromatic event queue ownership remains in `brk_event_state_t`. |
| Transport timing | next-step countdown, MIDI PLL correction, gate envelope, step-age phase and prior-playing transition | **Grouped in private `brk_timing_state_t` (PR #54).** Still one static owner; `brk_status_t` fields remain mapped separately. |
| Role/drum playback | Slice Map assignments, drum-lane settings, role-hit request/consumed counters and role-miss state | **Grouped in private `brk_role_state_t` (PR #55).** PR #96 exposes context-specific role assignment, drum-lane and role-hit APIs; role-hit rendering and event recording now use the supplied context. Volatile qualifiers and request/seen semantics are preserved; stateless role analysis remains in `sample_tools`. |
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
- **PR #67 — `brk_engine_context_t`:** aggregates lifecycle, control, scheduler, modifier, timing, repeat, DOUBLE, scratch, RANDOM, GLITCH, voice, split, event, layer, handoff and role owners. It backs both the legacy static `default_context` and caller-owned contexts.

These ownership groups are embedded in each caller-owned `brk_engine_context_t`. The legacy API retains one static `default_context`; public context calls operate on caller-provided instances.

## Public playback context API and propagation audit

### Public API

`include/choppah/engine/brk_context.h` exposes:

- Opaque `brk_engine_context_t` storage with `brk_engine_context_size()` and `brk_engine_context_alignment()`.
- Caller-owned construction via `brk_engine_context_init(memory, bytes)`, which rejects undersized or misaligned storage and performs no heap allocation.
- `brk_engine_context_reset()`, which resets runtime while the render is stopped; it does not free caller-owned PCM or layer sources.
- `brk_engine_context_render()`, an allocation-free, non-blocking render entry point.
- Context-specific controls for break lifecycle, transport, tempo/pitch, pads, keys, pattern, random/glitch, layer sources/configuration/queues/gains, event readers and MIDI sync.
- Legacy `brk_*` functions remain wrappers over the static default instance.

The context contains self-referential lane pointers. Initialization copies a valid template and explicitly rebinds those pointers to the new context's own voice arrays and current indices. Reset preserves the same instance's pointer topology.

### Explicit propagation completed

- PR #69 — voice sample path: Hermite/grain sampling, voice rendering, scratch rendering and read-span helpers accept the supplied context.
- PR #70 — timing/key snap path: step-length calculation and key snap/press helpers accept the supplied context.
- PR #71 — trigger path: slice-effect lookup/setup, voice-start helpers, role-event recording and trigger accept the supplied context.
- PR #74 and #76 — key lanes: key settings, lane refresh/start/release, chromatic start and lane selection use the supplied context; the legacy lane-pointer fallback was removed.
- PR #77 — scheduler/events: scheduler step, split folding, roll ownership, GLITCH/DOUBLE, role/drum trigger and related helpers use the supplied context.
- PR #79 — RANDOM/pads: RANDOM roll selection and pad transitions use the supplied context.
- PR #83 — layer render: layer window/bar, shot allocation, block/step scheduling, sample render and status helpers use the supplied context.
- PR #85 — render entry: `brk_render_ctx(ctx, ...)` owns the render body; public `brk_render()` remains the default-instance wrapper.
- PR #87 — initialization: `brk_init_ctx(ctx)` and pattern defaults use a supplied context; public `brk_init()` remains the default-instance wrapper.
- PR #88 — core controls: private context-aware implementations cover configuration, break lifecycle, transport, pattern and status functions.
- PR #90 — layer controls: context-specific source registration, loop/shot configuration, note/hit queues, instruments, voice counts, gains, stop/clear/status and output routing are exposed in `brk_context.h`.
- PR #93 — events and sync: key/pad/chromatic event producers, randomize, MIDI clock sync and clock/step/role event readers have context-aware implementations and public context-specific entry points.
- PR #96 — Slice Map controls: role assignments, drum-lane masks and role-hit requests now have context-specific entry points. The audit found and fixed a hidden leak in `chop_hit()`, which had sent role events and voice starts to `default_context` even when rendering another context.

### Evidence and remaining integration gates

- `tests/engine/test_contexts.c` initializes two independently aligned caller-owned contexts, rejects undersized/misaligned storage, renders each in isolation, then interleaves their render blocks and compares output against isolated references.
- The same test checks context-specific timing, reset/rebinding, and role-hit event isolation between two contexts.
- PR #98 extends this to two playback contexts paired with two independent FX contexts. Each playback instance routes its own echo/reverb sends into its matching FX context; isolated and alternating interleaved stereo outputs match sample-for-sample.
- PRs #102 and #105 extend the layer test to separate loop and one-shot ADPCM sources, per-context shot queues and separate overlay/shot output buffers. The isolated outputs match alternating interleaved renders.
- PRs #96, #98, #102 and #105 established the playback/layer and paired playback+FX baselines. PRs #108, #109 and #112 added independent DUB delay pools, external pad-state pools, audible chain-DUB tail isolation and sample-for-sample interleaved tail equivalence. PR #114 added routed fill/loop/shot source isolation. All current host regression, ASan/UBSan and AArch64 static-library checks pass.
- Current two-context coverage includes: role-event isolation; playback/FX pairing with per-instance echo/reverb sends; layer loop and one-shot sources; independent pad-state and DUB work buffers; audible DUB tails; independent DRIVE/CRUNCH pad audio; and fill/loop/shot route pointers at distinct chain positions.
- Remaining combined-path coverage: multi-loop voice contention/groups, shot choke/CUT/ADSR combinations under interleaving, every pad target/send/routing combination and simultaneous pad-voice combinations, long-duration interleaving and physical device integration.
- Break PCM and layer ADPCM remain caller-owned. They must outlive the final render/handoff that can read them; reset does not free or retain ownership of them.
- The control API retains a single-producer/main-loop contract. Do not call control producers concurrently from UI and MIDI threads without adapter serialization. `volatile` is not a C memory-model synchronization primitive.
- Physical FM-1 acceptance and integration into the product adapter remain separate from this portable SDK proof.

The FX source still has a static default compatibility context plus context-parameterized internals. Its other static declarations are helpers or function pointers, not extra mutable global DSP instances.

## Design constraints

1. **Do not mechanically wrap globals.** Control mailboxes and render-owned state have different writers and timing requirements. Preserve the existing control/render handoff.
2. **No allocation in render.** Context initialization may prepare storage, but the render callback must remain bounded and allocation-free.
3. **Keep immutable tables shared.** Do not duplicate constant lookup tables per context.
4. **Keep PCM ownership external.** Context reset/destruction must not free caller-owned break or layer PCM. Document the final-use point before buffers can be released.
5. **Make queues explicit.** The key-event queue currently assumes a single producer. Multiple UI/MIDI producers must be serialized by the adapter or the queue design must change deliberately.
6. **Do not treat volatile as synchronization.** It does not provide a portable C memory-model guarantee. Define the concurrency contract and use target-appropriate publication primitives.
7. **Preserve the legacy facade.** Existing FM-1-facing calls should continue to address one default context until a separately reviewed migration changes that contract.
8. **Keep every mutable access context-explicit.** Do not reintroduce hidden `default_context` reads inside helpers reachable from caller-owned context APIs; compatibility wrappers alone should select the default instance.

## Playback context migration sequence

1. **Completed:** group and aggregate mutable playback state (PRs #41–#67).
2. **Completed:** propagate the supplied context through voice, timing, trigger, key/lane, scheduler, pad, RANDOM, layer render, initialization and control paths (PRs #69–#90).
3. **Completed:** expose the opaque caller-owned playback context API, including size/alignment/init/reset/render and context-specific controls.
4. **Completed:** propagate event/MIDI sync and role/drum controls (PRs #93 and #96); preserve legacy wrappers over `default_context`.
5. **Completed:** extend two-context regression through layer loop/shot sources, FX source routing, external pad/DUB buffers and audible DUB tails.
6. **Completed at the SDK boundary:** document and test one FX context paired with each playback context, with unique send buffers and independently bound FX work buffers. Product adapter integration remains separate.
7. **In progress:** validate long-run interleaving, exhaustive pad routing, queue publication and control/render concurrency assumptions; keep rendering allocation-free.
8. Run physical FM-1 acceptance and preserve the product repository boundary; SDK capability does not imply FM-1 firmware integration is complete.

## Acceptance gates

- Legacy single-instance playback output and public status remain unchanged within a documented comparison tolerance.
- Two independent playback contexts can be initialized, controlled and rendered in alternating order without state bleed.
- Two playback contexts paired with separate FX contexts preserve isolated stereo output when blocks are interleaved. Independent source routes, layer sources, pad-state pools and DUB delay buffers have targeted isolation coverage.
- Reset and fresh initialization semantics are deterministic; reset/rebinding and nonzero caller-memory initialization are covered.
- No render-time allocation, blocking I/O or mutex acquisition.
- Control/render concurrency and queue producer constraints are documented and race-tested.
- Caller-owned PCM/source lifetime and all work-buffer sizes/alignment are explicit.
- Host regression, ASan/UBSan and AArch64 cross-build pass.

The SDK now supports independent caller-owned playback and FX contexts with paired render tests and targeted external-buffer/source-route isolation. Exhaustive combined FX routing, long-duration/concurrency validation and physical FM-1 integration remain open. This audit does not authorize changes to the FM-1 or Boy product repositories.
