# CHOPPAH SDK

Portable C99 break engine for CHOPPAH device applications.

> **Preview:** this repository is being prepared for the 0.2.0 preview series. The API is intentionally low-level and is not yet a stable 1.0 ABI. Do not assume multi-instance support.

## What is included

- C99 break engine, FX, split processing and IMA ADPCM decoder.
- Public C/C++ compatible headers.
- CMake package exported as `ChoppahCore`, with consumer target `choppah::core`.
- Host API smoke tests and an AArch64 cross-compile check.

This is the engine only. It does not include FM-1 firmware, device adapters, UI, PortMaster launchers, sample packs, commercial audio, or the private Core development tooling.

## Build

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
cmake --install build --prefix "$PWD/stage"
```

A consumer project can then use:

```cmake
find_package(ChoppahCore CONFIG REQUIRED)
target_link_libraries(my_device_app PRIVATE choppah::core)
```

The package installs headers below `include/choppah/engine/` and the static library under the platform's standard library directory.

## Important API constraints

- **Single instance / process-global state:** the current engine API uses global `brk_*` functions and static state. It does not provide independent engine contexts.
- **Render rate:** the engine's base rate is fixed at 44,100 Hz (`BRK_SR`).
- **Threading:** follow the header's main-loop-to-render publication model. The API is not generally thread-safe. The key-event queue is single-producer.
- **Memory ownership:** break descriptors reference caller-owned PCM and slice data. Keep those buffers alive while the engine can render or crossfade them.
- **FX memory:** pad state and delay-line storage are supplied by the consumer through the documented buffer functions. Allocation sizes are device/application concerns; FM-1 sizing is not a universal profile.
- **Audio integration:** the engine renders mono break audio. Stereo mixing, callback scheduling, device I/O and platform lifecycle belong to the device adapter.

Read [the API contract](docs/API_CONTRACT.md) before integrating. See [the release notes](CHANGELOG.md) for preview limitations.

## Versioning

The package version is declared in the root CMake project. Preview tags use `sdk-vX.Y.Z-preview.N`; stable releases will use `sdk-vX.Y.Z`. The public SDK release is separate from FM-1 firmware releases, but the supported SDK pin for each firmware release will be recorded in that firmware's release notes.

## License

MPL-2.0. See [LICENSE](LICENSE).
