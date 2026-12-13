# SDK architecture

## Design goal

CHOPPAH SDK is the portable C99 audio engine shared by device applications. It is deliberately smaller than a firmware or a complete instrument application. It owns break playback and musical processing; each device application owns the services around it.

The SDK is currently a **single process-global engine**, not a collection of independently instantiable DSP objects. Its source is divided into cohesive modules, but those modules are linked together as one engine. Do not interpret the file boundaries as independently supported libraries.

## Layer model

```text
Device application
  UI / controls / MIDI / files / sample packs / persistence
  Device adapter
    audio callback, clock, storage, input, output, lifecycle
    |
    v
CHOPPAH SDK (C99, fixed 44.1 kHz engine)
  playback + musical state       brk.c / brk.h
  effects and routing             brk_fx.c / brk_fx.h
  DSP math primitives             brk_math.c / brk_math.h
  break/slice preparation         brk_split.c / brk_split.h
  IMA ADPCM decode                 adpcm.c / adpcm.h
    |
    v
Caller-owned PCM, slice metadata, and caller-provided FX work buffers
```

The arrows are ownership boundaries, not a promise that the engine can be linked without its supporting modules.

## Module responsibilities

| Module | Responsibility | Public entry points |
| --- | --- | --- |
| Break engine | Playback, transport, slices, pads, patterns, overlays/layers, status and render | `brk_*`, selected role helpers |
| FX engine | FX chain, pad FX, routing, meters, delay/reverb storage and overload handling | `brk_fx_*`, `brk_mbc_*` |
| Math | Small deterministic math/DSP primitives shared by the engine and FX | `brk_*` math helpers |
| Split/preparation | PCM resampling, fades, chopping and slice-role analysis helpers | `brk_sp_*`, `roles_*` |
| ADPCM | IMA ADPCM decoding into caller-provided PCM | `adpcm_decode` |

The exact declarations and constants in the installed headers are authoritative. This table is a navigation aid, not a substitute for header documentation.

## Dependency and linking model

The supported CMake package currently exports one static target:

- Package: `ChoppahCore`
- Target: `choppah::core`
- Public include root: `<choppah/engine/...>`

Link the whole target. The current source modules share internal types, state and call paths; separate per-module link targets are not a supported configuration. The modularity guarantee today is source/header organization and API ownership, not independent linkability.

A future release may split independently useful utilities into optional targets only after their dependency graph and public contracts are proven. Until then, a consumer should not cherry-pick source files or compile the SDK's `.c` files itself.

## Device boundary

The SDK does not own an operating system, audio device, filesystem, MIDI port, display, controller, Bluetooth stack, network connection, or sample-pack format. A device adapter translates those services into calls to the engine.

Keep device-specific code out of the SDK:
- no SDL, ALSA, PortAudio, PortMaster, fm1-base or vendor SDK dependencies;
- no device-specific paths, flash addresses or controller mappings;
- no UI or application settings schema;
- no implicit file loading or allocation in the render path.

## Evolution

Preview releases may adjust APIs. Consumers must pin a version or immutable commit and test upgrades. A stable 1.x ABI is not promised until the context/lifecycle, memory sizing, threading and compatibility gates described in [API contract](API_CONTRACT.md) are resolved.
