# CHOPPAH SDK

Portable C99 break engine for CHOPPAH device applications.

> **Preview:** the SDK is in the 0.2.x preview series. The API is not a stable 1.0 ABI. It currently exposes one process-global engine instance; do not assume multi-instance support.

## What it is

The SDK contains the shared audio engine: break playback, musical processing, effects, DSP math, split/sample-preparation helpers and IMA ADPCM decoding. It is designed to be embedded by device applications.

It is **not** a complete instrument firmware or operating-system abstraction. Device applications provide audio I/O, sample and pack loading, filesystems, MIDI, controls, UI, persistence and platform lifecycle.

## Modular structure

The public API is organized into five logical modules:

| Module | Header | Responsibility |
| --- | --- | --- |
| Break engine | `brk.h` | Playback, transport, slices, pads, patterns, layers, events and rendering |
| Effects | `brk_fx.h` | FX chain, pad effects, routing, meters and external FX memory |
| DSP math | `brk_math.h` | Shared math and signal-processing primitives |
| Split/preparation | `brk_split.h` | PCM resampling, fades, chopping and slice-role helpers |
| ADPCM | `adpcm.h` | IMA ADPCM decode |

The modules have separate public headers and source units, but they are not independently linkable in this preview. The supported package is the complete `choppah::core` static library. See [Architecture](docs/ARCHITECTURE.md), [Module guide](docs/MODULES.md) and the [Modularization roadmap](docs/MODULARIZATION_ROADMAP.md).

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

Public headers are installed below `include/choppah/engine/`; the package exports `ChoppahCore` and the target `choppah::core`.

A minimal C consumer:

```c
#include <choppah/engine/brk.h>

int main(void) {
    brk_init();
    brk_play(0);
    return 0;
}
```

See [Device integration](docs/DEVICE_INTEGRATION.md) for lifecycle, audio callback, sample lifetime, FX memory and validation guidance.

## Important constraints

- **Single instance:** process-global `brk_*` state; no independent engine contexts.
- **Rate/output:** fixed 44,100 Hz engine rate; mono floating-point render. Device mixing and output conversion are external.
- **Threading:** not generally thread-safe. Serialize control producers; the key-event queue is single-producer.
- **Memory:** sample PCM and slice metadata are caller-owned and must outlive every engine reference. FX work buffers are supplied by the consumer.
- **Platform boundary:** no audio backend, filesystem, pack loader, MIDI transport, UI or device-specific integration is included.

Read [API contract](docs/API_CONTRACT.md) before integrating. See [source provenance](docs/SOURCE_PROVENANCE.md) and [changelog](CHANGELOG.md).

## Versioning

The package version is declared in the root CMake project. Preview tags use `sdk-vX.Y.Z-preview.N`; stable releases use `sdk-vX.Y.Z`. The SDK release is independent of device firmware releases. Each consuming firmware/device release should record the exact SDK tag or commit it was validated against.

## License

MPL-2.0. See [LICENSE](LICENSE).
