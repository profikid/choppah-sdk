/* SPDX-License-Identifier: MPL-2.0 */
/* CHOPPAH's break engine: a loop cut into slices, played in time by a 16th-note sequencer, rearranged by a
 * generator and mangled by performance pads. No platform code: it builds with plain gcc (tests/engine) as well as
 * for the FM-1 (an -O2 unit, fm1.toml o2) and the browser.
 *
 * Threads: the brk_* setters are called from the main loop (the UI), brk_render from the audio interrupt. Key
 * presses go through a lock-free single-producer queue; parameters are single words written whole. */
#pragma once
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define BRK_SR 44100u                    /* the render's rate */
#define BRK_STEPS_PER_BAR 16u
#define BRK_MAX_SLICES 32u
#define BRK_MAX_STEPS 64u                /* a pattern: up to four bars of 16ths */
#define BRK_NO_SLICE (-1)

/* the black keys, left to right (PRD 5.1) */
enum { PAD_ROLL8, PAD_ROLL16, PAD_ROLL32, PAD_REVERSE, PAD_GLITCH, PAD_HALF, PAD_TAPESTOP, PAD_GATE, PAD_RANDOM,
       PAD_FILTER, PAD_DUB, BRK_NPADS };

/* a break in RAM: mono int16 PCM at its own rate, its tempo, and where its slices start (sample offsets, rising,
 * slice[nslices] = len) */
typedef struct {
    const int16_t *pcm;
    uint32_t len;
    uint32_t rate;                       /* Hz */
    uint32_t bpm_x100;                   /* the tempo it was played at, 13690 = 136.90 BPM */
    uint32_t bars;                       /* whole bars in the loop (1..4) */
    uint32_t nslices;                    /* 1..BRK_MAX_SLICES */
    uint32_t slice[BRK_MAX_SLICES + 1];
    uint32_t split;                      /* a split break (PRD S-030): slices below it are its first half (bar 1,
                                          * break A), the rest its second (bar 2, break B); 0 none */
    char name[13];
} brk_break_t;

/* one step of a pattern (PRD B-21); slice BRK_NO_SLICE follows the loop */
typedef struct {
    int8_t slice;
    uint8_t on;
    int8_t pitch;                        /* semitones */
    uint8_t flags;                       /* STEP_REVERSE ... */
    uint8_t ratchet;                     /* 1..4 */
    uint8_t prob;                        /* 0..100 */
    uint8_t rsv[2];                      /* rsv[0]: the layer's event at this step (BRK_EV_*), 0 none */
} brk_step_t;
/* a step's layer event (PRD_LAYER LY-040/041): shot s (0..15) is BRK_EV_SHOT0 + 1 + s, loop i on (its group's others
 * off) BRK_EV_ON0 + 1 + i, off BRK_EV_OFF0 + 1 + i; the step is its point (no quantise of its own) */
#define BRK_EV_SHOT0 0u
#define BRK_EV_ON0 16u
#define BRK_EV_OFF0 20u
#define BRK_EV_MAX 24u
#define STEP_REVERSE 1u

typedef struct {
    float complexity, anchor, roll, fill;    /* 0..1 (PRD A-10) */
    uint32_t phrase_bars;                     /* 0 off, 2, 4, 8, 16 */
} brk_gen_t;

