# Bass synthesis

The optional `choppah::synth` component is a standalone, mono, 44.1 kHz bass voice. It is independent of the break playback/FX contexts and does not change their frozen API.

## Engines

| Engine | Synthesis | Engine-specific character |
| --- | --- | --- |
| SUB | Sine/triangle blend | Fundamental-first sub bass |
| 808 | Sine body with a short pitch fall | Tuned 808-style kick/bass notes |
| REESE | Two detuned band-limited saw oscillators | Dense moving bass with a compact state-variable filter |
| ACID | Band-limited saw and resonant state-variable filter | Envelope movement and accent |
| FM | Two-operator phase modulation | Metallic, hollow or bell-like bass tones |
| FOLD | Triangle oscillator and wavefolder | Harmonic-rich distorted bass |

The implementation is original CHOPPAH C99 code. Other projects may inform feature research, but no third-party DSP implementation is copied, ported, vendored or linked.

## Ownership and real-time contract

- Each voice has caller-owned storage obtained with `bass_context_size()` and `bass_context_alignment()`; initialize it with `bass_context_init()`.
- The current implementation is one monophonic voice per context. Multiple independent voices require separate caller-owned contexts.
- Rendering overwrites a caller-provided mono float buffer at exactly 44,100 Hz.
- The render path performs no allocation, locking, I/O, logging or table initialization.
- Keep control calls and rendering serialized. The API is C99 and intentionally does not introduce C11 atomics or hidden global state. A firmware adapter that edits parameters while audio is running should publish changes through its existing audio-thread command mechanism.
- No audio backend, MIDI transport, UI, preset storage or hardware dependency is included.

## Parameters

All values are normalized to 0..1. Unused parameters are ignored by the selected engine.

| Parameter | Purpose |
| --- | --- |
| tone | Oscillator brightness, filter cutoff or FM ratio |
| decay | Amplitude decay and 808 pitch fall |
| sustain | Held-note envelope level |
| release | Note-off tail |
| resonance | Filter resonance |
| modulation | FM index, acid envelope depth or additional fold amount |
| drive | Soft saturation |
| detune | Reese oscillator spread |
| glide | Portamento |
| accent | Accent level, used by ACID |
| fold | Wavefolder depth |
| sub | SUB sine/triangle blend |

Call `bass_set_engine()` to select an engine. It loads that engine's useful starting values. Call `bass_get_params()` to read them, then `bass_set_params()` to replace the complete parameter set. MIDI note-on uses note 0..127 and velocity 1..127; velocity zero is note-off.

## Example

```c
#include "choppah/synth/bass.h"

static union { unsigned long long align; unsigned char bytes[256]; } bass_memory;
static bass_context_t *bass;

void init_bass(void)
{
    bass = bass_context_init(bass_memory.bytes, sizeof bass_memory.bytes);
    bass_set_engine(bass, BASS_ENGINE_ACID);
    bass_note_on(bass, 36, 110);
}

void render_bass(float *mono, size_t frames)
{
    bass_render(bass, mono, frames);
}
```

## Resource targets and measurement

The design target is a single voice with a very small fixed context and no sample storage. These are design goals, not measured FM-1 performance claims. Benchmark with the target compiler and real firmware audio callback, including break playback and FX. Host CI validates correctness and portability, not device CPU headroom.

## UI integration

In FM-1 firmware, the EDIT page is the intended bass sound editor. SEQ remains the session editor. The firmware owns note input, audio routing, parameter publication, presets and display controls; the SDK remains unaware of the EDIT page and hardware.
