# SDK architecture

## Design goal

CHOPPAH SDK is the portable C99 audio engine shared by device applications. It owns break playback, musical processing and FX; each device application owns the services around it.

The runtime has two explicit state domains: caller-owned playback contexts and caller-owned FX contexts. An adapter pairs one of each to form an instrument instance. This context-only boundary is the frozen public runtime architecture.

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
  choppah::engine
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
| `choppah::engine` | Playback contexts, transport, slices, pads, patterns, layers, FX contexts, routing, meters and render | `choppah::adpcm`, `choppah::sample_tools` |
| `choppah::adpcm` | IMA ADPCM decoding into caller-provided PCM | None |
| `choppah::math` | Shared deterministic math/DSP primitives | None |
| `choppah::sample_tools` | PCM resampling, fades, chopping, Slice Map analysis and role-list helpers | `choppah::math` |
| `choppah::akai_stretch` | Offline vintage Akai-style cyclic stretch/compress for caller-owned PCM | None |

These targets are exported by the installed `ChoppahSDK` CMake package. A consumer can link a utility target without linking the playback engine. The `engine` target is the supported way to consume the runtime.

## Context boundary

Playback and FX contexts are opaque and caller-owned. Their memory size/alignment and initialization are queried through the public API; no heap allocation occurs in render. The FX context has its own storage and external pad/DUB work-memory requirements. Every stateful call takes its context explicitly. The SDK contains no default engine instance, compatibility singleton, wrapper or implicit active-context pointer.

The two context domains are not automatically bound together. The adapter owns the one-to-one pairing, tempo propagation, send-buffer wiring, FX event transfer and stereo output. See [Playback contexts](PLAYBACK_CONTEXTS.md).

## Device boundary

The SDK does not own an operating system, audio device, filesystem, MIDI port, display, controller, Bluetooth stack, network connection, or pack storage. It does define the pack format and read it from memory (`choppah::pack`, [PACK_FORMAT.md](PACK_FORMAT.md)), apart from the engine. A device adapter translates those services into calls to the engine.

Keep device-specific code out of the SDK:
- no SDL, ALSA, PortAudio, PortMaster, fm1-base or vendor SDK dependencies;
- no device-specific paths, flash addresses or controller mappings;
- no UI or application settings schema;
- no implicit file loading or allocation in the render path.

## Evolution

The public context API is frozen. Maintain the current boundary rather than restarting broad decomposition or introducing abstraction layers for their own sake. Internal refactors, correctness fixes, tests, documentation and evidence-backed memory/performance improvements are allowed when they preserve behaviour and the public contract. Additive public API changes need a concrete consumer requirement and maintainer approval; breaking changes need an explicitly agreed migration plan.

The freeze applies to the SDK public API and architecture, not to product development. CHOPPAH firmware, CHOPPAH Boy and Hub remain active and can continue shipping features independently. Their device-specific work belongs in their respective repositories and adapters.
