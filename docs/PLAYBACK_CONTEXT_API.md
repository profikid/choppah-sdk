# Playback context API

The SDK preview exposes independent caller-owned playback contexts alongside the existing legacy single-instance facade.

## Initialize storage

Include `choppah/engine/brk_context.h`. Query the size and alignment for the exact SDK build you ship:

```c
size_t bytes = brk_engine_context_size();
size_t alignment = brk_engine_context_alignment();

/* Allocate bytes of storage aligned to alignment using your platform allocator. */
void *storage = platform_aligned_allocate(alignment, bytes);
brk_engine_context_t *engine = brk_engine_context_init(storage, bytes);
if (!engine) {
    /* Storage was too small or incorrectly aligned. */
}
```

The SDK does not allocate or free the storage. Keep it at a stable address for the lifetime of the context. Do not copy or relocate an initialized context: its key lanes contain pointers into its own voice arrays and active indices. Initialization copies a private defaults template and rebinds those pointers to the caller's storage.

## Control and render

Use the context-specific form of each stateful API. The legacy form remains available and continues to target the default context.

```c
brk_set_break_ctx(engine, &break_descriptor);
brk_tempo_ctx(engine, 128.0f);
brk_pitch_ctx(engine, 0.0f);
brk_seed_ctx(engine, 0x12345678u);
brk_play_ctx(engine, 1);

/* In the audio callback: mono float output, no allocation or blocking. */
brk_engine_context_render(engine, output, frames);
```

The header declares the full `brk_*_ctx` family for transport, break handoff, pattern, key/pad/chromatic events, MIDI clock, role/drum events, layer sources/voices and status readers. Use the same context for every operation belonging to one playback instance.

## Reset and lifetime

Call `brk_engine_context_reset(engine)` only while the render consumer is stopped. It mirrors the existing `brk_init()` reset semantics, clears layer source registrations and restores playback defaults. Register layer sources again after reset.

Break PCM, slice metadata and layer ADPCM source data remain caller-owned. Keep them valid until the context can no longer reference them through playback, pending swaps, crossfades or scheduled handovers. The context has no destroy function; release storage only after rendering has stopped and all referenced data has reached its final use.

## Pairing with FX

Playback and FX contexts are separate opaque objects. For a complete instrument instance, pair one playback context with one FX context, then bind unique echo/reverb send buffers, DUB delay memory and pad-slot buffers. Do not share writable FX buffers between instances. The current playback isolation test covers two playback contexts; an end-to-end paired playback+FX stress test remains a release gate.

## Threading and real-time contract

- Use one serialized control producer and one audio render consumer per context.
- The key-event queue is single-producer. Serialize UI and MIDI producers in the adapter.
- Do not assume arbitrary concurrent setters are safe; `volatile` is not a portable synchronization primitive.
- Render performs no allocation, file I/O, blocking lock acquisition or sample loading.
- Query size/alignment from the exact pinned SDK revision. Preview releases do not promise a stable ABI.
