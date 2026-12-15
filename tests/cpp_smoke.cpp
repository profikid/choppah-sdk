#include <choppah/pack/pack.h>
#include <cstdint>
#include <cstdlib>
#include <choppah/engine/adpcm.h>
#include <choppah/engine/brk_context.h>
#include <choppah/engine/brk_fx.h>
#include <choppah/engine/brk_math.h>
#include <choppah/engine/brk_split.h>

static void *aligned_storage(std::size_t bytes, std::size_t alignment, void **allocation)
{
    auto *raw = std::malloc(bytes + alignment - 1u);
    *allocation = raw;
    if (!raw) return nullptr;
    auto address = reinterpret_cast<std::uintptr_t>(raw);
    address = (address + alignment - 1u) / alignment * alignment;
    return reinterpret_cast<void *>(address);
}

int main()
{
    adpcm_state_t decoder{};
    void *ea = nullptr, *fa = nullptr;
    auto *em = aligned_storage(brk_engine_context_size(), brk_engine_context_alignment(), &ea);
    auto *fm = aligned_storage(brk_fx_context_size(), brk_fx_context_alignment(), &fa);
    (void)decoder;
    if (!em || !fm) return 1;
    auto *engine = brk_engine_context_init(em, brk_engine_context_size());
    auto *fx = brk_fx_context_init(fm, brk_fx_context_size());
    if (!engine || !fx) return 2;
    brk_play_ctx(engine, 0);
    brk_fx_init_ctx(fx);
    std::free(ea); std::free(fa);
    return 0;
}
