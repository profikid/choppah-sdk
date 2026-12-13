#include "choppah/engine/brk_split.h"

int main(void)
{
    int16_t samples[4] = {1000, 1000, 1000, 1000};

    brk_sp_fade(samples, 4u, 1);
    return samples[0] == 1000 && samples[1] == 750 &&
           samples[2] == 500 && samples[3] == 250 ? 0 : 1;
}
