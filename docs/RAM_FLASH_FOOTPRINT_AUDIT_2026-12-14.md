# SDK RAM and Flash Footprint Audit

**Audit date:** 2026-12-14  
**Repository:** `profikid/choppah-sdk`  
**Audited baseline:** `main` at `b306a4917086b08423bea4288df86ad54617e272`  
**Scope:** static/runtime RAM, flash image size, code/data placement, allocation ownership, and opportunities to reduce memory without changing sound or product behaviour.

## Executive summary

This is a source-level audit, not a measured target-device memory report. The repository currently has host CMake tests, but the audit did not execute a JieLi/PI32V2 device build or inspect a final linker map. No savings are claimed until measured on the FM-1 target.

The highest-value work is to make memory costs explicit and measurable, then reduce fixed reservations and duplicate ownership where the product contract permits. Do not reduce audio buffers, delay/reverb lines, or voice counts merely because they are large: they are user-visible DSP capacity.

## Confirmed source-level findings

### 1. FX state is deliberately reserved for every chain slot and pad voice

- `BRK_FX_SLOTS = 6`, `BRK_FX_SAVED = 4`, `BRK_PAD_V = 4`, therefore `BRK_FX_ALL = 10` and six slot states are external.
- `BRK_PAD_ST_BYTES = 2200`; the FM-1 caller reserves `BRK_FX_POOL_ST * BRK_PAD_ST_BYTES = 6 * 2200 = 13,200 bytes`.
- The SDK also embeds four `slot_st_t` states in its FX state pool. A compile-time assertion proves each state fits within 2,200 bytes, not its exact size.
- The state structure carries storage for several effect families at once (including flanger/tape delay samples, EQ/filter state, multiband state and other effect state), even though a given slot runs one effect type at a time.

**Opportunity:** measure actual `sizeof(slot_st_t)` on the target compiler, then evaluate effect-specific overlays/unions or smaller effect-state representations. Keep per-slot isolation and independent instances. Only claim savings from measured structure sizes and target map deltas.

### 2. Reverb owns a fixed internal delay-memory array

The Dattorro reverb's `RV_MEM` formula resolves to **18,017 int16 samples = 36,034 bytes** of delay memory, before its scalar state and alignment. The implementation describes this as one shared reverb engine, not one reverb per slot.

**Opportunity:** preserve current decay/pre-delay and sound. Explore whether any line capacity is over-provisioned relative to supported parameter ranges; validate with tail, modulation, freeze/edge and audio regression tests. Do not shorten lines based on a nominal setting alone.

### 3. DUB delay storage is caller-owned

The SDK's `dub_pool_t` references caller-provided sample memory. The FM-1 currently supplies one 30,720-sample int16 buffer (61,440 bytes) split between the chain and DUB pad paths.

**Opportunity:** verify the actual maximum delay time, stereo/mono representation, sample rate and safety margins. Consider reducing only if a proven maximum-use calculation and listening/regression tests show no supported setting is lost.

### 4. Playback contexts are caller-owned and allocation-free

`brk_engine_context_size()` and `brk_engine_context_alignment()` expose the exact allocation contract; init/reset/render do not allocate. The implementation also retains a static legacy default context for compatibility.

**Opportunity:** measure the context size and inspect whether the target firmware links both the legacy default context and an explicitly allocated context. If the legacy facade is not needed by a consumer, split compatibility code/state so linker garbage collection can remove it. Do not create a second context unnecessarily.

### 5. Static compatibility state and context APIs need a whole-image audit

The SDK retains a static default FX engine state while also exposing caller-owned FX contexts. Verify whether both are retained in each consumer image and whether the application uses one API family consistently. The source-level existence of a static object does not prove it survives section garbage collection; inspect the map and symbols.

### 6. Build configuration and dead stripping are not yet an SDK guarantee

The SDK CMake target builds a static engine library and independently linkable math, ADPCM and sample-tools components. The target does not currently publish a target-device size report or a linker-map regression gate.

**Opportunity:** add a reproducible embedded-consumer size job using the exact JieLi compiler, flags, linker script and libraries used by FM-1. Report section totals and largest symbols. Keep host test sizes separate from device numbers.

## Prioritized opportunities

