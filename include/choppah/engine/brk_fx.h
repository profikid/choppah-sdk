/* SPDX-License-Identifier: MPL-2.0 */
/* CHOPPAH's effects (PRD 4.5): the break's DJ filter (and the FILTER pad's throw), then the master chain, six slots
 * in series (PRD A-49i: brk_fx_t holds the first four, as the settings always had them; 5 and 6 by brk_fx_set_ext),
 * each any effect of the library with three settings, a mix and a bypass (the order is the slots'); then
 * the drums around it join, the DUB pad's delay and a limiter. Mono in (the break), stereo out. Parameters are set from
 * the main loop, read once a block. */
#pragma once
#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct brk_fx_context brk_fx_context_t;
size_t brk_fx_context_size(void);
size_t brk_fx_context_alignment(void);
/* memory must be aligned to brk_fx_context_alignment() and at least brk_fx_context_size() bytes. */
brk_fx_context_t *brk_fx_context_init(void *memory, size_t bytes);

#include "choppah/engine/brk_math.h"

#define BRK_FX_SLOTS 6u
#define BRK_FX_SAVED 4u                  /* the slots brk_fx_t holds (the settings' layout); the rest: brk_fx_set_ext */
/* the ARP page's black keys (PRD B-55): each its own effect of the library (not MB COMP), on while held or latched,
 * over the whole mix after the chain (the drums around it too), before the limiter. BRK_PAD_V voices sound at once:
 * the main loop gives each pad sounding one (brk_fx_set_pad); a voice let go fades out in ~5 ms, REVERB's and DELAY's
 * send instead, so their tails ring on (brk_fx_pad_busy: until they are quiet). They are the engine's slots
 * BRK_FX_SLOTS .. BRK_FX_ALL - 1 for brk_fx_set_fxx, brk_fx_meter and brk_fx_watch; the overload guard sheds
 * the heaviest of all of them first. One REVERB and one DELAY in all: a pad's passes the sound on when the chain has its own */
