# Module guide

This guide explains where to look and how to consume the public modules. Public declarations live under `include/choppah/engine/`; implementation files live under `src/engine/`.

## Public headers

| Header | Use it for | Notes |
| --- | --- | --- |
| `brk.h` | Main playback engine, break descriptors, keys, pads, patterns, layers, events and render | Central API. Most applications start here. |
| `brk_fx.h` | FX types, chain/pad configuration, external work buffers, routing and meters | FX memory must be supplied by the application. |
| `brk_math.h` | Shared math and DSP primitives | Primarily support code for other modules; not a high-level instrument API. |
| `brk_split.h` | Offline/sample-preparation helpers for resampling, fades, chopping and role analysis | Preparation functions are not an audio backend. |
| `adpcm.h` | ADPCM decoder state and decode function | Caller supplies compressed input and decoded output storage. |

All public headers are C99 and provide C++ linkage guards. Include the namespaced path, for example:

```c
#include <choppah/engine/brk.h>
#include <choppah/engine/brk_fx.h>
```

## Recommended inclusion

- A normal player includes `brk.h` and `brk_fx.h`.
- A pack/sample loader may additionally include `adpcm.h` and `brk_split.h`.
- Include `brk_math.h` only when the application genuinely needs the exposed low-level math helpers. It is not a replacement for a general math library.

## What is not a module

The following are deliberately outside the SDK:
- sample file parsing and decoding other than the exposed ADPCM primitive;
- pack manifests, ZIP handling, download and installation;
- filesystem, persistence and settings migration;
- MIDI parsing, transport and device discovery;
- audio-device negotiation, stereo conversion and output;
- UI, display and controller abstractions.

Those belong in the device application or a separately versioned adapter/library.

## Source ownership

Treat `include/choppah/engine/*.h` as the public API. Treat `src/engine/*.c` as implementation. Do not include private source files from an application, patch internal structs, or depend on unlisted symbols. Report missing use cases as SDK API proposals rather than copying engine internals into a device repository.