| Priority | Area | Why it matters | Required evidence |
|---|---|---|---|
| P0 | Target build/map baseline | Without it, savings are guesses | ELF/map, `.text/.rodata/.data/.bss`, load/run addresses, largest symbols |
| P1 | Duplicate legacy/default contexts | May retain a second large state graph | Symbol/map proof and link variants |
| P1 | FX slot state representation | Up to 22,000 bytes reserved across ten slot states, including external pool | Target `sizeof`, active effect matrix, audio parity |
| P1 | Reverb line capacity | 36,034 bytes of fixed int16 storage | Parameter-bound proof and tail regression |
| P2 | DUB buffer capacity | Consumer-owned 61,440-byte FM-1 allocation | Maximum-time and audio validation |
| P2 | Context structure fields | Context size scales with every instance | Per-field size report and ownership/lifetime review |
| P3 | Constants/tables/strings | May contribute to flash and RAM depending on placement | Linker map and symbol section placement |

## Required measurement protocol

For each candidate firmware build, capture:

1. Exact SDK commit, firmware commit, toolchain version, compiler/linker flags and linker script.
2. Final ELF, map file, firmware package byte count, and section totals: flash load image, `.text`, `.rodata`, `.data`, `.bss`, custom RAM sections and stack/heap reservations.
3. Largest symbols by section and size; specifically both default contexts, FX state, reverb memory, DUB memory, PCM, UI caches and Bluetooth/platform objects.
4. Runtime high-water marks for stack and heap where supported; pool usage/free margin; peak audio/render stack.
5. Before/after deltas from the same toolchain and configuration. Report absolute bytes and percentages.
6. Host regression tests plus target build, installable image validation, and audio behaviour checks.

A source-only estimate must be labelled as such. Never add repository WAV/source-file sizes to firmware RAM totals. Never treat a file's Git blob size as its loaded image size.

## Guardrails

- No heap allocation in audio render paths.
- Preserve current sound, effect independence, supported FX slot/pad count, delay/reverb behaviour, playback and layer voice counts, and external source lifetime rules.
- No removal of public SDK APIs or compatibility behaviour as a side effect of a memory optimization.
- Do not reduce buffers until capacity limits and worst-case concurrency are documented.
- Keep changes independently reviewable and measured; do not combine speculative refactors with memory-saving claims.

## Recommended follow-up

1. Add target ELF/map and section/symbol reporting to the embedded consumer build.
2. Record exact `brk_engine_context_size()`, alignment and `brk_fx_context_size()` for the target ABI.
3. Prove whether default compatibility contexts are retained in FM-1 and other consumers.
4. Quantify `slot_st_t` actual size and identify the largest mutually exclusive fields.
5. Run one change at a time, compare target maps, then run audio and device acceptance tests.


## Expanded source inventory and audit findings

### Playback context

- The public opaque context is backed by the private layout in `src/engine/internal/brk_internal.h`; `brk_engine_context_size()` and `brk_engine_context_alignment()` are the authoritative ABI queries. Its size is not safely inferred by adding individual members because padding/alignment and nested structs matter.
- The context contains separate lifecycle, control, scheduler/timing, voice, layer, event-queue and handoff state. Queue capacities such as QLEN=32, CLK_MAX=32, EV_MAX=8, OVB=64, OV_CK=4096 and LY_NCK=192 are explicit memory/performance trade-offs; changing them needs overflow/concurrency tests.
- `src/engine/brk.c` also defines a static default playback context for legacy entry points. If an application allocates a caller-owned context but still links/uses legacy wrappers, it may pay for both. Whether the default object is removed for a context-only consumer depends on compiler data-section granularity, archive extraction and linker garbage collection; verify with the final target map, not source inspection alone.

### FX context and dominant state

- `src/engine/brk_fx.c` defines `fx_engine_state_t`, returned in size by `brk_fx_context_size()`. It includes FX control, slot state, master/limiter state, overload state, reverb, DUB pool descriptors and routing.
- The same translation unit defines a statically initialized `fx_engine` used by the legacy compatibility facade. Context-only consumers must prove that this default object is not retained alongside their caller-owned FX context. This is a high-priority link/map question because the object includes the reverb state and four saved slot states.
- Each `slot_st_t` contains `float fl[2][256]`: **2,048 bytes per slot** for FLANGER/TAPE delay storage alone. Four embedded chain states plus six FM-1 caller-provided states can therefore reserve 20,480 bytes in these lines alone. The complete state also includes filters, envelopes, multiband state and RNG. The current 2,200-byte reservation per external state is a cap, not a measured target sizeof.
- The fields are candidates for effect-family overlays because a slot runs one effect type at a time. That change needs a field-lifetime matrix and audio parity tests; do not overlay fields that are concurrently read by meters, tails or transitions.
- Reverb uses one shared `reverb_state_t` with 18,017 int16 samples (**36,034 bytes**) plus indexes and scalar state. It is not one reverb allocation per slot.
- DUB's `dub_pool_t` stores pointers and metadata; the large delay samples are supplied by the caller. Do not attribute caller-owned DUB line bytes to the SDK context size.

