# API contract — preview 0.2.x

This document describes the current engine contract, not a promise that every internal detail is frozen.

## Runtime model

The engine is a process-global, single-instance C API. Calls such as `brk_init()`, `brk_play()` and the `brk_*` setters operate on shared static state. There is no opaque context, create/destroy lifecycle or supported multi-instance mode.

The base engine render rate is 44,100 Hz (`BRK_SR`). The engine produces mono break audio. Device applications are responsible for stereo routing, mixing, callback integration and output-device configuration.

## Threading and real-time use

The intended model is:
- the application/main thread publishes supported settings;
- the audio render consumes those settings;
- key events are sent through the documented bounded single-producer queue.

This is not a general-purpose thread-safe API. Do not call arbitrary setters from multiple producer threads. Do not allocate, perform file I/O, block on locks, or perform device operations in the audio callback.

## Memory lifetime

Break descriptors refer to PCM and slice metadata owned by the caller. Those buffers must remain valid for every render, playback and crossfade that can reference them. Do not free or replace sample memory until the engine has stopped referencing it.

The consumer provides external FX memory using `brk_fx_pad_buffer()` and `brk_fx_delay_buffer()`. Required storage depends on the configuration and device integration. Do not copy FM-1 allocation figures into another target without measuring and validating that target's configuration.

## Portability

The portable SDK is the C99 engine only. It does not define:
- an audio backend or device callback ABI;
- a filesystem, asynchronous storage or sample-loading service;
- a MIDI transport or hot-plug lifecycle;
- display, input, controller or UI services;
- a stable C++ platform ABI.

A device adapter should own these responsibilities and keep the engine callback bounded.

## Compatibility

The 0.2.x preview series may make source/API adjustments before 1.0. Consumers should pin an exact tag or commit and avoid depending on undocumented internal symbols. Stable ABI and semantic compatibility guarantees are deferred until the 1.0 gate is completed.
