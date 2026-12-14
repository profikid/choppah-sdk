# Engine modularization

Status: in progress
Target: modular playback/FX implementation with caller-owned state. The original compatibility-preserving constraint is superseded by the final context-only architecture; see `FINAL_REFACTOR_PLAN.md`.
Baseline: `main` at the commit from which `refactor/engine-modularization` was created.

## Why

The SDK currently concentrates playback in `src/engine/brk.c` (145,766 bytes) and effects in
`src/engine/brk_fx.c` (90,276 bytes). Both files contain several independent responsibilities:
context/state ownership, transport and scheduling, voice and slice playback, layers, public API
wrappers, FX slot configuration, individual DSP algorithms, routing and metering.

The goal is not to split files mechanically. Each extracted module must have a coherent
responsibility, explicit dependencies, and a clear owner for mutable state.

## Non-negotiable compatibility constraints

- Preserve the public data model and C/C++ ABI for the context API; legacy singleton APIs are removed as part of the final architecture.
- Keep the existing exported CMake targets and aliases:
  `choppah::math`, `choppah::adpcm`, `choppah::sample_tools`, and `choppah::core`.
- Preserve C99 and C++ consumer compatibility.
- Preserve caller-owned playback and FX contexts. No new process-global mutable state,
  singleton active-context pointers, or cross-instance state sharing.
- Preserve the existing control-thread/audio-render-thread contract and lock-free event queues.
- Preserve allocation-free, non-blocking render paths. No heap allocation, locks, I/O, or lazy
  initialization in audio callbacks.
- Preserve PI32V2 placement/size attributes and linker-section constraints. Moving a function
  between translation units must not silently change its section, inlining, or call graph.
- Preserve sample output and deterministic behavior unless a separately reviewed bug fix is
  explicitly identified.
- Do not add a dependency on the archived Choppah Core repository.

## Target source layout

The following is the intended destination. Names are ownership boundaries, not permission to
create empty files or duplicate logic.

```text
src/engine/
  playback/
    brk_context.c       context size/alignment/init/reset and private state lifecycle
    brk_transport.c     tempo, swing, clock phase and transport timing
    brk_scheduler.c     step progression, phrase and scheduled hits
    brk_voice.c         voice allocation, trigger, key lanes and voice lifecycle
    brk_slice.c         sample reads, interpolation, slice/window calculations
    brk_pad.c           performance pad state and pad transitions
    brk_generator.c     pattern defaults, generation and randomization
    brk_modifier.c      glitch, scratch, HALF and playback modifiers
    brk_layer.c         loop/shot/overlay layer playback and status
    brk_events.c        key, chromatic, step, role and clock event queues
    brk_render.c        render orchestration and block processing
    brk_api.c           legacy singleton forwarding layer (removed at finalization)
  fx/
    fx_context.c        FX context lifecycle and defaults
    fx_chain.c          chain/block orchestration and master output
    fx_slot.c           slot state, configuration and lifecycle
    fx_modulation.c     per-slot modulators and trigger tracking
    fx_filter.c         shared filter primitives and filter effect
    fx_delay.c          delay and DUB delay-line processing
    fx_reverb.c         reverb state and processing
    fx_eq.c             EQ processing
    fx_multiband.c      multiband compressor processing
    fx_pad.c            independent FX pad voices
    fx_routing.c        sources, sends, routing and wet paths
    fx_limiter.c        master limiting and overload policy
    fx_api.c            public and legacy FX API forwarding
  internal/
    brk_internal.h      private cross-module declarations
    brk_state.h         playback context/state definitions
    fx_internal.h       private FX cross-module declarations
    fx_state.h          FX context/state definitions
  brk_math.c
  brk_split.c
  adpcm.c
```

## Audited responsibility map

### Playback: current `brk.c`

