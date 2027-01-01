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

/* The voice's modulation (additive since the FM-1's SUBWAY bass page, approved by the maintainer 18 Dec 2026).
 * It is kept apart from bass_params_t so that struct keeps its layout. A context that never receives
 * bass_set_mod() behaves exactly as before: its attack follows the tone, no sub octave, no LFO, every note-on
 * attacks again. Once set (even to all zeros) the voice uses the explicit attack and the voicing below:
 *   SUB  tone = PUNCH, a short pitch blip on the attack (it set the attack before)
 *   808  tone = the pitch fall's time (decay set it before), accent = the attack's overtone (CLICK)
 * The other engines read their parameters as before. */
typedef enum bass_lfo_target {
    BASS_LFO_TONE = 0,   /* the engine's brightness: REESE / ACID cutoff, FM index, FOLD fold, SUB shape, 808 drop */
    BASS_LFO_PITCH,      /* up to +-7 semitones at full depth */
    BASS_LFO_AMP,        /* the level: down to silence at full depth */
    BASS_LFO_TARGET_COUNT
} bass_lfo_target_t;

typedef enum bass_lfo_shape {
    BASS_LFO_SINE = 0,
    BASS_LFO_SAW,        /* falling */
    BASS_LFO_SQUARE,
    BASS_LFO_RANDOM,     /* a new value each cycle (sample and hold) */
    BASS_LFO_SHAPE_COUNT
} bass_lfo_shape_t;

typedef struct bass_mod {
    float attack;        /* 0..1: the amplitude attack, 1.5 ms .. 0.5 s */
    float sub_octave;    /* 0..1: a sine an octave below the note, on any engine */
    float lfo_hz;        /* the LFO's rate, 0..40 Hz (a tempo-synced rate is the caller's: Hz from its tempo) */
    float lfo_depth;     /* 0..1; 0: the LFO off */
    uint8_t lfo_target;  /* bass_lfo_target_t */
    uint8_t lfo_shape;   /* bass_lfo_shape_t */
    uint8_t legato;      /* 1: a note-on while a note is held changes the pitch (gliding with glide) without a new attack */
    uint8_t reserved;    /* 0 */
} bass_mod_t;

/* Caller-owned, 8-byte-aligned storage. No allocation or global voice state. */
size_t bass_context_size(void);
size_t bass_context_alignment(void);
bass_context_t *bass_context_init(void *memory, size_t bytes);
void bass_context_reset(bass_context_t *context);

void bass_set_engine(bass_context_t *context, bass_engine_t engine);
bass_engine_t bass_get_engine(const bass_context_t *context);
void bass_set_params(bass_context_t *context, const bass_params_t *params);
void bass_get_params(const bass_context_t *context, bass_params_t *params);

/* The modulation above (out-of-range values are clamped; NaN reads as 0). bass_context_reset() keeps it;
 * bass_set_engine() keeps it too. */
void bass_set_mod(bass_context_t *context, const bass_mod_t *mod);
void bass_get_mod(const bass_context_t *context, bass_mod_t *mod);
/* Puts the LFO at phase 0..1 now (a caller locks it to its bar: call it before each render with the transport's phase;
 * between calls it runs on at lfo_hz). */
void bass_set_lfo_phase(bass_context_t *context, float phase);
/* A pitch wheel: the voice this many semitones off its note, -12..12 (NaN reads as 0), at once and on any engine, what
 * sounds and what comes. Kept by bass_context_reset() and bass_set_engine(); 0 until it is called. */
void bass_set_bend(bass_context_t *context, float semitones);

/* MIDI note 0..127; velocity 0 is treated as note-off. One monophonic voice per context. */
void bass_note_on(bass_context_t *context, uint8_t midi_note, uint8_t velocity);
void bass_note_off(bass_context_t *context);

/* Mono float render at 44.1 kHz. Output is overwritten, not mixed. */
void bass_render(bass_context_t *context, float *output, size_t frames);

#ifdef __cplusplus
}
#endif

#endif
