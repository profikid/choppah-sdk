# API contract — context-only runtime

This document describes the current public contract. Installed headers remain authoritative for exact declarations, ranges and call semantics.

## Stability and freeze policy

The public runtime API is **frozen at the explicit caller-owned playback/FX context boundary**. This is a deliberate architectural/API freeze after migration of the supported consumers. It is not a promise of a stable binary ABI, nor does it mean the engine implementation or consuming products are feature-frozen.

- New integrations must use caller-owned playback and FX contexts and the `*_ctx` stateful API.
- The removed legacy singleton/default-instance functions, compatibility facades and implicit active-context state must not be reintroduced.
- Do not reopen broad API redesigns, compatibility layers or architectural decomposition without a concrete correctness, memory, performance or portability case and explicit maintainer approval.
- Bug fixes, internal refactors, tests, documentation and measured performance/memory improvements remain welcome when they preserve the public contract.
- Additive public API changes require a concrete consumer need, documentation, tests and explicit maintainer approval. Breaking changes require a separately agreed migration/versioning plan.
- Consumers pin an immutable SDK commit or release tag and validate upgrades. No stable binary ABI guarantee is implied by this freeze.

See [API freeze policy](API_FREEZE_POLICY.md) for the maintainer and consumer rules.

## Runtime model

- Playback exposes an opaque caller-owned `brk_engine_context_t` through `brk_context.h`. Query size/alignment, provide storage, initialize/reset it, render it, and use the context-specific `brk_*_ctx` control/event/layer APIs.
- FX exposes an opaque caller-owned `brk_fx_context_t` through `brk_fx.h`. Query its size, provide 8-byte-aligned storage, initialize it, and use the `brk_fx_*_ctx` family.
- Pair one FX context with one playback context. Do not share mutable FX contexts, send buffers, pad-slot state or DUB delay memory between playback instances.
- There are no legacy default instances, singleton wrappers or implicit active-context calls.
- The base render rate is fixed at 44,100 Hz (`BRK_SR`). Playback renders mono floating-point break audio; the FX chain outputs stereo floating-point audio.
- The SDK is a C99 library. Public headers provide C++ linkage guards; this does not constitute a stable C++ ABI.

See [Playback contexts](PLAYBACK_CONTEXTS.md) for allocation, pairing, buffer and callback examples.

## Playback context memory

The caller owns playback context storage. Use `brk_engine_context_size()` and `brk_engine_context_alignment()`; allocate at least the reported size with the reported alignment, then call `brk_engine_context_init(memory, bytes)`. Initialization returns NULL for invalid size/alignment and performs no heap allocation.

`brk_engine_context_reset()` must be called while rendering is stopped. It restores playback defaults and clears layer runtime; layer sources must be registered again. Reset does not free caller-owned PCM/ADPCM or work buffers. The audio render path is allocation-free and non-blocking.

## FX context and external work memory

The caller owns FX context storage. Query `brk_fx_context_size()`, provide at least that many bytes with 8-byte alignment, then call `brk_fx_context_init()`. There is no destroy function; release the storage only after it is no longer used.

Each FX context may also need unique external buffers:

- Pad slot state: `BRK_FX_POOL_ST * BRK_PAD_ST_BYTES` bytes passed to `brk_fx_pad_buffer_ctx()`. If omitted, external pad slots and pad voices are unavailable.
- DUB delay memory: caller-owned `int16_t` storage passed to `brk_fx_delay_buffer_ctx()`. Its `n` argument is a count of 16-bit samples. The available delay length is derived from the supplied memory; insufficient memory disables the DUB lines.
- Source/layer PCM referenced by `brk_fx_sources_ctx()` and `brk_fx_layer_ctx()` remains caller-owned.

Do not share writable buffers between contexts. Reinitializing an FX context invalidates its external buffer bindings; bind them again afterward. Reverb history is embedded in the FX context.

## Threading and real-time use

The intended model is one serialized control/main-thread producer and one audio render consumer, following the publication rules documented in the headers.

- This is not a general-purpose thread-safe API.
- Use one consistent playback context for all controls, events, sends and render calls belonging to that instance.
- Serialize UI and MIDI producers in the adapter; the key-event queue retains its single-producer contract.
- `volatile` does not provide portable C memory-model synchronization.
- Do not allocate, perform file I/O, decompress samples, block on locks, access devices, or perform network operations in the audio callback.
- Keep callback frame counts bounded and measure the target under worst-case FX settings.

## Memory ownership

Break descriptors refer to caller-owned PCM and slice metadata. Layer sources refer to caller-owned ADPCM. Keep those buffers valid through every render, crossfade, queued event and scheduled handover that can reference them. A pointer change does not itself prove that the old allocation is safe to release.

Playback send buffers passed to `brk_sends_ctx()` are non-owning pointers retained by the playback context. They must remain valid and sized for the largest render block until replaced or the context is no longer rendered.

The consumer supplies FX pad/DUB memory through the public functions in `brk_fx.h`. Use the sizing/alignment requirements and lifetime comments in the pinned header. Keep supplied memory stable for the entire period in which the FX engine can access it.

ADPCM decode writes into caller-provided output storage. The caller owns input and output buffers and is responsible for validating lengths and ensuring the destination is large enough.

## Portability boundary

The portable SDK is the C99 engine only. It does not define:
- an audio backend, callback ABI or device sample-rate negotiation;
- device mixing, stereo conversion or application master output;
- a filesystem, asynchronous storage or sample-loading service;
- pack storage, download or installation (reading one from memory is `choppah::pack`, beside the engine);
- MIDI transport, device discovery or hot-plug lifecycle;
- display, input, controller, Bluetooth or network services;
- a stable C++ platform ABI.

A device adapter owns these responsibilities and keeps the render callback bounded.

## 1.0 readiness gates

Before declaring a stable 1.0 contract, the project must decide and document:
1. a formal control-thread/audio-thread publication model and queue semantics;
2. explicit buffer sizing, alignment and ownership APIs for every externally supplied memory block, including a queryable DUB minimum/size policy;
3. supported render rates and channel model;
4. error reporting and invalid-input behaviour;
5. source/ABI compatibility policy and automated API compatibility checks;
6. device-independent regression fixtures for musical behaviour and long-run playback+FX integration.

The API freeze does not waive these readiness gates. Until they are met, consumers should pin preview versions and avoid depending on undocumented implementation details.

## Optional bass synthesizer component

The SDK also exposes an additive, independently linkable `choppah::synth` target through `choppah/synth/bass.h`. It is not part of the break playback/FX context pair and does not change that API contract.

- Bass voice memory is caller-owned and queried with `bass_context_size()` / `bass_context_alignment()`.
- One context is one mono voice. Separate contexts are independent.
- Rendering is fixed at 44,100 Hz and writes caller-owned mono float output.
- Control calls and rendering must be serialized by the consumer; live UI changes should be handed to the audio thread through the application's existing command mechanism.
- The render path is allocation-free and contains no platform I/O, locks or device dependencies.
- See [Bass synthesis](BASS_SYNTH.md) for engine and parameter details.
