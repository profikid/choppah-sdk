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
    if (bass_context_init(memory_a.bytes + 1u, sizeof(memory_a.bytes) - 1u) != NULL) return 9;
    puts("bass synth component: ok");
    return 0;
}
