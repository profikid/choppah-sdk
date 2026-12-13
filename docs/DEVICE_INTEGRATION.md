# Device integration guide

This guide describes the boundary between the portable engine and a device application. It is intentionally backend-neutral; it does not prescribe SDL2, ALSA, PortMaster, fm1-base or another platform.

## 1. Consume the package

Install the SDK and link its exported CMake target:

```cmake
find_package(ChoppahCore CONFIG REQUIRED)
target_link_libraries(my_device_app PRIVATE choppah::core)
```

Do not compile `src/engine/*.c` directly in the application. The package target carries the include path and platform math-library dependency.

## 2. Keep an adapter boundary

Create a device-owned adapter with a narrow responsibility set:

- initialize and shut down the engine at application lifecycle boundaries;
- provide the audio callback and convert engine output to the device's output format;
- translate device controls/MIDI into engine calls;
- load and own break/sample data;
- allocate and retain FX work buffers;
- coordinate sample replacement with the engine so buffers are never freed while referenced;
- expose device errors and timing diagnostics to the application.

Do not put device handles, file paths, UI state or platform structs in SDK-facing public data.

## 3. Initialize in a controlled order

The exact API call sequence depends on the selected features and the current headers. At a high level:

1. Allocate long-lived application-owned playback-context storage, FX-context storage, FX work buffers and sample/source storage.
2. Query playback context size/alignment and FX context size, allocate aligned storage, then initialize both contexts.
3. Bind separate FX delay/pad buffers and send routing to each playback/FX pair, then apply saved application settings through the matching *_ctx functions.
4. Register/load a break descriptor whose PCM and slice metadata remain alive.
5. Start the device audio stream only after all callback-visible state is valid.
6. On shutdown, stop the audio stream before releasing any engine-visible memory.

Consult the installed headers for exact signatures and required ordering. Playback and FX expose opaque caller-owned contexts; there is no universal create/destroy object. See [Playback context API](PLAYBACK_CONTEXT_API.md) and [API contract](API_CONTRACT.md).

## 4. Audio callback rules

The engine render function produces mono floating-point break audio at `BRK_SR` (44,100 Hz). The device adapter is responsible for:
- invoking render with a bounded frame count;
- mixing or duplicating/converting mono output to the device's required channel layout;
- applying device/master gain and clipping policy outside the engine where appropriate;
- handling underruns and reporting callback timing;
- keeping callback work bounded.

Never perform file I/O, decompression, network access, heap allocation, blocking locks, logging with unbounded latency, or device reconfiguration in the audio callback.

## 5. Sample ownership and handover

Break descriptors refer to caller-owned PCM and slice data. Keep the current and pending buffers alive while playback, crossfade, queued events or a scheduled handover can still reference them.

A safe replacement strategy is:
1. Load/decode the new sample into a separate buffer off the audio thread.
2. Validate its length, slices and metadata.
3. Publish/schedule the new descriptor through the supported engine API.
4. Wait for the engine's documented handover/completion condition.
5. Only then recycle the old buffer.

Do not assume that changing a pointer immediately makes the previous buffer safe to free. Follow the semantics documented beside the relevant API in `brk.h`.

## 6. FX work memory

The application supplies memory to the FX engine through its public buffer functions. Use the constants and sizing comments in `brk_fx.h` for the pinned SDK revision. Allocate with suitable alignment and lifetime, and keep the memory stable for as long as the engine uses it.

Do not copy FM-1 memory budgets or buffer sizes into a different target without measuring peak use and testing the target's worst-case FX configuration.

## 7. Threading

Each playback/FX subsystem can be instantiated with caller-owned context storage, but the API is not generally thread-safe. Use one designated control/main thread to publish settings and events, and one audio render consumer following the documented publication model. The key-event queue is single-producer; serialize producers in the adapter rather than calling it from several input/MIDI threads.

See [API contract](API_CONTRACT.md) for the current limitations.

## 8. Validation checklist

Before shipping a device integration, test at least:

- clean configure/build against the exact SDK pin;
- engine initialization and shutdown/reinitialization policy;
- silence/start/stop and sustained playback;
- slice/key triggering and release;
- tempo and pitch changes;
- FX chain and pad FX under worst-case settings;
- sample replacement while playing, including crossfade/handover;
- malformed, empty and maximum-supported sample inputs at the loader boundary;
- audio callback load, underruns and memory high-water mark;
- device sleep/resume and audio-device loss/recovery;
- long-duration soak with no leaks, stale sample pointers or audio dropouts.

Record the SDK tag/commit, compiler, target architecture, audio format, sample-rate conversion policy and device/OS version in the integration's release notes.
