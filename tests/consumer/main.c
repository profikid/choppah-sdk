#include <stdlib.h>
#include <stdint.h>
#include "choppah/engine/brk_context.h"
#include "choppah/engine/brk_fx.h"
int main(void)
{
    size_t eb = brk_engine_context_size(), ea = brk_engine_context_alignment();
    size_t fb = brk_fx_context_size(), fa = brk_fx_context_alignment();
    void *er = malloc(eb + ea - 1u), *fr = malloc(fb + fa - 1u);
    uintptr_t ep, fp;
    brk_engine_context_t *e;
    brk_fx_context_t *f;
    if (!er || !fr) return 1;
    ep = ((uintptr_t)er + ea - 1u) / ea * ea;
    fp = ((uintptr_t)fr + fa - 1u) / fa * fa;
    e = brk_engine_context_init((void *)ep, eb);
    f = brk_fx_context_init((void *)fp, fb);
    if (!e || !f) return 2;
    brk_play_ctx(e, 0);
    brk_fx_init_ctx(f);
    free(er); free(fr);
    return 0;
}