| Current symbols / region | Destination |
|---|---|
| `brk_context_bind`, `brk_context_defaults`, context size/alignment/init/reset | `playback/brk_context.c` |
| `pcm_at`, `hermite`, `loop_steps`, `slx_of` | `playback/brk_slice.c` or shared internal DSP helpers, based on call graph |
| `voice_fx`, `voice_fx_run`, `voice_start*`, `trigger`, `voice_tick` | `playback/brk_voice.c` |
| `keyset_of`, `key_refresh`, `key_begin`, `key_let_go`, `key_press`, chromatic key helpers | `playback/brk_voice.c` / `playback/brk_events.c`, after dependency analysis |
| `half_of`, `key_snap*` | `playback/brk_voice.c` / `playback/brk_events.c` |
| `fold`, `follow_slice`, `generate` | `playback/brk_generator.c` |
| `chop_hit`, role helpers, `drum_slice`, `dbl_*`, `glt_*`, `rnd_roll` | `playback/brk_pad.c` / `playback/brk_modifier.c` |
| `on_step`, `pads_changed`, `scr_tick` | `playback/brk_scheduler.c` / `playback/brk_pad.c` |
| `brk_ly_*`, `ly_*`, overlay and shot functions | `playback/brk_layer.c` |
| `read_span*`, `brk_render_ctx`, `brk_render` | `playback/brk_render.c` |
| Public `brk_*_ctx` and legacy `brk_*` entry points | `playback/brk_api.c`, with stateful implementation kept in owning modules |

### FX: current `brk_fx.c`

| Current symbols / region | Destination |
|---|---|
| `brk_fxx_defaults`, `fxx_get`, slot defaults and context lifecycle | `fx/fx_context.c` / `fx/fx_slot.c` |
| `rv_*` | `fx/fx_reverb.c` |
| `dl_*`, DUB preset and delay-buffer functions | `fx/fx_delay.c` |
| `svf_*`, `eq_band`, `eq_run` | `fx/fx_filter.c` / `fx/fx_eq.c` |
| `mod_block` | `fx/fx_modulation.c` |
| `slot_block`, `slot_run` | Split by algorithm into DSP modules, retaining a thin slot dispatcher in `fx/fx_slot.c` |
| `brk_fx_set_pad*`, pad buffers and busy state | `fx/fx_pad.c` |
| `brk_fx_sources*`, `brk_fx_route*` | `fx/fx_routing.c` |
| Master output, meter, overload and limiter | `fx/fx_chain.c` / `fx/fx_limiter.c` |
| Public `brk_fx_*_ctx` and legacy `brk_fx_*` entry points | `fx/fx_api.c` |

Symbol ownership must be confirmed against the complete call graph before moving static helpers.
The table intentionally identifies likely ownership rather than prescribing unsafe line slicing.

## Dependency rules

1. Public headers do not include private implementation headers.
2. Playback modules may depend on playback state and shared math, not on FX implementation.
3. FX modules may depend on FX state and shared math, not on playback implementation.
4. The render/chain orchestrators call subsystem entry points; subsystem modules do not call
   back into orchestrators.
5. Mutable state has exactly one context owner. Cross-module access is through the owning context
   or narrow internal functions.
6. Stateless helpers may be shared; stateful DSP instances may not be shared implicitly.
7. No cyclic module dependencies.

