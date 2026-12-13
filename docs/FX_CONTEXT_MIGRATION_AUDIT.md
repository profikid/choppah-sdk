# FX Runtime Context Migration Audit

Status: internal migration audit, not a public multi-instance API contract.

## Current ownership boundaries

The FX implementation now has explicit private owners for its major DSP domains:

| Owner | Contents | Status |
|---|---|---|
| `fx_slot_state_pool_t` | Built-in slot DSP state; caller-backed external slot/pad DSP state pointers; per-slot modulation phase, RNG, envelope and meters; derived slot config; extra-chain and pad settings/render copies; pad gate/peak/busy state; per-slot FXX and multiband-compressor settings | Grouped; passed explicitly through slot setup/render |
| `dub_pool_t` | DUB line descriptors, caller-backed delay memory, frame capacity, per-instance parameters, pad gate/send history and selected chain DELAY slot | Grouped; passed explicitly through setup/render |
| `fx_master_state_t` | Limiter envelope, DJ filter position and master DJ filter integrators | Grouped; passed into sample rendering |
| `reverb_state_t` | Plate delay memory, line cursors, damping/history, interpolation and plate parameters | Grouped; passed into slot setup/render |
| `fx_block_state_t` | Snapshot of step/Slice Map hit inputs, sample index, first-reverb selection, per-sample delay/reverb sends | Per-call stack state |
| `fx_runtime_context_t` | Non-owning pointers to the four persistent owners above | Constructed on the `brk_fx_process` stack and passed through render helpers |

The context is deliberately a non-owning view over the existing default singleton owners. It removes hidden dependencies from the render helper call graph, but **does not provide independent engine instances**.

## Remaining singleton state

The following mutable state still sits outside the four owner objects and must be assigned an explicit owner before an opaque multi-instance context can be considered:

- Saved FX configuration and its render copy: `p_fx`, `fx`.
- Tempo and wet override: `p_bpm`, `p_wet_override`.
- Route/source inputs and controls: `p_src`, `p_rat`, `p_rdj`, `p_rwet`, `p_rpads`, `p_rout`, `p_lay`.
- Pending trigger publication: `pending_hits` (copied into per-call block state, but still published through a singleton API).
- CPU shedding and modulator-watch controls: `shed_hit`, `shed_lv`, `shed_n`, `watch`.
- The default instances themselves: `slot_state_pool`, `fx_master`, `rv_state`, `dub_pool`.

Some of these are configuration mailboxes shared between the main loop and audio callback. Moving them requires preserving their current publication/consumption semantics; a simple struct move is not enough if it changes atomicity, volatility, or callback timing.

## Required context API design

Do not expose the current pointer-view as if it were an engine context. The public context API should be added only after the following are explicit:

1. **Ownership and lifetime:** every mutable value belongs to one context; immutable tables remain shared and const.
2. **Memory contract:** caller-owned aligned workspace for large DSP state and delay buffers, with size/alignment queries; no hidden allocation in the audio callback.
3. **Initialization/reset:** deterministic init, reset and teardown semantics, including external pad and DUB buffer binding.
4. **Processing contract:** explicit context parameter on all mutating/process APIs; no active-global-context pointer.
5. **Threading:** define which setters may run concurrently with process, and preserve safe publication of parameter snapshots.
6. **Compatibility:** keep the existing C API as a default-instance facade over one default context until FM1 migration is ready.
7. **Isolation acceptance:** two contexts with different settings, samples, DUB/reverb buffers and pad memory must render independently when interleaved; resetting one must not affect the other.
8. **Regression acceptance:** compare the compatibility facade against the current single-instance baseline for transport, slot routing, hit triggers, DUB, reverb, pad tails and limiter behaviour; retain host, ASan/UBSan and AArch64 CI.

## Recommended implementation order

1. Move the remaining configuration mailboxes and route inputs into named owners, without changing their publication semantics.
2. Turn the four current persistent owner instances into members of one private owning runtime structure.
3. Change internal entry points to accept that owning context, retaining the default-instance facade.
4. Add caller-workspace sizing/alignment and explicit bind/init/reset APIs.
5. Add two-context interleaving/isolation tests before exposing or pinning the public API.
6. Only then migrate the FM1 consumer and consider an SDK 1.0 stability contract.

## Release boundary

The current SDK remains a single-instance engine. The private owner/context refactors are preparatory work. Do not advertise multiple instances, freeze the context ABI, or bump the SDK to 1.0 until the isolation and memory/threading acceptance gates above pass on host and AArch64.
