# API contract — preview 0.2.x

This document describes the current public contract. The installed headers remain authoritative for exact declarations, ranges and call semantics.

## Stability level

The SDK is a **0.2.x preview**. Source/API adjustments may occur before 1.0. No stable ABI, binary compatibility or semantic compatibility guarantee is made for preview consumers. Pin an immutable commit or release tag and validate upgrades.

## Runtime model

- The engine is a process-global, single-instance C API. Calls such as `brk_init()`, `brk_play()` and the `brk_*` setters operate on shared static state.
- There is no opaque engine context, supported multi-instance mode, or general create/destroy lifecycle.
- The base render rate is fixed at 44,100 Hz (`BRK_SR`).
- The engine renders mono floating-point break audio. Stereo routing, device mixing and output conversion belong to the device adapter.
- The SDK is a C99 library. Public headers provide C++ linkage guards; this does not constitute a stable C++ ABI.

## Modules and linking

The public source is divided into five logical modules: break engine, FX, math, split/preparation and ADPCM. They are **not independently linkable components** in this preview. The supported package is the complete static target `choppah::core`. See [Architecture](ARCHITECTURE.md) and [Module guide](MODULES.md).

## Threading and real-time use

The intended model is one serialized control/main-thread producer and one audio render consumer, following the publication rules documented in the headers.

- This is not a general-purpose thread-safe API.
- Do not call arbitrary setters concurrently from multiple threads.
- The key-event queue is single-producer; serialize UI and MIDI producers in the adapter.
- Do not allocate, perform file I/O, decompress samples, block on locks, access devices, or perform network operations in the audio callback.
- Keep callback frame counts bounded and measure the target under worst-case FX settings.

## Memory ownership

Break descriptors refer to PCM and slice metadata owned by the caller. Those buffers must remain valid for every render, playback, crossfade and scheduled handover that can reference them. A pointer change does not itself prove that the old allocation is safe to release.

The consumer supplies FX memory through the public functions in `brk_fx.h`. Use the sizing/alignment requirements and lifetime comments in the pinned header. Keep supplied memory stable for the entire period in which the FX engine can access it.

ADPCM decode writes into caller-provided output storage. The caller owns input and output buffers and is responsible for validating lengths and ensuring the destination is large enough.

## Portability boundary

The portable SDK is the C99 engine only. It does not define:
- an audio backend, callback ABI or device sample-rate negotiation;
- stereo output routing or application master mixing;
- a filesystem, asynchronous storage or sample-loading service;
- a pack format, ZIP handling, download or installation workflow;
- MIDI transport, device discovery or hot-plug lifecycle;
- display, input, controller, Bluetooth or network services;
- a stable C++ platform ABI.

A device adapter owns these responsibilities and keeps the render callback bounded.

## Error handling and validation

The preview API is predominantly low-level C functions and caller-owned buffers; it does not provide a universal error object or allocation layer. Validate sample descriptors and all lengths at the application boundary. Check return values where a public function provides one, and treat unsupported input as an application-level error rather than assuming the engine sanitizes arbitrary data.

## 1.0 readiness gates

Before declaring a stable 1.0 contract, the project must decide and document:
1. whether process-global state remains or an opaque multi-instance context is introduced;
2. a formal control-thread/audio-thread publication model and queue semantics;
3. explicit buffer sizing, alignment and ownership APIs for all externally supplied memory;
4. supported render rates and channel model;
5. error reporting and invalid-input behaviour;
6. source/ABI compatibility policy and automated API compatibility checks;
7. device-independent regression fixtures for audio and musical behaviour.

Until those gates are met, consumers should pin preview versions and avoid depending on undocumented implementation details.
