# Device integration guide

This guide describes the boundary between the portable engine and a device application. It is backend-neutral; it does not prescribe SDL2, ALSA, PortMaster, fm1-base or another platform.

## 1. Consume the package

```cmake
find_package(ChoppahSDK CONFIG REQUIRED)
target_link_libraries(my_device_app PRIVATE choppah::engine)
```

Do not compile `src/engine/*.c` directly in the application. The package target carries the include path and platform math-library dependency.

## 2. Keep an adapter boundary

The device-owned adapter is responsible for:
- creating/destroying caller-owned playback and FX storage;
- pairing exactly one FX context with each playback context;
- providing the audio callback and converting stereo float output to the device format;
- translating device controls/MIDI into context-specific engine calls;
- loading and owning break/sample data and layer ADPCM sources;
- allocating FX pad/DUB work buffers and playback send/output buffers;
- coordinating sample replacement so buffers are never freed while referenced;
- exposing device errors and timing diagnostics to the application.

Do not put device handles, file paths, UI state or platform structs in SDK-facing public data.

## 3. Initialize a paired instance

Use `brk_engine_context_size()` and `brk_engine_context_alignment()` for playback storage. Use `brk_fx_context_size()` and 8-byte-aligned storage for FX. Keep the original allocation pointers so they can be freed after audio has stopped. Then:

1. Initialize the playback context with `brk_engine_context_init()`.
2. Initialize its FX context with `brk_fx_context_init()`.
3. Bind long-lived echo/reverb send buffers using `brk_sends_ctx()`.
4. Configure FX tempo and chain using `brk_fx_tempo_ctx()` and `brk_fx_set_ctx()`.
5. Optionally bind unique pad-slot and DUB delay memory using `brk_fx_pad_buffer_ctx()` and `brk_fx_delay_buffer_ctx()`.
6. Register the break descriptor and layer sources; their PCM/ADPCM buffers remain caller-owned.
7. Start the device audio stream only after all callback-visible state is valid.

See [Playback contexts](PLAYBACK_CONTEXTS.md) for a C99 allocation and callback example.

## 4. Audio callback rules

For each bounded block, the adapter:
1. calls `brk_engine_context_render(playback, dry, frames)`;
2. optionally retrieves step/role events and passes them to `brk_fx_hits_ctx()` for BAND GATE triggers;
3. calls `brk_fx_process_ctx(fx, dry, thru, echo, verb, post, left, right, frames, pads)`;
4. converts/mixes the stereo output for the device.

Use the same playback context for its controls, event reads, sends and render. Use the matching FX context for its settings, routing, event inputs and process. Never share writable state or send buffers between instances.

Never perform file I/O, decompression, network access, heap allocation, blocking locks, unbounded logging, or device reconfiguration in the audio callback.

## 5. Sample ownership and handover

Break descriptors refer to caller-owned PCM and slice data. Layer sources refer to caller-owned ADPCM. Keep current and pending buffers alive while playback, crossfade, queued events or a scheduled handover can still reference them.

A safe replacement strategy is:
1. Load/decode the new sample into a separate buffer off the audio thread.
2. Validate its length, slices and metadata.
3. Publish/schedule the new descriptor through the supported context API.
4. Wait for the engine's documented handover/completion condition.
5. Only then recycle the old buffer.

Do not assume that changing a pointer immediately makes the previous buffer safe to free. Follow the semantics documented beside the relevant API in `brk.h` and `brk_context.h`.

## 6. FX work memory

Each FX context owns its internal DSP/reverb state. The application supplies:
- `BRK_FX_POOL_ST * BRK_PAD_ST_BYTES` bytes for external pad slots through `brk_fx_pad_buffer_ctx()`;
- an `int16_t` DUB delay buffer through `brk_fx_delay_buffer_ctx()`; the `n` argument is a count of 16-bit samples and the effective delay length depends on the supplied size.

Give each context separate buffers with suitable alignment and lifetime. Reinitializing the FX context invalidates those bindings; bind them again afterward. Do not copy FM-1 memory budgets into another target without measuring peak use and testing the worst-case configuration.

## 7. Threading

The intended model is one serialized control/main-thread producer and one audio render consumer. The key-event queue is single-producer; serialize UI and MIDI producers in the adapter. `volatile` is not a portable synchronization primitive. Do not assume arbitrary control calls are thread-safe.

## 8. Validation checklist

Before shipping a device integration, test at least:
- clean configure/build against the exact SDK pin;
- initialization, reset and shutdown/reinitialization policy for both contexts;
- two paired instances rendering in alternating order without state bleed;
- silence/start/stop and sustained playback;
- slice/key triggering, release, layer loops and shots;
- tempo and pitch changes, including FX tempo propagation;
- FX chain, reverb/delay and pad FX under worst-case settings;
- sample replacement while playing, including crossfade/handover;
- malformed, empty and maximum-supported sample inputs at the loader boundary;
- audio callback load, underruns and memory high-water mark;
- device sleep/resume and audio-device loss/recovery;
- long-duration soak with no leaks, stale sample pointers or audio dropouts.

Record the SDK tag/commit, compiler, target architecture, audio format, sample-rate conversion policy and device/OS version in the integration's release notes.