/* the pads' own settings, tuned with K1-K4 while a pad is held (PRD 5.1) */
#define BRK_ROLL_DIVS 12u                /* IDs 0..7 stay stable; 8..11 add 3/16 3/8 1/2 1/4T */
#define BRK_GATE_DIVS 3u                 /* 1/8 1/16 1/32 */
typedef struct {
    uint8_t roll_div[3];                 /* each roll pad's rate (0..BRK_ROLL_DIVS-1): 1/8, 1/16, 1/32 by default */
    uint8_t dbl_mode;                    /* HALF SPEED's DOUBLE (was FREEZE's length: bit 0 read): DBL_CHOP the loop
                                          * twice as fast, its slices cut short (the pitch kept), DBL_SPEED faster and
                                          * higher */
    uint8_t gate_div;                    /* 0..BRK_GATE_DIVS-1 */
    uint8_t roll_level;                  /* the roll's repeats, % of full: 5..100, ghost notes low (0, in older saves:
                                          * 100) */
    uint8_t dbl_rate;                    /* DOUBLE's rate: 0 2X, 1 3X, 2 4X (BRK_DBL_RATES; a reserved byte before 1.10:
                                          * 0, 2X) */
    uint8_t stop_mode;                   /* TAPE STOP's MODE: STOP_TAPE the tape stop, STOP_SCRATCH the record under
                                          * your hand (ALGORITHM moves it, the other black keys cut); reserved, 0, before */
    float roll_decay;                    /* -0.9..0.9: > 0 each repeat this much quieter, < 0 louder (a swell up to
                                          * full) */
    float roll_pitch;                    /* -12..+12 semitones a repeat (the sum held to +-36) */
    float rev_speed;                     /* 0.5..2 */
    float dbl_pitch;                     /* DOUBLE's pitch, -12..+12 semitones (was the freeze's) */
    float half_speed;                    /* 0.25..0.75 */
    float stop_beats;                    /* tape stop: 0.25..4 beats down */
    float spin_steps;                    /* and 0.25..8 16ths back up */
    float gate_len;                      /* 0.1..0.9 of each gate */
    float rnd_amount;                    /* 0..1: the chance a step plays a random slice */
    float rnd_pitch;                     /* 0..12 semitones of random pitch */
} brk_padset_t;
extern const char *const BRK_ROLL_DIV_NAME[BRK_ROLL_DIVS];
enum { DBL_CHOP, DBL_SPEED, BRK_DBL_MODES };
#define BRK_DBL_RATES 3u                 /* 2X 3X 4X */
enum { STOP_TAPE, STOP_SCRATCH, BRK_STOP_MODES };
/* RANDOM's MODE (1.10): SHUFFLE any slice, DRIFT a few slices from where the loop is (RANGE), TWIST any slice and,
 * some of the time (TWIST %), a twist on it: reversed, the last rolled slice again, or two hits in the step */
enum { RND_SHUFFLE, RND_DRIFT, RND_TWIST, BRK_RND_MODES };
enum { RT_NONE, RT_REV, RT_RPT, RT_RAT, BRK_RT };
#define BRK_RND_RANGE 8u                 /* DRIFT: +-1 .. +-8 slices */

/* the white keys' own settings, tuned with K1-K4 while a key is held (PRD B-10a). Held, a key loops a window that
 * starts in its slice: LENGTH slices long (1/8 .. 16 of them), from START sixteenths into the slice, at PITCH, in
 * MODE. The loop restarts every LENGTH on the tempo's grid, playing or stopped. */
#define BRK_KEYS 16u
#define BRK_KEY_LENS 10u                 /* 1/8 1/4 1/2 1 2 4 8 16 slices, then 1.5 and 3 (3/16 and 3/8 of the bank's
                                          * 2-bar breaks, 16 slices each: the jungle chops: added 14 Nov 2026 at the end so saved lengths keep theirs;
                                          * LENGTH turns through them in order, BRK_KEY_ORDER) */
enum { KEY_LOOP, KEY_PINGPONG, KEY_REVERSE, KEY_ONESHOT, BRK_KEY_MODES };
typedef struct {
    uint8_t len;                         /* 0..BRK_KEY_LENS-1: 3 = one slice */
    int8_t pitch;                        /* -12..+12 semitones */
    uint8_t start;                       /* 0..15: sixteenths of the slice in */
    uint8_t mode;                        /* KEY_* */
} brk_keyset_t;                          /* 4 bytes: written to the render as one word */
extern const float BRK_KEY_SLICES[BRK_KEY_LENS];
extern const uint8_t BRK_KEY_ORDER[BRK_KEY_LENS];   /* the lengths shortest first: 0 1 2 3 8 4 9 5 6 7 */

/* each slice's own effect (PRD B-32), whenever that slice plays (the loop, a key, a roll): a filter, crunch, drive or
 * ring mod on the slice alone, or a throw of it into the FX chain's delay (ECHO) or reverb (VERB); and its own level.
 * amount, tone and level are 0..100 */
