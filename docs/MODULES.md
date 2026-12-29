# Module guide

This guide explains where to look and how to consume the public modules. Public declarations live under `include/choppah/engine/`; implementation files live under `src/engine/`.

## Public headers and link targets

| Header | CMake target | Use it for | Notes |
| --- | --- | --- | --- |
| `brk.h` | `choppah::engine` | Shared break descriptors, settings/status types and engine declarations | Do not use legacy singleton/default-instance entry points; stateful runtime calls use `brk_context.h` and explicit contexts. |
| `brk_context.h` | `choppah::engine` | Caller-owned playback context size/alignment/init/reset/render and context-specific controls/events/layers | Required API for new integrations and all stateful playback operations. |
| `brk_fx.h` | `choppah::engine` | FX types, caller-owned FX context, chain/pad configuration, external work buffers, routing and meters | Pair one FX context with each playback context. |
| `brk_math.h` | `choppah::math` | Shared math and DSP primitives | Standalone utility target. |
| `brk_split.h` | `choppah::sample_tools` | Offline/sample-preparation helpers for resampling, fades, chopping and Slice Map analysis | Depends on `choppah::math`; not an audio backend. |
| `akai_stretch.h` | `choppah::akai_stretch` | Offline vintage Akai-style cyclic stretch/compress for caller-owned PCM | Independent sample-preparation component; the engine has it live (`brk_cyclic_ctx`). See [AKAI_CYCLIC_STRETCH.md](AKAI_CYCLIC_STRETCH.md). |
| `pack/pack.h` | `choppah::pack` | Reading `.chpk` packs and FM-1 install images from memory ([PACK_FORMAT.md](PACK_FORMAT.md)) | Stateless, no allocation; depends on `choppah::adpcm`, not on the engine. |
| `adpcm.h` | `choppah::adpcm` | ADPCM decoder state and decode function | Standalone; caller supplies compressed input and decoded output storage. |

All public headers are C99 and provide C++ linkage guards. Include the namespaced path, for example:

```c
#include <choppah/engine/brk_context.h>
#include <choppah/engine/brk_fx.h>
#include <choppah/engine/adpcm.h>
```

## Link only what you use

A player links the complete runtime:

```cmake
find_package(ChoppahSDK CONFIG REQUIRED)
target_link_libraries(my_player PRIVATE choppah::engine)
```

A pack/sample loader can link preparation and ADPCM utilities without pulling in the playback engine:

```cmake
find_package(ChoppahSDK CONFIG REQUIRED)
target_link_libraries(my_pack_tool PRIVATE choppah::sample_tools choppah::adpcm)
```

The exported CMake targets carry their public include paths and transitive dependencies. Do not manually cherry-pick source files.

## What is not a module

The following are deliberately outside the SDK:
- sample file parsing; opening, keeping, downloading and installing packs (`choppah::pack` reads one from memory);
- filesystem, persistence and settings migration;
- MIDI parsing, transport and device discovery;
- audio-device negotiation, stereo conversion and output;
- UI, display and controller abstractions.

Those belong in the device application or a separately versioned adapter/library.

## Source ownership

Treat `include/choppah/engine/*.h` and `include/choppah/pack/pack.h` as the public API. Treat `src/` as implementation. Do not include private source files from an application, patch internal structs, or depend on unlisted symbols. Report missing use cases as SDK API proposals rather than copying engine internals into a device repository.
