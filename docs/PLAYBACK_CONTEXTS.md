# Playback and FX contexts

The SDK runtime is context-only. One playback context owns transport, voices, keys, pads, pattern, layer runtime and event queues. One FX context owns its effect chain, routing, reverb and FX runtime. A device adapter pairs one of each to form an instrument instance.

There are no legacy default instances or compatibility wrappers. Every stateful runtime call must use the explicit context belonging to that instrument.

## 1. Allocate and initialize playback state

Playback storage is opaque. Query both size and alignment; do not allocate or inspect the private struct. The following C99 helper keeps the original allocation pointer so it can be freed later:

```c
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <choppah/engine/brk_context.h>
#include <choppah/engine/brk_fx.h>

static void *align_up(void *memory, size_t alignment)
{
    uintptr_t p = (uintptr_t)memory;
    return (void *)(((p + alignment - 1u) / alignment) * alignment);
}

/* Keep raw_play/raw_fx; free those original pointers, not the aligned addresses. */
static int allocate_contexts(void **raw_play, brk_engine_context_t **play,
                             void **raw_fx, brk_fx_context_t **fx)
{
    size_t play_bytes = brk_engine_context_size();
    size_t play_align = brk_engine_context_alignment();
    size_t fx_bytes = brk_fx_context_size();

    *raw_play = malloc(play_bytes + play_align - 1u);
    *raw_fx = malloc(fx_bytes + 7u);
    if (!*raw_play || !*raw_fx)
        return 0;

    *play = brk_engine_context_init(align_up(*raw_play, play_align), play_bytes);
    *fx = brk_fx_context_init(align_up(*raw_fx, 8u), fx_bytes);
    return *play != NULL && *fx != NULL;
}
```

The FX context requires 8-byte alignment. Playback initialization checks the reported alignment and byte count and returns NULL for invalid storage. Neither initializer allocates heap memory internally.

## 2. Bind per-instance audio buffers

The playback context retains the send-buffer pointers, so those arrays must remain alive and large enough for the largest render block:

```c
#define AUDIO_BLOCK 256u

static float dry[AUDIO_BLOCK];
static float echo[AUDIO_BLOCK];
static float verb[AUDIO_BLOCK];
static float left[AUDIO_BLOCK];
static float right[AUDIO_BLOCK];

brk_sends_ctx(playback, echo, verb);
brk_fx_tempo_ctx(fx, 136.9f);
```

In a multi-instance application, these buffers belong to each instance. Do not reuse the same writable send/output buffers for two callbacks that can overlap.

## 3. Render a paired instance

The adapter runs the playback renderer first, then consumes its mono output and sends through the matching FX context:

```c
void render_block(brk_engine_context_t *playback, brk_fx_context_t *fx,
                  float *dry, float *echo, float *verb,
                  float *left, float *right, uint32_t frames)
{
    brk_engine_context_render(playback, dry, frames);
    brk_fx_process_ctx(fx, dry, NULL, echo, verb, NULL,
                       left, right, frames, 0u);
}
```

Call `brk_fx_tempo_ctx()` when the playback tempo changes. Configure the chain with `brk_fx_set_ctx()`; use `brk_fx_route_ctx()`, `brk_fx_buses_ctx()` (four buses and MASTER in place of its slot order), `brk_fx_sources_ctx()` and `brk_fx_layer_ctx()` for the optional routing paths.

For BAND GATE's STEP and SLICE triggers, read the matching playback context's events after its render and pass them to `brk_fx_hits_ctx()` before processing that block:

```c
uint16_t step_offsets[32], role_offsets[32];
uint8_t step_indices[32], role_bits[32];
uint32_t steps = brk_step_events_ctx(playback, step_offsets, step_indices, 32u);
uint32_t roles = brk_role_events_ctx(playback, role_offsets, role_bits, 32u);
brk_fx_hits_ctx(fx, step_offsets, step_indices, steps,
                role_offsets, role_bits, roles);
```

## 4. Optional FX work buffers

Each FX context embeds its core and reverb state, but some features use application-provided memory:

- Pad slot state: allocate `BRK_FX_POOL_ST * BRK_PAD_ST_BYTES` bytes and bind them with `brk_fx_pad_buffer_ctx(fx, memory)`. If omitted, the external pad slots/pad voices are unavailable.
- DUB delay lines: allocate an `int16_t` buffer and bind it with `brk_fx_delay_buffer_ctx(fx, memory, sample_count)`. The count is in 16-bit samples; the effective delay duration is based on the supplied buffer size. Insufficient memory leaves the DUB lines unavailable.

Give each FX context unique writable buffers. Rebind them after reinitializing the FX context. The API currently does not expose a dedicated DUB minimum-size query; treat the selected buffer size as an explicit device memory-budget decision and verify availability with `brk_fx_dub_available_ctx()`.

## 5. Lifecycle and ownership

- Stop the audio callback before calling `brk_engine_context_reset()` or reinitializing either context.
- Resetting playback restores defaults and clears layer runtime; re-register layer sources afterward.
- Reinitializing FX resets its chain state and invalidates external pad/DUB bindings; bind them again.
- Break PCM, slice metadata and layer ADPCM are caller-owned. Keep them valid through the final render/handoff that can reference them.
- Send buffers are non-owning pointers stored in playback context. Keep them alive while rendering.
- Free context storage and work buffers only after audio has stopped and no engine references remain.

## 6. Threading and real-time constraints

Use one serialized control/main-loop producer for each instance and one audio render consumer. The key-event queue retains a single-producer contract; serialize UI/MIDI input in the adapter. `volatile` does not establish C memory-model synchronization.

No heap allocation, file I/O, decompression, network access, blocking lock, or unbounded logging belongs in render. Keep blocks bounded and measure worst-case CPU and memory on the actual target.

## 7. Isolation evidence

`tests/engine/test_contexts.c` initializes two caller-owned playback contexts and two FX contexts. It compares isolated playback+FX output against alternating interleaved blocks, sample-for-sample, while routing each playback context's echo/reverb sends to its own FX context. It also tests playback reset/rebinding, Slice Map role-event isolation, layer-loop activation/source isolation and one-shot output isolation under interleaved rendering, and paired FX contexts with independent DUB and external pad-state buffers.

This is portable host/AArch64 regression evidence, not a substitute for a physical device soak test or validation of a particular operating system/audio backend.
