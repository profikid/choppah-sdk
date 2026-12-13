#include "choppah/engine/adpcm.h"
#include "choppah/engine/brk.h"
#include "choppah/engine/brk_fx.h"
#include "choppah/engine/brk_math.h"
#include "choppah/engine/brk_split.h"

int main()
{
    adpcm_state_t decoder{};
    (void)decoder;
    brk_init();
    brk_play(0);
    return 0;
}
