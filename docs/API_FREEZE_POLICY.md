# Public API freeze policy

## Decision

The CHOPPAH SDK public runtime API is frozen at the explicit caller-owned playback/FX context architecture. The supported runtime consists of one caller-owned `brk_engine_context_t` paired by the application with one caller-owned `brk_fx_context_t`. Stateful runtime calls use the explicit context APIs.

The freeze closes the singleton-to-context migration. It is intended to keep the SDK small, predictable and consistent across firmware and native ports.

## What is frozen

- No legacy singleton/default-instance API, compatibility facade, implicit active context or hidden global runtime state.
- No parallel stateful API surface that bypasses the caller-owned contexts.
- No broad architecture redesign or decomposition project without a demonstrated engineering need.
- No device-specific runtime, simulation backend or operating-system abstraction in the portable engine.

## What remains active

The freeze is not a feature freeze for CHOPPAH products and does not prohibit work inside the SDK implementation.

Allowed SDK work:
- correctness, stability and regression fixes;
- internal refactoring that preserves the public contract;
- measured CPU, flash, RAM and code-size improvements;
- test, build, portability and documentation improvements;
- narrowly scoped additive API changes when a real consumer requirement cannot be met cleanly with the existing API and maintainers explicitly approve it.

Any proposed public API addition must include its consumer use case, ownership/lifecycle semantics, tests and documentation. Any breaking change requires an explicit migration and versioning decision before implementation.

## Consumer rules

- Firmware and CHOPPAH Boy consume the SDK through the context-only API.
- CHOPPAH Boy remains platform-native and SDK-only; it must not import FM-1 firmware or hardware-specific code.
- Device services (audio I/O, storage, opening and installing packs, MIDI transport, Bluetooth, controls and UI) stay in the consuming application.
- Each consumer records the exact SDK commit or release tag validated by its build and target tests.
- A host build is not a substitute for the relevant hardware/native target validation.

## Product development is not frozen

CHOPPAH firmware, CHOPPAH Boy and CHOPPAH Hub remain actively developed. They may continue to add product features, improve workflows, optimize platform integrations and ship releases independently of the SDK API freeze.

## Review checklist

Before merging SDK changes, verify:

1. Does the change preserve the context-only public runtime boundary?
2. Does it avoid reintroducing global/singleton state or legacy forwarding APIs?
3. Is a public API change genuinely required by a consumer?
4. Are ownership, alignment, lifetime and real-time implications documented?
5. Are regression tests and relevant consumer/target builds green?
6. Is the exact SDK revision recorded by affected consumers?

If the change is internal and contract-preserving, proceed through normal review. If it changes the public surface, obtain explicit maintainer approval first.
