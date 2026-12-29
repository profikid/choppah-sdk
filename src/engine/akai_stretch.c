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
float choppah_akai_stretch_read(const float *input, size_t input_frames, size_t output_frame,
                                const choppah_akai_stretch_params_t *params)
{
    size_t out_frames, cycle, event_index;
    double ratio, interval, fade, position, phase, source, jump, last;
    float a;
    if (!input || !params || input_frames < 2u ||
        params->cycle_samples < 20u || params->cycle_samples > 2000u || params->width > 100u)
        return 0.0f;
    ratio = (double)params->ratio;
    out_frames = choppah_akai_stretch_output_frames(input_frames, params->ratio);
    if (!out_frames || output_frame >= out_frames)
        return 0.0f;
    if (ratio == 1.0)
        return read_linear(input, input_frames, (double)output_frame);
    cycle = (size_t)params->cycle_samples;
    if (cycle > input_frames)
        return 0.0f;
    interval = (double)cycle * ratio / (ratio > 1.0 ? ratio - 1.0 : 1.0 - ratio);
    fade = (double)params->width * 0.01 * (double)cycle;
    if (fade > interval)
        fade = interval;                 /* (compressing by more than half: splices come sooner than a cycle) */
    jump = ratio > 1.0 ? -(double)cycle : (double)cycle;
    position = (double)output_frame;
    event_index = (size_t)(position / interval);
    phase = position - (double)event_index * interval;
    if (phase < 0.0)                     /* (rounding, just at a splice) */
        phase = 0.0;
    source = position + (double)event_index * jump;
    a = read_linear(input, input_frames, source);
    if (event_index && phase < fade) {   /* just spliced: the head it was runs on, fading out */
        float b = read_linear(input, input_frames, source - jump);
        return b + (a - b) * (float)(phase / fade);
    }
    last = (double)(input_frames - 1u) - fade;
    if (ratio > 1.0 && source > last) {  /* the head is at the sample's end before the slow place is: the cycle once more */
        double w = fade > 0.0 && source < last + fade ? (source - last) / fade : 1.0;
        a += (read_linear(input, input_frames, source - (double)cycle) - a) * (float)w;
    }
    return a;
}
size_t choppah_akai_stretch_process(const float *input, size_t input_frames,
                                    float *output, size_t output_capacity,
                                    const choppah_akai_stretch_params_t *params)
{
    size_t out_frames, i;
    if (!input || !output || !params || input_frames < 2u)
        return 0u;
    out_frames = choppah_akai_stretch_output_frames(input_frames, params->ratio);
    if (!out_frames || out_frames > output_capacity)
        return 0u;
    if (params->cycle_samples < 20u || params->cycle_samples > 2000u || params->width > 100u ||
        params->cycle_samples > input_frames)
        return 0u;
    for (i = 0; i < out_frames; i++)
        output[i] = choppah_akai_stretch_read(input, input_frames, i, params);
    return out_frames;
}
