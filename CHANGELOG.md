# Changelog

## Unreleased

- Split stateless math, ADPCM, sample-preparation and Slice Map analysis utilities into independently linkable CMake components.
- Keep playback and FX together as `choppah::core` until engine state ownership is context-based.
- Add standalone and installed-package component link tests.

## 0.2.0-preview

- Initial public C99 SDK package and complete `choppah::core` target.
- C and C++ smoke tests, installed-consumer test and AArch64 cross-compilation.
- Architecture, API contract, module and device integration documentation.