enum { SLX_OFF, SLX_LOPASS, SLX_HIPASS, SLX_CRUNCH, SLX_DRIVE, SLX_RING, SLX_ECHO, SLX_VERB, BRK_SLX };
extern const char *const BRK_SLX_NAME[BRK_SLX];
typedef struct {
    uint8_t type;                        /* SLX_* */
    uint8_t amount;                      /* LO-PASS: darker; HI-PASS: thinner; CRUNCH, DRIVE: more; RING: its pitch;
                                          * ECHO, VERB: the send */
    uint8_t tone;                        /* the filters' resonance; RING's mix */
    uint8_t level;                       /* the slice's level */
} brk_slicefx_t;                         /* 4 bytes: a word to the render */
extern const char *const BRK_KEY_MODE_NAME[BRK_KEY_MODES];
extern const char *const BRK_GATE_DIV_NAME[BRK_GATE_DIVS];

/* what the UI shows (a copy, read any time) */
typedef struct {
    int32_t step;                        /* in the pattern, -1 stopped before the first */
    int32_t slice;                       /* sounding, -1 none */
    uint32_t bar;
    float pos;                           /* the playhead in the break's samples */
    uint32_t pads;                       /* bit PAD_*: active */
    uint8_t playing;
    uint8_t roll_div;                    /* the roll's rate (BRK_ROLL_DIVS), while one is held */
    uint16_t roll_n;                     /* repeats since the roll began */
    int32_t roll_slice;                  /* the slice the roll repeats, -1 none */
    float tape;                          /* tape speed: 1 running .. 0 stopped */
    float gate;                          /* the gate's level now, 0..1 */
    float phase;                         /* how far into the step, 0..1 */
    int32_t key;                         /* the white key looping (its slice), -1 none */
    float key_lo, key_w;                 /* its window: from key_lo, key_w samples of the break (it may run on round
                                          * the break's end) */
    float key_phase;                     /* how far into this repeat, 0..1 */
    uint16_t key_n;                      /* repeats since the key went down */
    uint8_t key_rev;                     /* this repeat plays backwards */
    int8_t bar16;                        /* the step's place in the bar, 0..15 (as brk_step_events), -1 none yet */
    int8_t half;                         /* the split's half in force (brk_half): -1 both, 0 the first, 1 the second */
    int32_t layer;                       /* the layer's key looping (its slice), -1 none (PRD S-032) */
    float layer_lo, layer_w, layer_phase;   /* its window and how far into this repeat, as the key's */
    float layer_pos;                     /* its playhead in the break's samples, -1 quiet */
    uint8_t role_missing;                /* bit r: role r found no slice (a drum lane or a MIDI drum note): silent */
    /* the pads of 1.10: HALF SPEED's DOUBLE, TAPE STOP's SCRATCH, GLITCH */
    float scr_pos;                       /* SCRATCH: the record turned since the hand went on, the break's samples */
    float scr_speed;                     /* its speed now, x the record's own (negative: backwards) */
    uint8_t scr;                         /* 0 none, 1 the hand on the record, 2 let go (spinning back) */
    uint8_t scr_cut;                     /* the fader cut (another black key held) */
    uint8_t dbl;                         /* DOUBLE's rate playing (2, 3, 4), 0 none */
    uint8_t glt;                         /* GLITCH: 1 running (from a part's start), 0 none (or waiting for one) */
    uint8_t glt_kind;                    /* the part playing's treatment (GK_*) */
    uint8_t glt_part;                    /* which part of the pattern */
    float glt_phase;                     /* how far into it, 0..1 */
    uint32_t steps;                      /* 16ths begun since PLAY or the reset (0: none yet): the recorder's clock
                                          * (with phase: where in the 16th) */
    /* RANDOM (1.10): the last step it rolled */
    uint32_t rnd_at;                     /* its steps count (= steps: this step was rolled), 0 none */
    int8_t rnd_grid;                     /* the slice the loop would have played there */
    int8_t rnd_slice;                    /* the slice it played */
    int8_t rnd_pitch;                    /* its pitch, semitones */
    uint8_t rnd_twist;                   /* RT_*: TWIST's twist on it */
    uint32_t silent_at;                  /* a muted break gone silent: the render it went silent on, 0 sounding */
    uint32_t to_next;                    /* samples (44.1 kHz) to the next step: at the bar's last 16th, its line */
    uint32_t read_lo, read_hi;           /* the break's samples the voices read now and until about the next 16th:
                                          * from the lowest (a looping or backwards one's window's start) to the
                                          * highest; both the break's length when none */
} brk_status_t;

