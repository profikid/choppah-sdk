/* SPDX-License-Identifier: MPL-2.0 */
/* Minimal host example: one caller-owned playback context paired with one caller-owned FX context. */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include "choppah/engine/brk_context.h"
#include "choppah/engine/brk_fx.h"

static void *aligned_storage(size_t bytes, size_t alignment, void **allocation)
{
    uintptr_t address;
    *allocation = malloc(bytes + alignment - 1u);
    if (!*allocation)
        return 0;
    address = (uintptr_t)*allocation;
    address = (address + alignment - 1u) / alignment * alignment;
    return (void *)address;
}

int main(void)
{
    size_t engine_bytes = brk_engine_context_size();
    size_t engine_alignment = brk_engine_context_alignment();
    size_t fx_bytes = brk_fx_context_size();
    size_t fx_alignment = brk_fx_context_alignment();
    void *engine_allocation = 0;
    void *fx_allocation = 0;
    void *engine_memory = aligned_storage(engine_bytes, engine_alignment, &engine_allocation);
    void *fx_memory = aligned_storage(fx_bytes, fx_alignment, &fx_allocation);
    brk_engine_context_t *engine;
    brk_fx_context_t *fx;
    float mono[128] = {0};
    float left[128] = {0};
    float right[128] = {0};
    uint32_t i;
    int result = 1;

    if (!engine_memory || !fx_memory) {
        fputs("context example: allocation failed\n", stderr);
        goto done;
    }
    engine = brk_engine_context_init(engine_memory, engine_bytes);
    fx = brk_fx_context_init(fx_memory, fx_bytes);
    if (!engine || !fx) {
        fputs("context example: initialization failed\n", stderr);
        goto done;
    }

    brk_tempo_ctx(engine, 120.0f);
    brk_play_ctx(engine, 1);
    brk_engine_context_render(engine, mono, 128u);
    brk_fx_process_ctx(fx, mono, 0, 0, 0, 0, left, right, 128u, 0u);

    for (i = 0; i < 128u; i++) {
        if (!isfinite(left[i]) || !isfinite(right[i])) {
            fputs("context example: non-finite output\n", stderr);
            goto done;
        }
    }

    puts("CHOPPAH SDK context example: playback and FX contexts rendered");
    result = 0;

done:
    free(engine_allocation);
    free(fx_allocation);
    return result;
}
