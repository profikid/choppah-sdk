# CHOPPAH SDK

Portable C99 break engine for CHOPPAH device applications.

> **Preview:** the SDK is in the 0.2.x preview series. The API is not a stable 1.0 ABI. Playback and FX now expose opaque caller-owned contexts. Legacy brk_* and brk_fx_* calls remain compatibility wrappers over default instances. Pair one playback context with one FX context and unique FX buffers; end-to-end paired-instrument isolation is still an integration test gate.

## What it is

The SDK contains the shared audio engine: break playback, musical processing, effects, DSP math, split/sample-preparation helpers and IMA ADPCM decoding. It is designed to be embedded by device applications.

It is **not** a complete instrument firmware or operating-system abstraction. Device applications provide audio I/O, sample and pack loading, filesystems, MIDI, controls, UI, persistence and platform lifecycle.

## Modular structure

| Module | Header | CMake target | Independently linkable |
| --- | --- | --- | --- |
| Break engine + FX | `brk.h`, `brk_fx.h` | `choppah::core` | Yes, as the complete runtime only |
| DSP math | `brk_math.h` | `choppah::math` | Yes |
| Sample preparation | `brk_split.h` | `choppah::sample_tools` | Yes, depends on math |
| ADPCM | `adpcm.h` | `choppah::adpcm` | Yes |

Playback and FX remain in the same complete runtime target, but both subsystems now support caller-owned contexts. See [Playback context API](docs/PLAYBACK_CONTEXT_API.md), [Architecture](docs/ARCHITECTURE.md), [Module guide](docs/MODULES.md), [State ownership audit](docs/STATE_OWNERSHIP_AUDIT.md) and [Modularization roadmap](docs/MODULARIZATION_ROADMAP.md).

## Build from source

Requirements: CMake 3.20+, a C99 compiler, and a C++20 compiler for the optional C++ smoke test.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure -C Release
cmake --install build --prefix "$PWD/stage"
```

## Consume from CMake

After installing the package:

```cmake
find_package(ChoppahCore CONFIG REQUIRED)
target_link_libraries(my_device_app PRIVATE choppah::core)
```

A pack/sample utility can avoid the engine:

```cmake
find_package(ChoppahCore CONFIG REQUIRED)
target_link_libraries(my_pack_tool PRIVATE choppah::sample_tools choppah::adpcm)
```

Public headers are installed below `include/choppah/engine/`. The package exports `ChoppahCore` and the targets `choppah::core`, `choppah::math`, `choppah::adpcm` and `choppah::sample_tools`.

See [Device integration](docs/DEVICE_INTEGRATION.md) for lifecycle, audio callback, sample lifetime, FX memory and validation guidance.

## Important constraints

- **Context boundary:** playback supports caller-owned contexts through brk_engine_context_size(), brk_engine_context_alignment(), brk_engine_context_init(), brk_engine_context_reset(), brk_engine_context_render() and the brk_*_ctx API. FX has its own caller-owned brk_fx_context_t API. Legacy functions still target their respective default contexts.
- **Rate/output:** fixed 44,100 Hz engine rate; mono floating-point render. Device mixing and output conversion are external.
- **Threading:** not generally thread-safe. Serialize control producers; the key-event queue is single-producer.
- **Memory:** sample PCM and slice metadata are caller-owned and must outlive every engine reference. Each playback context needs aligned, stable storage and caller-owned break/layer PCM. Pair it with a separate FX context and unique DUB delay/pad-slot buffers; do not copy or relocate initialized playback contexts.
- **Platform boundary:** no audio backend, filesystem, pack loader, MIDI transport, UI or device-specific integration is included.

Read [API contract](docs/API_CONTRACT.md) before integrating. See [source provenance](docs/SOURCE_PROVENANCE.md) and [changelog](CHANGELOG.md).

## Versioning

The package version is declared in the root CMake project. Preview tags use `sdk-vX.Y.Z-preview.N`; stable releases use `sdk-vX.Y.Z`. The SDK release is independent of device firmware releases. Each consuming firmware/device release should record the exact SDK tag or commit it was validated against.

## License

MPL-2.0. See [LICENSE](LICENSE).