### Build and component boundaries

- CMake exposes separate static components for math, ADPCM, sample tools and the engine. The engine currently compiles compatibility wrappers/defaults alongside context APIs. Link-time dead stripping can only remove unused functions/data at the granularity emitted by the target compiler.
- The SDK CI host build and AArch64 static-library build do not model the FM-1 PI32V2 ABI, linker script, platform pool or JieLi libraries. The added memory probe is explicitly labelled host ABI.
- The host probe reports exact host sizes for playback context, FX context and public structs. Run the same executable/probe with the actual target toolchain as part of the FM-1 build to get meaningful target context sizes.

## Follow-up audit matrix

| Domain | Confirmed source facts | Next measurable question |
|---|---|---|
| Playback context | Opaque caller-owned context plus static legacy default | Does FM-1 retain both after SDK migration? Exact target context bytes? |
| FX context | One reverb state, ten possible slot states, static legacy FX engine | Can context-only link drop default engine? Exact target sizeof and alignment? |
| Per-slot FX | 2,048-byte float flanger/tape line per slot | Can mutually exclusive state be overlaid or line storage compacted without audible change? |
| Reverb | 36,034-byte int16 delay memory | Can line lengths change while preserving full decay/tail and modulation? |
| DUB | Caller-owned external line memory | Exact supported time, sample rate, and line split; any excess capacity? |
| Queues | Fixed event/clock/layer queue capacities | Peak occupancy and overflow behavior on target? |
| Flash | Four static libraries/components; target image not measured here | Per-object target map, LTO/GC behavior and largest retained code/tables? |

## Measurement implementation added with this audit

- `tools/memory_report.c` prints host ABI context sizes and public structure sizes.
- `tools/memory_report.sh` captures host static-library section totals and largest symbols.
- SDK CI archives the report as an artifact.
- This host report is a reproducible baseline only; it is not a substitute for a PI32V2 ELF/map and runtime high-water report.


## Optimization 1 — mutually exclusive per-slot state overlay

Implemented on `optimize/fx-slot-state-overlay-2026-12`: the per-slot flanger/tape delay line (`float[2][256]`, 2,048 bytes) and the EQ state (`svf_t[3][2]`, 48 bytes because `svf_t` is two floats) now share a union. A slot runs exactly one effect type at a time, and these states are only accessed by their corresponding effect cases. The shared union therefore retains the 2,048-byte delay-line capacity while removing the additional 48-byte EQ allocation per slot. This is a source-layout saving of 48 bytes for each instantiated slot state; it is not a measured whole-device saving until the FM-1 target map confirms which slots are instantiated and retained. The separate `f[2]` filter state remains unchanged.

No DSP equations, buffer lengths, sample ordering, state reset paths, or effect parameters were changed. Target audio parity and target ABI size checks are required before merge.


## External FX slot stride follow-up

The first overlay reduced the per-slot state by 48 bytes, but the public external-slot stride remained at 2,200 bytes. The follow-up changes `BRK_PAD_ST_BYTES` to 2,152 bytes and replaces the loose fit assertion with an exact `sizeof(slot_st_t)` assertion. This allows the six caller-owned external slot states to use the compact stride, saving another 288 bytes in FM-1's external pool allocation; the four embedded states already gain 192 bytes from the overlay. Expected aggregate source-layout reduction is 480 bytes across four embedded and six external states. CI and the FM-1 target ELF report must validate the exact ABI and final image before treating this as shipped RAM savings.


## FX state overlay correction — TAPE requires concurrent storage

The short-lived 2,152-byte slot overlay was reverted after a source-level lifetime audit found that TAPE uses both `fl[2][FL_LEN]` as its wow delay line and `eq[0][2]` as its head-bump filters in the same processing path. Those buffers cannot share storage. The correct slot layout keeps the delay line and EQ filters separate, restores `BRK_PAD_ST_BYTES` to 2,200, and adds an exact compile-time assertion that the private slot structure matches the public external-slot stride. The prior 48-byte-per-slot / 480-byte target saving was invalid and must not be reported as a valid optimization. This correction prioritizes DSP correctness over the apparent RAM reduction.
