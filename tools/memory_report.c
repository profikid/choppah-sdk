/* SPDX-License-Identifier: MPL-2.0 */
/* Host ABI probe. These are host sizes, not FM-1 target measurements. */
#include <stdio.h>
#include "choppah/engine/brk_context.h"
#include "choppah/engine/brk_fx.h"

int main(void)
{
    printf("CHOPPAH SDK memory probe (host ABI; not target RAM totals)\n");
    printf("engine_context: %lu bytes, alignment %lu bytes\n",
           (unsigned long)brk_engine_context_size(),
           (unsigned long)brk_engine_context_alignment());
    printf("fx_context: %lu bytes, alignment %lu bytes\n",
           (unsigned long)brk_fx_context_size(),
           (unsigned long)brk_fx_context_alignment());
    printf("fx_external_state_pool: %lu bytes (%u slots x %u bytes reserved)\n",
           (unsigned long)(BRK_FX_POOL_ST * BRK_PAD_ST_BYTES),
           (unsigned)BRK_FX_POOL_ST, (unsigned)BRK_PAD_ST_BYTES);
    printf("brk_fx_t: %lu bytes\n", (unsigned long)sizeof(brk_fx_t));
    printf("brk_dub_params_t: %lu bytes\n", (unsigned long)sizeof(brk_dub_params_t));
    return 0;
}
