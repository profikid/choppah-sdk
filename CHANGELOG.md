# Changelog

## 0.2.0-preview.1

Initial public SDK packaging candidate, extracted from the reviewed CHOPPAH Core C99 engine.

- Publishes five engine implementation units and five public headers.
- Exports the CMake package `ChoppahCore` and target `choppah::core`.
- Adds C99, C++ consumer, installed-package and AArch64 compile checks.
- Explicitly documents single-instance state, 44.1 kHz render rate, caller-owned sample memory and threading constraints.

This is a preview, not a stable 1.0 API/ABI. No physical-device acceptance is implied.
