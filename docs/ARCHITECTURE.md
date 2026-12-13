# SDK architecture

## Design goal

CHOPPAH SDK is the portable C99 audio engine shared by device applications. It owns break playback and musical processing; each device application owns the services around it.

The preview SDK exposes three independently linkable utility components. Playback and FX remain in one complete runtime target, but each subsystem now has caller-owned context state. Full instrument isolation requires one playback context paired with one FX context and separate external FX buffers.

## Layer model

```text
Device application
  UI / controls / MIDI / files / sample packs / persistence
  Device adapter
    audio callback, clock, storage, input, output, lifecycle
    |
    v
CHOPPAH SDK
  choppah::core
    playback + musical state       brk.c / brk.h
    effects and routing             brk_fx.c / brk_fx.h
    |
    +--> choppah::adpcm             adpcm.c / adpcm.h
    +--> choppah::math              brk_math.c / brk_math.h

  Optional utility components
    choppah::sample_tools           brk_split.c / brk_split.h
    (depends on choppah::math)
    |
    v
Caller-owned PCM, slice metadata, and caller-provided FX work buffers
```

## Component targets

| CMake target | Responsibility | Dependencies |
| --- | --- | --- |
| `choppah::core` | Playback, transport, slices, pads, patterns, layers, FX chain, routing, meters and render | `choppah::adpcm`, `choppah::sample_tools` |
| `choppah::adpcm` | IMA ADPCM decoding into caller-provided PCM | None |
| `choppah::math` | Shared deterministic math/DSP primitives | None |
| `choppah::sample_tools` | PCM resampling, fades, chopping, Slice Map analysis and role-list helpers | `choppah::math` |

These targets are exported by the installed `ChoppahCore` CMake package. A consumer can link a utility target without linking the playback engine. The `core` target remains the only supported way to consume the runtime.

## Device boundary

The SDK does not own an operating system, audio device, filesystem, MIDI port, display, controller, Bluetooth stack, network connection, or sample-pack format. A device adapter translates those services into calls to the engine.

Keep device-specific code out of the SDK:
- no SDL, ALSA, PortAudio, PortMaster, fm1-base or vendor SDK dependencies;
- no device-specific paths, flash addresses or controller mappings;
- no UI or application settings schema;
- no implicit file loading or allocation in the render path.

## Runtime limitation

Playback and FX each expose caller-owned context APIs; legacy calls still use one default instance per subsystem. The context types are not separate CMake targets: `choppah::core` remains the complete runtime. Pair contexts explicitly and serialize control producers; see [Playback context API](PLAYBACK_CONTEXT_API.md) and [State ownership audit](STATE_OWNERSHIP_AUDIT.md).

## Evolution

Preview releases may adjust APIs. Consumers must pin a version or immutable commit and test upgrades. A stable 1.x ABI is not promised until the context/lifecycle, memory sizing, threading and compatibility gates described in [API contract](API_CONTRACT.md) are resolved.
