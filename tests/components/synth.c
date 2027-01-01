/* SPDX-License-Identifier: MPL-2.0 */
#include "choppah/synth/bass.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#define FRAMES 512u

static union aligned_context {
    uint64_t align;
    unsigned char bytes[1024];
} memory_a, memory_b;

static int finite_block(const float *samples, size_t count, float *peak)
{
    size_t i;
    *peak = 0.0f;
    for (i = 0u; i < count; ++i) {
        float x = samples[i];
        if (!(x == x) || x > 4.0f || x < -4.0f) return 0;
        if (fabsf(x) > *peak) *peak = fabsf(x);
    }
    return 1;
}

static float low_rms(const float *x, size_t n)   /* one pole at ~70 Hz: the level under the note */
{
    size_t i;
    float y = 0.0f, s = 0.0f;
    for (i = 0u; i < n; ++i) { y += (x[i] - y) * 0.01f; s += y * y; }
    return sqrtf(s / (float)n);
}

static float block_rms(const float *x, size_t n)
{
    size_t i;
    float s = 0.0f;
    for (i = 0u; i < n; ++i) s += x[i] * x[i];
    return sqrtf(s / (float)n);
}

/* bass_mod_t: the explicit attack, legato without a new attack, the sub octave and the LFO on each target */
static int mod_tests(void)
{
    static union aligned_context m;
    float block[FRAMES];
    float peak;
    float fast_rms;
    float slow_rms;
    unsigned int target;
    unsigned int shape;
    bass_params_t p;
    bass_mod_t mod = {0};
    bass_mod_t got;
    bass_context_t *c = bass_context_init(m.bytes, sizeof(m.bytes));
    if (!c) return 1;
    /* the attack: 0 is fast, 1 is slow (half a second), whatever the tone */
    bass_set_engine(c, BASS_ENGINE_SUB);
    bass_set_mod(c, &mod);
    bass_note_on(c, 36u, 120u);
    bass_render(c, block, FRAMES);
    fast_rms = block_rms(block, FRAMES);
    bass_context_reset(c);
    mod.attack = 1.0f;
    bass_set_mod(c, &mod);
    bass_note_on(c, 36u, 120u);
    bass_render(c, block, FRAMES);
    slow_rms = block_rms(block, FRAMES);
    if (!(slow_rms < fast_rms * 0.25f)) return 2;
    bass_get_mod(c, &got);
    if (got.attack != 1.0f || got.legato) return 3;
    /* legato: a second note while the first is held does not start the attack again */
    bass_context_reset(c);
    mod.attack = 0.0f;
    mod.legato = 1u;
    bass_set_mod(c, &mod);
    bass_get_params(c, &p);
    p.sustain = 0.8f;
    p.decay = 0.0f;
    bass_set_params(c, &p);
    bass_note_on(c, 36u, 120u);
    bass_render(c, block, FRAMES);
    bass_render(c, block, FRAMES);
    mod.attack = 1.0f;       /* (a slow attack: a retrigger would start near silence) */
    bass_set_mod(c, &mod);
    bass_note_on(c, 43u, 120u);
    bass_render(c, block, 64u);
    if (!(block_rms(block, 64u) > fast_rms * 0.3f)) return 4;
    /* without legato it does attack again */
    mod.legato = 0u;
    bass_set_mod(c, &mod);
    bass_note_on(c, 36u, 120u);
    bass_render(c, block, 64u);
    if (!(block_rms(block, 64u) < fast_rms * 0.1f)) return 5;
    /* the sub octave adds level under the note */
    bass_context_reset(c);
    mod.attack = 0.0f;
    mod.sub_octave = 0.0f;
    bass_set_engine(c, BASS_ENGINE_FM);
    bass_set_mod(c, &mod);
    bass_note_on(c, 48u, 120u);
    bass_render(c, block, FRAMES);
    fast_rms = low_rms(block, FRAMES);
    bass_context_reset(c);
    mod.sub_octave = 1.0f;
    bass_set_mod(c, &mod);
    bass_note_on(c, 48u, 120u);
    bass_render(c, block, FRAMES);
    if (!finite_block(block, FRAMES, &peak) || low_rms(block, FRAMES) <= fast_rms * 1.5f) return 6;
    /* the LFO: every target and shape bounded; AMP at full depth on a square takes the level down half the time */
    mod.sub_octave = 0.0f;
    for (target = 0u; target < (unsigned int)BASS_LFO_TARGET_COUNT; ++target)
        for (shape = 0u; shape < (unsigned int)BASS_LFO_SHAPE_COUNT; ++shape) {
            unsigned int e;
            for (e = 0u; e < (unsigned int)BASS_ENGINE_COUNT; ++e) {
                bass_context_reset(c);
                bass_set_engine(c, (bass_engine_t)e);
                mod.lfo_hz = 12.0f;
                mod.lfo_depth = 1.0f;
                mod.lfo_target = (uint8_t)target;
                mod.lfo_shape = (uint8_t)shape;
                bass_set_mod(c, &mod);
                bass_note_on(c, 40u, 110u);
                bass_render(c, block, FRAMES);
                if (!finite_block(block, FRAMES, &peak)) return 7;
            }
        }
    bass_context_reset(c);
    bass_set_engine(c, BASS_ENGINE_SUB);
    bass_get_params(c, &p);
    p.sustain = 1.0f;
    bass_set_params(c, &p);
    mod.lfo_hz = 10.0f;
    mod.lfo_target = (uint8_t)BASS_LFO_AMP;
    mod.lfo_shape = (uint8_t)BASS_LFO_SQUARE;
    bass_set_mod(c, &mod);
    bass_note_on(c, 36u, 120u);
    bass_render(c, block, FRAMES);
    bass_set_lfo_phase(c, 0.75f);   /* the square's low half: silence */
    bass_render(c, block, 256u);
    if (!(block_rms(block + 32, 128u) < 0.001f)) return 8;
    bass_set_lfo_phase(c, 0.25f);   /* its high half: full */
    bass_render(c, block, 256u);
    if (!(block_rms(block + 32, 128u) > 0.05f)) return 9;
    {   /* the pitch wheel: an octave up, zero crossings twice as many; NaN and 0 back on the note */
        static const float AT[4] = {0.0f, 12.0f, -12.0f, NAN};
        int n[4], k, j;
        size_t i;
        mod.lfo_depth = 0.0f;
        bass_set_mod(c, &mod);
        for (k = 0; k < 4; k++) {
            bass_set_bend(c, AT[k]);
            bass_note_on(c, 48u, 120u);
            for (n[k] = 0, j = 0; j < 40; j++) {
                bass_render(c, block, FRAMES);
                for (i = 1; i < FRAMES; i++)
                    n[k] += block[i - 1] < 0.0f && block[i] >= 0.0f;
            }
        }
        if (n[0] < 40 || abs(n[1] - 2 * n[0]) > 4 || abs(2 * n[2] - n[0]) > 4 || abs(n[3] - n[0]) > 2) return 20;
    }
    /* NaN and out of range clamp */
    mod.attack = -1.0f;
    mod.lfo_hz = 1000.0f;
    mod.lfo_target = 200u;
    bass_set_mod(c, &mod);
    bass_get_mod(c, &got);
    if (got.attack != 0.0f || got.lfo_hz != 40.0f || got.lfo_target != (uint8_t)BASS_LFO_TONE) return 10;
    return 0;
}

