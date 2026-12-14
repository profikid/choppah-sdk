# Final SDK refactor plan

Status: active, updated 2026-12-14 after the playback and FX decomposition merges.

## Current implementation

The SDK has independent utility targets, caller-owned playback and FX contexts, and two temporary engine targets: the compatibility engine and the context-only engine. The compatibility target remains necessary while FM-1 still calls the legacy singleton API.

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
- FM-1 still calls legacy `brk_render()` and `brk_fx_process()` from its audio path. It has not completed migration to caller-owned playback and FX contexts. Its current compact-state work is not a substitute for that API migration.
- Therefore the legacy default contexts, compatibility facades and duplicate CMake engine targets must remain until FM-1 is migrated and both device builds pass.

### Verification status

The latest merged decomposition PRs passed host build/tests, ASan/UBSan and AArch64 static-library builds. The post-merge `main` workflow for the top-level render extraction also passed those three jobs. This is not yet proof of PI32V2 firmware section placement or shipped-device memory totals.

## Non-negotiable end state

- One supported engine target: `choppah::engine`, built exclusively from explicit caller-owned playback and FX contexts.
- No legacy singleton APIs, default contexts, compatibility facades, compatibility-only targets or implicit active-instance selection.
- All mutable playback and FX state belongs to an explicitly supplied context.
- FM-1 and CHOPPAH Boy use the same portable SDK implementation; each owns only native platform/device services and adapters.
- CHOPPAH Boy has no FM-1 headers, sources, libraries, simulator or device-specific dependencies.
- No heap allocation, locks, blocking I/O or lazy initialization in audio render paths.
- Preserve public behavior, sample output, state isolation, target placement and real-time constraints unless a separately reviewed behavior change is intended.

## Remaining work

### 1. Migrate FM-1 to explicit contexts

- Replace legacy `brk_*` calls with the matching `brk_*_ctx` APIs using one caller-owned `brk_engine_context_t`.
- Replace legacy `brk_fx_*` calls with the matching `brk_fx_*_ctx` APIs using one caller-owned `brk_fx_context_t` paired with that playback context.
- Allocate context storage statically with the SDK-reported size/alignment; do not introduce heap allocation in the audio path.
- Migrate layer, status/event, meter, FX routing, source and overload paths—not only the two render calls.
- Keep hardware, UI, MIDI, storage and firmware services in FM-1.
- Verify deterministic audio output and run the real PI32V2 firmware build.

### 2. Remove the compatibility bridge

Only after FM-1 migration and consumer CI are green:

- Remove legacy single-instance declarations and definitions.
- Remove default playback/FX state objects and facade translation units.
- Remove the compatibility engine target and duplicate CMake source lists.
- Promote the context-only implementation to the sole `choppah::engine` target.
- Update installed-package exports, examples, tests and documentation.

### 3. Device and memory verification

- Run host regression and deterministic WAV fixture comparisons.
- Run paired playback/FX context-isolation tests, including layer, pad, routing and DUB paths.
- Run C and C++ installed-package consumer builds against the sole supported target.
- Run ASan/UBSan and AArch64 builds.
- Build FM-1 for PI32V2 and inspect the ELF/linker map for `.app_ram` placement of hot kernels and actual RAM/flash deltas.
- Audit exported symbols/public headers to prove legacy APIs are absent.
- Verify long-duration and concurrent-control publication behavior.
- Prove no render-path allocation, locks, blocking operations or lazy initialization.

### 4. Further decomposition only where justified

The largest remaining cohesive render units are `brk_render.c`, `brk_layer_render.c` and `brk_fx_render.c`. Audit their ownership boundaries and call graphs before splitting further. Do not create modules solely to reduce line counts or move hot kernels across translation units without a target-map and performance check.

## Execution order

1. Complete FM-1 explicit-context migration and keep CHOPPAH Boy on the same context-only SDK path.
2. Remove legacy facades/default contexts and collapse CMake to one context-only engine target.
3. Run the full host and device validation matrix, including PI32V2 map inspection.
4. Revisit remaining large render modules only if a cohesive independent ownership boundary is demonstrated.

Memory figures above are source/host-layout evidence, not shipped-device measurements. PI32V2 ELF and linker-map evidence remains the release gate for actual device RAM/flash claims.