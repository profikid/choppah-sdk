# FX Runtime Context Migration Audit

**Status:** public FX and playback context APIs are available in SDK preview 0.2.x. Paired playback+FX isolation has sample-for-sample host regression coverage. Broader routing combinations, long-duration operation and physical-target validation remain.

## Current ownership

The FX implementation defines an opaque caller-owned brk_fx_context_t. Its private implementation owns:

| Owner | Contents |
|---|---|
| fx_control_state_t | FX settings mailbox, tempo and wet override |
| fx_slot_state_pool_t | Built-in slot DSP state, external slot/pad state pointers, per-slot modulation/RNG/meters, slot config, pad settings/render copies, gates/peaks/busy flags, FXX/MBC settings and pending hit input |
| fx_master_state_t | Limiter envelope, DJ filter position and master DJ filter integrators |
| fx_load_state_t | Overload signal, shed level and recovery countdown |
| reverb_state_t | Plate delay memory, line cursors, damping/history, interpolation and plate parameters |
| dub_pool_t | DUB line descriptors, caller-backed delay memory/capacity, per-instance parameters, pad send history and selected chain DELAY slot |
| fx_route_state_t | Layer/source pointers, source slot positions, DJ mask, wet shares, pad level and output trim |

The per-call fx_block_state_t snapshots hit inputs and holds sample index, first-reverb selection and per-sample sends. fx_runtime_context_t is a non-owning render view over one owning FX context.

## Public API and compatibility

- brk_fx_context_size() reports required storage size.
- brk_fx_context_init(memory, bytes) validates non-null storage, capacity and 8-byte alignment, initializes defaults and returns an opaque context pointer.
- Stateful FX operations have brk_fx_*_ctx variants for settings, routing, sources/layer, pads, DUB buffers/settings, metering, overload controls and processing.
- Existing brk_fx_* functions remain compatibility wrappers over the default static FX context. No active-global-context pointer is used.
- Context memory belongs to the caller. There is no destroy function; releasing the storage ends its lifetime.
- Reverb memory is part of the context. DUB delay memory and external pad-slot state remain caller-provided and must be unique per context. PCM/layer source pointers remain caller-owned.

## Validation currently in place

- Existing full FX regression suite runs through the legacy default-context wrappers.
- A three-context FX regression applies a DRIVE chain to one context, renders two untouched contexts with the same input, and verifies those two outputs remain sample-identical.
- `tests/engine/test_contexts.c` pairs two caller-owned playback contexts with two FX contexts. Isolated playback→FX output is compared sample-for-sample with alternating interleaved blocks, using distinct tempo, DSP chains and echo/reverb send buffers.
- The same playback suite covers two-context layer-loop source registration/configuration/activation and one-shot source registration/output routing with interleaved sample-for-sample isolation, plus reset/rebinding and Slice Map role-event isolation.
- Two FX contexts bind independent DUB delay pools; clearing one pool leaves the other available. Two more independent pad-state pools are exercised by rendering DRIVE pad voices, verifying writes and pad-busy state remain isolated in both directions.
- The chain-DUB render path now checks availability through its owning `fx_runtime_context_t`, not the legacy default FX singleton. Two contexts with distinct tempo/feedback render audible DUB tails and remain sample-identical when interleaved; the test also checks the isolated tails are non-silent.
- Two FX contexts bind separate fill/loop/shot source arrays and route them at distinct chain positions. Each produces non-silent output, and isolated renders match interleaved renders sample-for-sample.
- Two FX contexts run independent DRIVE and CRUNCH pad voices with separate external state pools and distinct input signals. Both produce non-silent output and remain sample-identical when interleaved.
- Host regression, ASan/UBSan and AArch64 cross-build pass for the playback/layer/FX external-buffer isolation suite.
- Remaining gaps are exhaustive layer/FX route combinations (including every pad target/send combination and simultaneous pad voices), long-duration operation, concurrent control publication and physical-target performance/soak validation.

## Remaining scope

Playback/transport now has a separate opaque caller-owned `brk_engine_context_t` (see `docs/PLAYBACK_CONTEXTS.md`). Pair one playback context with one FX context and unique send/output/work buffers. The public legacy APIs remain wrappers over default instances. The paired regression demonstrates independent caller-owned instrument instances for the covered playback and FX paths, including pad-state ownership, audible chain-DUB tail isolation and routed fill/loop/shot source isolation. Exhaustive routing remains an explicit validation gate.

## Threading and memory contract

- Use one serialized control producer and one render consumer per FX context. Do not issue simultaneous render calls on one context or multiple unsynchronized control writers.
- volatile fields preserve the existing target-side publication pattern but are not, by themselves, portable synchronization primitives.
- No heap allocation occurs in the FX process call.
- Bind separate DUB delay buffers and pad-slot state buffers to each context. Do not share writable external buffers between contexts. The isolation suite exercises both external buffer families for ownership/binding isolation and sample-for-sample chain-DUB tail equivalence; it does not yet prove every pad routing combination.
- Keep layer/source PCM alive until the context can no longer reference it.
- brk_fx_context_init fully initializes caller storage. Reinitializing an existing context invalidates prior external buffer bindings; bind those buffers again.
