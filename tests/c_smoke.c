/* SPDX-License-Identifier: MPL-2.0 */
#include <stdint.h>
#include "choppah/engine/adpcm.h"
#include "choppah/engine/brk_context.h"
#include "choppah/engine/brk_fx.h"
#include "choppah/engine/brk_math.h"
#include "choppah/engine/brk_split.h"

int main(void)
{
    adpcm_state_t decoder = {0};
    union { uint64_t align; uint8_t bytes[65536]; } playback_storage, fx_storage;
    brk_engine_context_t *playback;
    brk_fx_context_t *fx;
    brk_fx_t settings;

    (void)decoder;
    playback = brk_engine_context_init(playback_storage.bytes, sizeof playback_storage.bytes);
    fx = brk_fx_context_init(fx_storage.bytes, sizeof fx_storage.bytes);
    if (!playback || !fx)
        return 1;
    brk_play_ctx(playback, 0);
    brk_fx_defaults(&settings);
    brk_fx_set_ctx(fx, &settings);
    return 0;
}