#define BRK_PAD_V 4u
#define BRK_FX_ALL (BRK_FX_SLOTS + BRK_PAD_V)
#define BRK_PAD_ST_BYTES 2064u           /* a slot's state (sizeof slot_st_t, a multiple of 8): brk_fx_pad_buffer wants
                                          * BRK_FX_POOL_ST of these (slots 5 and 6, the pads' voices) */
/* the library. Each effect's three settings are 0..1 (p[0..2]; brk_fx.c maps them), then its mix:
 *   FILTER   cutoff (30 Hz..16 kHz), resonance, mode (low-pass / band-pass / high-pass)
 *   CRUNCH   bits (16..2), rate (44.1 kHz..1 kHz), drive
 *   DRIVE    gain (1..30x), tone (dark..bright), level
 *   PUNCH    amount (a drum-bus compressor), attack (0.1..30 ms), release (20..500 ms)
 *   FLANGER  rate (0.02..10 Hz), depth, feedback (-0.9..+0.9)
 *   RING     frequency (20..2000 Hz), spread (the right side higher), -
 *   TREMOLO  rate (1/2 1/4 1/8 1/16 1/32 1/8T, on the tempo), depth, pan (0 tremolo .. 1 auto-pan)
 *   REVERB   size (decay 0.25..0.97), tone (bright .. dark), pre-delay (0..60 ms); its mix is the reverb's level over
 *            the dry sound. A Dattorro plate (stereo, modulated) at 22.05 kHz inside, 16-bit lines: there is one, so
 *            a second REVERB slot passes the sound on
 *   DELAY    time on the tempo (1/16 1/8 3/16 1/4 3/8 1/2 1/8T 1/4T), feedback, tone (dark .. bright repeats); its mix
 *            is the SEND into it (the echoes come back at full): a stereo ping-pong at 22.05 kHz on the DUB pad's
 *            line (0.74 s at most). One: it is also where the DUB pad and the slices' ECHO throw; without a DELAY slot the delay sits after the chain with the DUB pad's settings
 *   EQ       low (a shelf at 120 Hz), mid (a bell), high (a shelf at 8 kHz): -12..+12 dB each, 0.5 flat; its mix is
 *            the mid's frequency (200 Hz..5 kHz)
 *   MB COMP  a 3-band (multiband) compressor: low, mid, high (split at 200 Hz and 2.5 kHz by default), each band's
 *            amount (a macro: its threshold and its ratio from untouched to brk_mbc_t's, by default -30 dB and 8:1,
 *            made up by half its reduction at full scale); per band its own attack, release and gain, the splits, a
 *            knee, an output and a solo in brk_mbc_t (brk_fx_set_mbc); the bands sum back to the input when nothing
 *            is pressed. Its mix is the parallel mix (the pressed sound against the dry). brk_fx_mb_meter: its
 *            reduction and level per band
 *   CLIP     drive (0..+24 dB into it), knee (soft .. hard), ceiling (0..-12 dB): a clipper, the level held at the
 *            ceiling
 *   BAND GATE a gate keyed on a frequency band (PRD A-49j, after digitalfishphones' Floorfish): threshold (-60..0 dB;
 *            with the STEP trigger its pattern, BRK_BG_PAT_NAME, with SLICE the role, BRK_BG_ROLE_NAME), key (the
 *            band it listens to, 40 Hz .. 16 kHz, an octave wide), range (how far it closes: 0 .. -60 dB); MAIN:
 *            threshold, key and what it gates (ALL the sound, the BAND alone, BELOW the band, ABOVE it: the rest
 *            passes untouched); MORE: range, attack, release, trigger (LEVEL: open over threshold; DUCK: closed
 *            while it is; STEP: open on the pattern's 16ths; SLICE: open on the Slice Map's role hits)
 *   SHAPER   a transient shaper made for breaks: attack (-100..+100 %, 0.5 none: each hit's front up or down, 12 dB at
 *            most), sustain (-100..+100 %, 0.5 none: what rings after it, 24 dB down to 12 dB up), length (how long the
 *            front lasts, 2..60 ms). It goes by how fast the level moves, not how loud it is: a ghost note is shaped as
 *            the snare is, and starts a tail of its own */
enum { FXT_EMPTY, FXT_FILTER, FXT_CRUNCH, FXT_DRIVE, FXT_PUNCH, FXT_FLANGER, FXT_RING, FXT_TREMOLO, FXT_REVERB,
       FXT_DELAY, FXT_EQ, FXT_TAPE, FXT_MBCOMP, FXT_CLIP, FXT_BGATE, FXT_SHAPER,
       BRK_NFXT };
/* FXT_TAPE remains a reserved legacy ID and is always bypassed. */
enum { BG_LEVEL, BG_DUCK, BG_STEP, BG_SLICE, BG_TRIGS };   /* BAND GATE's trigger (x[2]) */
enum { BG_ALL, BG_BAND, BG_BELOW, BG_ABOVE, BG_SCOPES };   /* what it gates (x[3]) */
#define BRK_BG_PATS 8u
extern const char *const BRK_BG_PAT_NAME[BRK_BG_PATS];
extern const uint16_t BRK_BG_PAT[BRK_BG_PATS];            /* bit i: the bar's 16th i opens it */
#define BRK_BG_ROLES 7u
extern const char *const BRK_BG_ROLE_NAME[BRK_BG_ROLES];
extern const uint8_t BRK_BG_ROLE[BRK_BG_ROLES];           /* the role bits (brk.h ROLE_*) that open it */
static inline float brk_bg_thr_db(float v) { return 60.0f * v - 60.0f; }      /* -60 .. 0 */
static inline float brk_bg_key_hz(float v) { return 40.0f * brk_exp2f(v * 8.6439f); }   /* 40 .. 16k */
static inline float brk_bg_range_db(float v) { return -60.0f * v; }           /* 0 .. -60 */
static inline float brk_bg_att_ms(float v) { return 0.1f * brk_exp2f(v * 8.2288f); }    /* 0.1 .. 30 */
static inline float brk_bg_rel_ms(float v) { return 5.0f * brk_exp2f(v * 7.6439f); }    /* 5 .. 1000 */
static inline float brk_shp_len_ms(float v) { return 2.0f * brk_exp2f(v * 4.9069f); }    /* SHAPER's length: 2 .. 60 */
#define BRK_SHP_ATT_OCT 2.0f              /* what SHAPER does at most, in octaves of level: the front either way, */
#define BRK_SHP_UP_OCT 2.0f              /* the tail up, */
#define BRK_SHP_DOWN_OCT 4.0f            /* the tail down */
#define BRK_DLY_DIVS 8u
extern const char *const BRK_DLY_DIV_NAME[BRK_DLY_DIVS];
#define BRK_DUB_MS_COUNT 19u
#define BRK_DUB_DIV_CHOICES (BRK_DLY_DIVS + BRK_DUB_MS_COUNT)
extern const uint16_t BRK_DUB_MS[BRK_DUB_MS_COUNT];
extern const char *const BRK_FXT_NAME[BRK_NFXT];
#define BRK_TREM_DIVS 6u
extern const char *const BRK_TREM_DIV_NAME[BRK_TREM_DIVS];

typedef struct {
    uint8_t type;                        /* FXT_* */
    uint8_t on;                          /* 0: bypassed */
    uint8_t rsv[2];
    float p[3];                          /* its settings, 0..1 */
    float mix;                           /* 0..1 */
} brk_fxslot_t;

typedef struct {
    brk_fxslot_t slot[BRK_FX_SAVED];     /* the chain's first four, in order (5 and 6: brk_fx_set_ext) */
    float wet;                           /* the whole chain against the dry break, 0..1 (PERFORM's FX knob) */
    float dj;                            /* master DJ filter: -1 low-pass .. 0 off .. +1 high-pass */
    /* the FILTER pad's throw */
    float flt_target, flt_res, flt_speed;    /* -1 low-pass .. +1 high-pass, 0..0.95, 0..1 */
    /* the DUB pad's tempo-synced delay */
    uint8_t dub_div;                     /* 0..BRK_DUB_DIVS-1: 1/8 3/16 1/4 3/8 */
    uint8_t rsv[3];
    float dub_fb, dub_tone, dub_mix;     /* 0..0.95, 0..1 (dark .. bright), 0..1 */
} brk_fx_t;
#define BRK_DUB_DIVS 4u
extern const char *const BRK_DUB_DIV_NAME[BRK_DUB_DIVS];

/* DUB's parameter model. The app keeps one per chain slot and one for the DUB pad (BRK_DUB_PARAM_INSTANCES); the
 * engine plays two: the chain's DUB (its first DELAY slot) and the pad's. division is a note index or an offset
 * BRK_DUB_MS index. */
#define BRK_DUB_PRESETS 12u
#define BRK_DUB_PARAM_INSTANCES (BRK_FX_SLOTS + 1u)
#define BRK_DUB_CHAIN 0u                 /* the engine's instances */
#define BRK_DUB_PAD 1u
#define BRK_DUB_LIVE 2u
typedef struct {
    uint8_t division;                 /* note index, or a millisecond choice after BRK_DLY_DIVS */
    uint8_t filter_mode;              /* 0 off, 1 low-pass, 2 high-pass */
    uint8_t freeze;                   /* controlled recirculation, independent of the feedback knob */
    uint8_t safe;                     /* cap feedback at the safe limit unless frozen */
    float feedback, tone, mix;        /* 0..1 */
    float drive, width, input, output; /* 0..1; input/output map to 0..2x */
    float mod_rate, mod_depth, feedback_pan; /* 0..1 */
    float cutoff, duck;               /* 0..1 */
} brk_dub_params_t;
typedef char brk_dub_params_fit[(sizeof(brk_dub_params_t) == 52u) ? 1 : -1];
extern const char *const BRK_DUB_PRESET_NAME[BRK_DUB_PRESETS];
void brk_fx_dub_preset(uint32_t id, brk_dub_params_t *out);

/* MB COMP's detail (PRD A-49a), one per slot (kept apart from brk_fxslot_t: the settings only grow at the end).
 * The slot's p[0..2] stay each band's AMOUNT, a macro scaling the band's threshold and ratio from untouched (0) to as
 * set here (1); its mix stays the parallel mix. Everything 0..1 as the slots' settings, mapped by brk_mb_*() below */
enum { MB_LOW, MB_MID, MB_HIGH, MB_BANDS };
typedef struct {
    float thr[MB_BANDS];                 /* threshold at full amount: -48 .. 0 dB */
    float ratio[MB_BANDS];               /* at full amount: BRK_MB_RATIO's steps, 1:1 .. 20:1, LIMIT */
    float att[MB_BANDS];                 /* attack 0.1 .. 100 ms */
    float rel[MB_BANDS];                 /* release 10 .. 1000 ms */
    float gain[MB_BANDS];                /* the band's level after it: -12 .. +12 dB (0.5: none) */
    float xlo, xhi;                      /* the splits: low / mid 40 .. 800 Hz, mid / high 1 .. 12 kHz */
    float knee;                          /* hard .. 12 dB soft */
    float out;                           /* the output: -12 .. +12 dB (0.5: none) */
    uint8_t solo;                        /* 0 every band, 1 + MB_*: that band alone (no dry) */
    uint8_t rsv[3];
} brk_mbc_t;
#define BRK_MB_RATIOS 15u
extern const float BRK_MB_RATIO[BRK_MB_RATIOS];   /* the last is LIMIT (1000:1) */
static inline float brk_mb_thr_db(float v) { return 48.0f * v - 48.0f; }
static inline float brk_mb_ratio(float v)
{
    uint32_t i = (uint32_t)((v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v) * (float)(BRK_MB_RATIOS - 1u) + 0.5f);
    return BRK_MB_RATIO[i];
}
static inline float brk_mb_att_ms(float v) { return 0.1f * brk_exp2f(v * 9.9658f); }   /* 0.1 .. 100 */
static inline float brk_mb_rel_ms(float v) { return 10.0f * brk_exp2f(v * 6.6439f); }  /* 10 .. 1000 */
static inline float brk_mb_db24(float v) { return (v - 0.5f) * 24.0f; }                /* gain, out: -12 .. +12 */
static inline float brk_mb_xlo_hz(float v) { return 40.0f * brk_exp2f(v * 4.3219f); }  /* 40 .. 800 */
static inline float brk_mb_xhi_hz(float v) { return 1000.0f * brk_exp2f(v * 3.585f); } /* 1k .. 12k */
static inline float brk_mb_knee_db(float v) { return 12.0f * v; }
/* the reduction for a level `over` its threshold (any unit, dB or octaves), slope 1 - 1/ratio, knee width w (the same
 * unit; 0 hard): none below the knee, a quadratic through it, then over * slope */
BRK_INL float brk_mb_reduce(float over, float slope, float w)
{
    float t;
    if (2.0f * over <= -w)
        return 0.0f;
    if (2.0f * over >= w)
        return over * slope;
    t = over + 0.5f * w;
    return slope * t * t / (2.0f * w);
}
/* Every slot's extra knobs (PRD A-49b), one per slot as brk_mbc_t (the settings only grow at the end). x[0..3]: its
 * effect's MORE page (0..1 each; unused ones stay put), the defaults what the effect always did:
 *   FILTER   drive (1..8x into it), slope (12 / 24 dB), spread (the right's cutoff up to 2 octaves higher)
 *   CRUNCH   tone (a low-pass after it, 1 kHz .. off), dither (noise under the steps)
 *   DRIVE    shape (SOFT TUBE HARD FOLD), bias (even harmonics), low cut (20 Hz .. 800 Hz before it)
 *   PUNCH    ratio (BRK_PUNCH_RATIO), make-up (+0..+12 dB), side-chain high-pass (off .. 300 Hz: the lows don't pump)
 *   FLANGER  delay (0.2..2.7 ms the sweep starts from), spread (the right's phase 0..180 degrees), sync (off, or the
 *            sweep on the tempo: BRK_FLSYNC_NAME)
 *   RING MOD wave (SINE TRI SQUARE), mode (RING / AM)
 *   TREMOLO  shape (SINE TRI SQUARE SAW), smooth (the edges rounded)
 *   REVERB   width (mono .. wide), low cut (off .. 600 Hz into it), mod (the tank's wobble), diffusion
 *   DELAY    width (mono .. full ping-pong), low cut (off .. 1 kHz in its loop), duck (the echoes under the playing)
 *   EQ       low's frequency (40..400 Hz), mid's Q (0.3..4), high's frequency (2..16 kHz), level (-12..+12 dB)
 *   CLIP     bias (lopsided: even harmonics), output (-12..0 dB)
 *   BAND GATE attack (0.1..30 ms), release (5..1000 ms), trigger (BG_*: LEVEL DUCK STEP SLICE), what it gates (ALL
 *            BAND BELOW ABOVE)
 *   SHAPER   side-chain high-pass (off .. 300 Hz: the lows' own swing is not taken for hits), output (-12..+12 dB),
 *            clip (OFF, SOFT: clean to -2 dB, rounded off under full scale)
 * x[4..7]: its MOD page, a modulator on one of its settings: RATE on the tempo (BRK_MOD_DIV_NAME), DEPTH (0.5 none;
 * below, the other way), SHAPE (BRK_MOD_SHAPE_NAME: ENV follows the slot's own input), TARGET (its K1, K2, K3, MIX) */
#define BRK_FXX 8u
enum { FXX_RATE = 4, FXX_DEPTH, FXX_SHAPE, FXX_TARGET };
typedef struct {
    float x[BRK_FXX];
    uint8_t type;                        /* the effect they are for: another effect's are not used (its defaults are) */
    uint8_t rsv[3];
} brk_fxx_t;
#define BRK_MOD_DIVS 9u
#define BRK_MOD_SHAPES 7u
enum { MOD_SINE, MOD_TRI, MOD_SAW, MOD_RAMP, MOD_SQUARE, MOD_SH, MOD_ENV };
extern const char *const BRK_MOD_DIV_NAME[BRK_MOD_DIVS];
extern const char *const BRK_MOD_SHAPE_NAME[BRK_MOD_SHAPES];
#define BRK_FLSYNCS 6u
extern const char *const BRK_FLSYNC_NAME[BRK_FLSYNCS];
#define BRK_PUNCH_RATIOS 8u
extern const float BRK_PUNCH_RATIO[BRK_PUNCH_RATIOS];
BRK_INL uint32_t brk_idx(float v, uint32_t n)   /* a 0..1 setting as one of n choices */
{
    return (uint32_t)((v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v) * (float)(n - 1u) + 0.5f);
}
/* a modulator's shape at phase ph (turns): -1..1 (S&H and ENV are the engine's: 0 here). Inline: the engine runs
 * it per sample (TREMOLO, RING MOD) */
BRK_INL float brk_mod_wave(uint32_t shape, float ph)
{
    ph -= (float)(int32_t)ph;
    if (ph < 0.0f)
        ph += 1.0f;
    switch (shape) {
    case MOD_SINE: return brk_sin_turns(ph);
    case MOD_TRI: return ph < 0.5f ? 4.0f * ph - 1.0f : 3.0f - 4.0f * ph;
    case MOD_SAW: return 1.0f - 2.0f * ph;
    case MOD_RAMP: return 2.0f * ph - 1.0f;
    case MOD_SQUARE: return ph < 0.5f ? 1.0f : -1.0f;
    default: return 0.0f;
    }
}
void brk_fxx_defaults(brk_fxx_t *x, int type);
/* DRIVE's curves (shape 0..3): SOFT, TUBE (the negative side softer: lopsided), HARD, FOLD (past the top it folds
 * back down), with a bias (its offset taken back off); CLIP's: a cubic's soft curve (flat at 1.5) and a hard edge at
 * 1, blended by the knee (0 soft .. 1 hard), both starting at a slope of 1. Inline: per sample in the engine, and the
 * screen draws the same */
BRK_INL float brk_drive_curve(uint32_t shape, float u, float bias)
{
    float v, z;
    u += bias;
    switch (shape) {
    case 1u: v = u >= 0.0f ? brk_soft(u) : brk_soft(1.8f * u) * 0.5556f; z = brk_soft(bias); break;
    case 2u: v = brk_clampf(u, -0.8f, 0.8f); z = brk_clampf(bias, -0.8f, 0.8f); break;
    case 3u: v = 0.8f * brk_sin_turns(0.25f * u); z = 0.8f * brk_sin_turns(0.25f * bias); break;
    default: v = brk_soft(u); z = brk_soft(bias); break;
    }
    return v - z;
}
BRK_INL float brk_clip_curve(float u, float hard_k)
{
    float soft3, hard;
    u = brk_clampf(u, -1.5f, 1.5f);
    soft3 = u - 0.14814815f * u * u * u;
    hard = brk_clampf(u, -1.0f, 1.0f);
    return soft3 + (hard - soft3) * hard_k;
}
/* a slot now, for the screen: its level in and out (peaks, falling back), its modulator (-1..1; ENV 0..1), the phase
 * of its cycle, and its four settings as the modulator leaves them (0..1); zeros for a slot that is off */
typedef struct { float in, out, mod, ph, p[4]; } brk_fx_meter_t;
/* the slot whose level in and out the engine follows (brk_fx_meter's in, out; the others' stay 0): the one the
 * screen shows, BRK_FX_ALL for none. Following costs the render a little on every sample */
/* the overload guard (PRD E-7): brk_fx_overload from the audio interrupt when a render ran over 90 % of its time.
 * Two such blocks within 0.2 s: the effect that costs the most is bypassed (another ~25 ms later while it keeps
 * happening), faded out over a block and back in the same way. One comes back after 2 s clear; each time it proves too
 * much again it stays off twice as long, up to 32 s, and all come back at once when something is taken off the chain or
 * a pad is let go. brk_fx_shed: how many are shed now. BRK_FX_SHED_BY_COST 0: the guard until 2.0 (the last slot on,
 * cut, back every 2 s) */
#ifndef BRK_FX_SHED_BY_COST
#define BRK_FX_SHED_BY_COST 1
#endif

void brk_mbc_defaults(brk_mbc_t *m);
/* slot's MB COMP now, per band (low, mid, high): its gain (1 = no reduction) and its level in (the band's peak
 * followed, 1 = full scale); 1s and 0s when that slot is not an MB COMP that is on */

void brk_fx_defaults(brk_fx_t *p);
void brk_fx_slot_defaults(brk_fxslot_t *s, int type);   /* an effect put into a slot: its own starting settings */
/* A temporary performance override for the whole-chain wet mix; a negative value restores the saved setting. */
/* the chain's slots past brk_fx_t's (k: BRK_FX_SAVED .. BRK_FX_SLOTS - 1), from the main loop as brk_fx_set */
/* the state of the chain's slots 5 and 6 and the pads' voices: BRK_FX_POOL_ST * BRK_PAD_ST_BYTES, 4-aligned, in the
 * caller's RAM (the pool; 13 KB; slots 1-4 keep theirs in the engine). 0: none, and then slots 5 and 6 pass the sound
 * on untouched and the pads are silent */
#define BRK_FX_POOL_ST (BRK_FX_ALL - BRK_FX_SAVED)
/* this block's hits for BAND GATE's STEP and SLICE triggers (brk_step_events, brk_role_events), from the render
 * just before brk_fx_process: the steps' offsets and places in the bar, the slices' offsets and role bits */
/* voice v (0..BRK_PAD_V-1): its effect (on is ignored; MB COMP passes), on (held or latched) or let go */
/* the layer's samples (the loops and shots, mono) in the next brk_fx_process's block, or 0: a pad's TARGET (its slot's
 * rsv[0], docs/PRD_LAYER.md LY-035): 0 MIX (the whole mix, as always), 1 LAYER (the layer alone: what the pad adds or
 * takes is the layer's), 2 BREAK (all but the layer). The layer as it entered: routed through the chain, the chain's
 * own effect on it stays in both */
/* ROUTE (docs/PRD.md 8.5): the sources beside the break (brk_fx_process's in, source 0), this block's samples, 0 for
 * none: 1 (unused since the fills went, 6 Dec 2026), 2 LOOPS, 3 SHOTS. Each source goes into the chain at its slot (at[s], 0..5) times wet[s] and runs
 * through every slot after it; the rest, times 1 - wet[s], goes around and joins after the last slot. dj: bit s, the
 * DJ filter on that source (the break's alone at first); pads: the black keys' effects' level (1: as they are); out:
 * a trim into the limiter (1: none). With no sources and no route given the chain is as it was (thru, post below).
 * A pad's TARGET LAYER, with no brk_fx_layer, is LOOPS + SHOTS */
#define BRK_SRC 4u
/* BUSES: the six slots shared out over four buses, A to D (0..3), and MASTER (4), which every bus ends in. In place of
 * brk_fx_route's slot order; its wet, dj, pads and out hold as before. Bytes, so a caller can keep it in its settings:
 *   src       each source's bus (4: MASTER, no bus of its own)
 *   send_to   the bus a source is sent to beside it, by send (0..100, below); 4 and up: none
 *   slot      each slot's bus in the high 4 bits, its place on it in the low 3 (0 first; each place once)
 *   slot_to   where the slot's own sound goes, without the sound that went in: 0 on down its bus with it, else 1 + a bus
 *   into      the bus each of A to D runs into (4: MASTER)
 *   level     A to D, 0..100; wet: how much of what goes in comes out through the bus's effects, 0..100
 *   nodry     bit k: slot k takes the sound that went in out of its bus
 * The buses are worked out in an order that has each one ready before what it feeds. Where they feed each other in a
 * ring there is none: the sound sent to a bus already done is left out, so nothing can feed back */
#define BRK_BUSES 4u
typedef struct {
    uint8_t src[BRK_SRC], send_to[BRK_SRC], slot[BRK_FX_SLOTS], slot_to[BRK_FX_SLOTS];
    uint8_t into[BRK_BUSES], level[BRK_BUSES], wet[BRK_BUSES], nodry, rsv[3];
} brk_fx_buses_t;
/* the buses that sound as brk_fx_route's at does: the chain cut where a source comes in, each part running into the next */
void brk_fx_buses_from_route(brk_fx_buses_t *b, const uint8_t *at);
/* b: the buses from the next block on, copied; 0: brk_fx_route's slot order again. send: BRK_SRC amounts, 0..100 */
void brk_fx_buses_ctx(brk_fx_context_t *ctx, const brk_fx_buses_t *b, const uint8_t *send);
/* the DUB pool: 16-bit samples in the caller's RAM (the app's pool), holding both DUBs' state and lines, a fixed
 * half each (the chain's first, the pad's last) */
/* in: the break, through the DJ filter, then the chain; thru: joins it after the DJ filter, into the chain (the drums
 * through the chain; 0 for none); echo, verb: the slices' throws into the delay and the reverb (brk_sends, the DJ
 * filter on them too; 0 for none); post: joined after the chain, into the limiter, thrown nowhere (the drums around
 * the chain; 0 for none). pads: brk_status_t.pads */


/* Caller-owned FX context API. Allocate storage using the public size/alignment queries and initialize it before use. */
void brk_fx_overload_ctx(brk_fx_context_t *ctx);
uint32_t brk_fx_shed_ctx(brk_fx_context_t *ctx);
void brk_fx_watch_ctx(brk_fx_context_t *ctx, uint32_t slot);
void brk_fx_set_fxx_ctx(brk_fx_context_t *ctx, uint32_t slot, const brk_fxx_t *x);
void brk_fx_meter_ctx(brk_fx_context_t *ctx, uint32_t slot, brk_fx_meter_t *m);
void brk_fx_delay_buffer_ctx(brk_fx_context_t *ctx, int16_t *buf, uint32_t n);
void brk_fx_set_dub_ctx(brk_fx_context_t *ctx, uint32_t instance, const brk_dub_params_t *params);
int brk_fx_dub_available_ctx(brk_fx_context_t *ctx, uint32_t instance);
float brk_fx_dub_level_ctx(brk_fx_context_t *ctx, uint32_t instance);
float brk_fx_dub_capped_ms_ctx(brk_fx_context_t *ctx, uint32_t instance);
void brk_fx_tempo_ctx(brk_fx_context_t *ctx, float bpm);
float brk_fx_dj_now_ctx(brk_fx_context_t *ctx);
void brk_fx_init_ctx(brk_fx_context_t *ctx);
void brk_fx_set_ctx(brk_fx_context_t *ctx, const brk_fx_t *p);
void brk_fx_set_wet_override_ctx(brk_fx_context_t *ctx, float wet);
void brk_fx_set_ext_ctx(brk_fx_context_t *ctx, uint32_t k, const brk_fxslot_t *s);
void brk_fx_hits_ctx(brk_fx_context_t *ctx, const uint16_t *soff, const uint8_t *sidx, uint32_t ns,
                     const uint16_t *roff, const uint8_t *rbits, uint32_t nr);
void brk_fx_pad_buffer_ctx(brk_fx_context_t *ctx, void *mem);
void brk_fx_set_pad_ctx(brk_fx_context_t *ctx, uint32_t v, const brk_fxslot_t *s, uint32_t on);
uint32_t brk_fx_pad_busy_ctx(brk_fx_context_t *ctx);
void brk_fx_layer_ctx(brk_fx_context_t *ctx, const float *lay);
void brk_fx_sources_ctx(brk_fx_context_t *ctx, const float *fills, const float *loops, const float *shots);
void brk_fx_route_ctx(brk_fx_context_t *ctx, const uint8_t *at, const float *wet, uint32_t dj, float pads, float out);
void brk_fx_set_mbc_ctx(brk_fx_context_t *ctx, uint32_t slot, const brk_mbc_t *m);
void brk_fx_mb_meter_ctx(brk_fx_context_t *ctx, uint32_t slot, float *gr, float *lvl);
/* `l` may alias `in`: each input sample is consumed before the matching left output sample is written.
 * Keep `r` separate and never alias the two output buffers to one another. */
void brk_fx_process_ctx(brk_fx_context_t *ctx, const float *in, const float *thru, const float *echo,
                        const float *verb, const float *post, float *l, float *r, uint32_t n, uint32_t pads);

#ifdef __cplusplus
}
#endif