## Progress\n\n- [x] Extract stateless playback configuration defaults and glitch-pattern decoding into `src/engine/brk_defaults.c`; keep the public declarations and behavior unchanged.
- [x] Extract stateless FX slot, chain, per-slot modulation, and multiband-compressor defaults into `src/engine/brk_fx_defaults.c`.
- [x] Move the 26 legacy single-instance FX wrappers into `src/engine/brk_fx_api.c`; retain the default FX context in the DSP owner and expose only a private read-only handle.
- [x] Move the 70 legacy playback wrappers into `src/engine/brk_api.c`; retain default-context ownership in `brk.c` and use a private read-only handle.
- [x] Move the playback state structs and context layout into `src/engine/internal/brk_internal.h`.
- [x] Extract layer source/control APIs into `src/engine/brk_layer_api.c` and layer decoding/scheduling/rendering into `src/engine/brk_layer_render.c`.
- [x] Extract PCM interpolation and per-voice rendering into `src/engine/brk_voice_render.c`; leave voice selection/control in the playback orchestrator.
- [x] Extract slice folding, loop-follow slice selection, and procedural slice generation into `src/engine/brk_generator.c`.
- [x] Route render-status read-span calculation through `brk_handoff.c`; remove the duplicate implementation left in the playback orchestrator.
- [x] Remove the stale duplicate handoff API definitions from `brk.c`, so linking the handoff module does not produce duplicate public symbols.
- [x] Validate the generator extraction with host regression, AddressSanitizer/UBSan, and AArch64 static-library CI (workflow run 49246736332).
- [x] Extract block-rate SVF/EQ coefficient design into `src/engine/brk_fx_filter.c`; keep per-sample `svf_run`/`eq_run` kernels in the engine translation unit to preserve target-specific inlining and placement.
- [x] Move built-in DUB preset data and decoding into `src/engine/brk_fx_presets.c`.
- [x] Reconcile the branch with the latest `main` while preserving the modularization commits.
- [x] Extract scheduler step-boundary progression (step index, phrase/split half, bar count, and step-scoped repeat/gate resets) into `src/engine/brk_scheduler.c`; keep hit selection and voice actions in `brk.c`.
- [x] Move ordinary pattern-event resolution (probability, follow/generate/fold, reverse flag and ratchet state) behind a private scheduler interface; keep pad/drum precedence and voice triggering in `brk.c`.
- [ ] Decompose the remaining scheduler event/action path after explicit voice and event interfaces are established.
- [ ] Extract FX DSP algorithms while preserving target-specific inlining and placement.
- [ ] Complete host, installed-consumer, sanitizer, and device-target validation.

## Migration sequence

1. **Characterize baseline**: capture existing tests, compiler configurations, exported symbols,
   public header compatibility, and target-specific linker/section constraints.
2. **Introduce private state/internal headers** without changing layout or behavior.
3. **Extract low-coupling FX algorithms first**, preserving per-slot state and processing order.
4. **Extract playback leaf helpers and subsystems**, preserving voice graph, event queue and context
   ownership.
5. **Move orchestration and public wrappers last**, once leaf-module boundaries are proven.
6. **Update CMake source lists** while preserving exported target names and install behavior.
7. **Run host and target validation**, compare deterministic output, inspect symbols/map/sections,
   and test installed C and C++ consumers.

## Required validation

- Existing full engine regression suite and context-isolation suite.
- C and C++ smoke tests and installed-package consumer test.
- Existing deterministic render/WAV fixtures (byte-identical where the baseline is deterministic).
- Playback context isolation and paired playback/FX context isolation.
- Host builds with warnings-as-errors and sanitizers where supported.
- AArch64 and PI32V2 firmware builds, including map/section inspection.
- Exported symbol comparison and public-header compatibility.
- No render-path allocation, locks, blocking operations or lazy initialization.

## Extraction landed on this branch

The initial implementation is intentionally a set of cohesive seams rather than a wholesale
mechanical split. The branch now contains:

- `src/engine/internal/brk_internal.h`: private playback state and context layout shared by
  playback implementation units; it is not installed as public API.
- `src/engine/brk_context.c`: context alignment/size, default state, reset/init and voice-lane pointer binding,
  separated from the playback/render orchestrator.
- `src/engine/brk_scratch.c`: scratch/tapestop record motion, spin-up, and scratch voice rendering.
- `src/engine/brk_generator.c`: split-half slice folding, loop-follow slice selection, and procedural slice generation.
- `src/engine/brk_layer_api.c`: layer source registration, performance controls, and output APIs.
- `src/engine/brk_layer_render.c`: layer decoding, scheduling, and sample rendering.
- `src/engine/brk_voice_render.c`: PCM interpolation and per-voice rendering kernels.
- `src/engine/brk_handoff.c`: read-span calculation and break-range/handoff publication controls.
- `CMakeLists.txt`: adds the new translation units without renaming existing targets.

The original public headers and legacy wrappers remain the compatibility boundary. This first
pass does not claim that `brk.c` and `brk_fx.c` are fully decomposed; voice selection, transport,
scheduler, and much of the FX dispatcher remain in their original units pending further proven
boundaries.

## Completion criteria

Keep the PR in draft until the latest CI run passes on the final head, deterministic output and
context-isolation tests are confirmed, and target-specific placement constraints (including
PI32V2 where available) are inspected. If a proposed split requires widening public APIs or
sharing mutable state, redesign the boundary instead of accepting that coupling.