int main(void)
{
    float block[FRAMES];
    float peak;
    unsigned int engine;
    bass_context_t *a;
    bass_context_t *b;
    if (bass_context_size() > sizeof(memory_a.bytes) || bass_context_alignment() != 8u) return 1;
    a = bass_context_init(memory_a.bytes, sizeof(memory_a.bytes));
    b = bass_context_init(memory_b.bytes, sizeof(memory_b.bytes));
    if (!a || !b || a == b) return 2;
    for (engine = 0u; engine < (unsigned int)BASS_ENGINE_COUNT; ++engine) {
        bass_set_engine(a, (bass_engine_t)engine);
        if (bass_get_engine(a) != (bass_engine_t)engine) return 3;
        bass_note_on(a, 36u, 110u);
        bass_render(a, block, FRAMES);
        if (!finite_block(block, FRAMES, &peak) || peak < 0.00001f) return 4;
        bass_note_off(a);
        bass_render(a, block, FRAMES);
        if (!finite_block(block, FRAMES, &peak)) return 5;
    }
    bass_set_engine(a, BASS_ENGINE_FM);
    bass_set_engine(b, BASS_ENGINE_SUB);
    bass_note_on(a, 48u, 100u);
    bass_note_on(b, 36u, 100u);
    bass_render(a, block, FRAMES);
    if (!finite_block(block, FRAMES, &peak) || peak < 0.00001f) return 6;
    bass_context_reset(a);
    bass_render(a, block, FRAMES);
    if (!finite_block(block, FRAMES, &peak) || peak > 0.00001f) return 7;
    if (bass_context_init(memory_a.bytes, bass_context_size() - 1u) != NULL) return 8;
    { int r = mod_tests(); if (r != 0) { printf("mod test %d\n", r); return 20; } }
    if (bass_context_init(memory_a.bytes + 1u, sizeof(memory_a.bytes) - 1u) != NULL) return 9;
    puts("bass synth component: ok");
    return 0;
}
