# High-resolution Stretcher ratio

## Goal

Replace the current discrete 2x–8x stretch selection with a smooth, high-resolution ratio that extends beyond 8x, while preserving the SDK's caller-owned playback-context architecture.

## Intended behavior

- Pitch-preserving time stretch remains the algorithm; this is not a playback-rate/pitch control.
- Expose a continuous ratio from 2.0x through 32.0x, with a fine-grained control mapping (the UI should display tenths, while the engine accepts a normalized/high-resolution value).
- Smooth ratio changes in the render path to avoid zipper noise and abrupt grain repositioning.
- Keep grain overlap/windowing stable at high ratios; validate aliasing, transient quality and CPU cost.
- Keep all mutable state in `brk_engine_context_t`; no default/global playback context.

## Implementation status

- Implemented: `brk_stretch_ctx` takes 2x to 32x. It is a setting of HALF SPEED's STRETCH, heard only while that pad is held; `brk_stretch_block` (internal) is the one place that decides it. At 1x the pad plays its own `dbl_rate`, 2x to 8x.
- The chops a step while STRETCH is held (`brk_dbl_hits`): 2 3 4 2 3 4 2 for 2x to 8x, as `dbl_rate` gave them when it was the ratio, and 2 above 8x.
- A time to get there (`brk_stretch_time_ctx`, 15 Dec 2026): worked out once a block (`brk_stretch_block`), the voices' own smoothing between blocks. Under 2x on the way, the loop keeps its own pace; from there on the chops are those of the ratio set. Engine test: `test_stretch_time`.
- The grains, their window and the ratio's smoothing are the ones of the first version (`4c29942`), untouched.
- Host checks, 15 Dec 2026: 490 renders (five breaks, 2x to 8x, 140 and 170 BPM, the loop, keys with and without the pad, stopped, let go) are the same sample for sample as `4c29942`. Engine tests: `test_stretch_pad_ratio`, `test_keys_no_gap`, `test_stretch`.
- What went wrong in between (#177, #178): the pad going down wrote `dbl_rate` over the ratio, and a key held choked the break until its snap point.
- Known: the same 30 ms of sound is read again more often as the ratio grows, so from about 16x a tone at the grains' rate (67 Hz) comes up. Longer grains (`brk_pitch_mode_ctx`) lower it.
- Not yet checked: on an FM-1 (the sound, the callback's CPU).

## Compatibility and implementation checks

- Audit the existing `brk_padset_t.dbl_rate` save byte and every pack/settings serialization boundary before changing its meaning.
- Preserve old saved values: legacy STRETCH values 0..6 must map to their existing 2x..8x behavior.
- Do not silently change DOUBLE's 2x..4x mapping.
- Prefer an append-only persisted representation or an explicit versioned mapping; do not change existing struct offsets without a migration.
- Add host tests for range endpoints, intermediate precision, legacy mapping, ratio smoothing and context isolation. (The 32x endpoint and upper clamp regression are now added.)
- Measure worst-case render cost at 32x on target hardware before enabling the full range by default.

## Acceptance criteria

- STRETCH reaches 32.0x and offers substantially finer control than seven detents.
- The audio engine, not only the display, honors the selected ratio.
- Legacy settings load with their previous audible meaning.
- Existing SDK host tests and target build pass; no global state is introduced.
