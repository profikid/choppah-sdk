# Changelog

## Unreleased

- Rename the installed CMake package from `ChoppahCore` to `ChoppahSDK`.
- Rename the aggregate engine target from `choppah::core` to `choppah::engine`; the old package and target names are removed without compatibility aliases. This is a preview-series breaking change.

## 0.3.0-preview.1

- Add opaque caller-owned playback contexts with queried size/alignment, initialization, reset and context-specific rendering.
- Add context-aware playback controls, event readers, MIDI sync, layer controls and Slice Map role/drum controls while preserving legacy default-instance wrappers.
- Add caller-owned FX contexts and document one-to-one playback/FX pairing.
- Prove two paired playback+FX instances remain isolated when rendering blocks are interleaved; verify layer loop/shot sources and output buffers remain context-local.
- Fix a Slice Map role-hit path that previously routed voice starts and role events to the default playback instance.
- Keep stateless math, ADPCM and sample-preparation utilities independently linkable.
- Expand C99 integration, lifecycle, ownership, threading and release documentation.

This remains a preview release. The public context APIs are available, but the ABI and control/render concurrency contract are not frozen for 1.0.

## 0.2.0-preview

- Initial public C99 SDK package and complete `choppah::core` target.
- C and C++ smoke tests, installed-consumer test and AArch64 cross-compilation.
- Architecture, API contract, module and device integration documentation.
