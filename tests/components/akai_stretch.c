#include "choppah/engine/akai_stretch.h"
#include <math.h>
#include <stddef.h>
#include <stdio.h>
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
static float test_abs(float v) { return v < 0.0f ? -v : v; }
/* WIDTH is heard at every ratio, and a cycle comes back exactly: on a ramp the output says where the head is */
static int splices(void)
{
    static float ramp[8000], a[160000], b[160000];
    static const float RATIO[4] = {0.5f, 1.5f, 4.0f, 20.0f};
    choppah_akai_stretch_params_t p;
    size_t i, k, n;
    for (i = 0; i < 8000u; i++)
        ramp[i] = (float)i;
    p.cycle_samples = 400u;
    for (k = 0; k < 4u; k++) {
        float diff = 0.0f, far = 0.0f;
        p.ratio = RATIO[k];
        p.width = 0u;
        n = choppah_akai_stretch_process(ramp, 8000u, a, 160000u, &p);
        p.width = 50u;
        if (!n || choppah_akai_stretch_process(ramp, 8000u, b, 160000u, &p) != n)
            return 20;
        for (i = 0; i < n; i++) {
            float slow = (float)i / p.ratio;
            if (slow < 7000.0f && test_abs(a[i] - slow) > far)
                far = test_abs(a[i] - slow);
            if (test_abs(a[i] - b[i]) > diff)
                diff = test_abs(a[i] - b[i]);
        }
        printf("%.1fx: at most %.2f samples from its place (400 a cycle), WIDTH 50 differs by %.0f\n", (double)p.ratio, (double)far, (double)diff);
        if (far > 402.0f)                /* never more than a cycle from its place */
            return 21;
        if (diff < 100.0f)
            return 22;
    }
    p.width = 101u;
    return choppah_akai_stretch_process(ramp, 8000u, a, 160000u, &p) ? 23 : 0;
}
static int run(void)
{
    choppah_akai_stretch_params_t p;
    size_t n, i, crossings = 0u;
    for (i = 0; i < INPUT_FRAMES; i++)
        input[i] = sinf(6.28318530718f * 441.0f * ((float)i + 0.5f) / 44100.0f);
    p.ratio = 1.0f;
    p.cycle_samples = 1000u;
    p.width = 25u;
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
    printf("2x: %u periods of 882\n", (unsigned)crossings);
    if (crossings < 877u || crossings > 887u)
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
    return splices();
}
int main(void)
{
    int code = run();
    if (code)
        printf("FAIL: check %d\n", code);
    return code;
}
