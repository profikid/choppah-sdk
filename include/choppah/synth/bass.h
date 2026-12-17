/* SPDX-License-Identifier: MPL-2.0 */
#ifndef CHOPPAH_SYNTH_BASS_H
#define CHOPPAH_SYNTH_BASS_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define BASS_SAMPLE_RATE 44100u
#define BASS_PARAMETER_COUNT 12u

typedef struct bass_context bass_context_t;

typedef enum bass_engine {
    BASS_ENGINE_SUB = 0,
    BASS_ENGINE_808,
    BASS_ENGINE_REESE,
    BASS_ENGINE_ACID,
    BASS_ENGINE_FM,
    BASS_ENGINE_FOLD,
    BASS_ENGINE_COUNT
} bass_engine_t;

/* All controls are normalized to 0..1. Irrelevant controls are ignored by an engine. */
typedef struct bass_params {
    float tone;       /* oscillator brightness / filter cutoff */
    float decay;      /* amplitude and engine-specific pitch decay */
    float sustain;    /* held-note level */
    float release;    /* release time */
    float resonance;  /* resonant filter feedback */
    float modulation; /* FM index, acid envelope depth or fold amount */
    float drive;      /* output saturation */
    float detune;     /* Reese oscillator spread */
    float glide;      /* portamento time */
    float accent;     /* accent amount */
    float fold;       /* wavefolder amount */
    float sub;        /* sub-oscillator blend */
} bass_params_t;

/* Caller-owned, 8-byte-aligned storage. No allocation or global voice state. */
size_t bass_context_size(void);
size_t bass_context_alignment(void);
bass_context_t *bass_context_init(void *memory, size_t bytes);
void bass_context_reset(bass_context_t *context);

void bass_set_engine(bass_context_t *context, bass_engine_t engine);
bass_engine_t bass_get_engine(const bass_context_t *context);
void bass_set_params(bass_context_t *context, const bass_params_t *params);
void bass_get_params(const bass_context_t *context, bass_params_t *params);

/* MIDI note 0..127; velocity 0 is treated as note-off. One monophonic voice per context. */
void bass_note_on(bass_context_t *context, uint8_t midi_note, uint8_t velocity);
void bass_note_off(bass_context_t *context);

/* Additive mono float render at 44.1 kHz. Output is overwritten, not mixed. */
void bass_render(bass_context_t *context, float *output, size_t frames);

#ifdef __cplusplus
}
#endif

#endif
