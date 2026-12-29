/* SPDX-License-Identifier: MPL-2.0 */
/* Akai-style cyclic stretching of a whole sample, for preparing one: an independent implementation of the published
 * cyclic read-head technique, on caller-owned buffers. The playback engine has the same splice live, on its own voices
 * (brk_context.h, brk_cyclic_ctx): a device plays that, not this.
 */
#ifndef CHOPPAH_AKAI_STRETCH_H
#define CHOPPAH_AKAI_STRETCH_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct {
    float ratio;                 /* output/input frames: 0.25..20.0; 1.0 is transparent */
    uint16_t cycle_samples;      /* cycle/D-time control: 20..2000 input samples */
    uint8_t width;               /* a splice's linear crossfade, percent of the cycle: 0..100 (0: a hard cut) */
} choppah_akai_stretch_params_t;
/* Required output frames, rounded to nearest frame. Returns 0 for invalid input or overflow. */
size_t choppah_akai_stretch_output_frames(size_t input_frames, float ratio);
/* Read one output sample without preparing a destination buffer. The caller advances output_frame
 * once per rendered sample and wraps it at choppah_akai_stretch_output_frames(). Constant work and no allocation, but
 * in double precision, and it knows nothing of slices, tempo or a ratio on the move: a preview's, not a device's. Returns 0.0f for invalid arguments or frame index.
 */
float choppah_akai_stretch_read(const float *input, size_t input_frames, size_t output_frame,
                                const choppah_akai_stretch_params_t *params);
/* Stretch/compress mono float PCM into caller-owned output memory.
 * Returns frames written, or 0 for invalid arguments/capacity.
 * ratio > 1 inserts a repeated cycle; ratio < 1 removes a cycle. A splice fades linearly over width, after it.
 * Input and output must not overlap. No allocation or global state. Not for a real-time callback.
 */
size_t choppah_akai_stretch_process(const float *input, size_t input_frames,
                                    float *output, size_t output_capacity,
                                    const choppah_akai_stretch_params_t *params);
#ifdef __cplusplus
}
#endif
#endif
