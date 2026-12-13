#include "choppah/engine/adpcm.h"

int main(void)
{
    const uint8_t encoded[1] = {0x11u};
    int16_t decoded[2] = {0, 0};
    adpcm_state_t state = {0, 0u, 0u};

    adpcm_decode(&state, encoded, decoded, 2u);
    return decoded[0] == 1 && decoded[1] == 2 ? 0 : 1;
}
