#include <stdint.h>
#include <stdlib.h>
#include "choppah/engine/adpcm.h"
#include "choppah/engine/brk_context.h"
#include "choppah/engine/brk_fx.h"
#include "choppah/engine/brk_math.h"
#include "choppah/engine/brk_split.h"

static void *aligned_storage(size_t bytes, size_t alignment, void **allocation)
{
    uintptr_t address;
    *allocation = malloc(bytes + alignment - 1u);
    if (!*allocation) return 0;
    address = (uintptr_t)*allocation;
    address = (address + alignment - 1u) / alignment * alignment;
    return (void *)address;
}

int main(void)
{
    adpcm_state_t decoder = {0};
    void *ea = 0, *fa = 0;
    void *em = aligned_storage(brk_engine_context_size(), brk_engine_context_alignment(), &ea);
    void *fm = aligned_storage(brk_fx_context_size(), brk_fx_context_alignment(), &fa);
    brk_engine_context_t *engine;
    brk_fx_context_t *fx;
    (void)decoder;
    if (!em || !fm) return 1;
    engine = brk_engine_context_init(em, brk_engine_context_size());
    fx = brk_fx_context_init(fm, brk_fx_context_size());
    if (!engine || !fx) return 2;
    brk_play_ctx(engine, 0);
    brk_fx_init_ctx(fx);
    free(ea); free(fa);
    return 0;
}
