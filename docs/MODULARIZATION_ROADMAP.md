# Modularization roadmap

This roadmap distinguishes what the preview already provides from the architectural work still required for a genuinely composable SDK.

## Current state (0.2.x preview)

- Five logical source units and five public headers.
- One supported CMake static-library target: `choppah::core`.
- Process-global engine state and one supported engine instance.
- Device services remain outside the SDK.

This is useful source-level modularity, but not independent engine contexts or independently linkable DSP components. The preview documentation states that limitation explicitly.

## Phase 1 — make the current boundary dependable

- Keep public headers namespaced and C/C++ includable.
- Document ownership, valid ranges, thread rules and real-time constraints beside each public API.
- Add compile-time and runtime tests for public entry points.
- Record deterministic audio fixtures for playback, slice triggering, tempo/pitch, FX, split and sample handover.
- Add an API inventory/compatibility check so accidental public changes are visible in review.
- Keep one package target until internal dependencies are understood.

**Exit:** a device application can consume a pinned SDK without compiling or including private engine source.

## Phase 2 — introduce an explicit engine context

The current process-global state is the largest obstacle to composition and test isolation. Design a context-based API before splitting libraries:

- opaque `choppah_engine_t` handle;
- explicit create/configure/start/stop/destroy lifecycle;
- all mutable engine state owned by a context, not hidden globals;
- caller-provided allocator/work-memory policy or a documented bounded allocation strategy;
- explicit control-thread to render-thread publication model;
- no implicit cross-context shared state.

Keep the existing `brk_*` API as a compatibility facade during migration if practical. Do not promise multiple contexts until tests prove that two engines can render independently and concurrently without state leakage.

**Exit:** two independent contexts can be created, configured, rendered and destroyed in one process with deterministic isolation tests.

## Phase 3 — define stable subsystem contracts

After state ownership is explicit, define internal subsystem interfaces with narrow inputs/outputs:

1. transport and scheduling;
2. break/sample voice and slice playback;
3. effects and routing;
4. sample preparation/analysis;
5. codec utilities.

A subsystem becomes a separate public component only if it has a coherent standalone use case, no hidden dependency on global engine state, a documented ownership contract and its own tests. Math helpers remain implementation support unless a stable public use case justifies exposing them.

**Exit:** dependency graph is acyclic and documented; each candidate component has standalone tests and can be linked without pulling in unrelated engine code.

## Phase 4 — optional package components

Only after Phase 3, consider exported targets such as `choppah::engine`, `choppah::sample_tools` or `choppah::codecs`. Target names are illustrative, not current API.

Do not create CMake interface aliases that imply optionality while still linking the entire engine. A component target must have a real source/dependency boundary and an install/export test proving that a consumer can link it independently.

**Exit:** package tests build minimal consumers for each advertised component, plus an aggregate full-engine consumer.

## Phase 5 — stable 1.0 contract

A 1.0 release requires:
- approved context/lifecycle and threading model;
- explicit memory sizing, alignment and ownership contracts;
- supported render-rate/channel contract;
- defined error and invalid-input behaviour;
- API/ABI versioning policy;
- compatibility checks and migration guide;
- deterministic regression fixtures;
- successful host and target-architecture validation;
- at least one real device integration accepted against the release candidate.

## Non-goals

- Do not make SDL2, ALSA, PortMaster, fm1-base or another device runtime a dependency of the portable engine.
- Do not move UI, MIDI transport, filesystem, pack installation or hardware lifecycle into the engine.
- Do not break existing FM-1 release work to force a speculative redesign.
- Do not duplicate DSP implementations in each device repository once a supported SDK integration exists.

## Consumer strategy during the transition

Consumers pin an immutable SDK revision. The current Boy and FM-1 applications remain on their validated engine revisions until a specific SDK pin passes their own integration and audio regression tests. A new SDK release does not automatically upgrade a device firmware.
