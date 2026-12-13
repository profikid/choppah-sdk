# Engine State Ownership Audit

**Status:** implementation audit updated 2026-12-13  
**Audited revision:** `main` after SDK documentation PR #1  
**Scope:** `src/engine/brk.c` and `src/engine/brk_fx.c`; supporting DSP files reviewed for translation-unit state.

This document records remaining whole-engine ownership work after the FX context implementation. The FX subsystem now has an opaque caller-owned context API; playback/transport in brk.c remains process-global.

## Executive finding

The current SDK is not multi-instance because its mutable engine state is held in translation-unit static storage. The largest ownership domains are:

1. **Playback/transport and musical scheduling** in `brk.c`: parameter mailboxes, voices, sequencer state, clock/event queues, scratch/roll/glitch state, split state and status.
2. **Layer/sample playback** in `brk.c`: loop and shot sources, ADPCM decoder state, voice pools, pending shot events, output pointers, cut/replace handover and role maps.
3. **FX graph and effect memory** in `brk_fx.c`: saved/extended slots, per-slot DSP state, pads, modulation, reverb memory, DUB delay pool, routing and metering state.

The other source files are comparatively close to stateless helpers: `adpcm.c`, `brk_math.c`, and `brk_split.c` expose operations over caller-provided data and have no persistent file-scope mutable engine state in this audit. This makes them useful early extraction candidates, but their contracts and aliasing assumptions still need tests.

## State inventory

### `brk.c`

| State family | Representative storage | Ownership implication |
|---|---|---|
| Control mailboxes | `p_tempo`, `p_pitch`, `p_swing`, `p_playing`, `p_reset`, `p_gen`, `p_ps`, `p_keys`, `p_slx`, `p_cut`, `p_half`, `p_rnd`, `p_glt` | Must become per-engine command/control state; concurrency semantics must be preserved. |
| Playback voices | `v`, `lv`, lane state, current voice indices, gate/tape/roll/ratchet/double state | Render-owned mutable state; cannot be shared between instances. |
| Scheduling and clock | key/chromatic queues, `clk_*`, `ev_*`, `rev_*`, step/bar counters, phrase/split state | Per-instance timeline; deterministic reset and event ordering required. |
| Performance effects | scratch/jog, half-speed, random, glitch, chromatic state | Per-instance musical performance state. |
| Layer engine | `ly_src`, `ly_ck`, `ly_l`, `ly_ld`, `ly_s`, `sh_src`, `p_sinst`, shot queues and voice indices | Per-instance decoder and playback state; source PCM lifetime remains caller-owned. |
| Layer routing/handover | `ov_out`, `sh_out`, cut request/destination, loop/shot gains, role maps and hit counters | Per-instance routing and handover state; output buffers must be supplied/owned under a documented contract. |
| Status | `status`, `ly_st`, render counters and status snapshots | Per-instance observable state; snapshot consistency must be specified. |
| Immutable tables | names, lookup arrays and constant step tables | Can remain shared read-only file-scope constants. |

### `brk_fx.c` — current implementation

| State family | Representative storage | Ownership implication |
|---|---|---|
| FX parameter mailbox | `p_fx`, `p_bpm`, `p_wet_override`, `p_ext`, `p_pad`, `p_fxx`, `p_mbc`, `p_dub` | Per-instance control state with block-boundary snapshot semantics. |
| FX graph and DSP state | `st_chain`, `st`, `ext_sl`, `pad_sl`, `pad_g`, `pad_pk`, `sc`, limiter and filter state | Per-instance graph and state; reset and reconfiguration must not leak between engines. |
| Reverb | `rv_mem`, `rvp` | Large mutable delay memory must be explicitly allocated and sized. |
| DUB delay | `dub`, `dub_total`, `dub_k` | Caller-provided work memory or explicit allocator; lifecycle and capacity must be validated. |
| Routing and meters | `p_src`, `p_rat`, `p_rdj`, `p_rwet`, `p_rpads`, `p_rout`, `watch`, hit offsets/counters | Per-instance routing and telemetry; no hidden cross-instance state. |
| Immutable tables | preset/name/ratio/division tables | May remain shared read-only constants. |

## FX context implementation status

