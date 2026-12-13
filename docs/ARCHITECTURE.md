# SDK architecture

## Design goal

CHOPPAH SDK is the portable C99 audio engine shared by device applications. It owns break playback, musical processing and FX; each device application owns the services around it.

The runtime has two explicit state domains: caller-owned playback contexts and caller-owned FX contexts. An adapter pairs one of each to form an instrument instance. The legacy APIs remain wrappers over one default playback and one default FX instance for existing consumers.

## Layer model

```text
Device application
  UI / controls / MIDI / files / sample packs / persistence
  Device adapter
    lifecycle, clock, storage, input, output, sample ownership
    |
    +--> Playback context (caller-owned)
    |      transport, slices, keys, pads, patterns, layers
    |      mono render + echo/reverb send buffers
    |
    +--> FX context (caller-owned, paired one-to-one)
           chain, routing, pads, DUB, meters, stereo process
    |
    v
  Caller-owned PCM, slice metadata, ADPCM sources and FX work buffers

CHOPPAH SDK
  choppah::core
    brk.c / brk_context.h / brk.h
    brk_fx.c / brk_fx.h
    |
    +--> choppah::adpcm
    +--> choppah::math
    +--> choppah::sample_tools (optional consumer utility)
```

## Component targets

| CMake target | Responsibility | Dependencies |
| --- | --- | --- |
| `choppah::core` | Playback contexts, transport, slices, pads, patterns, layers, FX contexts, routing, meters and render | `choppah::adpcm`, `choppah::sample_tools` |
| `choppah::adpcm` | IMA ADPCM decoding into caller-provided PCM | None |
| `choppah::math` | Shared deterministic math/DSP primitives | None |
| `choppah::sample_tools` | PCM resampling, fades, chopping, Slice Map analysis and role-list helpers | `choppah::math` |

These targets are exported by the installed `ChoppahCore` CMake package. A consumer can link a utility target without linking the playback engine. The `core` target remains the supported way to consume the runtime.

## Context and compatibility boundary

Playback contexts are opaque and caller-owned. Their memory size/alignment and initialization are queried through the public API; no heap allocation occurs in render. The FX context has its own storage and external pad/DUB work-memory requirements. Context-specific calls must always receive the matching instance; no global active-context pointer is used.

The old `brk_*` and `brk_fx_*` functions remain available as compatibility wrappers over default instances. New integrations should use explicit contexts consistently rather than mixing context-specific and default-instance calls.

The two context domains are not automatically bound together. The adapter owns the one-to-one pairing, tempo propagation, send-buffer wiring, FX event transfer and stereo output. See [Playback contexts](PLAYBACK_CONTEXTS.md).

## Device boundary

The SDK does not own an operating system, audio device, filesystem, MIDI port, display, controller, Bluetooth stack, network connection, or sample-pack format. A device adapter translates those services into calls to the engine.

Keep device-specific code out of the SDK:
- no SDL, ALSA, PortAudio, PortMaster, fm1-base or vendor SDK dependencies;
- no device-specific paths, flash addresses or controller mappings;
- no UI or application settings schema;
- no implicit file loading or allocation in the render path.

## Evolution

Preview releases may adjust APIs. Consumers must pin a version or immutable commit and test upgrades. A stable 1.x ABI is not promised until the context/lifecycle, memory sizing, threading and compatibility gates described in [API contract](API_CONTRACT.md) are resolved.
