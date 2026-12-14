# Device code ownership audit: FM-1 and CHOPPAH Boy

**Status:** ownership proposal and migration guardrails. This document does not claim that either consumer has completed migration.

## Decision

The CHOPPAH SDK is the single implementation authority for portable audio-engine and sample-processing algorithms shared by device applications. FM-1 and CHOPPAH Boy should adapt their platform services to that implementation rather than maintain independent copies.

A source file is not SDK-owned merely because it is duplicated. It must be portable, have a coherent engine/utility contract, and be testable without a device runtime.

## Confirmed duplicated DSP units

The following files were compared in the FM-1 and Boy trees. The SDK already has corresponding implementation units.

| Concern | FM-1 | CHOPPAH Boy | SDK owner | Audit result |
| --- | --- | --- | --- | --- |
| Break playback / engine | `app/dsp/brk.c` | `app/dsp/brk.c` | `src/engine/brk.c` | Both device copies exist and differ; SDK implementation is the shared authority candidate. |
| Effects engine | `app/dsp/brk_fx.c` | `app/dsp/brk_fx.c` | `src/engine/brk_fx.c` | Both device copies exist and differ; do not reconcile by copying one device version over the SDK. |
| DSP math | `app/dsp/brk_math.c` | `app/dsp/brk_math.c` | `src/engine/brk_math.c` | Device copies were byte-identical in the comparison. |
| IMA ADPCM | `app/dsp/adpcm.c` | `app/dsp/adpcm.c` | `src/engine/adpcm.c` | Device copies were byte-identical in the comparison. |
| Split / sample helpers | `app/dsp/brk_split.c` | `app/dsp/brk_split.c` | `src/engine/brk_split.c` | Device copies were byte-identical in the comparison. |

The SDK already exposes the corresponding CMake components: `choppah::engine`, `choppah::math`, `choppah::adpcm`, and `choppah::sample_tools`. The engine target intentionally remains a complete playback + FX runtime; utility targets are independently linkable.

## Ownership boundaries

| Code / responsibility | Owner | Reason |
| --- | --- | --- |
| Break playback, scheduling, slices, layers and portable musical processing | SDK engine | Shared deterministic audio behavior. |
| FX algorithms, routing and DSP state implementation | SDK engine | Shared audio behavior; each instrument instance owns its playback and paired FX contexts. |
| Stateless DSP math, codecs and portable sample transformations | SDK utility components | Reusable without a device runtime. |
| Pack discovery, filesystem access, install/update flows and persistent storage | Device application | Paths, media and lifecycle differ by platform. |
| Audio-device setup, callback/thread lifecycle, output conversion and hardware buffers | Device adapter | Platform-specific runtime integration. |
| Buttons, knobs, display, LED behavior, Bluetooth and hardware identity | Device application | Hardware-specific behavior. |
| MIDI transport, USB/Bluetooth I/O and device-specific controller mapping | Device application | Transport and mappings vary by device. Portable event semantics may be shared only after a separate API design. |
| UI, navigation, emulator presentation and application settings | Device application | Presentation and product workflows are not portable engine responsibilities. |
| Pack-building CLI, source discovery and filesystem orchestration | Host tooling / device tooling | The reusable transformation algorithms may live in SDK sample tools; orchestration does not. |

## Consumer migration status observed during this audit

### CHOPPAH Boy

PR [#4 — use Boy-owned SDK playback and FX contexts](https://github.com/profikid/choppah-boy/pull/4) adds an opt-in SDK backend and a Boy-owned context adapter. The local DSP backend remains the default and its source files are retained. That is a safe migration stage, not proof that the duplicate implementation can already be deleted.

Required before making SDK the only backend:
- one shared deterministic parity harness that feeds identical events, samples, settings and render duration to both backends;
- explain and resolve every output mismatch (do not compare unrelated test suites or loosen thresholds);
- SDK-backed desktop and target-architecture build/link;
- device acceptance for lifecycle, memory and audio behavior;
- an explicit decision to remove the local fallback.

### FM-1

The current `build.sh` delegates firmware compilation to `base/tools/build.py`. The application source tree still contains legacy DSP files and legacy DSP header references. This audit has not yet established the exact production source list or proved that the released firmware is linked against the SDK revision.

Required next:
- trace the real fm1-base build manifest and source selection used by the production firmware, host simulator and web emulator;
- verify the pinned SDK revision and compile definitions in each target;
- route the production build through the SDK context API and a small FM-1-owned adapter;
- compare deterministic render fixtures and inspect target memory/linker placement before removing local sources.

Do not infer successful migration from the presence of SDK files, a submodule, or a host-only build.

## Related SDK work

SDK PR [#123 — modularize playback and FX internals](https://github.com/profikid/choppah-sdk/pull/123) is complementary: it decomposes the portable engine implementation internally while preserving the public API and compatibility facade. This ownership audit does not duplicate or replace that work.

## Safe migration sequence

1. Keep the SDK as the canonical source for shared DSP; do not introduce new device-local copies.
2. Complete the Boy parity gate and FM-1 production build-path audit independently.
3. Move only missing portable algorithms into SDK modules, with public contracts and SDK-owned regression tests.
4. Switch each device to a pinned SDK revision behind its own adapter; retain fallback code until parity and device acceptance pass.
5. Remove each device's duplicate DSP source only in the same consumer PR that proves the SDK path is used by all relevant build targets.
6. Keep UI, hardware, storage, MIDI transport and platform lifecycle in the device repositories.

## Explicit non-goals

- No wholesale move of `app/app.c`, UI or application state into the SDK.
- No move of PortMaster, SDL, fm1-base, filesystem or hardware code into the SDK.
- No deletion of local DSP sources based on filename similarity alone.
- No breaking FM-1 release work to force an unverified SDK migration.
- No claim that a proposed or open PR is shipped firmware.

## Validation checklist for future extraction PRs

- [ ] Ownership and dependency rationale documented for every moved file.
- [ ] Public headers remain C99 and C++ consumer compatible.
- [ ] No device/platform dependencies enter SDK targets.
- [ ] No allocation, locks, blocking I/O or lazy initialization in render paths.
- [ ] Context ownership and external buffer lifetimes are explicit.
- [ ] Same-source deterministic parity tests cover the consumer migration.
- [ ] Host tests, sanitizer tests and target-architecture build/link pass.
- [ ] Consumer release records the exact SDK tag or immutable commit.
