# Modularization roadmap

Status: in progress. This document describes the current repository state and the required end state as of 2026-12-14.

## Current implementation

The SDK now has independent utility targets (\`choppah::math\`, \`choppah::adpcm\`, \`choppah::sample_tools\`), caller-owned playback and FX contexts, and a \`choppah::engine_context_only\` target. The original \`choppah::engine\` target and legacy \`brk_*\` / \`brk_fx_*\` wrappers still exist as a migration bridge; they are not the desired final architecture.

Playback has been partially decomposed into context, scheduler, scratch, generator, handoff, voice-render, layer API and layer-render translation units. The main playback orchestrator still owns voice selection/triggering, pad precedence and portions of event handling.

FX remains concentrated in \`src/engine/brk_fx.c\` (about 75 KB at this baseline). Presets, block-rate filter coefficient design, defaults and the legacy facade have been extracted, but the DSP dispatcher and most algorithms remain together. Do not describe FX decomposition as complete.

## Non-negotiable end state

- One supported engine target: \`choppah::engine\`, built exclusively from explicit caller-owned playback and FX contexts.
- No legacy singleton APIs, default contexts, compatibility facades, compatibility-only targets or implicit active-instance selection.
- All mutable playback and FX state belongs to an explicitly supplied context.
- Device applications use the SDK for portable playback/DSP and own only platform services and adapters.
- CHOPPAH Boy has no FM-1 headers, sources, libraries, simulator or device-specific dependencies.
- No heap allocation, locks, blocking I/O or lazy initialization in audio render paths.
- Preserve public behavior, sample output, state isolation, target placement and real-time constraints unless a separately reviewed behavior change is intended.

## Workstreams

### 1. Playback decomposition

Extract the remaining scheduler event/action path behind narrow private interfaces. Separate transport, voice lifecycle/triggering, slice reads, pad state, modifiers, event queues and render orchestration only where the call graph supports independent ownership. Avoid empty files and mechanical line splitting.

### 2. FX decomposition

Break the current FX implementation into cohesive private modules:
- context and slot lifecycle;
- chain/block orchestration;
- per-slot modulation and trigger tracking;
- filter and EQ primitives;
- delay and DUB processing;
- reverb;
- multiband compression;
- FX pad voices;
- source routing/sends;
- master limiting and metering;
- public context API.

Before moving a hot DSP kernel, document its PI32V2 section, inlining and call-graph requirements. A translation-unit split must not silently move code out of required audio RAM or change target performance. Keep state ownership explicit and preserve per-slot/per-context isolation.

### 3. Remove legacy compatibility

After both device consumers have migrated and their CI is green:
- remove legacy single-instance declarations and definitions;
- remove default playback/FX state objects and facade translation units;
- remove the compatibility target and duplicate CMake source lists;
- make the context-only implementation the sole engine target;
- update all examples, tests, package exports and documentation.

Do not remove compatibility APIs while a supported consumer still relies on them. The migration bridge is temporary, not a second permanent product surface.

### 4. Consumer migration

- FM-1: use explicit SDK contexts for all portable playback and FX behavior; retain hardware, UI, storage, MIDI and firmware services locally.
- CHOPPAH Boy: use the SDK plus native handheld/platform services only; do not import FM-1 implementation code.
- Remove duplicate portable DSP from both applications only after equivalent SDK behavior is covered by regression tests.

### 5. Verification and release gates

- Full host regression and deterministic WAV fixture comparison.
- Paired playback/FX context isolation, including all relevant layer, pad, routing and DUB paths.
- C and C++ installed-package consumer tests against the sole supported target.
- ASan/UBSan and AArch64 builds.
- PI32V2 firmware build, linker map and section-placement inspection.
- Exported-symbol/public-header audit proving legacy APIs are absent.
- Long-duration and concurrent-control publication tests.
- No render-path allocation, locks, blocking operations or lazy initialization.
- Consumer CI and audio regression evidence for both FM-1 and CHOPPAH Boy.

## Execution order

1. Complete the remaining playback seams and begin FX decomposition as small, independently reviewable changes.
2. Migrate FM-1 and CHOPPAH Boy to explicit context APIs and remove duplicated portable DSP.
3. Delete the legacy facade and collapse CMake to one context-only engine target.
4. Run the complete host and device validation matrix; update memory claims only from target linker-map evidence.

A source-level memory estimate is not a shipped-device measurement. The current TAPE removal / exclusive FLANGER versus EQ-MULTIBAND state overlay is 48 bytes per slot at source-layout level; PI32V2 ELF/map evidence remains required for actual device totals.
