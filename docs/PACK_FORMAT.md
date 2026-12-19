# CHOPPAH's pack format

One pack, every device. This page is the format; `choppah/pack/pack.h` (`choppah::pack`) reads it in C, `chpk.js` in fm1-break-choppah reads and writes it in JavaScript, and `tests/packs` holds packs with what a reader must find in them.

All numbers are little-endian. Offsets are in bytes. CRCs are CRC-32 as zlib makes it. Sound is mono IMA ADPCM, 4 bits a sample, low nibble first, from predictor 0 and index 0: `(samples + 1) / 2` bytes.

## The rules

1. One format for every device. A device plays the parts it can and skips the rest; it never needs a variant of its own.
2. Chunks, effects and numbers are only ever added. None is reordered, reused or given another meaning.
3. What a program doesn't know, it keeps when it saves: unknown chunks, and unknown keys in `META`.
4. A chunk longer than a reader knows is read for the part it knows. A shorter one is wrong.
5. "Is this a pack?" and "does it fit this device?" are two questions with two answers. Every pack on choppah.app also fits an FM-1; that is the hub's rule, not the format's.
6. What is in a pack refers only to that pack. What is kept outside one refers to the pack's id and a number within it.

## The kinds of file

| | Starts with | What it is |
| --- | --- | --- |
| `.chpk` | `CHPK` | The pack: made by the builder, kept by the hub |
| Install file | `CHIM` | What an FM-1 is sent: one or two banks |
| Bank | `CHB1` | Breaks, and from version 2 on the pack's chunks. Before packs, a file of its own (`.chb`) |

### `.chpk`

| At | | |
| --- | --- | --- |
| 0 | 4 | `CHPK` |
| 4 | u16 | version, 1 |
| 6 | u16 | chunks |
| 8 | u32 | bytes after this header |
| 12 | u32 | their CRC |
| 16 | | the chunks: tag (4), length (u32), data, zeros up to 4 bytes |

`META` and `BANK` must be there. No known chunk may be there twice. An unknown one may.

### Install file

`CHIM`, u16 version 1, u16 banks (1 or 2), a u32 length for each, then the banks. Length 0: that bank is emptied. The breaks of both banks are one list; the chunks of both are one set.

### Bank

| At | | |
| --- | --- | --- |
| 0 | 4 | `CHB1` |
| 4 | u16 | version: 1, or 2 with chunks |
| 6 | u16 | breaks, 0 to 16 (0 only in version 2) |
| 8 | u32 | bytes after this header |
| 12 | u32 | their CRC |
| 16 | 168 each | the breaks |
| | | version 2: u32 count, then chunks as in a `.chpk` |
| | | the breaks' sound |

A break:

| At | | |
| --- | --- | --- |
| 0 | 12 | name, zeros after it |
| 12 | u32 | tempo x 100 |
| 16 | u32 | Hz |
| 20 | u32 | samples |
| 24 | u32 | where its sound is, from the bank's start |
| 28 | u32 | its bytes |
| 32 | u8 | bars |
| 33 | u8 | slices, 1 to 32 (8, 16 or 32 from the builder) |
| 34 | 2 | zeros |
| 36 | u32 x 33 | where each slice starts, never going back; the one after the last is the break's length. A reader takes the length there also when a maker's rounding left it a few short; an FM-1 refuses such a break |

## The chunks

`.chpk` says the pack's details in `META`. A device without a JSON parser gets the same as `PACK`, `SSET` and `THEM` in its install file. The other chunks are the same in both.

| Level | Chunks | Who reads them |
| --- | --- | --- |
| Core | `META` or `PACK` `SSET` `THEM`; the breaks | Every device |
| Layer | `OVLY` `LOOP` `SHOT` `SHEX` | Devices that play the SDK's layer |
| Sound | `PADS` `FXCH` `SLCE` | Devices with the SDK's effects |
| Extras | `KMAP` `PATN` `MIDI` `THMB` | Devices that have the feature |

### `META`: the details, JSON in UTF-8

