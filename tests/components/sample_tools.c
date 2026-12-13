#include "choppah/engine/brk_split.h"
#include <math.h>
#include <string.h>

int main(void)
{
    int16_t samples[4] = {1000, 1000, 1000, 1000};
    int16_t pcm[4096];
    uint8_t whole[BRK_MAX_SLICES], streamed[BRK_MAX_SLICES];
    uint8_t known[4] = {1u << ROLE_KICK, 1u << ROLE_SNARE, 1u << ROLE_HAT, 1u << ROLE_PERC};
    uint8_t list[BRK_MAX_SLICES];
    brk_break_t b;
    roles_acc_t acc;
    uint32_t i, n;

    brk_sp_fade(samples, 4u, 1);
    if (samples[0] != 1000 || samples[1] != 750 ||
        samples[2] != 500 || samples[3] != 250)
        return 1;

    if (role_slices(known, 4u, ROLE_SNARE, list) != 1u || list[0] != 1u)
        return 2;

    memset(&b, 0, sizeof b);
    b.pcm = pcm;
    b.len = 4096u;
    b.rate = 44100u;
    b.bars = 1u;
    b.nslices = 4u;
    for (i = 0; i <= b.nslices; ++i)
        b.slice[i] = i * 1024u;
    for (i = 0; i < b.len; ++i) {
        uint32_t slice = i / 1024u;
        float hz = slice == 0u ? 80.0f : slice == 1u ? 1000.0f : slice == 2u ? 10000.0f : 400.0f;
        float phase = 6.28318530718f * hz * (float)i / (float)b.rate;
        pcm[i] = (int16_t)(sinf(phase) * 12000.0f);
    }

    roles_hear(&b, whole);
    roles_begin(&acc, &b);
    for (i = 0; i < b.len; i += 137u) {
        n = b.len - i < 137u ? b.len - i : 137u;
        roles_feed(&acc, pcm + i, i, n);
    }
    roles_end(&acc, streamed);
    return memcmp(whole, streamed, sizeof whole) == 0 ? 0 : 3;
}
