# Akai-style cyclic stretching

## What this is

The SDK provides an independent, allocation-free C99 implementation of the classic cyclic read-head technique as an
offline sample-preparation operation. In Choppah this is an additional, separately selectable S950-style page/mode on
the existing pad workflow. It must coexist with the current Stretcher page and its grain engine; it must never replace,
change the defaults of, or silently alter the existing Stretcher implementation. It stretches or compresses mono floating-point audio while keeping local read
speed (and therefore pitch) approximately constant. Its metallic/comb-like character comes from periodically
inserting or removing a short section and crossfading the splice.

This is **not** a byte-for-byte S950 ROM emulator. The S950 manual documents its offline STRETCH operation, D-TIME,
AUTO-D and separate Mono/Poly modes. Public documentation describes the resulting metallic/tremolo character, but
does not specify the complete internal algorithm. This implementation uses the published cyclic read-head model;
cycle length is the user-facing counterpart to the vintage cycle/D-time control. It does not reproduce original
firmware Auto-D or Mono/Poly analysis yet.

The Z950 reference documents CYCLIC/INTELL behavior derived from S1000 v4.4 firmware. Its INTELL search is specifically
S1000-derived. This SDK implementation does not copy Z950 or other third-party source code.

## API

Link the choppah::akai_stretch target and include choppah/engine/akai_stretch.h.

- ratio: output length divided by input length, 0.25x..20x. 1.0 is a transparent copy.
- cycle_samples: cycle length in input samples, 20..2000.
- width: linear crossfade width, 0..4 cycles.
- choppah_akai_stretch_output_frames: query destination capacity.
- choppah_akai_stretch_process: prepare a complete output buffer into caller-owned memory.
- choppah_akai_stretch_read: calculate one output sample directly from the source and output-frame position. The
  caller advances the frame counter and wraps at the queried output length. This constant-work, allocation-free read
  API is the intended primitive for a real-time pad renderer; it does not allocate or copy a stretched buffer.

The caller owns both buffers for the offline process API; they must not overlap. No allocation, locks, file access, or
global state are used. The real-time read API performs a bounded number of arithmetic and interpolation operations per
sample, with no allocation or mutable shared state. Benchmark its worst-case cost on the target FM-1 before enabling it
in the live renderer. Both APIs return zero for invalid parameters or out-of-range requests.

## Choppah UI and integration contract

- Preserve the existing Stretcher page, grain engine, parameters, saved settings, and sound unchanged.
- Add a separate S950/Cyclic page to the pad's page/mode navigation. Switching pages selects the new algorithm only
  for that page; it does not migrate or overwrite existing Stretcher settings.
- Keep the algorithm selectable alongside the existing mode. The user can return to the original Stretcher page at
  any time and get its existing behaviour.
- The current SDK component is an offline/sample-preparation prototype. The `choppah_akai_stretch_read` sample-at-position API now supplies the bounded-cost read primitive for a separate
  real-time pad mode. Firmware integration and target-device callback benchmarking remain separate work; it must not
  replace the current grain renderer.

## Validation and next fidelity work

The component test covers unity transparency, stretch/compression duration, finite output, pitch retention on a
440 Hz reference, and destination-capacity rejection.

Before describing this as an accurate S950 recreation, compare rendered outputs against real S950 captures across
different source classes and D-TIME settings. Remaining fidelity work is to characterize AUTO-D and Mono/Poly behavior
from measured references, then benchmark sample-preparation time and memory requirements on target hardware.
