# Akai-style cyclic stretching

The time stretch of the old Akai samplers, in two places:

- **Live, in the playback engine:** HALF SPEED's mode 3, CYCLIC (`brk_half_mode_ctx`, `brk_cyclic_ctx`,
  `brk_cyclic_auto_ctx` in [brk_context.h](../include/choppah/engine/brk_context.h)). This is what a device plays.
- **A whole sample at a time:** `choppah::akai_stretch`
  ([akai_stretch.h](../include/choppah/engine/akai_stretch.h)), for tools that prepare samples. The FM-1 firmware doesn't
  link it.

It stands beside STRETCH, the engine's two overlapping grains. Neither has any of the other's settings, and HALF, DOUBLE
and STRETCH sound bit for bit as they did.

## The method

One head reads the break at its own speed, so its pitch stays. The slowed break falls behind it. When the head is one
cycle ahead, it goes back to where the slow break is, and the head it was fades out: that cycle is heard again. Under 1x
the head is behind, and goes on by a cycle: one is left out. A splice starts a new cycle every `D * x / |x - 1|` samples.
A slice always starts with its own hit, untouched.

| Setting | Range | What it does |
| --- | --- | --- |
| ratio | 0.25 to 20 | How much longer the break lasts; 1 is as it is |
| cycle (D-TIME) | 20 to 2000 samples at 44.1 kHz | Short: a buzz with a pitch of its own. Long: an audible stutter |
| width | 0 to 100 % of the cycle | How long a splice fades. Short is hard and metallic, long is smoother |
| AUTO-D (`brk_cyclic_auto_ctx`) | gives a cycle | The period the break's loudest part repeats at, at this tempo |

## What it slows

The same as STRETCH: the loop's steps, a key's loop, the generator, and the pack's loops and one-shots when the layer has
its memory (`brk_stretch_layer_buffer_ctx`). The transport, the patterns and the MIDI clock keep the tempo, and let go, the
break is where it would have been. A break's pitch setting stays. The ratio eases over a few milliseconds; STRETCH's TIME
and RELEASE don't apply.

## Cost

Per voice and sample: one interpolated read, two while a splice fades (STRETCH always takes two). No allocation, division
or search in the callback, except one division for the slowed step. AUTO-D reads about 250,000 products and belongs in the
main loop. The voices grow by 12 bytes each; the layer's memory stays 3,336 bytes. Not yet measured on an FM-1.

## How faithful it is

This is not a ROM emulation, and no S950 was measured. The S950's manual names D-TIME, AUTO-D and MONO / POLY without
giving the algorithm, so AUTO-D here is our own (autocorrelation), and MONO / POLY is left to the app as two widths. It was
written from the published description of cyclic stretching. No code comes from Z950 or any other project. Comparing
renders with a real S950 is still to be done.

## Tests

`test_cyclic` and `test_cyclic_layer` in `tests/engine/test_engine.c`: ratios from 0.25x to 20x heard as asked, the pitch
kept, no click or hole, the cycle found again D-TIME later in noise, a wide splice softer than a hard one, STRETCH's times
ignored, the break and the loops in place afterwards, AUTO-D's period at two tempos. `tests/components/akai_stretch.c`: the
whole-sample version.
