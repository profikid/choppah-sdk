# Bass synthesis provenance

## Implementation origin

The CHOPPAH bass synth in `src/synth/bass.c` and `include/choppah/synth/bass.h` is original CHOPPAH implementation code, written for this SDK. No source code, DSP routines, tables, patches or binaries were copied, ported, vendored or linked from another project.

## Research references

The following projects were considered only as high-level technical/design references during feature research:

- DaisySP: embedded synthesis patterns and lightweight oscillator/filter design.
- Mutable Instruments Plaits: compact synthesis voice architecture and distinct engine character.
- Open303: acid-style resonant subtractive synthesis concepts.
- Cinderwave and related small synth engines: small-footprint bass voice design.

These references do not create implementation dependencies or alter the SDK's MPL-2.0 licensing. Any future use of external source code requires a separate provenance and license review before it is proposed or accepted.

## Design decisions

- One mono voice per caller-owned context.
- Six original synthesis algorithms: SUB, 808, REESE, ACID, FM and FOLD.
- Shared envelope, phase, saturation and filter primitives.
- No sample assets, wavetable storage, heap allocation or external runtime dependency.
- Portable C99; hardware/UI responsibilities stay in the consuming application.
