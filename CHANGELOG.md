# Changelog

## Unreleased

- Add `choppah::pack` (`choppah/pack/pack.h`): reads `.chpk` packs and FM-1 install images from memory, checked, without allocation and without the engine. Approved by the maintainer on 15 December 2026 for CHOPPAH Boy 3D, the first device after the FM-1 to play packs. The frozen engine API is unchanged.
- Write the pack format down (`docs/PACK_FORMAT.md`) and add shared test packs (`tests/packs`) made with the hub's own module.
- Fail the build when an SDK type that packs store changes its size.
- Freeze the public runtime API at the caller-owned playback/FX context boundary. Legacy singleton/default-instance APIs and compatibility facades are removed and must not return.
- Document that the SDK API freeze does not freeze CHOPPAH firmware, CHOPPAH Boy or Hub product development.
- Rename the installed CMake package from `ChoppahCore` to `ChoppahSDK`.
- Rename the aggregate engine target from `choppah::core` to `choppah::engine`; the old package and target names are removed without compatibility aliases. This is a preview-series breaking change.

## 0.3.0-preview.1

- Add opaque caller-owned playback contexts with queried size/alignment, initialization, reset and context-specific rendering.
- Add context-aware playback controls, event readers, MIDI sync, layer controls and Slice Map role/drum controls.
- Add caller-owned FX contexts and document one-to-one playback/FX pairing.
- Remove legacy singleton/default-instance APIs and compatibility facades; all stateful runtime calls use explicit contexts.
- Prove two paired playback+FX instances remain isolated when rendering blocks are interleaved; verify layer loop/shot sources and output buffers remain context-local.
- Fix a Slice Map role-hit path that previously routed voice starts and role events to the default playback instance.
- Keep stateless math, ADPCM and sample-preparation utilities independently linkable.
- Expand C99 integration, lifecycle, ownership, threading and release documentation.

This preview release establishes the context-only public runtime boundary. The API freeze is not a stable binary ABI guarantee and does not waive the documented 1.0 readiness gates.

## 0.2.0-preview

- Initial public C99 SDK package and complete `choppah::core` target.
- C and C++ smoke tests, installed-consumer test and AArch64 cross-compilation.
- Architecture, API contract, module and device integration documentation.