/* --------------------------------------------------------------- the Slice Map --- */
/* The break's slices tagged with roles (heard when a break loads), and what plays them: the pattern's drum lanes
 * (kick, snare, hat, 16 steps a bar, the role's slice in the loop's place) and MIDI's drum notes. Every hit is a
 * slice of the break on the break's own voice. */
enum { ROLE_KICK, ROLE_SNARE, ROLE_HAT, ROLE_PERC, N_ROLES };   /* bit 1 << role in a slice's role byte */
void brk_roles(const uint8_t *roles, uint32_t n);   /* slice i's role bits, for the break playing (main loop) */
void roles_hear(const brk_break_t *b, uint8_t *roles);   /* the Slice Map heard from b's audio (BRK_MAX_SLICES
                                          * role bytes): KICK, SNARE and HAT each at least once (main loop) */
void brk_drum_lanes(uint16_t kick, uint16_t snare, uint16_t hat);   /* the pattern's drum lanes: bit n, step n of
                                          * each bar: the loop plays the role's first slice there instead of its own
                                          * (one voice: the snare wins, then the kick, then the hat) */
void brk_role_hit(uint32_t role);        /* the role's first slice on the break's voice, at the next render (MIDI) */
uint32_t role_slices(const uint8_t *roles, uint32_t n, uint32_t role, uint8_t *list);   /* the slices of a role,
                                          * in order, into list (BRK_MAX_SLICES); their count */

/* the Slice Map heard in a stream (a break change: the next break decoded piece by piece from the flash): begin with
 * the break's slices and rate (its pcm unused), feed its samples in order, end with the roles = roles_hear' */
typedef struct {
    const brk_break_t *b;
    uint32_t n, s;
    float lo[BRK_MAX_SLICES], mid[BRK_MAX_SLICES], hr[BRK_MAX_SLICES], en[BRK_MAX_SLICES], mxe;
    float a_l, a_m1, a_m2, a_h, l1, m1, m2, h1, el, em, eh, et;
} roles_acc_t;
void roles_begin(roles_acc_t *a, const brk_break_t *b);
void roles_feed(roles_acc_t *a, const int16_t *x, uint32_t at, uint32_t cnt);
void roles_end(roles_acc_t *a, uint8_t *roles);

void brk_init(void);
void brk_set_break(const brk_break_t *b);   /* main loop; takes effect at once (call stopped, or at a bar) */
void brk_mute(int on);                   /* the break silent (an 8 ms fade), the clock and the steps running on */
void brk_change_lead(uint32_t samples);  /* a break change: the render mutes the break itself, samples before the next
                                          * bar line (from the 8 ms fade's start), so the main loop has just that long
                                          * to load the next one and swap it in on the bar; 0 off (a swap clears it) */
void brk_window(const brk_break_t *b, uint32_t lo, uint32_t hi, const brk_break_t *head);   /* b holds only its
                                          * samples [lo, hi) (and head, if any, its first head->len, for a loop
                                          * running round its end): the rest reads as silence from the next render
                                          * on; b 0 lets go */
void brk_rebase(const brk_break_t *from, const brk_break_t *to);   /* the next render reads to (the same break,
                                          * its samples elsewhere) in from's place, its voices playing on */
void brk_guard(uint32_t k, const brk_break_t *b, uint32_t lo, uint32_t hi);   /* guard k (0, 1): b's samples
                                          * [lo, hi) read as silence from the next render on (being written over, or
                                          * not written yet); b 0 lets go */
void brk_swap_break(const brk_break_t *b);   /* b takes over at the next step (stopped: the next render), its
                                          * voices clean, and the mute ends. Swapping while the old break
                                          * plays muted lets the main loop rewrite its PCM meanwhile */
/* After the app has muted the source and prepared b in the shared PCM buffer, play this CUT one-shot from the
 * next bar boundary. The destination becomes active on the exact sample where the fill ends. Returns 0 if invalid. */
int brk_cut_swap(uint32_t shot, const brk_break_t *b);
int brk_cut_busy(void);                  /* pending or currently playing a CUT-assisted break handoff */
const brk_break_t *brk_get_break(void);

