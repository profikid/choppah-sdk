/* SPDX-License-Identifier: MPL-2.0 */
/* Independent implementation of the published Akai-style cyclic read-head method. */
#include "choppah/engine/akai_stretch.h"
static float read_linear(const float *x, size_t n, double pos)
{
    size_t i;
    double f;
    if (pos <= 0.0)
        return x[0];
    if (pos >= (double)(n - 1u))
        return x[n - 1u];
    i = (size_t)pos;
    f = pos - (double)i;
    return x[i] + (x[i + 1u] - x[i]) * (float)f;
}
size_t choppah_akai_stretch_output_frames(size_t input_frames, float ratio)
{
    double count;
    if (!input_frames || !(ratio >= 0.25f && ratio <= 20.0f))
        return 0u;
    count = (double)input_frames * (double)ratio + 0.5;
    if (count < 1.0 || count > (double)(size_t)-1)
        return 0u;
    return (size_t)count;
}
size_t choppah_akai_stretch_process(const float *input, size_t input_frames,
                                    float *output, size_t output_capacity,
                                    const choppah_akai_stretch_params_t *params)
{
    size_t out_frames, i, cycle;
    double ratio, interval, fade, jump;
    if (!input || !output || !params || input_frames < 2u)
        return 0u;
    if (params->cycle_samples < 20u || params->cycle_samples > 2000u || params->width > 4u)
        return 0u;
    ratio = (double)params->ratio;
    out_frames = choppah_akai_stretch_output_frames(input_frames, params->ratio);
    if (!out_frames || out_frames > output_capacity)
        return 0u;
    if (ratio == 1.0) {
        for (i = 0; i < input_frames; i++)
            output[i] = input[i];
        return input_frames;
    }
    cycle = (size_t)params->cycle_samples;
    if (cycle > input_frames)
        return 0u;
    /* One cycle is inserted/removed every interval output frames. */
    interval = (double)cycle * ratio / (ratio > 1.0 ? ratio - 1.0 : 1.0 - ratio);
    fade = (double)(params->width + 1u) * (double)cycle;
    if (fade > interval)
        fade = interval;
    jump = ratio > 1.0 ? -(double)cycle : (double)cycle;
    for (i = 0; i < out_frames; i++) {
        double position = (double)i;
        double event = (double)i / interval;
        size_t event_index = (size_t)event;
        double phase = position - (double)event_index * interval;
        double source = position + (double)event_index * jump;
        float a = read_linear(input, input_frames, source);
        if (phase >= interval - fade) {
            double blend = (phase - (interval - fade)) / fade;
            float b = read_linear(input, input_frames, source + jump);
            output[i] = a + (b - a) * (float)blend;
        } else {
            output[i] = a;
        }
    }
    return out_frames;
}
