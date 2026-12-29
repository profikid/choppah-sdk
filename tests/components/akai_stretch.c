#include "choppah/engine/akai_stretch.h"
#include <math.h>
#include <stddef.h>
#define INPUT_FRAMES 44100u
#define OUTPUT_FRAMES 88200u
static float input[INPUT_FRAMES];
static float output[OUTPUT_FRAMES];
static int finite_buffer(const float *x, size_t n)
{
    size_t i;
    for (i = 0; i < n; i++)
        if (!isfinite(x[i]))
            return 0;
    return 1;
}
int main(void)
{
    choppah_akai_stretch_params_t p;
    size_t n, i, crossings = 0u;
    for (i = 0; i < INPUT_FRAMES; i++)
        input[i] = sinf(6.28318530718f * 440.0f * (float)i / 44100.0f);
    p.ratio = 1.0f;
    p.cycle_samples = 1000u;
    p.width = 1u;
    n = choppah_akai_stretch_process(input, INPUT_FRAMES, output, OUTPUT_FRAMES, &p);
    if (n != INPUT_FRAMES)
        return 1;
    for (i = 0; i < n; i++)
        if (output[i] != input[i])
            return 2;
    p.ratio = 2.0f;
    n = choppah_akai_stretch_output_frames(INPUT_FRAMES, p.ratio);
    if (n != OUTPUT_FRAMES)
        return 3;
    if (choppah_akai_stretch_process(input, INPUT_FRAMES, output, OUTPUT_FRAMES, &p) != OUTPUT_FRAMES)
        return 4;
    if (!finite_buffer(output, OUTPUT_FRAMES))
        return 5;
    for (i = 0; i < OUTPUT_FRAMES; i++)
        if (choppah_akai_stretch_read(input, INPUT_FRAMES, i, &p) != output[i])
            return 14;
    if (choppah_akai_stretch_read(input, INPUT_FRAMES, OUTPUT_FRAMES, &p) != 0.0f)
        return 15;
    for (i = 1; i < OUTPUT_FRAMES; i++)
        if (output[i - 1u] <= 0.0f && output[i] > 0.0f)
            crossings++;
    if (crossings < 875u || crossings > 885u)
        return 6;
    p.ratio = 0.5f;
    n = choppah_akai_stretch_output_frames(INPUT_FRAMES, p.ratio);
    if (n != INPUT_FRAMES / 2u)
        return 7;
    if (choppah_akai_stretch_process(input, INPUT_FRAMES, output, OUTPUT_FRAMES, &p) != n)
        return 8;
    if (!finite_buffer(output, n))
        return 9;
    if (choppah_akai_stretch_process(input, INPUT_FRAMES, output, n - 1u, &p) != 0u)
        return 10;
    p.ratio = 21.0f;
    if (choppah_akai_stretch_output_frames(INPUT_FRAMES, p.ratio) != 0u)
        return 11;
    p.ratio = NAN;
    if (choppah_akai_stretch_output_frames(INPUT_FRAMES, p.ratio) != 0u)
        return 12;
    p.ratio = INFINITY;
    if (choppah_akai_stretch_output_frames(INPUT_FRAMES, p.ratio) != 0u)
        return 13;
    return 0;
}
