# CHOPPAH SDK

Portable C99 break engine for CHOPPAH device applications.

> **Preview:** the SDK is in the 0.2.x preview series. The API is not a stable 1.0 ABI. The break playback engine remains process-global. FX also exposes caller-owned brk_fx_context_t instances; this isolates FX graphs, not complete instrument/playback engines.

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

Playback and FX are not yet separate targets. Playback remains process-global; the FX context API is independently instantiable but is not a full playback-engine context. See [Architecture](docs/ARCHITECTURE.md), [Module guide](docs/MODULES.md), [State ownership audit](docs/STATE_OWNERSHIP_AUDIT.md) and [Modularization roadmap](docs/MODULARIZATION_ROADMAP.md).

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

- **Context boundary:** playback/transport remains a single process-global instance. FX supports independent caller-owned contexts through brk_fx_context_size(), brk_fx_context_init() and brk_fx_*_ctx functions; legacy brk_fx_* functions still address the default FX context.
- **Rate/output:** fixed 44,100 Hz engine rate; mono floating-point render. Device mixing and output conversion are external.
- **Threading:** not generally thread-safe. Serialize control producers; the key-event queue is single-producer.
- **Memory:** sample PCM and slice metadata are caller-owned and must outlive every engine reference. Each FX context needs its own aligned state block plus separate external DUB delay and pad-slot buffers.
- **Platform boundary:** no audio backend, filesystem, pack loader, MIDI transport, UI or device-specific integration is included.

Read [API contract](docs/API_CONTRACT.md) before integrating. See [source provenance](docs/SOURCE_PROVENANCE.md) and [changelog](CHANGELOG.md).

## Versioning

The package version is declared in the root CMake project. Preview tags use `sdk-vX.Y.Z-preview.N`; stable releases use `sdk-vX.Y.Z`. The SDK release is independent of device firmware releases. Each consuming firmware/device release should record the exact SDK tag or commit it was validated against.

## License

MPL-2.0. See [LICENSE](LICENSE).