void brk_play(int on);
void brk_reset(void);                    /* to the pattern's first step (the next step played is step 0) */
void brk_tempo(float bpm);               /* 40..300 */
float brk_get_tempo(void);
void brk_pitch(float semitones);         /* -24..+24, on top of the tempo's repitch */
/* how pitch sounds (PRD E-9): SPEED, the classic repitch (up is shorter, down longer), or KEEP LENGTH: the voices
 * run at the tempo's speed and two overlapping grains of grain_ms (10..80) read them at the pitch, so a slice keeps
 * its length. Applies to every pitch in semitones (OCT, steps, a key's, the roll's and the freeze's); the tempo's
 * repitch, HALF, REVERSE's speed and the tape stop stay speed */
void brk_pitch_mode(int keep_length, float grain_ms);
/* a split break (brk_break_t.split, PRD S-030 to S-032): a white key held in the half the key looping isn't in layers
 * on voices of its own (one key a half; within a half the last pressed wins). brk_half keeps the loop to one half
 * (0, 1; -1 both, the default): the change waits for the next bar line, and the loop's own slices (the pattern's,
 * the generator's, RANDOM's) fold into that half; keys still play any slice. Without a split it does nothing */
void brk_half(int h);
int brk_get_half(void);                  /* the half asked for */
/* the split's PHRASE: with no half latched (brk_half -1) bar k of every n (1..16) after PLAY plays the half in bit
 * k of bits (0 the first, 1 the second); a latched half wins, SEL + a key gives it back. n 0: off (both halves) */
void brk_phrase(uint32_t bits, uint32_t n);
void brk_swing(float s);                 /* 0.5 straight .. 0.75 */
/* the gate (PRD B-30): how much of each slice the loop plays sounds, 0.05..1 (1: all of it). A slice gated at g
 * fades out once it has played g of its own length (at whatever speed), so it follows the tempo and the pitch. For
 * the loop's slices, ratchets and the RANDOM pad; key loops and rolls have their own lengths */
void brk_gate(float g);
/* the snap (PRD B-31): where a white key pressed while playing begins, in slices of the break: 0 at once, else at the
 * next point of a grid that many slices apart from the pattern's start (1/8 .. 4; 0.5 is the next 16th on a 2-bar
 * break of 16 slices, the default). Whole steps follow the swing; less than a step is timed straight */
void brk_snap(float slices);

/* the white keys: a press plays slice s at the next snap point (brk_snap; at once when stopped: free play); held, it
 * loops its window (brk_keyset) until released, the last key pressed winning */
void brk_key(int slice, int down);
void brk_key_vel(int slice, int down, uint32_t vel);   /* with its velocity, 1..16 (16 full: brk_key's) */
void brk_keyset_defaults(brk_keyset_t *k);   /* one slice, no pitch, from the slice's start, LOOP */
void brk_keyset(uint32_t key, const brk_keyset_t *k);   /* main loop; the next repeat follows it */
void brk_slicefx_defaults(brk_slicefx_t *f);   /* off, level 100 */
void brk_slicefx(uint32_t slice, const brk_slicefx_t *f);   /* main loop; the slice's next hit follows it */
/* the render, before brk_render: where it writes the slices' throws (ECHO, VERB) for the effects; 0: none */
void brk_sends(float *echo, float *verb);
/* the overlay (PRD_PACKS 7, PO-001): a longer loop of the pack's (4, 8 or 16 bars of IMA ADPCM, read from flash as it
 * plays: never decoded whole) under the breaks, on the transport's bars (bar b plays its bar b mod bars), repitched
 * with the tempo; TAPE STOP, HALF and STOP reach it, nothing else of the pads. brk_overlay: main loop (0: none; it
 * walks the data once to mark where decoding can start); brk_overlay_on: while a break of its pack plays;
 * brk_overlay_out: before each brk_render, where its samples go (0: nowhere) */
void brk_overlay(const uint8_t *adpcm, uint32_t len, uint32_t bars);
void brk_overlay_on(int on);
void brk_overlay_out(float *o);
/* ROUTE's buses (docs/PRD.md 8.5), before each brk_render, 0 for none (as before): brk_shots_out, the shots apart
 * (brk_overlay_out's samples are then the loops alone) */