| Key | | When it is missing or wrong |
| --- | --- | --- |
| `id` | The pack's UUID, the same in all its versions | refused |
| `name` | Up to 16 of `A-Z 0-9 . _ -` and space. Others become a space, letters capitals | refused when nothing is left |
| `author` | The same | empty |
| `author_full` | As it was typed, up to 80 characters | `author` |
| `created`, `updated` | Unix seconds. `updated` tells versions apart | 0 |
| `theme` | `bg panel text dim hi mid wave warn`, each `#rrggbb` | CHOPPAH's amber, colour by colour |
| `themes` | 1 to 8 of those, each with a `name` (12). The first is the pack's own and wins over `theme` | `theme` |
| `slots` | For each break in order: the table below | as in the table |
| `description`, `tags`, `midi_tracks` | For people and the hub | |

| In `slots` | | When it is missing or wrong |
| --- | --- | --- |
| `loop_steps` | The part that loops, in 32nds of the break: 4, 8, 16, 32 | 32, all of it |
| `loop_start` | Where it starts, 0 to 31. Past the end: as late as it fits | 0 |
| `bpm` | A tempo in place of the break's own, 40 to 300 | the break's own |
| `gain_db` | -24 to 12 | 0 |
| `pitch` | -24 to 24 semitones | 0 |
| `swing` | 50 to 75 % | the device's |
| `roles` | What each slice is: `K` `S` `H` `P`, `-` for none. Up to 32 | heard from the sound |
| `pitch_mode` | `keep` or `speed` | the device's. No reader uses it yet |

A number outside its range is moved to its nearest end.

### `PACK` (56), `SSET` (40 a break), `THEM`

| `PACK` | | `SSET` | |
| --- | --- | --- | --- |
| 0 | id, 16 bytes | 0, 1 | `loop_steps`, `loop_start` |
| 16 | name (16) | 2, 3 | `pitch`, `gain_db`, signed |
| 32 | author (16) | 4 | u16 tempo x 100, 0 the break's own |
| 48 | u32 created | 6 | `swing`, 0 the device's |
| 52 | u32 updated | 8 | 32 x role: 1 kick, 2 snare, 4 hat, 8 other, 0 none, `FF` heard |

`THEM`: 16 bytes a theme, its eight colours as RGB565 in `theme`'s order, then 16 zeros. A theme of zeros ends the list. Themes have no names here: a device shows the pack's name and a number.

### `OVLY`, `LOOP`: up to 4 loops

`OVLY` is one loop: u32 Hz, u32 samples, u32 tempo x 100, u8 bars, 3 zeros, its sound. In a pack without `LOOP` it is loop 1.

`LOOP` is a u32 count, 32 bytes for each, then their sound:

| At | | |
| --- | --- | --- |
| 0 | 8 | name |
| 8, 12, 16 | u32 | Hz, samples (64 to 655,360), tempo x 100 |
| 20 | u32 | where its sound is, from the chunk's data |
| 24 | u8 | bars, 1 to 32 |
| 25 | u8 | 1: on when PLAY starts (loop 1 always is). 2: its sound is `OVLY`'s |
| 26 | u8 | level, 0 to 100 |
| 27 | i8 | filter: -50 low-pass, 0 none, 50 high-pass |
| 28 | u8 | comes in: 0 now, 1 beat, 2 bar, 3 its window |
| 29, 30 | u8 | its window: first bar, bars (0 all) |
| 31 | u8 | group 1 to 4, of which one loop plays at a time. 0: one of its own |

### `SHOT`, `SHEX`: up to 16 one-shots

`SHOT` is a u32 count, 32 bytes for each, then their sound:

| At | | |
| --- | --- | --- |
| 0 | 8 | name |
| 8, 12 | u32 | Hz, samples (2 or more) |
| 16 | u32 | tempo x 100: it follows the tempo. 0: it keeps its own speed |
| 20 | u32 | where its sound is, from the chunk's data |
| 24 | u8 | level, 0 to 100 |
| 25 | u8 | 0 plays out, 1 while held, 2 loops while held |
| 26 | u8 | choke group, 0 none, 1 to 4 |
| 27 | u8 | comes in: 0 now, 1 the 16th, 2 the beat |
| 28 | i8 | pitch, -24 to 24 |
| 29 | u8 | decay: 0 none, 1 long to 31 short |
| 30 | u8 | 1: the break is silent while it sounds |

