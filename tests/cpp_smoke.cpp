/* SPDX-License-Identifier: MPL-2.0 */
#include <cstdint>
#include "choppah/engine/adpcm.h"
#include "choppah/engine/brk_context.h"
#include "choppah/engine/brk_fx.h"
#include "choppah/engine/brk_math.h"
#include "choppah/engine/brk_split.h"

int main()
{
    adpcm_state_t decoder{};
    union { std::uint64_t align; std::uint8_t bytes[65536]; } playback_storage{}, fx_storage{};
    auto *playback = brk_engine_context_init(playback_storage.bytes, sizeof playback_storage.bytes);
    auto *fx = brk_fx_context_init(fx_storage.bytes, sizeof fx_storage.bytes);
    brk_fx_t settings{};

    (void)decoder;
    if (!playback || !fx)
        return 1;
    brk_play_ctx(playback, 0);
    brk_fx_defaults(&settings);
    brk_fx_set_ctx(fx, &settings);
    return 0;
}
