# Changelog

## Unreleased

- Add `brk_ly_hit_vel_ctx`, `brk_ly_note_vel_ctx` and `brk_role_hit_vel_ctx`: a one-shot, a chromatic note and a Slice Map hit at a velocity, 1..16, its level the square as `brk_key_vel_ctx`'s. The calls without one play full, sample for sample as before. Add `bass_set_bend`: a pitch wheel for the bass, up to an octave either way. For the FM-1's MIDI in (M-014, M-016). The engine context grows by a few bytes, the bass's by 4; the caller's storage must follow `brk_engine_context_size` and `bass_context_size`.
- Add `brk_ly_hit_at_ctx`: a one-shot at its own tick, on its sample, as `brk_key_at_ctx` does for a slice; it can be taken back before it sounds.
- Add SHAPER (`FXT_SHAPER`, 15, appended to the library): a transient shaper made for breaks. Attack and sustain either way, the front's length; on its MORE page a side-chain high-pass, an output and a soft clip. Asked for by the maintainer on 31 December 2026. The FX context does not grow; `BRK_NFXT` is 16, so a table by effect needs its row.
- The gate goes down to silence: `brk_gate_ctx` takes 0..1 (it stopped at 0.05). At 0 the break counts on without a sound and what is played over it is heard whole: a key let go ends with its window (the silent loop neither cuts it nor carries it on), a role hit ends with its slice, a roll sounds from its first hit, SCRATCH plays the record. Above 0 nothing changes. Same signature, no context change. Asked for by the maintainer on 31 December 2026 for the FM-1's GATE knob.
- Fix an outside clock followed (`brk_sync_ctx`): the clock's ticks are measured on the straight grid of a swung pair, so SWING is kept (at 75 % it was pulled to 72 and the beats came 30 ms early); far off, the jump lands on the clock's 16th with what is left of it, not a 16th ahead. Same signature, no context change. Asked for by the maintainer on 30 December 2026.
- CYCLIC, HALF SPEED's mode 3: the old Akai samplers' cyclic time stretch, live on the break, the keys and the layer, 0.25x to 20x (`brk_cyclic_ctx`: ratio, cycle, width; `brk_cyclic_auto_ctx`: AUTO-D). STRETCH, HALF and DOUBLE sound bit for bit as before. The same for a whole sample: `choppah::akai_stretch` ([docs/AKAI_CYCLIC_STRETCH.md](docs/AKAI_CYCLIC_STRETCH.md)).
- The FX chain costs about a quarter less with six effects on (host instructions; an effect 14 to 63 %): `brk_fx_samples` takes 16 samples through one effect at a time instead of walking the whole chain for every sample, DUB no longer works out its place twice, divides for a DRIVE of 0 or takes a sine for a MOD of 0, and the plate takes one sine for its two wobbles. The sound is the same (most effects bit for bit, the rest within rounding); a black key's DELAY reaches the DUB 0.34 ms later.
- The overload guard sheds by cost (`BRK_FX_SHED_BY_COST`, 1; 0 is the guard as it was): two late blocks within 0.2 s bypass the effect that costs the most, not the last one on. It fades out over a block and back in the same way, starts from nothing, and comes back after 2 s, twice as long each time it proves too much again (up to 32 s), or as soon as something is taken off the chain. `brk_fx_overload_ctx` and `brk_fx_shed_ctx` are as before. Asked for by the maintainer on 25 December 2026. The FX context grows by 76 bytes on PI32V2, 80 on a 64-bit host; the caller's storage must follow `brk_fx_context_size`.
- Fix long loops playing out of tune: a loop's place is kept as whole samples and the rest, no longer as one float. From 65,536 samples on the float only held 128ths, so a 16 kHz loop's step of 0.3628 became 0.3594: 16 cents flat, put back on its place with a jump at every bar line. The one-shots and STRETCH's grains keep the float. Reported and asked for by the maintainer on 25 December 2026. The context grows by 16 bytes on a 64-bit host; the caller's storage must follow `brk_engine_context_size`.
- Add the FX buses: `brk_fx_buses_t`, `brk_fx_buses_ctx`, `brk_fx_buses_from_route` and `BRK_BUSES`. The six slots are shared out over four buses and MASTER; each source has its bus and a second one it is sent to; a bus has a level and a wet and runs into another; a slot's own sound can go to another bus without what went in, or stay with what went in taken out. `brk_fx_route_ctx` sounds as before (within rounding, 2e-5) and is now the same path: its slot order is made into buses. Every slot still runs once a sample. Asked for by the maintainer on 24 December 2026 for the FM-1's ROUTE and FX pages. The FX context grows by 48 bytes; the caller's storage must follow `brk_fx_context_size`.
- Add RESAMPLE, pitch mode 2 of `brk_pitch_mode_ctx`: as KEEP LENGTH, and the grains read at the break's own rate, so the tempo moves the loop on the grid while the break keeps its own pitch at any BPM. The argument `keep_length` is now `mode`: 0 SPEED and 1 KEEP LENGTH are as before; 2, which was KEEP LENGTH too, is RESAMPLE. Contributed by [@sarahnvanweeren](https://github.com/sarahnvanweeren) (#190).
- Add `brk_stretch_layer_buffer_ctx` (and `BRK_STRETCH_LAYER_BYTES`): with this memory STRETCH takes the layer with it, the loops (the overlay) and the one-shots as slow as the break with their pitch kept, and the loops are sample for sample on their bars once it is over. Without it the layer keeps the tempo, as before. Asked for by the maintainer on 22 December 2026.
- Add `brk_stretch_release_ctx`: how long STRETCH takes to come back once its pad is let go, in 16ths. The ratio falls to the break's own speed and bounces there twice, then the break is where it would have been. 0, as a reset leaves it, is off at once, as before. Asked for by the maintainer on 22 December 2026 for the FM-1's STRETCH pad.
- Add `brk_key_at_ctx` (and `BRK_KEY_TPS`): a key at its own place on the transport, for a sequence played back. It is not snapped, and each down is its own hit, even when several fall in one snap or one step: the FM-1's SEQ played every hit as a hand's key, so a hit waited for the next snap point and a second hit before it took its place. Sent a little ahead, a down begins on its sample; a flush drops what still waits (a seek). Asked for by the maintainer on 20 December 2026 for the FM-1's session editor. The context grows by 72 bytes (TQLEN 8 timed keys).
- Add `bass_mod_t`, `bass_set_mod`, `bass_get_mod` and `bass_set_lfo_phase` to `choppah::synth`: an explicit attack, legato without a new attack, a sub octave on every engine and an LFO (SINE, SAW, SQUARE, RANDOM) on the tone, the pitch or the level, its phase lockable to the caller's bar. A context that never receives a `bass_mod_t` sounds as before. Asked for by the maintainer on 18 December 2026 for the FM-1's SUBWAY bass page. The context grows to 196 bytes (64-bit host).
- Fix the bass's sine for a negative phase: FM at a high index could leave the sine's range (peaks to 18).
- STRETCH is the break in slow motion: held, its steps, its slices and a white key's loop last the ratio times as long and go round as ever. It ran on DOUBLE's path, through the loop two to four times too fast, and a key held stopped looping. The transport's steps, the clock and the pack's loops keep their tempo, and let go, the break and a key's loop are where they would have been. A key pressed under the pad starts at its snap point.
- HALF SPEED's modes are apart: no mode hears another's settings.
- Add `brk_stretch_time_ctx`: how long STRETCH takes from the press to its ratio, in 16ths, each doubling as long as the one before; 0 (a reset's) is at once, as it was. `brk_status_t.stretch`, appended, is the ratio sounding. Asked for by the maintainer on 15 December 2026 for the FM-1's TIME knob.
- Fix the holes between slices played on the keys: a white key held no longer mutes the break bus. Its loop takes the break's own voice at the snap point, and what was sounding now sounds until then, as before #178.
- STRETCH plays the ratio set with `brk_stretch_ctx`. HALF SPEED going down, or its mode being sent again, no longer puts DOUBLE's 2x..8x rate in its place.
- `brk_stretch_ctx` sets the pad's ratio and is heard only while HALF SPEED is held in STRETCH (it was heard without the pad, and stayed on after it). Same signature; not in any release yet.
- Add `choppah::pack` (`choppah/pack/pack.h`): reads `.chpk` packs and FM-1 install images from memory, checked, without allocation and without the engine. Approved by the maintainer on 15 December 2026 for CHOPPAH Boy 3D, the first device after the FM-1 to play packs. The frozen engine API is unchanged.
- Write the pack format down (`docs/PACK_FORMAT.md`) and add shared test packs (`tests/packs`) made with the hub's own module.
- Fail the build when an SDK type that packs store changes its size.
- Freeze the public runtime API at the caller-owned playback/FX context boundary. Legacy singleton/default-instance APIs and compatibility facades are removed and must not return.
- Document that the SDK API freeze does not freeze CHOPPAH firmware, CHOPPAH Boy or Hub product development.
- Rename the installed CMake package from `ChoppahCore` to `ChoppahSDK`.
- Rename the aggregate engine target from `choppah::core` to `choppah::engine`; the old package and target names are removed without compatibility aliases. This is a preview-series breaking change.

## 0.3.0-preview.1

- Add opaque caller-owned playback contexts with queried size/alignment, initialization, reset and context-specific rendering.
- Add context-aware playback controls, event readers, MIDI sync, layer controls and Slice Map role/drum controls.
- Add caller-owned FX contexts and document one-to-one playback/FX pairing.
- Remove legacy singleton/default-instance APIs and compatibility facades; all stateful runtime calls use explicit contexts.
- Prove two paired playback+FX instances remain isolated when rendering blocks are interleaved; verify layer loop/shot sources and output buffers remain context-local.
- Fix a Slice Map role-hit path that previously routed voice starts and role events to the default playback instance.
- Keep stateless math, ADPCM and sample-preparation utilities independently linkable.
- Expand C99 integration, lifecycle, ownership, threading and release documentation.

This preview release establishes the context-only public runtime boundary. The API freeze is not a stable binary ABI guarantee and does not waive the documented 1.0 readiness gates.

## 0.2.0-preview

- Initial public C99 SDK package and complete `choppah::core` target.
- C and C++ smoke tests, installed-consumer test and AArch64 cross-compilation.
- Architecture, API contract, module and device integration documentation.

## Unreleased

- Add optional caller-owned mono bass synthesis component with SUB, 808, REESE, ACID, FM and FOLD engines.
- Export the independent `choppah::synth` CMake target and add synthesis component regression coverage and provenance documentation.