`SHEX` plays them as notes: the same count, then 8 bytes for each: 1 when it is on, root note, attack, decay, sustain, release (0 to 127), 2 zeros. Without it: off, 60, 0, 24, 96, 24.

### `PADS` (616), `FXCH` (852 or 1,224), `SLCE` (176 legacy or 212 current): the SDK's own types

These hold SDK types as they are in memory, floats included (IEEE, 32 bits).

| Chunk | Holds |
| --- | --- |
| `PADS` | 11 times `brk_fxslot_t` (20) and `brk_fxx_t` (36). `rsv[0]` of the slot is what the pad works on: 0 the mix, 1 the layer, 2 the break |
| `FXCH` | `brk_fx_t` (116: slots 1 to 4), `brk_mbc_t` x 4 (320), `brk_fxx_t` x 4 (144), then slots 5 and 6: `brk_fxslot_t` x 2 (40), `brk_mbc_t` x 2 (160), `brk_fxx_t` x 2 (72) |
| `FXCH`, 1,224 | and then 1, seven preset numbers, and `brk_dub_params_t` x 7 (364): the DUB of each slot, and the DUB pad's |
| `SLCE` | `brk_keyset_t` x 16 (64), `brk_slicefx_t` x 16 (64), `brk_padset_t` (84). A 176-byte legacy chunk has the former 48-byte padset; readers accept it and use default independent roll settings. |

These types are stored in memory layout. Changing a stored type changes its chunk length; readers accept the previous 176-byte `SLCE` layout and the current 212-byte layout. `src/pack/pack.c` stops the build when a stored type's expected size changes. A device must still check the values: an effect it doesn't have, a float that is no number. A device must still check the values: an effect it doesn't have, a float that is no number.

### `KMAP` (44), `PATN`, `MIDI`, `THMB`

- `KMAP`: 4 bytes for each of the FM-1's 11 black keys: 0 its effect pad, 1 a loop, 2 a one-shot, 4 nothing; which one; 2 zeros. 3 is read as 0.
- `PATN`: the FM-1's recorder. `PAT2`, u32 events, 8 bytes; 16 patterns of 16 bytes (u16 first event, u16 events, u8 bars 0 to 8, u8 next pattern or `FF`, u8 1 when it holds a whole take, u8 quantise, u16 kick, snare and hat steps as bits, 2 zeros); then 4 bytes an event. What an event means is the FM-1's, so other devices can't play them yet.
- `MIDI`: u16 version 1, u16 1 when it loops, u32 events (1 to 16,000), u32 milliseconds, u32 microseconds a beat; then 8 bytes an event, in order of time: u32 milliseconds, status (channel messages only), two data bytes, track.
- `THMB`: a WebP, PNG or JPEG of at most 64 KB. Never in an install file.

### No longer used

`SCNE` `CHAN` `GRUV` `EVNT` `GROO` `FILL`: left out since CHOPPAH 2.0. A reader passes over them without a word. Their tags stay taken.

## What an FM-1 is sent

Its INFO version says what it reads. Below 3: version 1 banks, the breaks alone. 3: `PACK` `SSET` `THEM` `OVLY`. 5: the layer, `PADS`, `KMAP` (with a layer and no map of its own, a pack gets one: its loops, then its one-shots, on the first keys). 10: `SLCE`, `PATN` and the first 852 bytes of `FXCH`. 11: `MIDI`. 13: all of `FXCH`.

## The test packs

`tests/packs/both` are packs the hub's module reads too; each `.txt` is what it finds. `refused` are files that are no pack, with the reader's reason. `wider` are packs by this page that an FM-1, and today's `chpk.js`, don't take: another rate, another number of slices, longer chunks. `tests/packs/dump.c` says what the C reader finds in the same words.