The former FX control, slot, master, load-shed, reverb, DUB and route state is owned by brk_fx_context_t. brk_fx_context_size() and brk_fx_context_init() provide caller-owned storage; brk_fx_*_ctx functions operate on an explicit context and legacy brk_fx_* functions forward to the default context. A focused three-context isolation test plus host, sanitizer and AArch64 CI are in place. The complete playback engine in brk.c remains global and single-instance.

## Important design constraints

- **Do not mechanically wrap globals in a struct.** The control mailbox and render-owned state have different writers and timing requirements. The refactor must preserve the existing block-boundary snapshot model and must not introduce locks or allocation into the render callback.
- **Do not move immutable tables into each context.** Keep constant tables shared and read-only.
- **No allocation in render.** Context creation/configuration may allocate, or the SDK may expose a size/alignment query plus caller-provided storage. The choice must be explicit and testable.
- **PCM ownership stays external.** Break/sample descriptors and layer source pointers refer to consumer memory. Context destruction must not free caller-owned PCM; docs must state how long each source must remain valid.
- **FX work memory must be explicit.** Reverb and DUB buffers are current hidden state/capacity constraints. Define size, alignment, reset and ownership before exposing a public context API.
- **Threading must be contractual.** Define which control calls may run concurrently with render, whether multiple control writers are supported, and how status is read without data races. Existing `volatile` qualifiers alone are not a portable C memory model or synchronization strategy.
- **Legacy API compatibility matters.** Keep the existing global API as a facade over one default context during migration, where feasible. Do not silently change timing, defaults, buffer ownership or serialized structures.

## Recommended migration sequence

### 0. Lock down behaviour before moving state

- Add deterministic render fixtures from known PCM, break descriptors, control sequences and fixed block sizes.
- Compare output samples and public status at block boundaries; use exact comparison where deterministic, otherwise define a documented tolerance.
- Cover transport start/stop/reset, tempo and pitch changes, slice/key triggering, roll/ratchet, split, layer loop/shot playback, FX chain/pads, reverb and DUB.
- Add repeated init/reset and long-run tests; run under address/undefined-behaviour sanitizers on host.
- Record allocation sizes and maximum context/work-memory requirements.

### 1. Define an internal context boundary

- Introduce a private `engine_context` aggregate, not yet public.
- Move mutable playback state into it in cohesive groups; keep immutable lookup tables at file scope.
- Pass the context explicitly through internal helpers. Avoid a giant public struct and avoid exposing internal layout.
- Keep legacy public functions forwarding to a single default context.
- Keep the render path allocation-free and preserve existing control snapshot points.

### 2. Separate playback and FX ownership

- Establish a clear engine context ↔ FX context relationship.
- Give each context independent FX state and explicit work-memory lifecycle.
- Make reset semantics explicit: transport reset, voice reset, FX reset and full context reset should not be accidentally conflated.
- Add a two-context test that interleaves rendering and control changes and proves there is no state bleed.

### 3. Extend the context boundary to playback/transport

The FX context API is now public. The remaining major work is a separate opaque context for brk.c playback/transport, with caller-owned memory, reset semantics, explicit sample/layer ownership and a documented relationship to the FX context.

### 4. Split independently linkable components

Only after state ownership is explicit should transport/scheduling, playback, FX, sample preparation and codecs become separate link components. Each component needs an independent link test and a documented dependency graph. Until then, `choppah::core` remains the only supported link target.

## Acceptance gates

- Existing single-instance output and behaviour remain unchanged within the agreed deterministic comparison.
- Two contexts can be initialized, controlled, rendered and destroyed independently, in alternating order, with no cross-instance state bleed.
- Render performs no heap allocation, blocking I/O, mutex acquisition or unbounded work.
- Control/render concurrency is documented and validated with race-focused tests; no reliance on `volatile` as synchronization.
- External sample/PCM lifetime and FX work-memory requirements are explicit and covered by tests.
- Context reset/destroy is safe after partial initialization and after repeated start/stop cycles.
- Host sanitizers and AArch64 cross-compilation pass.
- Only after these gates: publish the opaque context API and consider independent CMake components.

## Out of scope for this audit

This document does not claim the complete playback engine is multi-instance or generally thread-safe. FX now has a caller-owned context API; the full engine still has no playback context or independently linkable playback/FX components. It does not authorize changes to FM1 or Boy product repositories. Device adapters, audio backends, filesystem, MIDI, UI and hardware ABI remain outside the portable SDK engine boundary.
