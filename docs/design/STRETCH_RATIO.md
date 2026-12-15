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

- Implemented: the existing context API now accepts pitch-preserving stretch up to 32x; the render path retains its two overlapping grains and smoothed live ratio changes.
- Added host regression coverage for 2x versus 32x advancement and the 32x upper clamp.
- Not yet validated: full CMake/CTest, high-ratio listening quality, and FM-1 callback CPU.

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
