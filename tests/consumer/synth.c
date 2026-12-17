#include "choppah/synth/bass.h"
int main(void)
{
    return BASS_SAMPLE_RATE == 44100u && BASS_ENGINE_COUNT == 6 ? 0 : 1;
}
