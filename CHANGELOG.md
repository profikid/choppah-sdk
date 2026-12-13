# Changelog

## Unreleased

- Split stateless math, ADPCM, sample-preparation and Slice Map analysis utilities into independently linkable CMake components.
- Add an opaque caller-owned playback context API with size/alignment queries, initialization, reset, render and context-specific control/event/layer entry points; keep legacy `brk_*` wrappers on the default context.
- Add alternating two-playback-context isolation regression coverage, including reset and pointer rebinding.
- Keep playback and FX together as `choppah::core`; each subsystem now exposes its own caller-owned context.
- Add standalone and installed-package component link tests.

## 0.2.0-preview

- Initial public C99 SDK package and complete `choppah::core` target.
- C and C++ smoke tests, installed-consumer test and AArch64 cross-compilation.
- Architecture, API contract, module and device integration documentation.