void brk_shots_out(float *o);
/* the layer (docs/PRD_LAYER.md): the pack's loops (up to BRK_LY_LOOPS, the overlay is loop 0) and one-shots (up to
 * BRK_LY_SHOTS), both read from flash as they play, into brk_overlay_out's samples. A loop sounds while it is on, the
 * transport plays and brk_overlay_on says so; on its own bars always (in phase), through its window. A shot plays
 * from its start, at its rate (with the tempo when it has one), its pitch, decay, mode and choke; a CUT shot silences
 * the break while it sounds (a fill), the break running on underneath. Main loop: brk_ly_loop / brk_ly_shot set the
 * sources (0: none; a loop's walk marks where decoding can start), the *_cfg words their settings (BRK_LY_* fields),
 * brk_ly_want turns a loop on or off at a quantise point (LYQ_*), brk_ly_hit fires a shot or lets its key go,
 * brk_ly_voices the voices allowed (GLOBAL's LAYER: the render's cost, PRD_LAYER LY-053), brk_ly_gain the MIXER's
 * loops and shots levels. brk_ly_clear: everything let go (before the flash it reads is erased) */
#define BRK_LY_LOOPS 4u
#define BRK_LY_LV 2u                     /* loop voices at most */
#define BRK_LY_SHOTS 16u
#define BRK_LY_SV 4u                     /* shot voices at most */
enum { LYQ_NOW, LYQ_BEAT, LYQ_BAR, LYQ_LOOP, LYQ_N };   /* a loop's quantise: at once, the beat, the bar, its window */
enum { SHQ_NOW, SHQ_16, SHQ_BEAT, SHQ_N };             /* a shot's */
enum { SHM_ONE, SHM_GATE, SHM_LOOP, SHM_N };           /* a shot's mode: plays out, stops on release, loops held */
/* a loop's cfg word: level 0..100 | (filter + 50) << 7 (-50 low-pass .. 0 open .. +50 high-pass) | window start bar
 * << 14 (0..15) | window bars - 1 << 18 (0..15; past the loop's bars: all of it) | quantise << 23 | auto << 25 (on
 * when PLAY starts) */
#define BRK_LY_LCFG(lv, flt, ws, wl, q, au) ((uint32_t)(lv) | (uint32_t)((flt) + 50) << 7 | (uint32_t)(ws) << 14 | \
                                             (uint32_t)((wl) - 1u) << 18 | (uint32_t)(q) << 23 | (uint32_t)(au) << 25)
#define BRK_LY_LCFG_G(lv, flt, ws, wl, q, au, group) (BRK_LY_LCFG(lv, flt, ws, wl, q, au) | (uint32_t)((group) & 3u) << 26)
/* a shot's: level 0..100 | (pitch + 24) << 7 | decay << 13 (0 none, 1 long .. 31 short) | mode << 18 | choke << 20
 * (0 none, 1..4) | quantise << 23 | cut << 25 (silences the break while it sounds) */
#define BRK_LY_SCFG(lv, pt, dc, md, ch, q, cut) ((uint32_t)(lv) | (uint32_t)((pt) + 24) << 7 | (uint32_t)(dc) << 13 | \
                                                 (uint32_t)(md) << 18 | (uint32_t)(ch) << 20 | (uint32_t)(q) << 23 | \
                                                 (uint32_t)(cut) << 25)
void brk_ly_loop(uint32_t i, const uint8_t *adpcm, uint32_t len, uint32_t bars);
void brk_ly_loop_cfg(uint32_t i, uint32_t cfg);
void brk_ly_want(uint32_t i, int on, uint32_t q);
void brk_ly_restart(uint32_t i);
void brk_ly_shot(uint32_t i, const uint8_t *adpcm, uint32_t len, uint32_t rate, uint32_t bpm_x100);
void brk_ly_shot_cfg(uint32_t i, uint32_t cfg);
void brk_ly_shot_instrument(uint32_t i, int chromatic, uint8_t root, uint8_t attack, uint8_t decay, uint8_t sustain, uint8_t release);
void brk_ly_note(uint32_t i, uint8_t note, int down);
void brk_ly_hit(uint32_t i, int down);
void brk_ly_voices(uint32_t loops, uint32_t shots);
void brk_ly_gain(float loops, float shots);
void brk_ly_stop(void);                  /* request a render-synchronised 5 ms fade of every loop/shot */
void brk_ly_clear(void);
/* what the layer does, for the screen: loops on, waiting for their point, each one's place in its window (0..255),
 * the shots sounding, the break cut */
