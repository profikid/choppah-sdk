# Changelog

## Unreleased

- Documented the SDK's logical module boundaries, package/linking model and device-adapter responsibilities.
- Added architecture, module and device integration guides.
- Expanded the preview API contract with real-time, memory ownership, portability and 1.0 readiness requirements.
- Clarified that the five source modules are not independently linkable in the current preview; consumers use the complete `choppah::core` target.

## 0.2.0-preview.1

Initial public SDK packaging candidate, extracted from the reviewed CHOPPAH Core C99 engine.

- Publishes five engine implementation units and five public headers.
- Exports the CMake package `ChoppahCore` and target `choppah::core`.
- Adds C99, C++ consumer, installed-package and AArch64 compile checks.
- Explicitly documents single-instance state, 44.1 kHz render rate, caller-owned sample memory and threading constraints.

This is a preview, not a stable 1.0 API/ABI. No physical-device acceptance is implied.
