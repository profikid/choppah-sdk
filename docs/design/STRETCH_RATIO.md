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
- STRETCH has a time of its own (`brk_slow_state_t`, 15 Dec 2026): while it is held the loop's steps, the generator's phrase and the keys' repeats pass 1 / ratio as fast, eased as the voices are, so the break runs on without a jump and round its end. The transport's steps count on underneath: the clock and the patterns keep the tempo (the pack's loops too, without the layer's memory), a key's snap point is on it, and let go, the loop's next slice and a key's loop are back on it. A voice that was stretched is `late`: after the pad nothing runs on from it. None of DOUBLE's or HALF's path or settings is in it (`HALF_IS`). Engine tests: `test_stretch_slow`, `test_stretch_keys`, `test_half_modes_apart`.
- A time to get there (`brk_stretch_time_ctx`, 15 Dec 2026): worked out once a block (`brk_stretch_block`), the voices' own smoothing between blocks. Engine test: `test_stretch_time`.
- A time to come back (`brk_stretch_release_ctx`, 22 Dec 2026): the pad let go, `stretch_back` drops the ratio from where it was to 1x and lets it bounce twice, to a quarter and a sixteenth of its doublings, over that many 16ths; STRETCH's own time runs on until then (`slow.held`), so the end is the plain let go it always was. 0, the default, is off at once. Engine test: `test_stretch_release`.
- The layer too (`brk_stretch_layer_buffer_ctx`, 22 Dec 2026): two grains a voice in the caller's memory, each with an ADPCM decoder copied from the voice's own at its slow place, so no grain decodes again from a mark (about twice a loop's usual decoding). A loop's `pos` stays on the bars underneath and it fades onto that in 5 ms at the end; a one-shot goes on from where it is. A shot landing a break change keeps its time. Engine test: `test_stretch_layer`.
- The grains, their window and the ratio's smoothing are the ones of the first version (`4c29942`), untouched.
- Host checks, 15 Dec 2026: the grains themselves are the first version's, but the loop under the pad no longer sounds as `4c29942` did, on purpose: that one ran at DOUBLE's pace, this one is slowed. Engine tests: `test_stretch_pad_ratio`, `test_keys_no_gap`, `test_stretch`.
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