typedef struct {
    uint8_t on, pend, cut, busy;             /* busy: any layer voice still sounding / fading */
    uint8_t ph[BRK_LY_LOOPS];
    uint16_t shots, starts;              /* starts: the shots begun so far (counted, wrapping) */
} brk_ly_status_t;
void brk_ly_status(brk_ly_status_t *s);
void brk_pad(int pad, int down);         /* (TAPE STOP's SCRATCH held: another pad is the fader's cut instead) */
void brk_jog(int32_t detents);           /* SCRATCH: the record moved (ALGORITHM's detents; main loop) */
void brk_half_mode(int dbl);             /* HALF SPEED's MODE: 0 HALF (half_speed), 1 DOUBLE (the dbl_ settings) */
void brk_half_pitch(int pitch);          /* HALF SPEED's HALF-mode pitch, -12..+12 semitones */
/* GLITCH (1.10): held, the one-bar loop in parts on the grid (1/16, 1/8, 1/4); each part has a pattern treatment:
 * stutter (1/32 or 1/64), crush, pitch bent down or up, backwards, or unchanged. Quantised from the next part's start.
 * The word: grid | CHROMATIC mode << 8 (reused legacy bars bit) | amount << 16 | variation << 24 */
enum { GK_CLEAN, GK_STUTTER, GK_STUTTER2, GK_CRUSH, GK_BEND_DOWN, GK_BEND_UP, GK_REVERSE, BRK_GK };
#define BRK_GLT_GRIDS 3u                 /* 1/16 1/8 1/4 */
#define BRK_GLT_MODE_CHROMATIC (1u << 8) /* replaces GLITCH's legacy two-bar length bit */
void brk_glitch(uint32_t word);
void brk_chromatic_sample(int slice);     /* the GLITCH pad's CHROMATIC mode: the held slice played by its keys */
void brk_chromatic_key(int key, int pitch, int down); /* key 0..26; pitch in semitones from the sample's root */
void brk_random(uint32_t word);          /* RANDOM's MODE: RND_* | range (1..BRK_RND_RANGE) << 8 | twist % << 16 */
uint32_t brk_glitch_kind(uint32_t word, uint32_t part);   /* GK_*: part's treatment in that pattern */
uint32_t brk_glitch_parts(uint32_t word);                 /* the pattern's parts */
void brk_gen(const brk_gen_t *g);
void brk_padset_defaults(brk_padset_t *p);
void brk_padset(const brk_padset_t *p);  /* main loop; the render follows it at once, also while a pad is held */
void brk_seed(uint32_t seed);

/* the pattern: the break's own length in steps, all "follow, on" by default (the app's sequencer writes it) */
void brk_step_set(uint32_t i, const brk_step_t *s);
void brk_step_get(uint32_t i, brk_step_t *s);
void brk_randomize(void);                /* writes random slices into the pattern (PRD A-11) */

/* MIDI clock (PRD N-1, N-2). Out: while playing, the render marks MIDI's 24 ticks a beat (straight, whatever the
 * swing; the first on step 0): brk_clock_ticks, called after brk_render in the same context, gives the sample offsets
 * of the last render's. In: brk_sync, called from the render before brk_render, says the outside clock's 24-PPQN
 * tick n24 (counted from Start) began age samples ago; a per-edge phase/frequency PLL disciplines the loop.
 * The external tempo estimate still comes from brk_tempo. */
uint32_t brk_clock_ticks(uint16_t *off, uint32_t max);
void brk_sync(uint32_t n24, float age);
/* the steps begun in the last render (called after brk_render, in its context): their sample offsets, and each one's
 * place in the bar (0..15, counted from the reset like the outside clock's, whatever the loop's length). The kick's
 * lane (kick.h) plays from these. */
uint32_t brk_step_events(uint16_t *off, uint8_t *idx, uint32_t max);
/* the last render's slices begun (the loop's steps, the keys, the drum lanes) that have a role in the Slice Map: their
 * offsets in the block and role bits (1 << ROLE_*), up to max; for BAND GATE's SLICE trigger (brk_fx_hits) */
uint32_t brk_role_events(uint16_t *off, uint8_t *bits, uint32_t max);

/* audio interrupt: n mono frames into out[] (-1..1 floats). The FX and the output stage are the caller's
 * (brk_fx.h) */
void brk_render(float *out, uint32_t n);
void brk_status(brk_status_t *st);
uint32_t brk_renders(void);              /* renders so far: two more since brk_set_break(0) = the old break let go */

/* the host tests' view */
uint32_t brk_step_len_samples(void);

#ifdef __cplusplus
}
#endif
