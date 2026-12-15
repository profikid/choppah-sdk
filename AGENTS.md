# Instructions for coding agents

These rules apply to every change in this repository.

## Authority and API boundary

1. The installed public headers under include/choppah/engine are the exact API authority.
2. Read README.md, docs/API_CONTRACT.md, docs/API_FREEZE_POLICY.md and the relevant context/device guides before changing runtime behavior.
3. Use caller-owned brk_engine_context_t and brk_fx_context_t instances. Stateful playback and FX calls must use the explicit context APIs.
4. Do not add singleton/default-instance state, implicit active contexts, compatibility wrappers or legacy runtime entry points.
5. Do not treat this API freeze as a product-development freeze. Internal fixes, tests, documentation, performance and memory work remain in scope when the public contract is preserved.

## Architecture

- Keep the SDK portable C99. Device audio I/O, filesystem, opening, keeping and installing packs and samples, MIDI, Bluetooth, controls, UI and platform lifecycle belong in consuming applications.
- Do not add firmware-specific, SDL, PortMaster, ALSA, browser or operating-system dependencies to the engine.
- Keep the render path allocation-free, non-blocking and bounded. No file I/O, decompression, network calls, locks or unbounded logging in the callback.
- Preserve caller-owned buffer lifetime and alignment rules. Never release PCM, slice metadata, ADPCM, sends or FX work buffers while any context can still reference them.
- Preserve per-instance isolation. Never share writable playback/FX state or work buffers between overlapping instances.

## Packs

- The SDK is the home of the pack format: docs/PACK_FORMAT.md, the reader choppah::pack and the packs in tests/packs. Change all three together.
- The reader only parses: memory in, checked views out. No files, network, allocation or state, and the engine never depends on it.
- A pack may come from anywhere. Check every offset and length before using it, and run choppah_sdk_packs_use under the sanitizers after a change.
- Chunks and numbers are only ever added. Never reuse, reorder or change one. A type that packs store (see the STORED list in src/pack/pack.c) can't change its layout.
- Make the test packs with tools/make_test_packs.mjs and the chpk.js of the firmware repository; never edit a .txt in both/ by hand.

## Documentation and examples

- Keep docs aligned with the actual public headers. The generated docs/API_REFERENCE.md is an index; it does not replace reading the declarations and comments in the pinned headers.
- If a public header is added or removed, run python3 tools/generate_api_reference.py and commit the generated index.
- Keep examples executable. The paired-context example in examples/context_smoke.c must continue to compile and run through CTest.
- Version-specific consumer documentation must point to the exact SDK tag or immutable commit, never a moving main branch.

## Validation and reporting

- Run the normal CMake build and CTest suite.
- Preserve the sanitizer and AArch64 CI builds.
- Add or update regression tests for behavior changes, especially multiple-context isolation.
- Measure RAM, flash and callback CPU on the intended target when making footprint/performance claims.
- Report host tests, cross-compilation and physical-device validation separately. Never describe a host pass as device acceptance.
- Public API additions require a concrete consumer need and maintainer approval. Breaking changes require an agreed migration/versioning plan.
