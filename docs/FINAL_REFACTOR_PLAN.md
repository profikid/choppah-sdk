# Final SDK refactor plan

Status: active, updated 2026-12-14 after the FM-1 caller-owned context migration merged.

## Current implementation

The SDK has independent utility targets, caller-owned playback and FX contexts, and two temporary engine targets: the compatibility engine and the context-only engine. Both production consumers—FM-1 and CHOPPAH Boy—now use caller-owned contexts. The compatibility target remains only for legacy SDK tests, smoke tests and downstream compatibility while the SDK itself is converted to context-only.

### Playback decomposition

The original monolithic playback implementation has been split into focused private modules:

- `brk.c` (about 14 KB): public context control/configuration entry points and the optional legacy default context.
- `brk_render.c` (about 30 KB): top-level sample render orchestration and break handoff.
- `brk_voice.c` and `brk_voice_render.c`: voice/key lifecycle, slice triggering, snap/repeat behavior and voice DSP.
- `brk_pad.c`: manual slice/role/drum triggers, DOUBLE actions and pad transitions.
- `brk_modifier.c`: RANDOM and GLITCH behavior.
- `brk_scheduler.c`: transport progression, pattern resolution and step-boundary action ordering.
- `brk_scratch.c`, `brk_handoff.c`, `brk_generator.c`, `brk_context.c`, `brk_defaults.c` and `brk_api.c`: focused runtime, context, generation and compatibility responsibilities.
- `brk_layer_render.c` and `brk_layer_api.c`: ADPCM-backed loop/shot rendering and layer controls.

The render, layer-render and voice-render modules remain real-time owners. Do not split them mechanically; any further decomposition must preserve sample ordering, hot-path inlining, state ownership and PI32V2 section placement.

### FX decomposition

The original roughly 90 KB FX implementation has been decomposed. `brk_fx.c` is now about 4.5 KB; the private implementation is distributed across:

- `brk_fx_context.c`: caller-owned state lifecycle and control API.
- `brk_fx_chain.c`: block/chain orchestration.
- `brk_fx_render.c`: real-time sample rendering and slot DSP.
- `brk_fx_slot_config.c`: block-rate effect parameter configuration.
- `brk_fx_modulation.c`, `brk_fx_delay.c`, `brk_fx_reverb.c` and `brk_fx_filter.c`: focused DSP kernels.
- `brk_fx_presets.c`, `brk_fx_defaults.c` and `brk_fx_api.c`: preset/default and compatibility responsibilities.

FX mutable state is private and belongs to an explicit FX context. The per-effect state overlay changed the slot stride from 2,152 to 2,064 bytes: 88 bytes per slot, with 880 bytes across the ten allocated states in the current layout. The TAPE effect-slot ID remains reserved/bypassed; this does not remove or change the TAPE STOP performance pad.

### Consumers and compatibility

- CHOPPAH Boy's native build uses caller-owned SDK contexts and has no FM-1 headers, sources, libraries or simulator dependency.
- FM-1 migrated all app and UI playback/FX calls to `brk_*_ctx` / `brk_fx_*_ctx` in `fm1-break-choppah` PR #233. Its firmware source manifest excludes `brk_api.c` and `brk_fx_api.c`, defines `CHOPPAH_NO_LEGACY_DEFAULT_CONTEXT=1`, and owns statically aligned playback/FX context storage.
- CHOPPAH Boy already uses the context-only SDK build and has no FM-1 dependencies.
- Neither production consumer now requires the legacy singleton API. The compatibility default target and facade source files remain solely for the SDK's own legacy smoke/regression tests and compatibility transition; they are the next removal target.

### Verification status

The playback and FX decomposition PRs passed host build/tests, ASan/UBSan and AArch64 static-library builds. FM-1 PR #233 passed the engine regression, layer acceptance, UX recovery, pack-builder, emulator and PI32V2 firmware build workflows.

The PI32V2 build comparison against the immediately preceding legacy-context firmware build measured:

