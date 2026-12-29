# CHOPPAH SDK

Portable C99 break engine for CHOPPAH device applications.

> **API policy:** the public runtime API is frozen at the caller-owned playback/FX context boundary. The legacy singleton/default-instance API has been removed and must not return. This is an API-surface freeze, not a freeze on CHOPPAH firmware, CHOPPAH Boy, or Hub development. See [API freeze policy](docs/API_FREEZE_POLICY.md).

## Coding agents

Repository-specific rules for Codex, Claude Code and other agents are in [AGENTS.md](AGENTS.md). Start there before changing the SDK.

## What it is

The SDK contains the shared audio engine: break playback, musical processing, effects, DSP math, split/sample-preparation helpers and IMA ADPCM decoding. It is designed to be embedded by device applications.

It is **not** a complete instrument firmware or operating-system abstraction. Device applications provide audio I/O, opening and keeping samples and packs, filesystems, MIDI, controls, UI, persistence and platform lifecycle.

## Modular structure

| Module | Header | CMake target | Independently linkable |
| --- | --- | --- | --- |
| Break engine + FX | `brk.h`, `brk_context.h`, `brk_fx.h` | `choppah::engine` | Yes, as the complete runtime; each playback/FX instance is caller-owned |
| DSP math | `brk_math.h` | `choppah::math` | Yes |
| Sample preparation | `brk_split.h` | `choppah::sample_tools` | Yes, depends on math |
| Vintage cyclic stretch | `akai_stretch.h` | `choppah::akai_stretch` | Yes, standalone: whole samples (live: `brk_cyclic_ctx`) |
| ADPCM | `adpcm.h` | `choppah::adpcm` | Yes |

Playback and FX remain one linkable runtime target, but both support independent caller-owned contexts. The application pairs one playback context with one FX context and supplies unique external work buffers. See [Playback contexts](docs/PLAYBACK_CONTEXTS.md), [Architecture](docs/ARCHITECTURE.md), [Module guide](docs/MODULES.md), [State ownership audit](docs/STATE_OWNERSHIP_AUDIT.md) and [Modularization roadmap](docs/MODULARIZATION_ROADMAP.md).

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
find_package(ChoppahSDK CONFIG REQUIRED)
target_link_libraries(my_device_app PRIVATE choppah::engine)
```

CHOPPAH's packs (`.chpk` files and the images an FM-1 is sent) are read by `choppah::pack`, from memory and without the engine; see [docs/PACK_FORMAT.md](docs/PACK_FORMAT.md).

A pack/sample utility can avoid the engine:

```cmake
find_package(ChoppahSDK CONFIG REQUIRED)
target_link_libraries(my_pack_tool PRIVATE choppah::sample_tools choppah::adpcm)
```

Public headers are installed below `include/choppah/engine/`. The package exports `ChoppahSDK` and the targets `choppah::engine`, `choppah::math`, `choppah::adpcm`, `choppah::sample_tools`, and `choppah::akai_stretch`.

See [Akai-style cyclic stretching](docs/AKAI_CYCLIC_STRETCH.md) for the cyclic stretch, live and offline. See [Playback contexts](docs/PLAYBACK_CONTEXTS.md) for paired instance setup, [Device integration](docs/DEVICE_INTEGRATION.md) for lifecycle and memory guidance, [Public API reference](docs/API_REFERENCE.md) for the generated header index, and [Runnable examples](docs/EXAMPLES.md) for compile-tested integration code.

## Important constraints

- **Context boundary:** playback uses `brk_engine_context_size/alignment/init/reset/render` and `brk_*_ctx` functions. FX uses `brk_fx_context_size/init` and `brk_fx_*_ctx` functions. Stateful runtime calls require explicit caller-owned contexts; there are no default singleton instances or compatibility facades.
- **Rate/output:** fixed 44,100 Hz engine rate; mono floating-point render. Device mixing and output conversion are external.
- **Threading:** not generally thread-safe. Serialize control producers; the key-event queue is single-producer.
- **Memory:** break PCM, slice metadata and layer ADPCM are caller-owned and must outlive every engine reference. Each FX context needs its own aligned state block and unique DUB delay/pad-slot buffers when those features are used.
- **Platform boundary:** no audio backend, filesystem, pack storage or installer, MIDI transport, UI or device-specific integration is included.

Read [API contract](docs/API_CONTRACT.md) before integrating. The API reference is generated from the installed public headers and CI rejects a stale index. See [source provenance](docs/SOURCE_PROVENANCE.md) and [changelog](CHANGELOG.md).

## Versioning

The package version is declared in the root CMake project. Preview tags use `sdk-vX.Y.Z-preview.N`; stable releases use `sdk-vX.Y.Z`. The SDK release is independent of device firmware releases. Each consuming firmware/device release should record the exact SDK tag or commit it was validated against. The public context API is frozen; release/version changes do not authorize reintroducing legacy entry points or silently changing the context contract.

## License

MPL-2.0. See [LICENSE](LICENSE).

## Optional bass synthesis

A compact mono bass synthesizer is available as the independently linkable `choppah::synth` target. It provides SUB, 808, REESE, ACID, FM and FOLD engines without changing the break playback/FX context contract:

```cmake
find_package(ChoppahSDK CONFIG REQUIRED)
target_link_libraries(my_device_app PRIVATE choppah::synth)
```

See [Bass synthesis](docs/BASS_SYNTH.md) for caller-owned memory, controls, engine behavior and the firmware EDIT-page integration boundary.
