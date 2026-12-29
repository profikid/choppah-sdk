# Akai-style cyclic stretching

## What this is

The SDK provides an independent, allocation-free C99 implementation of the classic cyclic read-head technique as an
offline sample-preparation operation. It stretches or compresses mono floating-point audio while keeping local read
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
- choppah_akai_stretch_process: process into caller-owned output memory.

The caller owns both buffers. They must not overlap. No allocation, locks, file access, or global state are used. Run
this operation during sample preparation, not inside the audio render callback. It returns zero for invalid parameters
or insufficient output capacity.

## Validation and next fidelity work

The component test covers unity transparency, stretch/compression duration, finite output, pitch retention on a
440 Hz reference, and destination-capacity rejection.

Before describing this as an accurate S950 recreation, compare rendered outputs against real S950 captures across
different source classes and D-TIME settings. Remaining fidelity work is to characterize AUTO-D and Mono/Poly behavior
from measured references, then benchmark sample-preparation time and memory requirements on target hardware.
