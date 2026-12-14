#include <stdint.h>
#include "choppah/engine/brk_context.h"

int main(void)
{
    union { uint64_t align; uint8_t bytes[65536]; } storage;
    brk_engine_context_t *ctx = brk_engine_context_init(storage.bytes, sizeof storage.bytes);
    if (!ctx)
        return 1;
    brk_play_ctx(ctx, 0);
    return 0;
}
