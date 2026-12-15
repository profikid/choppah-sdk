/* SPDX-License-Identifier: MPL-2.0 */
/* CHOPPAH packs, read: the .chpk files of choppah.app and the install images an FM-1 is sent, with the same calls.
 * docs/PACK_FORMAT.md is the format, byte by byte.
 *
 * Memory in, checked views out. No files, no network, no allocation, no state: opening a file, keeping it and
 * installing it are the application's. chpk_read() checks everything it hands out, so a pack may come from anywhere.
 * What it hands out points into the memory it was given: keep that for as long as the pack is in use.
 *
 * "This is a pack" and "this device can play it" are two questions. The reader answers the first; how much memory a
 * break takes, or which parts a device plays, is for the application to look at (chpk_t has the sizes).
 *
 * Not for the audio callback: reading and decoding belong on another thread, before the sound needs them. */
#pragma once
#include <stdint.h>
#include "choppah/engine/brk.h"

#ifdef __cplusplus
extern "C" {
#endif

#define CHPK_BREAKS 32u                  /* most breaks: an FM-1's two banks of 16 (a .chpk has at most 16) */
#define CHPK_THEMES 8u
#define CHPK_LOOPS 4u
#define CHPK_SHOTS 16u
#define CHPK_PADS 11u
#define CHPK_UNKNOWN 8u

typedef enum {
    CHPK_OK,
    CHPK_E_KIND,                         /* not a pack: none of the three kinds of file */
    CHPK_E_CUT,                          /* shorter than it says */
    CHPK_E_DAMAGED,                      /* the checksum is wrong */
    CHPK_E_VERSION,                      /* made for a newer reader */
    CHPK_E_CHUNKS,                       /* a chunk missing, twice, or past the end */
    CHPK_E_META,                         /* its details aren't what they should be */
    CHPK_E_BREAK,                        /* a break that can't be played (chpk_t.at: which, from 1) */
    CHPK_E_LOOP,                         /* a loop or the overlay; at: which */
    CHPK_E_SHOT,                         /* a one-shot; at: which */
    CHPK_E_SOUND,                        /* PADS, KMAP, FXCH or SLCE */
    CHPK_E_PATTERNS,
    CHPK_E_MIDI,
    CHPK_ERRORS
} chpk_err_t;

typedef struct { const uint8_t *data; uint32_t len; } chpk_view_t;   /* data 0: not in this pack */

/* A theme's colours, 0xRRGGBB, in this order. */
enum { CHPK_BG, CHPK_PANEL, CHPK_TEXT, CHPK_DIM, CHPK_HI, CHPK_MID, CHPK_WAVE, CHPK_WARN, CHPK_COLOURS };
typedef struct {
    uint32_t rgb[CHPK_COLOURS];
    char name[13];                       /* "" when it has none: show the pack's name (install images have no names) */
} chpk_theme_t;

typedef struct {
    char name[13];
    uint32_t bpm_x100, rate, len;        /* its tempo, Hz, samples */
    uint8_t bars, nslices;
    uint32_t slice[BRK_MAX_SLICES + 1];  /* where each starts; slice[nslices] = len */
    const uint8_t *adpcm;                /* (len + 1) / 2 bytes */
    /* its settings, chosen by whoever made the pack */
    uint8_t loop_steps, loop_start;      /* the part that loops, in 32nds of the break: 4, 8, 16 or 32 (all) from 0..31 */
    int8_t pitch, gain_db;               /* -24..24 semitones, -24..12 dB */
    uint32_t bpm_set_x100;               /* a tempo to use in place of its own, 0 none */
    uint8_t swing;                       /* 50..75 %, 0 the device's own */
    uint8_t roles[BRK_MAX_SLICES];       /* 1 << ROLE_* for a slice, 0xFF: not said, roles_hear() finds it */
} chpk_break_t;

typedef struct {
    char name[9];
    uint32_t rate, len, bpm_x100;
    const uint8_t *adpcm;
    uint8_t bars, level, quant;          /* 1..32, 0..100, LYQ_* */
    int8_t filter;                       /* -50 low-pass .. 0 .. 50 high-pass */
    uint8_t wstart, wbars;               /* its window: the first bar, how many (0 all) */
    uint8_t autoplay;                    /* on when PLAY starts. The first loop always is */
    uint8_t group;                       /* 0..3: a loop coming on stops another of its group */
} chpk_loop_t;

typedef struct {
    char name[9];
    uint32_t rate, len, bpm_x100;        /* bpm 0: it keeps its own speed, else it follows the tempo */
    const uint8_t *adpcm;
    uint8_t level, mode, choke, quant;   /* 0..100, SHM_*, 0 none or 1..4, SHQ_* */
    int8_t pitch;                        /* -24..24 */
    uint8_t decay, cut;                  /* 0 none, 1 long .. 31 short; the break is silent while it sounds */
    uint8_t chromatic, root, attack, env_decay, sustain, release;   /* as brk_ly_shot_instrument_ctx takes them */
} chpk_shot_t;

typedef struct {
    uint32_t at;                         /* with CHPK_E_BREAK, _LOOP, _SHOT: which one, from 1 */
    uint8_t has_id;                      /* 0: a bank of before packs had one. Nothing below it is known then */
    uint8_t id[16];                      /* the pack's UUID: the same in every version of it */
    char name[17], author[17];           /* A-Z 0-9 . _ - and spaces */
    char author_full[241];               /* UTF-8, as it was typed; "" in install images */
    uint32_t created, updated;           /* Unix seconds. updated tells versions of one pack apart */
    uint8_t nbreaks, nthemes, nloops, nshots;   /* nthemes is never 0 */
    chpk_break_t breaks[CHPK_BREAKS];
    chpk_theme_t themes[CHPK_THEMES];    /* the first is the pack's own */
    chpk_loop_t loops[CHPK_LOOPS];
    chpk_shot_t shots[CHPK_SHOTS];
    chpk_view_t pads;                    /* 11 x (brk_fxslot_t, brk_fxx_t): the effect pads */
    chpk_view_t keys;                    /* 11 x 4 bytes: what each black key plays */
    chpk_view_t fx;                      /* the FX chain: 852 bytes, or 1,224 with the DUB settings */
    chpk_view_t slices;                  /* brk_keyset_t[16], brk_slicefx_t[16], brk_padset_t */
    chpk_view_t patterns;                /* the FM-1 recorder's image */
    chpk_view_t midi;
    chpk_view_t picture;                 /* WebP, PNG or JPEG; never in install images */
    uint32_t npatterns, nmidi;           /* recorded events, MIDI events */
    uint32_t nunknown;                   /* chunks from a newer maker: all of them, the first CHPK_UNKNOWN by tag */
    char unknown[CHPK_UNKNOWN][5];
} chpk_t;

/* Reads a .chpk, an install file (both its banks) or one bank. On anything but CHPK_OK the pack must not be used,
 * except for at. */
chpk_err_t chpk_read(chpk_t *pack, const void *data, uint32_t len);
const char *chpk_why(chpk_err_t e);      /* a few words for people, in English */

/* ADPCM from its start: n samples, at most the len it came with. */
void chpk_decode(const uint8_t *adpcm, int16_t *pcm, uint32_t n);

/* A break ready for brk_set_break_ctx / brk_swap_break_ctx, the way an FM-1 plays it: decoded into pcm (b->len samples,
 * the caller's), its gain in the samples, its own tempo, and its loop window repeated over the whole length, with the
 * slices to match. Pitch and swing are the engine's to set: brk_pitch_ctx, brk_swing_ctx.
 * roles (BRK_MAX_SLICES bytes, or 0): the pack's Slice Map for these slices, 0xFF where it doesn't say: take
 * roles_hear()'s there, then brk_roles_ctx. */
void chpk_break_load(const chpk_break_t *b, int16_t *pcm, brk_break_t *out, uint8_t *roles);

/* The words brk_ly_loop_cfg_ctx and brk_ly_shot_cfg_ctx take. */
uint32_t chpk_loop_cfg(const chpk_loop_t *l);
uint32_t chpk_shot_cfg(const chpk_shot_t *s);

#ifdef __cplusplus
}
#endif