| Metric | Legacy contexts | Caller-owned contexts |
|---|---:|---:|
| Firmware image | 558,712 B | 558,932 B |
| RAM `.data + .bss` | 95,948 B | 95,244 B |
| RAM code `.ram_text` | 17,740 B | 17,740 B |
| Pool | 337,036 B | 337,036 B |
| Boot-packed `.ram_text + .data` before compression | 75,076 B | 20,780 B |
| Boot-packed data after LZMA | 10,400 B | 10,196 B |

This is a measured 704-byte reduction in `.data + .bss` with unchanged pool use. The firmware image grew by 220 bytes; it is not a net flash-size reduction. Physical-device runtime, long-duration and final linker/symbol audits remain release gates.

## Non-negotiable end state

- One supported engine target: `choppah::engine`, built exclusively from explicit caller-owned playback and FX contexts.
- No legacy singleton APIs, default contexts, compatibility facades, compatibility-only targets or implicit active-instance selection.
- All mutable playback and FX state belongs to an explicitly supplied context.
- FM-1 and CHOPPAH Boy use the same portable SDK implementation; each owns only native platform/device services and adapters.
- CHOPPAH Boy has no FM-1 headers, sources, libraries, simulator or device-specific dependencies.
- No heap allocation, locks, blocking I/O or lazy initialization in audio render paths.
- Preserve public behavior, sample output, state isolation, target placement and real-time constraints unless a separately reviewed behavior change is intended.

## Remaining work

### 1. Convert SDK tests and examples to caller-owned contexts

- Migrate `tests/c_smoke.c` and `tests/cpp_smoke.cpp` from legacy singleton calls to explicit playback/FX contexts.
- Migrate the deterministic `tests/engine/test_engine.c` suite to the context APIs; preserve all existing audio fixtures and regression coverage.
- Keep `tests/engine/test_contexts.c` as the isolation/concurrency test suite and expand it where the old suite covered behavior not yet exercised with contexts.
- Ensure test runners compile the context-only source set without `brk_api.c` or `brk_fx_api.c`.
- Audit examples, docs, installed-package consumers and all downstream source manifests for legacy API usage.

### 2. Remove the compatibility bridge

Once the SDK tests and all supported consumers are green:

- Remove legacy single-instance declarations from public headers.
- Remove legacy wrapper implementations and the `brk_api.c` / `brk_fx_api.c` translation units.
- Remove default playback/FX state objects from `brk.c` and `brk_fx.c`; no implicit active context may remain.
- Remove `CHOPPAH_NO_LEGACY_DEFAULT_CONTEXT` as a build-time switch once there is no compatibility mode.
- Remove the duplicate compatibility engine target and promote the context-only implementation to the sole `choppah::engine` target.
- Update installed-package exports, CMake tests, examples and documentation.

### 3. Device, memory and ABI verification

- Keep the measured PI32V2 before/after figures above as the baseline; do not describe the change as a flash-size saving.
- Inspect the final PI32V2 ELF/linker map and symbol table to prove the default contexts and legacy facade symbols are absent.
- Run C and C++ installed-package consumer builds against the sole supported target.
- Run deterministic WAV fixture comparisons, paired context-isolation tests, ASan/UBSan and AArch64 builds.
- Verify long-duration transport, concurrent control publication, layer, pad, routing, FX and DUB behavior on actual hardware.
- Prove no render-path allocation, locks, blocking operations or lazy initialization.

### 4. Further decomposition only where justified

The largest remaining cohesive render units are `brk_render.c`, `brk_layer_render.c` and `brk_fx_render.c`. Audit their ownership boundaries and call graphs before splitting further. Do not create modules solely to reduce line counts or move hot kernels across translation units without a target-map and performance check.

## Execution order

1. Convert the SDK's remaining legacy smoke/regression tests and examples to caller-owned contexts.
2. Remove legacy facades/default contexts and collapse CMake to one context-only engine target.
3. Run the full host, sanitizer, AArch64 and PI32V2 validation matrix, then verify long-duration behavior on hardware.
4. Revisit remaining large render modules only if a cohesive independent ownership boundary is demonstrated.

Memory figures above are source/host-layout evidence, not shipped-device measurements. PI32V2 ELF and linker-map evidence remains the release gate for actual device RAM/flash claims.