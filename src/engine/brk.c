/* SPDX-License-Identifier: MPL-2.0 */
/* CHOPPAH's break engine (brk.h): the sequencer, the generator, the pads and two crossfading slice voices. */
#include "choppah/engine/brk.h"
#include "choppah/engine/adpcm.h"
#include "choppah/engine/brk_math.h"

#define FADE_IN 44.0f                    /* samples: 1 ms in, 2 ms out on every cut (PRD A-6) */
#define FADE_OUT 88.0f
#define GATE_FADE 132.0f                 /* samples: a gated slice's 3 ms fade */
#define QLEN 32u                         /* key events between two renders */

/* ---------------------------------------------------------------- shared --- */
/* written by the main loop, read by the render (single words) */
static const brk_break_t *volatile brk_now;
static const brk_break_t *volatile p_swap;   /* a break waiting for the next step (brk_swap_break) */
static volatile int p_mute;              /* the break silent (brk_mute), still running */
static float mute_amp = 1.0f;
static volatile uint32_t p_chg_lead;     /* brk_change_lead: mute this many samples before the bar line, 0 off */
static uint32_t chg_silent;              /* the render the muted break went silent on (n_renders), 0 sounding */
static volatile float p_tempo = 136.9f, p_pitch, p_swing = 0.5f;
static volatile int p_playing;
static volatile uint32_t p_pads;         /* bit PAD_*: held */
static volatile uint32_t p_reset;        /* a count: changed = reset at the next render */
static volatile int p_keep;              /* pitch keeps the length (granular), not the speed */
static volatile float p_gate = 1.0f;     /* how much of each of the loop's slices sounds */
static volatile float p_snap = 0.5f;     /* where a key pressed while playing begins: slices (0 at once) */
static volatile float p_grain = 1323.0f; /* its grains, samples (30 ms) */
static brk_gen_t p_gen;
static brk_padset_t p_ps;                /* the pads' settings (brk_padset) */
static brk_step_t pat[BRK_MAX_STEPS];
static volatile uint32_t p_keys[BRK_KEYS];   /* the white keys' settings, a brk_keyset_t a word */
static volatile uint32_t p_slx[BRK_KEYS];    /* each slice's effect, a brk_slicefx_t a word */
typedef union { uint32_t w; brk_slicefx_t f; } slxword_t;
const char *const BRK_SLX_NAME[BRK_SLX] = {"OFF", "LO-PASS", "HI-PASS", "CRUNCH", "DRIVE", "RING MOD", "ECHO", "VERB"};
static float *send_echo, *send_verb;     /* the render's throws (brk_sends) */
typedef union { uint32_t w; brk_keyset_t k; } keyword_t;

/* Keep the first eight IDs: settings and CHPK packs already store them. New rates are appended. */
const char *const BRK_ROLL_DIV_NAME[BRK_ROLL_DIVS] = {"1/4", "1/8", "1/16", "1/32", "1/64", "1/8T", "1/16T", "1/32T",
                                                       "3/16", "3/8", "1/2", "1/4T"};
const char *const BRK_GATE_DIV_NAME[BRK_GATE_DIVS] = {"1/8", "1/16", "1/32"};
static const float ROLL_STEPS[BRK_ROLL_DIVS] = {4.0f, 2.0f, 1.0f, 0.5f, 0.25f, 4.0f / 3.0f, 2.0f / 3.0f, 1.0f / 3.0f,
                                                3.0f, 6.0f, 8.0f, 8.0f / 3.0f};
static const float GATE_STEPS[BRK_GATE_DIVS] = {2.0f, 1.0f, 0.5f};
const float BRK_KEY_SLICES[BRK_KEY_LENS] = {0.125f, 0.25f, 0.5f, 1.0f, 2.0f, 4.0f, 8.0f, 16.0f, 1.5f, 3.0f};
const uint8_t BRK_KEY_ORDER[BRK_KEY_LENS] = {0u, 1u, 2u, 3u, 8u, 4u, 9u, 5u, 6u, 7u};
const char *const BRK_KEY_MODE_NAME[BRK_KEY_MODES] = {"LOOP", "PING-PONG", "REVERSE", "ONE SHOT"};

typedef struct { int8_t slice; uint8_t down; uint8_t vel; } kev_t;   /* vel: 1..16 (16 full) */
static kev_t q[QLEN];
static volatile uint32_t q_w, q_r;       /* the main loop writes q_w, the render q_r */
typedef struct { uint8_t key; int8_t pitch; uint8_t down; } chrom_ev_t;
static chrom_ev_t chrom_q[QLEN];
static volatile uint32_t chrom_w, chrom_r;
static volatile int p_chrom_sample = -1;

/* ----------------------------------------------------------------- render --- */
typedef struct {
    float pos, dir;                      /* dir +1 / -1 */
    float lo, hi;                        /* bounds: it stops (or loops) there */
    float amp, amp_to, amp_step;
    int32_t slice;
    uint8_t active, loop;
    uint8_t wrap;                        /* runs on round the whole loop (playing, forwards) */
    float g_pos[2], g_age;               /* KEEP LENGTH: the two grains' read positions, samples into the cycle */
    float gate_left;                     /* the gate: the break's samples left before it fades (< 0: no gate) */
    /* the slice's own effect (brk_slicefx), set as it starts */
    uint8_t fxt;
    float lvl, echo, verb;               /* its level; its throws */
    float f1, f2, fa1, fa2, fa3, fk;     /* LO-PASS / HI-PASS: a TPT state-variable filter */
    float fq, fstep, fph, fhold;         /* CRUNCH: levels, the rate's step, phase, held; RING: fstep, fph, fq = mix */
    float fg;                            /* DRIVE: gain */
} voice_t;

static voice_t v[2];
static int cur;                          /* the voice that plays; the other fades out */
static voice_t lv[2];                    /* the layer's two voices (a key held in the split's other half, PRD S-032) */
static int lcur;
static int32_t step = -1, last_slice = -1;
static uint32_t bar, held_mask, reset_seen, pads_now, rng = 0x1234567u;
static float to_next;                    /* samples to the next step */
static float sync_rate = 1.0f;           /* the MIDI PLL's small frequency correction */
static float tape = 1.0f;                /* tape stop: 1 running .. 0 stopped */
static float gate_amp = 1.0f;
/* rolls (beat repeat), ratchets */
static float roll_len, roll_left, roll_pos;
static int32_t roll_slice = -1;
static uint8_t roll_arm;                 /* a roll pressed while playing starts at the next step (quantised) */
static int32_t roll_pad = -1;            /* the roll pad whose rate rolls (the last pressed) */
static uint32_t roll_n;                  /* repeats since the roll began */
static float roll_gain = 1.0f;           /* this repeat's level (the decay) */
static float gate_pos;                   /* samples into the gate's cycle */
static float rat_len, rat_left;
static uint32_t rat_count;
static int32_t rat_slice;
static int rat_rev;
static float rat_pitch, step_pitch;
static uint32_t step_in_len;             /* the length of the step playing, for the gate */
/* DOUBLE (1.10): the loop read R times as fast on the grid. The step's own hit, then R-1 more inside it, each the
 * slice the loop (or the pattern) has at the virtual step dbl_vs: twice as many steps in the same time */
static uint8_t dbl_arm, dbl_on;          /* pressed while playing: from the next step; running */
static uint32_t dbl_n, dbl_vs;           /* the step's hits still to come; the virtual step */
static float dbl_len, dbl_left;
/* SCRATCH (1.10, TAPE STOP's MODE): the hand on the record. ALGORITHM's detents (p_jog, a count) are where the hand
 * wants the record; it follows through two one-poles (no steps: the knob clicks, the record glides), plus what is
 * left of its own spin (scr_vd: stopped by the hand in ~25 ms, back to speed when let go). The loop's voices read at
 * that speed, either way round the break, quiet as the record crawls (a stopped record is silent) and cut by the
 * fader (p_cut: the other black keys held) */
static volatile int32_t p_jog;
static volatile uint32_t p_cut;          /* bit PAD_*: the black keys held as the fader's cut */
static int32_t scr_jog0;
static float scr_t1, scr_x, scr_vd, scr_gain, scr_pos, scr_speed;
static uint8_t scr_on, scr_init;         /* 0 none, 1 the hand on, 2 let go and spinning back */
/* HALF SPEED's MODE (1.10): DOUBLE lives there. p_hmode as set; hlf_dbl as it was when the pad went down */
static volatile int p_hmode;
static volatile int8_t p_half_pitch;
static uint8_t hlf_dbl;
#define DBL_HELD() (((pads_now >> PAD_HALF) & 1u) && hlf_dbl)
/* GLITCH (1.10): the part playing, its treatment, and the treatments' state */
static volatile uint32_t p_rnd = RND_SHUFFLE | 2u << 8 | 50u << 16;   /* RANDOM's MODE (brk_random) */
static uint32_t rnd_at;                  /* RANDOM's last roll (status) */
static int8_t rnd_grid, rnd_sl, rnd_pt, rnd_last = -1;
static uint8_t rnd_tw;
static volatile uint32_t p_glt = 1u | 0u << 8 | 60u << 16 | 1u << 24;   /* 1/8, a bar, 60 %, pattern 1 */
static uint8_t glt_on, glt_kind, glt_part;
static uint8_t chrom_active;
static int8_t chrom_key = -1;
static float glt_age, glt_len, glt_rep, glt_rep_left, glt_pos0, glt_hold;
static int32_t glt_slice;
static uint32_t glt_ch;
static float step_age;
static brk_status_t status;
/* the key loops (brk_keyset), two lanes. Lane 0: the key held last loops its window on the loop's own voices
 * (the sequencer quiet meanwhile), restarting every steps 16ths. Lane 1, the layer (PRD S-032): with a split
 * (brk_split), a key held in the half lane 0's key isn't in loops on voices of its own, on top; one a half, the last
 * key pressed in a half winning */
typedef struct {
    voice_t *pv;                         /* its two voices */
    int *pc;                             /* which of them plays */
    int32_t slice;                       /* the key looping, -1 none */
    int32_t pending;                     /* a key pressed while playing, waiting for its snap point (BRK_NO_SLICE) */
    uint32_t pending_at;                 /* the snap: the step (counted from the reset) it begins on */
    float pending_wait;                  /* or, less than a step apart, the samples until it does (< 0: a step) */
    brk_keyset_t set;                    /* its settings, as the repeat playing began */
    float steps;                         /* its length in 16ths of the tempo */
    float left;                          /* samples to the next repeat */
    float lo, w;                         /* its window in the break's samples */
    float pitch;                         /* semitones, while its sound plays */
    uint32_t n;                          /* repeats since the key went down */
    float vel;                           /* its hit's level (the velocity it was played at), 0..1 */
} lane_t;
static lane_t kl[2] = {{v, &cur, -1, BRK_NO_SLICE, 0u, -1.0f, {3u, 0, 0u, 0u}, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0u, 1.0f},
                       {lv, &lcur, -1, BRK_NO_SLICE, 0u, -1.0f, {3u, 0, 0u, 0u}, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0u, 1.0f}};
#define K0 (&kl[0])
#define K1 (&kl[1])
/* the split (PRD S-030): brk_break_t.split */
static volatile int p_half = -1;         /* the half asked for: -1 both, 0 the first, 1 the second */
static int half_on = -1;                 /* the half in force: it changes at a bar line */
static volatile uint32_t p_phrase;       /* the split's PHRASE (brk_phrase): bit k the half of bar k, n << 16 bars */
static uint32_t phr_bar;                 /* bar lines since PLAY (the phrase's place) */
/* MIDI clock */
#define CLK_MAX 32u
static uint16_t clk_off[CLK_MAX];        /* the last render's ticks: their sample offsets */
static uint32_t clk_cnt;
static float clk_left;                   /* samples to the next tick */
static uint32_t clk_k = 12u;             /* ticks given in this pair of 16ths (12: done until the next pair) */
#define EV_MAX 8u
static uint16_t ev_off[EV_MAX];          /* the last render's steps: offsets and places in the bar */
static uint8_t ev_idx[EV_MAX];
static uint32_t ev_cnt;
static uint16_t rev_off[EV_MAX];         /* the last render's slices begun: offsets and their role bits (BAND GATE) */
static uint8_t rev_bits[EV_MAX];
static uint32_t rev_cnt, blk_i;          /* (blk_i: the sample of the block the render is on) */
static uint32_t steps_total;             /* steps begun since the reset (the outside clock counts from its start) */
/* the layer (docs/PRD_LAYER.md): the loops (the overlay is loop 0) and the one-shots, read from the flash as they
 * play. Each voice decodes two blocks of OVB ahead (ly_dec_t), so a sample and the next are always in hand; a loop's
 * jump starts from the mark before it (every OV_CK, all the loops' marks in ly_ck) */
#define OVB 64u
#define OV_CK 4096u
#define LY_NCK 192u                      /* (786,432 samples of loops: more than the flash holds) */
#define LY_FADE (1.0f / 220.0f)          /* 5 ms */
#define LY_NONE 0xFFFFFFFFu
typedef struct {
    adpcm_state_t st;                    /* after the two blocks in buf */
    uint32_t b0;                         /* buf[0] is sample b0 (LY_NONE: nothing yet) */
    int16_t buf[2u * OVB];
} ly_dec_t;
typedef struct {
    const uint8_t *d;
    uint32_t len, bars, ck0;             /* ck0: its first mark in ly_ck */
} ly_src_t;
typedef struct {
    float pos, amp, lp;                  /* its place (samples), its fade, its filter */
    uint32_t age;                        /* when it came on (renders): the oldest gives up its voice */
    uint8_t on, pend, pon, pq, restart; /* on; a change waiting (pon at quantise pq); restart at bar 1 */
    int8_t vox;                          /* its voice, or -1 */
} ly_loop_t;
typedef struct { uint8_t chromatic, root, attack, decay, sustain, release; } ly_sinst_t;
typedef struct {
    float pos, inc, amp, env, dk, env_a, env_d, env_r;
    uint32_t age;
    int8_t shot;                         /* -1: free */
    uint8_t held, rel, cut, chromatic, env_stage, root, note, sustain;
    ly_dec_t dec;
} ly_shot_t;
static ly_src_t ly_src[BRK_LY_LOOPS];
static adpcm_state_t ly_ck[LY_NCK];
static volatile uint32_t p_ly_gen, p_ly_stop, p_lcfg[BRK_LY_LOOPS], p_lwant[BRK_LY_LOOPS], p_lrestart[BRK_LY_LOOPS], p_scfg[BRK_LY_SHOTS];
static volatile uint32_t p_ly_nv = 1u | 3u << 4;   /* loop voices | shot voices << 4: GLOBAL's LAYER (the fallback) */
static volatile float p_ly_lg = 1.0f, p_ly_sg = 1.0f;
static uint32_t ly_gen_seen, lwant_seen[BRK_LY_LOOPS], lrestart_seen[BRK_LY_LOOPS];
static ly_loop_t ly_l[BRK_LY_LOOPS];
static ly_dec_t ly_ld[BRK_LY_LV];        /* the loop voices' decoders */
static int8_t ly_lv_loop[BRK_LY_LV] = {-1, -1};
static struct { const uint8_t *d; uint32_t len, rate, bpm_x100; } sh_src[BRK_LY_SHOTS];
static ly_shot_t ly_s[BRK_LY_SV];
static volatile ly_sinst_t p_sinst[BRK_LY_SHOTS];
static struct { int8_t shot; uint8_t q, note; } sh_pend[BRK_LY_SV];
#define SQ_LEN 16u
static volatile uint16_t sq[SQ_LEN];    /* shot[0..3] | down[4] | MIDI note[5..11] */
static volatile uint32_t sq_w, sq_r;
static float ly_cut = 1.0f, ly_lgain = 1.0f, ly_sgain = 1.0f, *ov_out, *sh_out, ly_ys;
/* Fill-assisted break handoff. The main loop publishes the destination before the request word; the render owns
 * the active shot and destination from the next bar boundary until the sample-accurate landing. */
static const brk_break_t *volatile p_cut_dest;
static volatile uint32_t p_cut_req;
static const brk_break_t *volatile cut_dest;
static int32_t cut_shot_active = -1;
static uint8_t cut_done;
static volatile uint32_t p_ov_on;
static brk_ly_status_t ly_st;
static int was_playing;                  /* the transport at the last render: a stop fades the break out */
static volatile uint32_t n_renders;
/* the Slice Map: the roles, the drum lanes, the role hits */
static uint8_t p_roles[BRK_MAX_SLICES];      /* slice i's role bits (the Slice Map) */
static volatile uint16_t p_dl[3];        /* the pattern's drum lanes (kick, snare, hat) */
static volatile uint32_t p_rhit[N_ROLES];   /* role hits asked (counts) */
static uint32_t rhit_seen[N_ROLES];
static uint8_t role_miss;               /* bit r: role r found no slice (a drum lane or a role hit silent) */

static inline float pcm_at(const brk_break_t *b, int32_t i)
{
    if (i < 0)
        i = 0;
    else if ((uint32_t)i >= b->len)
        i = (int32_t)b->len - 1;
    return (float)b->pcm[i];
}

/* a break change in progress (brk_guard): samples [lo, hi) of a break that the main loop is writing, or hasn't
 * written yet, read as silence (a block's copy: the main loop sets it before it writes) */
static const brk_break_t *volatile p_gd_b[2];
static volatile uint32_t p_gd_lo[2], p_gd_hi[2];
static const brk_break_t *gd_b[2];
static int32_t gd_lo[2], gd_hi[2];
/* and a break that is only a window of itself (brk_rebase: its samples [lo, hi) kept elsewhere while the pool is
 * rewritten, brk_window): the rest of it reads as silence */
static const brk_break_t *volatile p_gw_b, *volatile p_gw_hb;
static volatile uint32_t p_gw_lo, p_gw_hi;
static const brk_break_t *gw_b, *gw_hb;  /* gw_hb: its head [0, gw_hb->len) too, kept beside (a loop running round) */
static int32_t gw_lo, gw_hi;
static const brk_break_t *volatile p_rb_from, *volatile p_rb_to;   /* brk_rebase: one for the other, voices kept */

/* 4-point Hermite (PRD E-1) */
static inline float hermite(const brk_break_t *b, float pos)
{
    int32_t i = (int32_t)pos;
    float t = pos - (float)i;
    if ((b == gd_b[0] && i + 2 >= gd_lo[0] && i - 1 < gd_hi[0]) ||
        (b == gd_b[1] && i + 2 >= gd_lo[1] && i - 1 < gd_hi[1]))
        return 0.0f;
    if (b == gw_b && (i - 1 < gw_lo || i + 2 >= gw_hi)) {
        if (!gw_hb || i + 2 >= (int32_t)gw_hb->len)
            return 0.0f;
        b = gw_hb;                       /* (round the loop's end: its head, from beside the window) */
    }
    float xm1 = pcm_at(b, i - 1), x0 = pcm_at(b, i), x1 = pcm_at(b, i + 1), x2 = pcm_at(b, i + 2);
    float c1 = 0.5f * (x1 - xm1);
    float c2 = xm1 - 2.5f * x0 + 2.0f * x1 - 0.5f * x2;
    float c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
    return ((c3 * t + c2) * t + c1) * t + x0;
}

static float step_len(void)              /* a 16th at the tempo, in samples */
{
    float t = brk_clampf(p_tempo, 40.0f, 300.0f);
    return (float)BRK_SR * 60.0f / (t * 4.0f) * sync_rate;
}

static uint32_t loop_steps(const brk_break_t *b)
{
    uint32_t n = (b ? b->bars : 1u) * BRK_STEPS_PER_BAR;
    return n < 1u ? 1u : n > BRK_MAX_STEPS ? BRK_MAX_STEPS : n;
}

/* slice s's effect word (off, level 100 past the keys) */
static uint32_t slx_of(int32_t s)
{
    return (s >= 0 && (uint32_t)s < BRK_KEYS) ? p_slx[s] : 0x64000000u;
}

/* a voice's slice effect, from the slice's settings as it starts */
static void voice_fx(voice_t *n, const brk_break_t *b, int32_t s)
{
    slxword_t u;
    float a, t;
    (void)b;
    u.w = slx_of(s);
    a = (float)(u.f.amount > 100u ? 100u : u.f.amount) * 0.01f;
    t = (float)(u.f.tone > 100u ? 100u : u.f.tone) * 0.01f;
    n->fxt = u.f.type < BRK_SLX ? u.f.type : SLX_OFF;
    n->lvl = (float)(u.f.level > 100u ? 100u : u.f.level) * 0.01f;
    n->echo = n->verb = 0.0f;
    n->f1 = n->f2 = n->fph = n->fhold = 0.0f;
    switch (n->fxt) {
    case SLX_LOPASS:
    case SLX_HIPASS: {                   /* LO-PASS 16 kHz down to 150 Hz, HI-PASS 30 Hz up to 5 kHz */
        float hz = n->fxt == SLX_LOPASS ? 16000.0f * brk_exp2f(-a * 6.74f) : 30.0f * brk_exp2f(a * 7.38f);
        float g = brk_tan_pi(hz / (float)BRK_SR);
        n->fk = 2.0f - 1.9f * t;
        n->fa1 = 1.0f / (1.0f + g * (g + n->fk));
        n->fa2 = g * n->fa1;
        n->fa3 = g * n->fa2;
        break;
    }
    case SLX_CRUNCH:                     /* 16 bits at 44.1 kHz down to 3 bits at 2.8 kHz */
        n->fq = brk_exp2f(15.0f - 12.0f * a);
        n->fstep = brk_exp2f(-a * 4.0f);
        break;
    case SLX_DRIVE:
        n->fg = 1.0f + 24.0f * a * a;
        break;
    case SLX_RING:                       /* 40 Hz .. 2 kHz, mixed by tone (0: half) */
        n->fstep = 40.0f * brk_exp2f(a * 5.64f) / (float)BRK_SR;
        n->fq = 0.5f + 0.5f * t;
        break;
    case SLX_ECHO:
        n->echo = a;
        break;
    case SLX_VERB:
        n->verb = a;
        break;
    default:
        break;
    }
}

/* the voice's sample through its slice effect (the ECHO and VERB throws are taken from it after) */
static inline float voice_fx_run(voice_t *o, float x)
{
    switch (o->fxt) {
    case SLX_LOPASS:
    case SLX_HIPASS: {
        float v3 = x - o->f2, v1 = o->fa1 * o->f1 + o->fa2 * v3, v2 = o->f2 + o->fa2 * o->f1 + o->fa3 * v3;
        o->f1 = 2.0f * v1 - o->f1;
        o->f2 = 2.0f * v2 - o->f2;
        x = o->fxt == SLX_LOPASS ? v2 : x - o->fk * v1 - v2;
        break;
    }
    case SLX_CRUNCH:                     /* (x in the PCM's units, +-32768) */
        o->fph += o->fstep;
        if (o->fph >= 1.0f) {
            o->fph -= 1.0f;
            o->fhold = (float)(int32_t)(x * (1.0f / 32768.0f) * o->fq) / o->fq * 32768.0f;
        }
        x = o->fhold;
        break;
    case SLX_DRIVE: {
        float y = x * (1.0f / 32768.0f) * o->fg;
        x = y / (1.0f + brk_absf(y)) * 32768.0f * (1.0f + 0.15f * o->fg / 25.0f);
        break;
    }
    case SLX_RING:
        x = x * (1.0f - o->fq) + x * brk_sin_turns(o->fph) * o->fq;
        o->fph += o->fstep;
        if (o->fph >= 1.0f)
            o->fph -= 1.0f;
        break;
    default:
        break;
    }
    x *= o->lvl;
    return x;
}

/* a voice of the pair pv (pc: the one playing) starts slice s; the other fades out */
static void voice_start_in(voice_t *pv, int *pc, const brk_break_t *b, int32_t s, int rev, float at, float gain)
{
    voice_t *o = &pv[*pc], *n;
    if (o->active) {                     /* the old voice fades out */
        o->amp_to = 0.0f;
        o->amp_step = o->amp / FADE_OUT;
    }
    *pc ^= 1;
    n = &pv[*pc];
    n->slice = s;
    n->lo = (float)b->slice[s];
    /* playing, a slice runs on into the next until the next trigger; stopped (free play) it stops at its end */
    n->hi = (float)(p_playing ? b->len : b->slice[s + 1]);
    n->dir = rev ? -1.0f : 1.0f;
    if (rev) {                           /* backwards: from the slice's end to its start */
        n->hi = (float)b->slice[s + 1];
        n->pos = at >= 0.0f ? at : n->hi - 1.0f;
    } else
        n->pos = at >= 0.0f ? at : n->lo;
    n->amp = 0.0f;
    n->amp_to = gain;
    n->amp_step = gain / FADE_IN;
    n->loop = 0;
    n->wrap = (uint8_t)(p_playing && !rev);
    n->g_pos[0] = n->g_pos[1] = n->pos;  /* the grains start on the hit (the second at full: the attack whole) */
    n->g_age = 0.0f;
    n->gate_left = -1.0f;
    voice_fx(n, b, s);
    n->active = 1;
    if (pv == v)
        last_slice = s;
}
static void voice_start(const brk_break_t *b, int32_t s, int rev, float at, float gain)
{
    voice_start_in(v, &cur, b, s, rev, at, gain);
}

static void role_ev(int32_t s)            /* slice s begins now: its roles, for the effects (brk_role_events) */
{
    if (rev_cnt < EV_MAX && s >= 0 && s < (int32_t)BRK_MAX_SLICES && p_roles[s]) {
        rev_off[rev_cnt] = (uint16_t)blk_i;
        rev_bits[rev_cnt++] = p_roles[s];
    }
}
static void trigger(const brk_break_t *b, int32_t s, int rev)
{
    voice_t *c = &v[cur];
    if (!b || s < 0 || (uint32_t)s >= b->nslices)
        return;
    role_ev(s);
    /* the sound playing is already where slice s begins (the slices in order): it runs on, so 1..16 is the record as
     * it is, its timing and all (PRD A-10). The markers sit on the hits, up to 2/3 of a 16th off the grid: a jump
     * there would skip a bit or play a hit twice */
    if (c->active && !rev && c->dir > 0.0f && c->wrap && !c->loop && c->amp_to > 0.0f && c->slice >= 0 &&
        c->slice != s && slx_of(s) == slx_of(c->slice)) {
        float d = c->pos - (float)b->slice[s], n = (float)b->len;
        if (d > 0.5f * n)
            d -= n;
        else if (d < -0.5f * n)
            d += n;
        if (d * d < 0.49f * (n * n) / (float)(b->bars * b->bars * BRK_STEPS_PER_BAR * BRK_STEPS_PER_BAR)) {
            c->slice = s;
            last_slice = s;
            c->gate_left = -1.0f;
            c = 0;
        }
    }
    if (c)
        voice_start(b, s, rev, -1.0f, 1.0f);
    if (p_gate < 0.999f)                 /* the gate: this much of the slice, then a short fade */
        v[cur].gate_left = p_gate * (float)(b->slice[s + 1] - b->slice[s]);
}

static brk_keyset_t keyset_of(int32_t s)
{
    keyword_t u;
    u.w = (s >= 0 && (uint32_t)s < BRK_KEYS) ? p_keys[s] : 0x00000003u;   /* (the defaults: one slice, LOOP) */
    if (u.k.len >= BRK_KEY_LENS)
        u.k.len = 3u;
    if (u.k.mode >= BRK_KEY_MODES)
        u.k.mode = KEY_LOOP;
    return u.k;
}

/* key s's settings as they are now: its length in 16ths */
static void key_refresh(lane_t *k, const brk_break_t *b, int32_t s)
{
    k->set = keyset_of(s);
    k->steps = BRK_KEY_SLICES[k->set.len] * (float)(b->bars * BRK_STEPS_PER_BAR) / (float)b->nslices;
}

/* a repeat of key s's loop: its window from the start, forwards or backwards (the mode, the REVERSE pad) */
static void key_begin(lane_t *k, const brk_break_t *b, int32_t s)
{
    float ns = (float)b->len / (float)(b->bars * BRK_STEPS_PER_BAR);         /* a 16th in the break's samples */
    float hi;
    int rev;
    voice_t *n;
    if (s < 0 || (uint32_t)s >= b->nslices)
        return;
    key_refresh(k, b, s);
    k->lo = (float)b->slice[s] + (float)(k->set.start & 15u) * (1.0f / 16.0f) * (float)(b->slice[s + 1] - b->slice[s]);
    k->w = k->steps * ns;
    if (k->w < 32.0f)
        k->w = 32.0f;
    rev = k->set.mode == KEY_REVERSE || (k->set.mode == KEY_PINGPONG && (k->n & 1u));
    rev ^= (int)((pads_now >> PAD_REVERSE) & 1u);
    hi = k->lo + k->w > (float)b->len ? (float)b->len : k->lo + k->w;
    voice_start_in(k->pv, k->pc, b, s, rev, rev ? hi - 1.0f : k->lo, k->vel);
    n = &k->pv[*k->pc];
    n->lo = k->lo;
    if (rev) {                           /* backwards: round the window until the next repeat */
        n->hi = hi;
        n->loop = (uint8_t)(k->set.mode != KEY_ONESHOT);
        n->wrap = 0u;
    } else if (k->set.mode == KEY_ONESHOT) {   /* once through the window, then quiet */
        n->hi = hi;
        n->wrap = 0u;
    } else {                             /* forwards it runs on (round the break's end) until the next repeat */
        n->hi = (float)b->len;
        n->wrap = 1u;
    }
    k->pitch = (float)k->set.pitch;
}

/* the key let go (or tapped): playing, lane 0's sound runs on into the loop; stopped (and the layer always), it ends
 * with its window */
static void key_let_go(lane_t *k, const brk_break_t *b)
{
    voice_t *c = &k->pv[*k->pc];
    int run = p_playing && k == K0;
    k->slice = -1;
    if (!c->active)
        return;
    c->loop = 0u;
    if (c->dir > 0.0f) {
        c->hi = run ? (float)b->len : (k->lo + k->w > (float)b->len ? (float)b->len : k->lo + k->w);
        c->wrap = (uint8_t)run;
    }
}

/* The GLITCH pad's CHROMATIC mode borrows the split layer's existing crossfade pair. One pitched note is live at a
 * time; each new key retriggers it, and a held note loops the selected slice until key-up. */
static void chrom_start(const brk_break_t *b, int32_t s, int32_t pitch)
{
    voice_t *o;
    if (!b || s < 0 || (uint32_t)s >= b->nslices)
        return;
    if (K1->slice >= 0)
        key_let_go(K1, b);              /* the old note finishes its current slice under the new one */
    K1->pending = BRK_NO_SLICE;
    K1->pending_wait = -1.0f;
    K1->slice = s;
    K1->set = keyset_of(s);
    K1->lo = (float)b->slice[s];
    K1->w = (float)(b->slice[s + 1u] - b->slice[s]);
    K1->pitch = (float)pitch;
    K1->vel = 1.0f;
    K1->n = 0u;
    voice_start_in(K1->pv, K1->pc, b, s, 0, K1->lo, 1.0f);
    o = &K1->pv[*K1->pc];
    o->lo = K1->lo;
    o->hi = K1->lo + K1->w;
    o->loop = 1u;
    o->wrap = 0u;
}

static int half_of(const brk_break_t *b, int32_t s) { return b->split && (uint32_t)s >= b->split; }

/* the lane a key pressed goes to: the layer when lane 0 has a key of the other half (or the layer one of this
 * half), else lane 0 */
static lane_t *lane_for(const brk_break_t *b, int32_t s)
{
    int32_t a = K0->slice >= 0 ? K0->slice : K0->pending, l = K1->slice >= 0 ? K1->slice : K1->pending;
    if (!b->split)
        return K0;
    if (l >= 0 && half_of(b, l) == half_of(b, s))
        return K1;
    return a >= 0 && half_of(b, a) != half_of(b, s) ? K1 : K0;
}

/* the half in force keeps the loop's own slices in it: one of the other half folds over */
static int32_t fold(const brk_break_t *b, int32_t s)
{
    uint32_t lo = half_on ? b->split : 0u, hi = half_on ? b->nslices : b->split;
    if (half_on < 0 || s < 0 || hi <= lo || b->split >= b->nslices)
        return s;
    return (uint32_t)s >= lo && (uint32_t)s < hi ? s : (int32_t)(lo + (uint32_t)s % (hi - lo));
}

/* the slice the loop itself plays at step i, or -1 (no slice starts there) */
static int32_t follow_slice(const brk_break_t *b, uint32_t i)
{
    uint32_t steps = b->bars * BRK_STEPS_PER_BAR, p = i % steps;
    int32_t f = (int32_t)(p * b->nslices / steps);
    int32_t prev = p ? (int32_t)((p - 1u) * b->nslices / steps) : -1;
    return f != prev ? f : -1;
}

/* the generator (PRD A-10): f is the loop's own slice at this step */
static int32_t generate(const brk_break_t *b, int32_t f)
{
    brk_gen_t g = p_gen;
    float cx = g.complexity;
    uint32_t in_bar = (uint32_t)step % BRK_STEPS_PER_BAR;
    if (g.phrase_bars && bar % g.phrase_bars == g.phrase_bars - 1u)
        cx += g.fill * (1.0f - cx);      /* the phrase's last bar breaks the rules */
    if (cx <= 0.0f)
        return f;                        /* straight: the loop as it is */
    if ((in_bar == 0u || in_bar == 8u || in_bar == 4u || in_bar == 12u) && brk_randf(&rng) < g.anchor)
        return f;                        /* kick on 1 and 3, snare on 2 and 4 */
    if (brk_randf(&rng) >= cx)
        return f;
    if (last_slice >= 0 && brk_randf(&rng) < g.roll) {   /* a repeat, or the slice next door */
        float r = brk_randf(&rng);
        int32_t s = r < 0.5f ? last_slice : last_slice + (r < 0.75f ? -1 : 1);
        return s < 0 ? 0 : (uint32_t)s >= b->nslices ? (int32_t)b->nslices - 1 : s;
    }
    return (int32_t)(brk_rand(&rng) % b->nslices);
}

static int suppressed(void)              /* pads that own the voice: the sequencer counts on but stays quiet */
{
    if (roll_arm)
        return DBL_HELD() || (pads_now & 1u << PAD_TAPESTOP) != 0u;
    return DBL_HELD() || (pads_now & (1u << PAD_ROLL8 | 1u << PAD_ROLL16 | 1u << PAD_ROLL32 |
                                      1u << PAD_TAPESTOP)) != 0u;
}

static void roll_begin(const brk_break_t *b)   /* the roll repeats the slice sounding, from its start */
{
    const voice_t *c = &v[cur];
    roll_arm = 0u;
    if (!c->active || c->slice < 0)
        return;
    roll_slice = c->slice;
    roll_pos = c->dir > 0.0f ? (float)b->slice[c->slice] : (float)b->slice[c->slice + 1] - 1.0f;
    roll_left = roll_len;                /* this hit has just started: the next one a roll's length on */
    roll_n = 0u;
    roll_gain = (float)(p_ps.roll_level ? p_ps.roll_level : 100u) * 0.01f;   /* the repeats begin at the level */
    if (roll_gain > 1.0f)
        roll_gain = 1.0f;
}

/* a key pressed while playing, at its snap point: its loop starts here (released already: one hit) */
static void key_snapped(lane_t *k, const brk_break_t *b)
{
    int32_t s = k->pending;
    k->pending = BRK_NO_SLICE;
    k->pending_wait = -1.0f;
    k->n = 0u;
    key_begin(k, b, s);
    k->left = k->steps * step_len();
    if ((held_mask >> s) & 1u)
        k->slice = s;
    else
        key_let_go(k, b);                /* a tap: one hit */
}

/* a key pressed while playing: where it begins (brk_snap). Whole steps wait for that step (the swing's); less than a
 * step counts samples, straight. now_len: the step playing's length */
static void key_snap(lane_t *k, const brk_break_t *b, int32_t s)
{
    float sps = (float)(b->bars * BRK_STEPS_PER_BAR) / (float)b->nslices, snap = p_snap * sps, pos, target;
    k->pending = s;
    k->pending_wait = -1.0f;
    if (!steps_total || !step_in_len) {  /* not begun yet: the first step */
        k->pending_at = steps_total;
        return;
    }
    pos = (float)(steps_total - 1u) + ((float)step_in_len - to_next) / (float)step_in_len;   /* in 16ths */
    if (snap <= 0.0f) {                  /* OFF: now */
        k->pending_wait = 0.0f;
        return;
    }
    target = snap * (float)((uint32_t)(pos / snap) + 1u);    /* the next grid point after now */
    if (snap >= 0.999f && target - (float)(uint32_t)(target + 0.001f) < 0.002f)
        k->pending_at = (uint32_t)(target + 0.5f);   /* a whole step: on_step begins it */
    else
        k->pending_wait = (target - pos) * step_len();
}

/* a key down on lane k: playing, at its snap point; stopped (free play), now, looping while held */
static void key_press(lane_t *k, const brk_break_t *b, int32_t s, int playing, float sl)
{
    if (playing)
        key_snap(k, b, s);
    else {
        k->n = 0u;
        key_begin(k, b, s);
        k->left = k->steps * sl;
        k->slice = s;
    }
}

/* ---- the Slice Map: a role's slices */
uint32_t role_slices(const uint8_t *roles, uint32_t n, uint32_t role, uint8_t *list)
{
    uint32_t i, c = 0u;
    if (n > BRK_MAX_SLICES)
        n = BRK_MAX_SLICES;
    for (i = 0; i < n; i++)
        if (roles[i] >> role & 1u)
            list[c++] = (uint8_t)i;
    return c;
}

/* slice s on the break's voice (the one sound playing, its fade the cut): at gain, backwards, gate % of it (and of
 * HOME's GATE, as the loop's slices), at pitch semitones; playing, it runs on into the break; stopped, it ends with its slice. A key looping
 * or a pad holding the voice (a roll, a freeze, the tape stop) keeps it: the hit is counted, not heard */
static void chop_hit(const brk_break_t *b, int32_t s, float gain, int rev, uint32_t gate, float pitch)
{
    voice_t *n;
    if (s < 0 || (uint32_t)s >= b->nslices || K0->slice >= 0 || suppressed())
        return;
    role_ev(s);
    voice_start(b, s, rev, -1.0f, gain);
    n = &v[cur];
    if (!p_playing) {  /* (dry: to the slice's end) */
        n->hi = (float)b->slice[s + 1];
        n->wrap = 0u;
    }
    {                                    /* the hit's gate times HOME's GATE (the loop's): this much, then a fade */
        float gl = (gate < 100u ? (float)gate * 0.01f : 1.0f) * p_gate;
        if (gl < 0.999f)
            n->gate_left = gl * (float)(b->slice[s + 1] - b->slice[s]);
    }
    K0->pitch = 0.0f;
    step_pitch = pitch;
}

/* a role's first slice (MIDI's drum notes): on the break's voice, at once */
static int32_t role_first(const brk_break_t *b, uint32_t role)
{
    uint8_t list[BRK_MAX_SLICES];
    uint32_t n = role_slices(p_roles, b->nslices, role, list);
    if (!n) {
        role_miss |= (uint8_t)(1u << role);
        return -1;
    }
    role_miss &= (uint8_t)~(1u << role);
    return list[0];
}
static void role_hit(const brk_break_t *b, uint32_t role)
{
    chop_hit(b, role_first(b, role), 1.0f, 0, 100u, 0.0f);
}
/* the pattern's drum lanes at this step (bit at, the bar's 16th): the slice they put in the loop's place, -1 none.
 * One voice, so one wins: the snare, then the kick, then the hat */
static int32_t drum_slice(const brk_break_t *b, uint32_t at)
{
    static const uint8_t ORDER[3] = {1u, 0u, 2u};
    uint32_t k;
    for (k = 0; k < 3u; k++)
        if (p_dl[ORDER[k]] >> at & 1u) {
            int32_t s = role_first(b, ORDER[k]);
            if (s >= 0)
                return s;
        }
    return -1;
}

/* DOUBLE: nothing else owns the loop's voice (a roll, TAPE STOP, a key looping or waiting) */
static int dbl_free(void)
{
    return !(pads_now & (1u << PAD_ROLL8 | 1u << PAD_ROLL16 | 1u << PAD_ROLL32 | 1u << PAD_TAPESTOP)) &&
           K0->slice < 0 && K0->pending == BRK_NO_SLICE;
}

/* DOUBLE's hit at the virtual step dbl_vs: the pattern's slice there, or the loop's own when one starts there (else
 * the voice runs on); the generator and the drum lanes keep to the real steps */
static void dbl_hit(const brk_break_t *b)
{
    uint32_t vs = dbl_vs % loop_steps(b);
    const brk_step_t *p = &pat[vs];
    int rev = (pads_now >> PAD_REVERSE) & 1u;
    int32_t s;
    if (!p->on)
        return;
    s = p->slice >= 0 ? p->slice : follow_slice(b, vs);
    if (s < 0)
        return;
    if (p->flags & STEP_REVERSE)
        rev ^= 1;
    step_pitch = (float)p->pitch;
    K0->pitch = 0.0f;
    trigger(b, fold(b, s), rev);
    step_pitch = (float)p->pitch;
}

static uint32_t glt_hash(uint32_t x)
{
    x ^= x >> 16;
    x *= 0x7FEB352Du;
    x ^= x >> 15;
    x *= 0x846CA68Bu;
    return x ^ (x >> 16);
}

BRK_COLD uint32_t brk_glitch_parts(uint32_t w)
{
    return 16u >> ((w & 255u) % BRK_GLT_GRIDS); /* one bar; bit 8 is MODE, not the legacy length */
}

BRK_COLD uint32_t brk_glitch_kind(uint32_t w, uint32_t part)
{
    uint32_t amt = (w >> 16) & 255u, h = glt_hash(((w >> 24) & 255u) * 0x9E3779B1u + part * 0x85EBCA77u + 0x2545F491u);
    if (h % 100u >= amt)
        return GK_CLEAN;
    return 1u + (h >> 8) % (BRK_GK - 1u);
}

/* GLITCH: nothing else owns the voice (a roll, TAPE STOP, DOUBLE, a key looping or waiting) */
static int glt_free(void)
{
    return !(pads_now & (1u << PAD_ROLL8 | 1u << PAD_ROLL16 | 1u << PAD_ROLL32 | 1u << PAD_TAPESTOP)) &&
           !DBL_HELD() && K0->slice < 0 && K0->pending == BRK_NO_SLICE;
}


/* RANDOM's roll (the step's): the slice by the MODE, its pitch, TWIST's twist; what it did kept for the screen */
BRK_COLD static int32_t rnd_roll(const brk_break_t *b, int *rev)
{
    uint32_t w = p_rnd, mode = (w & 255u) % BRK_RND_MODES, n = b->nslices ? b->nslices : 1u;
    int32_t g = follow_slice(b, (uint32_t)step), s;
    if (g < 0)                           /* (between the loop's own slices: the one sounding) */
        g = (int32_t)((uint32_t)step * n / loop_steps(b));
    if (mode == RND_DRIFT) {             /* +-1 .. +-RANGE slices from the loop's, round the break */
        uint32_t r = (w >> 8) & 255u, o;
        r = r < 1u ? 1u : r > BRK_RND_RANGE ? BRK_RND_RANGE : r;
        uint32_t lo = 0u, m = n;
        if (half_on >= 0 && b->split && b->split < b->nslices) {   /* (one half in force: round that half) */
            lo = half_on ? b->split : 0u;
            m = half_on ? b->nslices - b->split : b->split;
        }
        g = fold(b, g);
        o = 1u + brk_rand(&rng) % r;
        o = o < m ? o : m > 1u ? m - 1u : 0u;
        s = (int32_t)(lo + ((uint32_t)g - lo + m * BRK_RND_RANGE + ((brk_rand(&rng) & 1u) ? o : m - o)) % m);
    } else
        s = (int32_t)(brk_rand(&rng) % n);
    step_pitch = (float)(int32_t)((brk_randf(&rng) * 2.0f - 1.0f) * p_ps.rnd_pitch);
    rnd_tw = RT_NONE;
    if (mode == RND_TWIST && brk_randf(&rng) * 100.0f < (float)((w >> 16) & 255u)) {
        uint32_t k = brk_rand(&rng) % 3u;
        if (k == 1u && rnd_last < 0)
            k = 0u;
        if (k == 0u) {                   /* reversed */
            *rev ^= 1;
            rnd_tw = RT_REV;
        } else if (k == 1u) {            /* the last rolled slice again, a stutter */
            s = rnd_last;
            rnd_tw = RT_RPT;
        } else
            rnd_tw = RT_RAT;
    }
    s = fold(b, s);
    if (rnd_tw == RT_RAT) {              /* two hits in the step (as a step's ratchet) */
        rat_count = 1u;
        rat_len = (float)step_in_len * 0.5f;
        rat_left = rat_len;
        rat_slice = s;
        rat_rev = *rev;
        rat_pitch = step_pitch;
    }
    rnd_at = steps_total + 1u;           /* (counted up after the step: status.steps then) */
    rnd_grid = (int8_t)fold(b, g);
    rnd_sl = (int8_t)s;
    rnd_last = (int8_t)s;
    rnd_pt = (int8_t)step_pitch;
    return s;
}

/* GLITCH: a part begins (gs steps of the grid): its treatment, and what it does to the voice now */
static void glt_start(const brk_break_t *b, uint32_t w, uint32_t gs)
{
    uint32_t n = loop_steps(b), at = (uint32_t)step % n, ps = brk_glitch_parts(w) * gs;
    float gp = (float)b->len * (float)at / (float)n;
    int32_t sl0 = fold(b, (int32_t)(at * b->nslices / n));
    glt_on = 1u;
    glt_part = (uint8_t)((steps_total % ps) / gs);
    glt_kind = (uint8_t)brk_glitch_kind(w, glt_part);
    glt_age = 0.0f;
    glt_len = (float)step_in_len * (float)gs;
    K0->pitch = 0.0f;
    step_pitch = 0.0f;
    switch (glt_kind) {
    case GK_STUTTER:                     /* the part's first 1/32 (or 1/64), again and again */
    case GK_STUTTER2:
        glt_rep = (float)step_in_len * (glt_kind == GK_STUTTER ? 0.5f : 0.25f);
        glt_rep_left = glt_rep;
        glt_pos0 = gp;
        glt_slice = sl0;
        voice_start(b, sl0, 0, gp, 1.0f);
        break;
    case GK_REVERSE: {                   /* the part played backwards, from its end to its start */
        float ge = (float)b->len * (float)(at + gs > n ? n : at + gs) / (float)n;
        int32_t se = (int32_t)(((at + gs > n ? n : at + gs) * b->nslices + n - 1u) / n) - 1;
        voice_start(b, fold(b, se < 0 ? 0 : se), 1, ge - 1.0f, 1.0f);
        v[cur].lo = gp;
        break;
    }
    case GK_BEND_DOWN:                   /* from where the loop is, the pitch bent across the part */
    case GK_BEND_UP:
        trigger(b, sl0, 0);
        break;
    default: break;                      /* CLEAN, CRUSH: the loop as it plays */
    }
}

static void on_step(const brk_break_t *b)
{
    uint32_t n = loop_steps(b), hl = n / 2u;
    const brk_step_t *p;
    int32_t s = BRK_NO_SLICE;
    int rev = (pads_now >> PAD_REVERSE) & 1u;
    if (step < 0)
        phr_bar = 0u;                    /* (PLAY: the phrase from its first bar) */
    step = (int32_t)(((uint32_t)(step + 1)) % n);
    if (hl && !((uint32_t)step % hl)) {  /* a bar line (a split's halves are its bars): the half asked for */
        uint32_t ph = p_phrase, pn = ph >> 16;
        half_on = b->split ? p_half : -1;
        if (b->split && half_on < 0 && pn)   /* no half latched: the PHRASE's half for this bar */
            half_on = (int)((ph >> (phr_bar % pn)) & 1u);
        phr_bar++;
        if (half_on >= 0 && (uint32_t)step / hl != (uint32_t)half_on)
            step = (int32_t)((uint32_t)half_on * hl);   /* one half alone: round that bar again */
    }
    if (step == (half_on > 0 ? (int32_t)hl : 0))
        bar++;
    step_age = 0.0f;
    rat_count = 0u;
    step_pitch = 0.0f;
    if (p_ps.gate_div != 0u || !(step & 1))
        gate_pos = 0.0f;                 /* the gate starts with the step (1/8: every other step) */
    if (K1->pending != BRK_NO_SLICE && K1->pending_wait < 0.0f && steps_total >= K1->pending_at)
        key_snapped(K1, b);              /* the layer's snap point (the pads leave it alone) */
    if ((dbl_arm || dbl_on) && DBL_HELD() && dbl_free()) {   /* DOUBLE: R hits a step */
        uint32_t r = 2u + p_ps.dbl_rate % BRK_DBL_RATES;
        dbl_arm = 0u;
        dbl_on = 1u;
        dbl_vs = (uint32_t)step * r;
        dbl_n = r - 1u;
        dbl_len = (float)step_in_len / (float)r;
        dbl_left = dbl_len;
        rat_count = 0u;
        dbl_hit(b);
        return;
    }
    dbl_n = 0u;
    if (((pads_now >> PAD_GLITCH) & 1u) && !(p_glt & BRK_GLT_MODE_CHROMATIC) && glt_free()) { /* GLITCH: a part on the grid */
        uint32_t w = p_glt, gs = 1u << ((w & 255u) % BRK_GLT_GRIDS);
        if (!(steps_total % gs))
            glt_start(b, w, gs);
        if (glt_on && glt_kind != GK_CLEAN && glt_kind != GK_CRUSH)
            return;                      /* the part owns the voice */
    } else
        glt_on = 0u;
    if (suppressed())
        return;
    p = &pat[step];
    if (K0->pending != BRK_NO_SLICE && K0->pending_wait < 0.0f && steps_total >= K0->pending_at) {   /* the snap */
        key_snapped(K0, b);
        if (roll_arm)
            roll_begin(b);
        return;
    }
    if (K0->slice >= 0) {                /* a key looping owns the voice: the sequencer counts on, quiet */
        if (roll_arm)
            roll_begin(b);
        return;
    }
    if ((s = drum_slice(b, steps_total & 15u)) >= 0) {   /* the pattern's drum lanes: their slice in the loop's place */
        step_pitch = 0.0f;
    } else if (((pads_now >> PAD_RANDOM) & 1u) && brk_randf(&rng) < p_ps.rnd_amount) {
        s = rnd_roll(b, &rev);           /* a random slice (by the MODE), a random pitch for it */
    } else {
        int32_t f;
        if (!p->on)
            return;
        if (p->prob < 100u && brk_randf(&rng) * 100.0f >= (float)p->prob)
            return;
        f = follow_slice(b, (uint32_t)step);
        if (p->slice >= 0)
            s = p->slice;
        else if (f >= 0)
            s = generate(b, f);
        else
            return;
        s = fold(b, s);
        if (p->flags & STEP_REVERSE)
            rev ^= 1;
        step_pitch = (float)p->pitch;
        if (p->ratchet > 1u) {           /* the step's ratchet: the rest of the hits inside the step */
            rat_count = p->ratchet - 1u;
            rat_len = (float)step_in_len / (float)p->ratchet;
            rat_left = rat_len;
            rat_slice = s;
            rat_rev = rev;
            rat_pitch = step_pitch;
        }
    }
    K0->pitch = 0.0f;                    /* the loop's own sound now, not a key's */
    {
        float keep = step_pitch;         /* (trigger leaves it; the random step set its own) */
        trigger(b, s, rev);
        step_pitch = keep;
    }
    if (roll_arm)
        roll_begin(b);
}

/* pads pressed and let go since the last render */
static void pads_changed(const brk_break_t *b, uint32_t now, float sl)
{
    uint32_t on = now & ~pads_now, off = pads_now & ~now;
    voice_t *c = &v[cur];
    uint32_t rolls = now & (1u << PAD_ROLL8 | 1u << PAD_ROLL16 | 1u << PAD_ROLL32), k;
    pads_now = now;
    for (k = 0; k < 3u; k++)             /* the roll pad pressed last sets the rate */
        if ((on >> k) & 1u)
            roll_pad = (int32_t)k;
    if (roll_pad < 0 || !((rolls >> roll_pad) & 1u))
        for (roll_pad = -1, k = 0; k < 3u; k++)
            if ((rolls >> k) & 1u)
                roll_pad = (int32_t)k;
    if (rolls) {
        roll_len = ROLL_STEPS[p_ps.roll_div[roll_pad] % BRK_ROLL_DIVS] * sl;
        if (roll_slice < 0 && !roll_arm) {
            if (p_playing)
                roll_arm = 1u;           /* on the grid: from the next step */
            else if (c->active) {        /* free play: from the slice's start, now */
                roll_begin(b);
                roll_left = 0.0f;
            }
        }
    } else {
        roll_slice = -1;
        roll_arm = 0u;
    }
    if (on & 1u << PAD_REVERSE && c->active) {   /* reverse flips the voice playing now */
        c->dir = -1.0f;
        c->lo = (float)b->slice[c->slice];
    }
    if (off & 1u << PAD_REVERSE && c->active) {
        c->dir = 1.0f;
        c->hi = (float)b->len;
    }
    if (on & 1u << PAD_HALF) {           /* HALF SPEED: HALF, or DOUBLE on the grid from the next step (stopped: SPEED's
                                          * speed alone) */
        hlf_dbl = (uint8_t)(p_hmode != 0);
        dbl_arm = (uint8_t)(hlf_dbl && p_playing);
    }
    if (off & 1u << PAD_HALF)
        dbl_arm = dbl_on = 0u, dbl_n = 0u;
    if (off & 1u << PAD_GLITCH)          /* GLITCH let go: the loop's from the next step (it counted on) */
        glt_on = 0u;
    if (on & 1u << PAD_TAPESTOP && p_ps.stop_mode == STOP_SCRATCH) {   /* SCRATCH: the hand on the record */
        if (!c->active && b->nslices) {  /* (nothing sounding: the record where the break last was) */
            voice_start(b, last_slice >= 0 && (uint32_t)last_slice < b->nslices ? last_slice : 0, 0, -1.0f, 1.0f);
            c = &v[cur];
        }
        c->lo = 0.0f;
        c->hi = (float)b->len;
        c->dir = 1.0f;
        c->loop = 0;
        c->wrap = 1u;
        c->gate_left = -1.0f;
        scr_on = 1u;
        scr_init = 1u;
        scr_jog0 = p_jog;
        scr_t1 = scr_x = scr_pos = 0.0f;
        tape = 1.0f;
    }
    if (off & 1u << PAD_TAPESTOP && scr_on) {   /* let go: it spins back up; stopped, it fades away */
        scr_on = 2u;
        if (!p_playing && c->active) {
            c->amp_to = 0.0f;
            c->amp_step = c->amp / FADE_OUT + 1e-6f;
        }
    }
}

static inline float grain_at(const brk_break_t *b, float p)   /* (round the break: a loop's grains run on) */
{
    float n = (float)b->len;
    if (p >= n)
        p -= n;
    else if (p < 0.0f)
        p += n;
    return hermite(b, p);
}

/* one sample of a voice: inc its speed, pf the pitch to read it at (1: as it runs). KEEP LENGTH with a pitch: two
 * grains half a cycle apart, each a triangle (the two sum to one), each reading pf times as fast from where the voice
 * was when it began; a grain begins again at the foot of its triangle, so nothing clicks */
static void voice_tick(const brk_break_t *b, voice_t *o, float inc, float pf, float *acc, float *ea, float *va)
{
    float x;
    if (!o->active)
        return;
    if (pf > 0.9999f && pf < 1.0001f)
        x = hermite(b, o->pos);
    else {
        float g = p_grain, half = 0.5f * g, ph0 = o->g_age / g, ph1 = ph0 + 0.5f, step = inc * pf * o->dir;
        float w0, w1, age;
        if (ph1 >= 1.0f)
            ph1 -= 1.0f;
        w0 = 1.0f - (ph0 > 0.5f ? 2.0f * ph0 - 1.0f : 1.0f - 2.0f * ph0);
        w1 = 1.0f - (ph1 > 0.5f ? 2.0f * ph1 - 1.0f : 1.0f - 2.0f * ph1);
        x = grain_at(b, o->g_pos[0]) * w0 + grain_at(b, o->g_pos[1]) * w1;
        o->g_pos[0] += step;
        o->g_pos[1] += step;
        age = o->g_age + 1.0f;
        if (o->g_age < half && age >= half)
            o->g_pos[1] = o->pos;        /* grain 1 at its foot: again from the voice */
        if (age >= g) {
            age -= g;
            o->g_pos[0] = o->pos;        /* grain 0 at its foot */
        }
        o->g_age = age;
    }
    x = voice_fx_run(o, x) * o->amp;     /* the slice's own effect and level, then the voice's fade */
    *acc += x;
    *ea += x * o->echo;
    *va += x * o->verb;
    o->pos += inc * o->dir;
    if (o->gate_left >= 0.0f) {          /* gated: once it has played its share, it fades */
        o->gate_left -= inc;
        if (o->gate_left < 0.0f && o->amp_to > 0.0f) {
            o->amp_to = 0.0f;
            o->amp_step = o->amp / GATE_FADE;
            if (o->amp_step <= 0.0f)
                o->amp_step = 1.0f / GATE_FADE;
        }
    }
    if (o->dir > 0.0f ? o->pos >= o->hi : o->pos < o->lo) {
        if (o->wrap && !o->loop && o->dir > 0.0f && o->hi >= (float)b->len)
            o->pos -= (float)b->len;     /* a loop player: round again */
        else if (o->loop && o->hi > o->lo + 1.0f)
            o->pos += (o->dir > 0.0f ? -1.0f : 1.0f) * (o->hi - o->lo);
        else {
            o->pos = o->dir > 0.0f ? o->hi - 1.0f : o->lo;
            if (o->amp_to > 0.0f) {      /* the end: a short fade instead of a click */
                o->amp_to = 0.0f;
                o->amp_step = o->amp / FADE_IN;
            }
        }
    }
    if (o->amp < o->amp_to) {
        o->amp += o->amp_step;
        if (o->amp > o->amp_to)
            o->amp = o->amp_to;
    } else if (o->amp > o->amp_to) {
        o->amp -= o->amp_step;
        if (o->amp <= 0.0f) {
            o->amp = 0.0f;
            o->active = 0;
        }
    }
}

static const brk_break_t *swap_now(void);

/* sample j of a source: the two blocks in hand moved on, or (a jump) decoded again from the mark before j (a shot,
 * without marks: from its start) */
static int16_t ly_at(ly_dec_t *v, const uint8_t *d, uint32_t len, uint32_t j, const adpcm_state_t *ck)
{
    uint32_t k, a;
    if (j - v->b0 < 2u * OVB && v->b0 != LY_NONE)
        return v->buf[j - v->b0];
    if (j >= len)
        return 0;
    if (v->b0 != LY_NONE && j - v->b0 < 3u * OVB) {   /* the next block: one decoded */
        for (k = 0; k < OVB; k++)
            v->buf[k] = v->buf[OVB + k];
        v->b0 += OVB;
        a = v->b0 + OVB;
    } else {                             /* a jump: from the mark (or the start), to j's block */
        a = j & ~(OVB - 1u);
        k = ck ? a / OV_CK : 0u;
        if (ck)
            v->st = ck[k];
        else
            v->st.pred = 0, v->st.index = 0;
        for (k *= OV_CK; ck && k < a; k += OVB) {
            int16_t tmp[OVB];
            adpcm_decode(&v->st, d + k / 2u, tmp, OVB);
        }
        if (!ck && a) {                  /* (a shot: decoded on from its start) */
            int16_t tmp[OVB];
            for (k = 0; k < a; k += OVB)
                adpcm_decode(&v->st, d + k / 2u, tmp, OVB);
        }
        v->b0 = a;
        for (k = 0; k < OVB; k++)
            v->buf[k] = 0;
        if (a < len)
            adpcm_decode(&v->st, d + a / 2u, v->buf, len - a < OVB ? len - a : OVB);
        a += OVB;
    }
    for (k = 0; k < OVB; k++)
        v->buf[OVB + k] = 0;
    if (a < len)
        adpcm_decode(&v->st, d + a / 2u, v->buf + OVB, len - a < OVB ? len - a : OVB);
    return v->buf[j - v->b0];
}

/* main loop: loop i's source (its marks made by walking it once) */
BRK_COLD void brk_ly_loop(uint32_t i, const uint8_t *adpcm, uint32_t len, uint32_t bars)
{
    adpcm_state_t st = {0, 0, 0};
    int16_t tmp[OVB];
    uint32_t at, ck0 = 0u, k;
    if (i >= BRK_LY_LOOPS)
        return;
    ly_src[i].d = 0;                     /* (the render lets go first) */
    p_ly_gen++;
    for (k = 0; k < BRK_LY_LOOPS; k++)   /* its marks after the other loops' */
        if (k != i && ly_src[k].d)
            ck0 = ck0 > ly_src[k].ck0 + (ly_src[k].len + OV_CK - 1u) / OV_CK ? ck0
                  : ly_src[k].ck0 + (ly_src[k].len + OV_CK - 1u) / OV_CK;
    if (!adpcm || len < OVB || !bars || ck0 + (len + OV_CK - 1u) / OV_CK > LY_NCK)
        return;
    for (at = 0; at < len; at += OVB) {
        if (!(at % OV_CK))
            ly_ck[ck0 + at / OV_CK] = st;
        adpcm_decode(&st, adpcm + at / 2u, tmp, len - at < OVB ? len - at : OVB);
    }
    ly_src[i].len = len;
    ly_src[i].bars = bars;
    ly_src[i].ck0 = ck0;
    ly_src[i].d = adpcm;
    p_ly_gen++;
}
BRK_COLD void brk_ly_loop_cfg(uint32_t i, uint32_t cfg) { if (i < BRK_LY_LOOPS) p_lcfg[i] = cfg; }
void brk_ly_want(uint32_t i, int on, uint32_t q)
{
    if (i < BRK_LY_LOOPS)
        p_lwant[i] = ((p_lwant[i] >> 8) + 1u) << 8 | (q & 3u) << 1 | (on != 0);
}
void brk_ly_restart(uint32_t i)
{
    if (i < BRK_LY_LOOPS)
        p_lrestart[i]++;
}
BRK_COLD void brk_ly_shot(uint32_t i, const uint8_t *adpcm, uint32_t len, uint32_t rate, uint32_t bpm_x100)
{
    if (i >= BRK_LY_SHOTS)
        return;
    sh_src[i].d = 0;
    sh_src[i].len = len;
    sh_src[i].rate = rate >= 4000u && rate <= 48000u ? rate : 22050u;
    sh_src[i].bpm_x100 = bpm_x100;
    if (adpcm && len >= 2u)
        sh_src[i].d = adpcm;
}
BRK_COLD void brk_ly_shot_cfg(uint32_t i, uint32_t cfg) { if (i < BRK_LY_SHOTS) p_scfg[i] = cfg; }
BRK_COLD void brk_ly_shot_instrument(uint32_t i, int chromatic, uint8_t root, uint8_t attack, uint8_t decay, uint8_t sustain, uint8_t release)
{
    if (i >= BRK_LY_SHOTS) return;
    p_sinst[i].chromatic = chromatic ? 1u : 0u; p_sinst[i].root = root & 127u;
    p_sinst[i].attack = attack & 127u; p_sinst[i].decay = decay & 127u;
    p_sinst[i].sustain = sustain & 127u; p_sinst[i].release = release & 127u;
}
void brk_ly_note(uint32_t i, uint8_t note, int down)
{
    if (i >= BRK_LY_SHOTS || sq_w - sq_r >= SQ_LEN) return;
    sq[sq_w % SQ_LEN] = (uint16_t)(i | (down ? 16u : 0u) | ((uint16_t)(note & 127u) << 5));
    sq_w++;
}
void brk_ly_hit(uint32_t i, int down)
{
    if (i >= BRK_LY_SHOTS || sq_w - sq_r >= SQ_LEN)
        return;
    sq[sq_w % SQ_LEN] = (uint16_t)(i | (down ? 16u : 0u) | ((uint16_t)(p_sinst[i].root & 127u) << 5));
    sq_w++;
}
BRK_COLD void brk_ly_voices(uint32_t loops, uint32_t shots)
{
    loops = loops < 1u ? 1u : loops > BRK_LY_LV ? BRK_LY_LV : loops;
    shots = shots < 1u ? 1u : shots > BRK_LY_SV ? BRK_LY_SV : shots;
    p_ly_nv = loops | shots << 4;
}
BRK_COLD void brk_ly_gain(float loops, float shots) { p_ly_lg = loops; p_ly_sg = shots; }
BRK_COLD void brk_ly_stop(void) { p_ly_stop = 1u; }
BRK_COLD void brk_ly_clear(void)
{
    uint32_t i;
    for (i = 0; i < BRK_LY_LOOPS; i++)
        ly_src[i].d = 0;
    for (i = 0; i < BRK_LY_SHOTS; i++)
        sh_src[i].d = 0;
    p_ly_gen++;
}
void brk_ly_status(brk_ly_status_t *s) { *s = ly_st; }

/* the overlay of 1.7 (PRD_PACKS 7): loop 0, all of it on its bars, on whenever PLAY plays */
BRK_COLD void brk_overlay(const uint8_t *adpcm, uint32_t len, uint32_t bars)
{
    brk_ly_loop_cfg(0u, BRK_LY_LCFG(100u, 0, 0u, 16u, LYQ_NOW, 1u));
    brk_ly_loop(0u, adpcm, len, bars);
    brk_ly_want(0u, 1, LYQ_NOW);
}
void brk_overlay_on(int on) { p_ov_on = on != 0; }
void brk_overlay_out(float *o) { ov_out = o; }
void brk_shots_out(float *o) { sh_out = o; }

/* a loop's window: its first bar and its bars (cfg), inside the loop */
static uint32_t ly_win(uint32_t i, uint32_t *wl)
{
    uint32_t c = p_lcfg[i], bars = ly_src[i].bars, ws = c >> 14 & 15u, w = (c >> 18 & 15u) + 1u;
    if (ws >= bars)
        ws = 0u;
    if (w > bars - ws)
        w = bars - ws;
    *wl = w;
    return ws;
}
/* loop i's place at the bar line beginning now: its window's bar for the transport's bar */
static void ly_bar(uint32_t i, uint32_t bar_n)
{
    uint32_t wl, ws = ly_win(i, &wl);
    if (ly_src[i].d)
        ly_l[i].pos = (float)(ws + bar_n % wl) * (float)ly_src[i].len / (float)ly_src[i].bars;
}
static ly_shot_t *ly_start_shot(uint32_t s, uint32_t note)
{
    uint32_t c = p_scfg[s], nv = p_ly_nv >> 4, v, best = 0u, ch = c >> 20 & 7u;
    ly_shot_t *o;
    float sec;
    if (!sh_src[s].d)
        return 0;
    best = nv < BRK_LY_SV ? nv : BRK_LY_SV;
    for (v = 0; v < nv && v < BRK_LY_SV; v++) {   /* a transition fill owns its voice until its last sample */
        ly_shot_t *x = &ly_s[v];
        if (cut_shot_active >= 0 && x->shot == cut_shot_active)
            continue;
        if (x->shot >= 0 && ((x->shot == (int8_t)s && (!p_sinst[s].chromatic || x->note == (uint8_t)note)) ||
            (ch && (p_scfg[x->shot] >> 20 & 7u) == ch)))
            x->rel = 1u;
    }
    for (v = 0; v < nv && v < BRK_LY_SV; v++) {   /* a free voice, else the oldest non-transition voice */
        if (cut_shot_active >= 0 && ly_s[v].shot == cut_shot_active)
            continue;
        if (ly_s[v].shot < 0) {
            best = v;
            break;
        }
        if (best >= BRK_LY_SV || (int32_t)(ly_s[v].age - ly_s[best].age) < 0)
            best = v;
    }
    if (best >= BRK_LY_SV)
        return 0;                         /* the fill is the only allowed shot voice */
    o = &ly_s[best];
    ly_st.starts++;
    o->shot = (int8_t)s;
    o->pos = 0.0f;
    o->amp = 0.0f;
    o->chromatic = p_sinst[s].chromatic ? 1u : 0u;
    o->root = p_sinst[s].root & 127u;
    o->note = (uint8_t)(note & 127u);
    o->sustain = p_sinst[s].sustain & 127u;
    o->env_stage = o->chromatic ? 1u : 0u;
    o->env = o->chromatic ? 0.0f : 1.0f;
    o->env_a = 1.0f / (float)((uint32_t)(1u + p_sinst[s].attack * p_sinst[s].attack * 2000u / 16129u) * BRK_SR / 1000u);
    o->env_d = (1.0f - (float)o->sustain / 127.0f) / (float)((uint32_t)(1u + p_sinst[s].decay * p_sinst[s].decay * 2000u / 16129u) * BRK_SR / 1000u);
    o->env_r = 1.0f / (float)((uint32_t)(5u + p_sinst[s].release * p_sinst[s].release * 3000u / 16129u) * BRK_SR / 1000u);
    o->held = 1u;
    o->rel = 0u;
    o->cut = (uint8_t)(c >> 25 & 1u);
    o->age = n_renders;
    o->dec.b0 = LY_NONE;
    sec = (c >> 13 & 31u) ? 0.03f * brk_exp2f_c((float)(31u - (c >> 13 & 31u)) * 0.25f) : 0.0f;
    o->dk = sec > 0.0f ? brk_exp2f_c(-1.4427f / (sec * (float)BRK_SR)) : 1.0f;
    o->inc = (float)sh_src[s].rate / (float)BRK_SR * brk_exp2f_c((float)((int32_t)(c >> 7 & 63u) - 24 + (o->chromatic ? (int32_t)o->note - (int32_t)o->root : 0)) * (1.0f / 12.0f));
    if (sh_src[s].bpm_x100 >= 4000u)     /* a tempo: it follows the tempo (a fill) */
        o->inc *= p_tempo * 100.0f / (float)sh_src[s].bpm_x100;
    return o;
}
/* the keys of the shots, and the voices for the loops: at each render's start */
static void ly_block(int playing)
{
    uint32_t i, v, nlv = p_ly_nv & 15u, nsv = p_ly_nv >> 4;
    if (p_ly_stop) {                      /* flash write requested: stop new triggers, then let the render fade */
        p_ly_stop = 0u;
        sq_r = sq_w;
        for (i = 0; i < BRK_LY_LOOPS; i++) {
            ly_l[i].on = ly_l[i].pon = ly_l[i].pend = 0u;
        }
        for (v = 0; v < BRK_LY_SV; v++) {
            sh_pend[v].shot = -1;
            if (ly_s[v].shot >= 0) {
                ly_s[v].held = 0u;
                ly_s[v].rel = 1u;
            }
        }
    }
    if (p_ly_gen != ly_gen_seen) {       /* new sources: every voice from its mark again */
        ly_gen_seen = p_ly_gen;
        for (v = 0; v < BRK_LY_LV; v++)
            ly_ld[v].b0 = LY_NONE;
        for (i = 0; i < BRK_LY_LOOPS; i++)
            ly_bar(i, steps_total ? (steps_total - 1u) >> 4 : 0u);
        for (v = 0; v < BRK_LY_SV; v++)
            if (ly_s[v].shot >= 0 && (!sh_src[ly_s[v].shot].d || ly_s[v].shot == cut_shot_active)) {
                if (ly_s[v].shot == cut_shot_active)
                    cut_done = 1u;        /* a pack/source refresh completes the handoff instead of stranding it */
                ly_s[v].shot = -1;
            }
    }
    for (i = 0; i < BRK_LY_LOOPS; i++) { /* the main loop's wants: at once, or at their point (stopped: at once) */
        uint32_t w = p_lwant[i];
        if (w >> 8 != lwant_seen[i]) {
            uint32_t j, q;
            lwant_seen[i] = w >> 8;
            ly_l[i].pon = (uint8_t)(w & 1u);
            ly_l[i].pq = (uint8_t)(w >> 1 & 3u);
            ly_l[i].pend = 1u;
            if (ly_l[i].pon) {
                uint32_t group = p_lcfg[i] >> 26 & 3u;
                for (j = 0; j < BRK_LY_LOOPS; j++) {
                    if (j == i || (p_lcfg[j] >> 26 & 3u) != group ||
                        (!ly_l[j].on && !(ly_l[j].pend && ly_l[j].pon)))
                        continue;
                    q = ly_l[i].pq;
                    if (!playing || !q)
                        ly_l[j].on = ly_l[j].pon = ly_l[j].pend = 0u;
                    else {
                        ly_l[j].pon = 0u;
                        ly_l[j].pq = (uint8_t)q;
                        ly_l[j].pend = 1u;
                    }
                }
            }
            if (!playing || !ly_l[i].pq || ly_l[i].pon == ly_l[i].on) {
                ly_l[i].pend = 0u;
                if (ly_l[i].pon && !ly_l[i].on)
                    ly_l[i].age = n_renders;
                ly_l[i].on = ly_l[i].pon;
            }
        }
        if (p_lrestart[i] != lrestart_seen[i]) {
            lrestart_seen[i] = p_lrestart[i];
            ly_l[i].pon = 1u;
            ly_l[i].pq = LYQ_BAR;
            ly_l[i].pend = (uint8_t)playing;
            ly_l[i].restart = 1u;
            if (!playing) {
                ly_l[i].on = 1u;
                ly_l[i].restart = 0u;
                ly_bar(i, 0u);
            }
        }
    }
    for (v = 0; v < BRK_LY_LV; v++)      /* a voice quiet whose loop is off (or beyond the voices allowed): free */
        if (ly_lv_loop[v] >= 0) {
            ly_loop_t *l = &ly_l[ly_lv_loop[v]];
            if ((!l->on || !ly_src[ly_lv_loop[v]].d || v >= nlv) && l->amp <= 0.0f) {
                l->vox = -1;
                ly_lv_loop[v] = -1;
            } else if (v >= nlv)
                l->on = 0u;
        }
    for (i = 0; i < BRK_LY_LOOPS; i++) { /* a loop on without a voice: a free one, else the oldest gives its up */
        ly_loop_t *l = &ly_l[i];
        int32_t old = -1;
        if (!l->on || l->vox >= 0 || !ly_src[i].d)
            continue;
        for (v = 0; v < nlv; v++)
            if (ly_lv_loop[v] < 0)
                break;
        if (v < nlv) {
            ly_lv_loop[v] = (int8_t)i;
            l->vox = (int8_t)v;
            l->amp = 0.0f;
            ly_ld[v].b0 = LY_NONE;
            continue;
        }
        for (v = 0; v < nlv; v++)
            if (ly_l[ly_lv_loop[v]].on &&
                (old < 0 || (int32_t)(ly_l[ly_lv_loop[v]].age - ly_l[ly_lv_loop[old]].age) < 0))
                old = (int32_t)v;
        if (old >= 0 && (int32_t)(ly_l[ly_lv_loop[old]].age - l->age) < 0)
            ly_l[ly_lv_loop[old]].on = 0u;   /* (it fades, then its voice is this one's) */
    }
    while (sq_r != sq_w) {               /* the shots' keys */
        uint32_t e = sq[sq_r % SQ_LEN], s = e & 15u, note = e >> 5 & 127u, q = p_scfg[s] >> 23 & 3u, md = p_scfg[s] >> 18 & 3u;
        sq_r++;
        if (e & 16u) {
            if (!playing || q == SHQ_NOW)
                ly_start_shot(s, note);
            else {
                for (v = 0; v < BRK_LY_SV; v++)
                    if (sh_pend[v].shot < 0 || (sh_pend[v].shot == (int8_t)s && sh_pend[v].note == (uint8_t)note))
                        break;
                if (v < BRK_LY_SV) {
                    sh_pend[v].shot = (int8_t)s;
                    sh_pend[v].q = (uint8_t)q;
                    sh_pend[v].note = (uint8_t)note;
                }
            }
        } else {
            for (v = 0; v < BRK_LY_SV; v++) {
                if (ly_s[v].shot == (int8_t)s && (!ly_s[v].chromatic || ly_s[v].note == (uint8_t)note))
                    ly_s[v].held = 0u;
                if (sh_pend[v].shot == (int8_t)s && sh_pend[v].note == (uint8_t)note && (md != SHM_ONE || p_sinst[s].chromatic))
                    sh_pend[v].shot = -1;   /* (let go before its point: never heard) */
            }
        }
    }
    for (v = nsv; v < BRK_LY_SV; v++)    /* the voices beyond those allowed: quiet */
        if (ly_s[v].shot >= 0)
            ly_s[v].rel = 1u;
}
/* a step begins (playing): the loops' and shots' points, the loops on their bars */
static void ly_step(uint32_t st)
{
    uint32_t i, wl, e = step >= 0 && step < (int32_t)BRK_MAX_STEPS ? pat[step].rsv[0] : 0u;
    for (i = 0; i < BRK_LY_SV; i++)      /* the pattern's last hit (GATE, LOOP): a step long */
        if (ly_s[i].held == 2u)
            ly_s[i].held = 0u;
    if (e > BRK_EV_SHOT0 + BRK_LY_SHOTS && e <= BRK_EV_OFF0 + BRK_LY_LOOPS) {   /* a loop on (its group's others
                                          * off) or off, here: the step is its point */
        uint32_t j = (e - BRK_EV_SHOT0 - BRK_LY_SHOTS - 1u) % BRK_LY_LOOPS, on = e <= BRK_EV_ON0 + BRK_LY_LOOPS,
                 g = p_lcfg[j] >> 26 & 3u;
        if (on)
            for (i = 0; i < BRK_LY_LOOPS; i++)
                if (i != j && (p_lcfg[i] >> 26 & 3u) == g)
                    ly_l[i].on = ly_l[i].pon = ly_l[i].pend = 0u;
        if (on && !ly_l[j].on)
            ly_l[j].age = n_renders;
        ly_l[j].on = ly_l[j].pon = (uint8_t)on;
        ly_l[j].pend = 0u;
    }
    for (i = 0; i < BRK_LY_LOOPS; i++) {
        ly_loop_t *l = &ly_l[i];
        if (l->pend) {
            uint32_t q = l->pq;
            ly_win(i, &wl);
            if ((q == LYQ_BEAT && !(st & 3u)) || (q == LYQ_BAR && !(st & 15u)) ||
                (q == LYQ_LOOP && !(st % (16u * (ly_src[i].d ? wl : 1u))))) {
                l->pend = 0u;
                if (l->pon && !l->on)
                    l->age = n_renders;
                l->on = l->pon;
            }
        }
        if (!(st & 15u)) {
            if (l->on && l->restart) {
                ly_bar(i, 0u);
                l->restart = 0u;
            } else
                ly_bar(i, st >> 4);
        }
    }
    for (i = 0; i < BRK_LY_SV; i++)
        if (sh_pend[i].shot >= 0 && (sh_pend[i].q == SHQ_16 || !(st & 3u))) {
            ly_start_shot((uint32_t)sh_pend[i].shot, sh_pend[i].note);
            sh_pend[i].shot = -1;
        }
    if (e > BRK_EV_SHOT0 && e <= BRK_EV_SHOT0 + BRK_LY_SHOTS) {   /* the pattern's shot: at once (the step is its
                                          * point), let go at the next step */
        ly_shot_t *o = ly_start_shot(e - BRK_EV_SHOT0 - 1u, p_sinst[e - BRK_EV_SHOT0 - 1u].root);
        if (o)
            o->held = 2u;
    }
}
/* one sample of the layer (and the break's cut), the transport's speed sp (HALF and the tape) */
static float ly_sample(int playing, float sl, float half, float tape)
{
    float y = 0.0f, ys = 0.0f, cut = 1.0f;
    uint32_t i, v, nsv = p_ly_nv >> 4;
    for (i = 0; i < BRK_LY_LOOPS; i++) {
        ly_loop_t *l = &ly_l[i];
        const uint8_t *d = ly_src[i].d;
        uint32_t c = p_lcfg[i];
        if (!d)
            continue;
        if (l->vox >= 0) {
            float want = l->on && playing && p_ov_on ? (float)(c & 127u) * 0.01f : 0.0f, x;
            int32_t f = (int32_t)(c >> 7 & 127u) - 50;
            uint32_t len = ly_src[i].len, ip;
            l->amp += l->amp < want ? LY_FADE : l->amp > want ? -LY_FADE : 0.0f;
            if (l->amp < 0.0f || (want <= 0.0f && l->amp < LY_FADE))
                l->amp = l->amp < 0.0f || want <= 0.0f ? 0.0f : l->amp;
            if (l->amp > 0.0f) {
                ly_dec_t *dv = &ly_ld[l->vox];
                const adpcm_state_t *ck = ly_ck + ly_src[i].ck0;
                float fr;
                if (l->pos >= (float)len || l->pos < 0.0f)
                    l->pos = 0.0f;
                ip = (uint32_t)l->pos;
                fr = l->pos - (float)ip;
                x = (float)ly_at(dv, d, len, ip, ck);
                if (ip + 1u < len)
                    x += ((float)ly_at(dv, d, len, ip + 1u, ck) - x) * fr;
                if (f) {                 /* its filter: one pole, low-pass 16 kHz .. 90 Hz, high-pass 30 Hz .. 5 kHz */
                    float a = (f < 0 ? 16000.0f : 30.0f) * brk_exp2f((float)f * 0.15f) * 1.4247e-4f;
                    l->lp += (x - l->lp) * (a < 1.0f ? a : 1.0f);
                    x = f < 0 ? l->lp : x - l->lp;
                }
                y += x * l->amp;
            }
        }
        if (playing)                     /* on the bars, with the tempo, HALF and the tape */
            l->pos += (float)ly_src[i].len / ((float)ly_src[i].bars * 16.0f * sl) * half * tape;
    }
    for (v = 0; v < BRK_LY_SV; v++) {
        ly_shot_t *o = &ly_s[v];
        if (v >= nsv && o->shot != cut_shot_active)
            continue;                /* keep a transition fill alive if the user lowers the shot voice count */
        uint32_t c, len, ip, md;
        const uint8_t *d;
        float x, fr;
        if (o->shot < 0)
            continue;
        c = p_scfg[o->shot];
        d = sh_src[o->shot].d;
        len = sh_src[o->shot].len;
        md = c >> 18 & 3u;
        if (!d) {
            if (cut_shot_active == o->shot)
                cut_done = 1u;            /* pack removal cannot strand a muted break transition */
            o->shot = -1;
            continue;
        }
        if (o->shot == cut_shot_active)
            o->rel = 0u;                  /* a queued break handoff must not be stranded by STOP / choke */
        if (o->chromatic) {
            if ((o->rel || !o->held) && o->env_stage != 3u) {
                uint32_t rs = (uint32_t)(5u + p_sinst[(uint32_t)o->shot].release * p_sinst[(uint32_t)o->shot].release * 3000u / 16129u) * BRK_SR / 1000u;
                o->env_stage = 3u; o->env_r = o->env / (float)(rs ? rs : 1u);
            }
            if (o->env_stage == 1u) { o->env += o->env_a; if (o->env >= 1.0f) { o->env = 1.0f; o->env_stage = 2u; } }
            else if (o->env_stage == 2u) { o->env -= o->env_d; if (o->env <= (float)o->sustain / 127.0f) { o->env = (float)o->sustain / 127.0f; o->env_stage = 0u; } }
            else if (o->env_stage == 3u) { o->env -= o->env_r; if (o->env <= 0.0f) { o->env = 0.0f; if (cut_shot_active == o->shot) cut_done = 1u; o->shot = -1; continue; } }
            if (o->amp < 1.0f) o->amp = o->amp + 0.05f > 1.0f ? 1.0f : o->amp + 0.05f;
        } else if (o->rel || (!o->held && md != SHM_ONE)) {
            o->amp -= LY_FADE;
            if (o->amp <= 0.0f) {
                if (cut_shot_active == o->shot)
                    cut_done = 1u;
                o->shot = -1;
                continue;
            }
        } else if (o->amp < 1.0f)
            o->amp = o->amp + 0.05f > 1.0f ? 1.0f : o->amp + 0.05f;
        if (o->cut && !o->rel && (o->held || md == SHM_ONE))
            cut = 0.0f;
        ip = (uint32_t)o->pos;
        fr = o->pos - (float)ip;
        x = (float)ly_at(&o->dec, d, len, ip, 0);
        if (ip + 1u < len)
            x += ((float)ly_at(&o->dec, d, len, ip + 1u, 0) - x) * fr;
        ys += x * o->amp * o->env * (float)(c & 127u) * 0.01f;
        if (!o->chromatic) o->env *= o->dk;
        o->pos += o->inc * tape * (sh_src[o->shot].bpm_x100 >= 4000u ? half : 1.0f);
        if (o->pos >= (float)len) {
            if (md == SHM_LOOP && (o->held || (o->chromatic && o->env_stage == 3u)) && !o->rel) {
                o->pos -= (float)len;
                o->dec.b0 = LY_NONE;
                if (!o->chromatic) o->env = 1.0f;
                else if (o->env_stage == 0u) o->env = (float)o->sustain / 127.0f;
            } else {
                if (cut_shot_active == o->shot)
                    cut_done = 1u;
                o->shot = -1;
            }
        }
    }
    ly_cut += cut > ly_cut ? LY_FADE : cut < ly_cut ? -LY_FADE : 0.0f;
    if (ly_cut < 0.0f)
        ly_cut = 0.0f;
    if (ly_cut > 1.0f)
        ly_cut = 1.0f;
    ly_lgain += (p_ly_lg - ly_lgain) * 0.002f;
    ly_sgain += (p_ly_sg - ly_sgain) * 0.002f;
    ly_ys = ys * ly_sgain;               /* (the shots alone, for brk_shots_out) */
    return y * ly_lgain + ly_ys;
}
static void ly_status(void)
{
    uint32_t i, wl, v;
    ly_st.on = ly_st.pend = ly_st.busy = 0u;
    for (i = 0; i < BRK_LY_LOOPS; i++) {
        uint32_t ws = ly_win(i, &wl);
        float a = ly_src[i].d ? (float)ly_src[i].len / (float)ly_src[i].bars : 1.0f;
        ly_st.on |= (uint8_t)((ly_l[i].on && ly_src[i].d) << i);
        ly_st.pend |= (uint8_t)(ly_l[i].pend << i);
        if (ly_l[i].amp > 0.0001f)
            ly_st.busy = 1u;
        ly_st.ph[i] = (uint8_t)brk_clampf((ly_l[i].pos / a - (float)ws) / (float)wl * 256.0f, 0.0f, 255.0f);
    }
    ly_st.shots = 0u;
    for (v = 0; v < BRK_LY_SV; v++)
        if (ly_s[v].shot >= 0) {
            ly_st.shots |= (uint16_t)(1u << ly_s[v].shot);
            ly_st.busy = 1u;
        }
    ly_st.cut = ly_cut < 0.5f;
}

/* SCRATCH, a sample: the record where the hand has it (norm: the record's own speed, the break's samples a sample) */
static void scr_tick(const brk_break_t *b, float norm, float sl, float *acc, float *ea, float *va)
{
    const float A = 1.0f / (0.008f * (float)BRK_SR), STOP = 1.0f - 1.0f / (0.025f * (float)BRK_SR);
    int held = (int)((pads_now >> PAD_TAPESTOP) & 1u);
    float T = (float)(p_jog - scr_jog0) * norm * sl * 0.5f;   /* a detent: half a 16th of the record */
    float dxf, dx, a = 0.0f, e = 0.0f, w = 0.0f, sp, gt, n = (float)b->len;
    uint32_t k;
    if (scr_init) {                      /* the record's own spin when the hand came down */
        scr_init = 0u;
        scr_vd = norm * tape;
        scr_gain = 1.0f;
    }
    scr_t1 += (T - scr_t1) * A;
    dxf = (scr_t1 - scr_x) * A;
    scr_x += dxf;
    if (held && scr_on == 1u)
        scr_vd *= STOP;                  /* the hand stops the record */
    else {                               /* let go: back to its speed in the SPIN UP setting's time */
        float k2 = 3.0f / (brk_clampf(p_ps.spin_steps, 0.25f, 8.0f) * sl);
        scr_vd += (norm - scr_vd) * (k2 > 1.0f ? 1.0f : k2);
    }
    dx = dxf + scr_vd;
    for (k = 0; k < 2u; k++) {
        voice_t *o = &v[k];
        voice_tick(b, o, dx, 1.0f, &a, &e, &w);
        while (o->pos < 0.0f)            /* round the break, either way */
            o->pos += n;
        while (o->pos >= n)
            o->pos -= n;
    }
    sp = brk_absf(dx) / (norm > 1e-6f ? norm : 1e-6f);
    gt = (sp - 0.04f) * 4.5f;            /* quiet as it crawls, silent nearly stopped; the fader */
    gt = held && p_cut ? 0.0f : gt < 0.0f ? 0.0f : gt > 1.0f ? 1.0f : gt;
    scr_gain += (gt - scr_gain) * 0.02f;
    *acc += a * scr_gain;
    *ea += e * scr_gain;
    *va += w * scr_gain;
    scr_pos += dx;
    scr_speed = dx / (norm > 1e-6f ? norm : 1e-6f);
    if (!held && brk_absf(T - scr_x) < 1.0f && brk_absf(scr_vd - norm) < 0.002f * norm)
        scr_on = 0u;                     /* back at speed: the sequencer has it again (it counted on) */
}

/* where in b the voices read now and until the next bar line or so: from the lowest sample a voice reads (its window's
 * start, if it loops or plays backwards) to the highest (its window's end then; a voice running forwards, a 16th of
 * the break's two bars ahead of it); [len, len) when none is. What a break change mustn't write over while b plays */
static void read_span_of(const voice_t *o, float ahead, float *lo, float *hi)
{
    float x = o->pos, y;
    if (!o->active)
        return;
    if ((o->loop || o->dir < 0.0f) && o->lo < x)
        x = o->lo;                       /* (it turns back to its window's start) */
    if (p_keep) {                        /* KEEP LENGTH's grains (pitched) lag the voice by a grain at most; left
                                          * further behind they're idle (no pitch: the voice reads at pos) */
        if (o->g_pos[0] < x && o->g_pos[0] > o->pos - 2.0f * p_grain)
            x = o->g_pos[0];
        if (o->g_pos[1] < x && o->g_pos[1] > o->pos - 2.0f * p_grain)
            x = o->g_pos[1];
    }
    y = o->loop || o->dir < 0.0f ? o->hi : o->pos + ahead + 2.0f * p_grain;
    if (x < *lo)
        *lo = x;
    if (y > *hi)
        *hi = y;
}
static void read_span(const brk_break_t *b, uint32_t *lo, uint32_t *hi)
{
    float l, h, ahead;
    *lo = *hi = b ? b->len : 0u;
    if (!b || !b->len)
        return;
    l = (float)b->len;
    h = 0.0f;
    ahead = (float)b->len / 16.0f;       /* (two of its 16ths: the rest of this one at any tempo, and some) */
    read_span_of(&v[0], ahead, &l, &h);
    read_span_of(&v[1], ahead, &l, &h);
    read_span_of(&lv[0], ahead, &l, &h);
    read_span_of(&lv[1], ahead, &l, &h);
    if (h <= 0.0f)
        return;                          /* (none) */
    l -= 4.0f;                           /* (Hermite's reach) */
    h += 4.0f;
    *lo = l > 0.0f ? (uint32_t)l : 0u;
    *hi = h < (float)b->len ? (uint32_t)h : b->len;
}

void brk_render(float *out, uint32_t n)
{
    const brk_break_t *b;
    uint32_t i, pads = p_pads, chg_at = n;
    float sl = step_len(), inc, pf, half, ratio, sw = brk_clampf(p_swing, 0.5f, 0.75f);
    int playing = p_playing, keep = p_keep;
    n_renders++;
    for (i = 0; i < 2u; i++) {
        gd_b[i] = p_gd_b[i];
        gd_lo[i] = (int32_t)p_gd_lo[i];
        gd_hi[i] = (int32_t)p_gd_hi[i];
    }
    gw_b = p_gw_b;
    gw_hb = p_gw_hb;
    gw_lo = (int32_t)p_gw_lo;
    gw_hi = (int32_t)p_gw_hi;
    if (p_rb_from) {                     /* brk_rebase: the same break read from elsewhere, nothing restarted */
        if (brk_now == p_rb_from)
            brk_now = p_rb_to;
        p_rb_from = 0;
    }
    b = brk_now;
    rev_cnt = blk_i = 0u;
    if (p_swap && (!playing || !b))      /* stopped: a break waiting takes over at once */
        b = swap_now();
    if (!b || !b->len || !b->nslices) {
        for (i = 0; i < n; i++) {
            out[i] = 0.0f;
            if (ov_out)
                ov_out[i] = 0.0f;
            if (sh_out)
                sh_out[i] = 0.0f;
            if (send_echo)
                send_echo[i] = 0.0f;
            if (send_verb)
                send_verb[i] = 0.0f;
        }
        return;
    }
    {                                    /* role hits asked (MIDI's drum notes): now */
        uint32_t r;
        for (r = 0; r < N_ROLES; r++)
            if (p_rhit[r] != rhit_seen[r]) {
                rhit_seen[r] = p_rhit[r];
                role_hit(b, r);
            }
    }
    chg_silent = p_mute && mute_amp < 0.001f ? (chg_silent ? chg_silent : n_renders) : 0u;
    ly_block(playing);
    if (p_reset != reset_seen) {
        for (i = 0; i < BRK_LY_LOOPS; i++)
            ly_l[i].pos = 0.0f;
        reset_seen = p_reset;
        step = -1;
        bar = 0u;
        to_next = 0.0f;
        sync_rate = 1.0f;
        steps_total = 0u;
        rnd_at = 0u;
        rnd_last = -1;
    }
    clk_cnt = 0u;
    ev_cnt = 0u;
    if (was_playing && !playing) {       /* stopped: the break fades out (2 ms), but a key held loops on */
        uint32_t k, j;
        roll_slice = -1;
        roll_arm = 0u;
        rat_count = 0u;
        for (j = 0; j < BRK_LY_LOOPS; j++)   /* (the loops too: PLAY starts the AUTO ones again) */
            ly_l[j].on = ly_l[j].pend = 0u;
        for (j = 0; j < 2u; j++) {
            kl[j].pending = BRK_NO_SLICE;
            if (kl[j].slice < 0)
                for (k = 0; k < 2u; k++) {
                    voice_t *o = &kl[j].pv[k];
                    if (o->active) {
                        o->amp_to = 0.0f;
                        o->amp_step = o->amp / FADE_OUT + 1e-6f;
                        o->loop = o->wrap = 0u;
                    }
                }
        }
    }
    if (!was_playing && playing) {       /* started: the AUTO loops on (the overlay of 1.7 is one) */
        uint32_t j;
        for (j = 0; j < BRK_LY_LOOPS; j++)
            if (p_lcfg[j] >> 25 & 1u && ly_src[j].d && !ly_l[j].on) {
                ly_l[j].on = 1u;
                ly_l[j].age = n_renders;
            }
    }
    was_playing = playing;
    while (q_r != q_w) {                 /* the keys */
        kev_t e = q[q_r % QLEN];
        q_r++;
        if (e.slice < 0 || (uint32_t)e.slice >= b->nslices || e.slice >= 32)
            continue;
        if (e.down) {                    /* playing: quantised, the next snap point; stopped: now */
            lane_t *k = lane_for(b, e.slice);
            held_mask |= 1u << e.slice;
            k->vel = (float)(e.vel * e.vel) * (1.0f / 256.0f);   /* (its velocity, squared: 8 of 16 is -12 dB) */
            key_press(k, b, e.slice, playing, sl);
        } else {
            uint32_t j;
            held_mask &= ~(1u << e.slice);
            for (j = 0; j < 2u; j++) {   /* the key looping let go: another still held takes over, or none */
                lane_t *k = &kl[j], *o = &kl[j ^ 1u];
                uint32_t m = held_mask;
                if (e.slice != k->slice)
                    continue;
                key_let_go(k, b);
                if (o->slice >= 0)       /* (not the other lane's key) */
                    m &= ~(1u << o->slice);
                if (o->pending >= 0)
                    m &= ~(1u << o->pending);
                if (j) {                 /* the layer: a key of its own half */
                    int32_t t;
                    for (t = 0; t < 32; t++)
                        if (half_of(b, t) != half_of(b, e.slice))
                            m &= ~(1u << t);
                }
                if (m) {
                    int32_t t = 0;
                    while (!((m >> t) & 1u))
                        t++;
                    key_press(k, b, t, playing, sl);
                }
            }
        }
    }
    if (pads != pads_now)
        pads_changed(b, pads, sl);
    {
        int want_chromatic = ((pads_now >> PAD_GLITCH) & 1u) && (p_glt & BRK_GLT_MODE_CHROMATIC);
        if (want_chromatic && !chrom_active) {
            glt_on = 0u;                 /* a mode change during GLITCH drops the old part's treatment */
            if (K1->slice >= 0)
                key_let_go(K1, b);      /* CHROMATIC temporarily owns the layer lane */
            K1->pending = BRK_NO_SLICE;
            K1->pending_wait = -1.0f;
            chrom_active = 1u;
            chrom_key = -1;
        } else if (!want_chromatic && chrom_active) {
            if (K1->slice >= 0)
                key_let_go(K1, b);      /* releasing the pad leaves the sample's short tail */
            K1->pending = BRK_NO_SLICE;
            K1->pending_wait = -1.0f;
            chrom_active = 0u;
            chrom_key = -1;
            chrom_r = chrom_w;          /* discard any stale key-ups after an immediate mode change */
        }
        if (chrom_active) {
            while (chrom_r != chrom_w) {
                chrom_ev_t e = chrom_q[chrom_r % QLEN];
                int32_t s = p_chrom_sample;
                chrom_r++;
                if (e.down) {
                    if (e.key >= 27u || s < 0 || (uint32_t)s >= b->nslices)
                        continue;
                    chrom_start(b, s, e.pitch);
                    chrom_key = (int8_t)e.key;
                } else if (chrom_key == (int8_t)e.key) {
                    key_let_go(K1, b);
                    chrom_key = -1;
                }
            }
        } else
            chrom_r = chrom_w;
    }
    if (roll_pad >= 0 && roll_slice >= 0)    /* the settings, followed while the pads are held */
        roll_len = ROLL_STEPS[p_ps.roll_div[roll_pad] % BRK_ROLL_DIVS] * sl;
    half = (pads >> PAD_HALF) & 1u && !hlf_dbl ? brk_clampf(p_ps.half_speed, 0.25f, 0.75f) : 1.0f;
    if (!playing)
        glt_on = 0u;
    if ((pads >> PAD_REVERSE) & 1u)
        half *= brk_clampf(p_ps.rev_speed, 0.5f, 2.0f);
    ratio = (float)b->rate / (float)BRK_SR * (p_tempo * 100.0f / (float)b->bpm_x100);
    chg_at = n;                          /* a break change on its way: go silent just in time for the bar line */
    if (p_chg_lead && playing && !p_mute && steps_total && step_in_len) {
        uint32_t r = 15u - ((steps_total - 1u) & 15u);   /* whole 16ths left in the bar after this one */
        float left = to_next + (float)r * sl - ((r & 1u) ? (2.0f * sw - 1.0f) * sl : 0.0f);   /* (never over) */
        float lead = (float)p_chg_lead;
        if (left >= lead && left - lead < (float)n)
            chg_at = (uint32_t)(left - lead);    /* (armed too late for this bar: the next one) */
    }
    for (i = 0; i < n; i++) {
        float acc = 0.0f, ea = 0.0f, va = 0.0f, g;
        blk_i = i;
        if (i == chg_at)
            p_mute = 1;
        if (playing) {
            to_next -= 1.0f;
            if (to_next <= 0.0f) {
                /* swing: the even 16th takes sw of the pair, the odd one the rest */
                float len = 2.0f * sl * ((((uint32_t)(step + 1)) & 1u) ? 1.0f - sw : sw);
                step_in_len = (uint32_t)len;
                if (p_swap) {            /* a break waiting: in on this step (the main loop asks at a bar's end) */
                    b = swap_now();
                    ratio = (float)b->rate / (float)BRK_SR * (p_tempo * 100.0f / (float)b->bpm_x100);
                }
                if (p_cut_req && !(steps_total & 15u)) { /* fill-assisted break: begin on a bar boundary */
                    uint32_t fs = p_cut_req - 1u;
                    const brk_break_t *dest = p_cut_dest;
                    cut_dest = dest;     /* publish busy before clearing the pending request */
                    p_cut_req = 0u;
                    p_cut_dest = 0;
                    if (dest && fs < BRK_LY_SHOTS && ly_start_shot(fs, p_sinst[fs].root)) {
                        cut_shot_active = (int32_t)fs;
                        cut_done = 0u;
                        ly_cut = 0.0f;     /* the old PCM buffer is already the destination: never leak it */
                        p_mute = 0;
                    } else if (dest) {
                        cut_dest = 0;
                        p_swap = dest;
                        b = swap_now();   /* a late/missing fill fails safely to a clean break change */
                        ratio = (float)b->rate / (float)BRK_SR * (p_tempo * 100.0f / (float)b->bpm_x100);
                    } else
                        cut_dest = 0;
                }
                on_step(b);
                if (ev_cnt < EV_MAX) {
                    ev_off[ev_cnt] = (uint16_t)i;
                    ev_idx[ev_cnt++] = (uint8_t)(steps_total & 15u);
                }
                ly_step(steps_total);   /* the layer's points; the loops on their bars (no drift, ever) */
                steps_total++;
                to_next += len;
                if (!(step & 1)) {       /* MIDI clock: twelve straight ticks over each pair of 16ths */
                    clk_left = 0.0f;
                    clk_k = 0u;
                }
            }
            if (clk_k < 12u) {
                if (clk_left <= 0.0f) {
                    if (clk_cnt < CLK_MAX)
                        clk_off[clk_cnt++] = (uint16_t)i;
                    clk_left += sl / 6.0f;
                    clk_k++;
                }
                clk_left -= 1.0f;
            }
            step_age += 1.0f;
            if (glt_on) {                /* GLITCH: the part's age; a stutter's repeats */
                glt_age += 1.0f;
                if (glt_kind == GK_STUTTER || glt_kind == GK_STUTTER2) {
                    glt_rep_left -= 1.0f;
                    if (glt_rep_left <= 0.0f) {
                        glt_rep_left += glt_rep;
                        voice_start(b, glt_slice, 0, glt_pos0, 1.0f);
                    }
                }
            }
            if (dbl_n && dbl_on) {       /* DOUBLE: the step's other hits */
                dbl_left -= 1.0f;
                if (dbl_left <= 0.0f) {
                    dbl_left += dbl_len;
                    dbl_n--;
                    dbl_vs++;
                    dbl_hit(b);
                }
            }
            if (rat_count) {             /* the step's ratchet hits */
                rat_left -= 1.0f;
                if (rat_left <= 0.0f) {
                    rat_left += rat_len;
                    rat_count--;
                    trigger(b, rat_slice, rat_rev);
                    step_pitch = rat_pitch;
                }
            }
        }
        {
            uint32_t j;
            for (j = 0; j < 2u; j++) {   /* (the pads that own the loop's voice hold lane 0, not the layer) */
                lane_t *k = &kl[j];
                int go = j || !suppressed();
                if (j && chrom_active)
                    continue;            /* its layer voice is the chromatic keyboard, not the split key */
                if (k->pending != BRK_NO_SLICE && k->pending_wait >= 0.0f && playing && go) {
                    k->pending_wait -= 1.0f;   /* a snap less than a step (or OFF): its moment */
                    if (k->pending_wait <= 0.0f)
                        key_snapped(k, b);
                }
                if (k->slice >= 0 && go) {   /* the key loop: its window again, every steps 16ths */
                    k->left -= 1.0f;
                    if (k->left <= 0.0f) {   /* (the settings as they are now: a one shot turned back to a loop
                                              * loops again) */
                        key_refresh(k, b, k->slice);
                        if (k->set.mode != KEY_ONESHOT) {
                            k->n++;
                            key_begin(k, b, k->slice);
                        }
                        k->left += k->steps * sl;
                    }
                }
            }
        }
        if (roll_slice >= 0) {           /* the roll: the captured spot again, every roll_len */
            roll_left -= 1.0f;
            if (roll_left <= 0.0f) {
                roll_left += roll_len;
                float dc = brk_clampf(p_ps.roll_decay, -0.9f, 0.9f);
                roll_n++;                /* each repeat at the level, then quieter (the decay) or louder (a swell) */
                voice_start(b, roll_slice, (pads_now >> PAD_REVERSE) & 1u, roll_pos, roll_gain);
                if (dc >= 0.0f)
                    roll_gain *= 1.0f - dc;
                else
                    roll_gain += (1.0f - roll_gain) * -dc;
                if (roll_gain < 0.02f)
                    roll_gain = 0.02f;
            }
        }
        /* tape stop: stop_beats down to nothing, spin_steps back up */
        if ((pads_now >> PAD_TAPESTOP) & 1u && p_ps.stop_mode != STOP_SCRATCH) {
            tape -= 1.0f / (brk_clampf(p_ps.stop_beats, 0.25f, 4.0f) * 4.0f * sl);
            if (tape < 0.0f)
                tape = 0.0f;
        } else if (tape < 1.0f) {
            tape += 1.0f / (brk_clampf(p_ps.spin_steps, 0.25f, 8.0f) * sl);
            if (tape > 1.0f)
                tape = 1.0f;
        }
        {
            float fxp = 0.0f;            /* the pads' own pitch: HALF, DOUBLE, GLITCH and the roll's ramp */
            if (roll_slice >= 0)
                fxp += brk_clampf((float)roll_n * p_ps.roll_pitch, -36.0f, 36.0f);
            if (DBL_HELD())
                fxp += p_ps.dbl_pitch;
            else if ((pads_now >> PAD_HALF) & 1u)
                fxp += (float)p_half_pitch;
            if (glt_on && (glt_kind == GK_BEND_DOWN || glt_kind == GK_BEND_UP))   /* GLITCH's bend: an octave */
                fxp += (glt_kind == GK_BEND_DOWN ? -12.0f : 12.0f) * brk_clampf(glt_age / (glt_len > 1.0f ? glt_len : 1.0f), 0.0f, 1.0f);
            fxp += K0->pitch;
            pf = brk_exp2f((p_pitch + step_pitch + fxp) * (1.0f / 12.0f));
            inc = ratio * half * tape;
            if (!keep) {                 /* SPEED: the pitch is the speed */
                inc *= pf;
                pf = 1.0f;
            }
        }
        if (scr_on)                      /* SCRATCH: the record under the hand */
            scr_tick(b, ratio * half, sl, &acc, &ea, &va);
        else {
            float di = inc, dp = pf;
            if (DBL_HELD() && p_ps.dbl_mode % BRK_DBL_MODES == DBL_SPEED) {   /* DOUBLE's SPEED */
                float r = (float)(2u + p_ps.dbl_rate % BRK_DBL_RATES);
                di *= r;
                if (keep)
                    dp *= r;
            }
            if (glt_on && glt_kind == GK_CRUSH) {   /* GLITCH's crush: held ~7 kHz, 4 bits and the sign */
                float a = 0.0f;
                voice_tick(b, &v[0], di, dp, &a, &ea, &va);
                voice_tick(b, &v[1], di, dp, &a, &ea, &va);
                if (++glt_ch >= 6u) {
                    glt_ch = 0u;
                    glt_hold = (float)(int32_t)(a * (1.0f / 2048.0f)) * 2048.0f;
                }
                acc += glt_hold;
            } else {
                voice_tick(b, &v[0], di, dp, &acc, &ea, &va);
                voice_tick(b, &v[1], di, dp, &acc, &ea, &va);
            }
        }
        if (lv[0].active | lv[1].active) {   /* the layer: the tempo, HALF, REVERSE's speed, the tape, its own pitch */
            float lpf = brk_exp2f((p_pitch + K1->pitch) * (1.0f / 12.0f)), linc = ratio * half * tape;
            if (!keep) {
                linc *= lpf;
                lpf = 1.0f;
            }
            voice_tick(b, &lv[0], linc, lpf, &acc, &ea, &va);
            voice_tick(b, &lv[1], linc, lpf, &acc, &ea, &va);
        }
        /* the gate pad: open for gate_len of each 1/8, 1/16 or 1/32 */
        g = 1.0f;
        gate_pos += 1.0f;
        if (((pads_now >> PAD_GATE) & 1u) && playing) {
            float per = GATE_STEPS[p_ps.gate_div % BRK_GATE_DIVS] * sl, ph = gate_pos;
            while (ph >= per)
                ph -= per;
            g = ph < brk_clampf(p_ps.gate_len, 0.1f, 0.9f) * per ? 1.0f : 0.0f;
        }
        gate_amp += (g - gate_amp) * 0.02f;
        mute_amp += ((p_mute ? 0.0f : 1.0f) - mute_amp) * 0.02f;   /* (-60 dB in 8 ms) */
        {
            float k = (1.0f / 32768.0f) * gate_amp * mute_amp * (tape < 0.02f ? tape * 50.0f : 1.0f);
            out[i] = acc * k;
            {
                float layer = ly_sample(playing, sl, half, tape);
                if (cut_done) {         /* the fill's final sample has rendered: land on this exact sample */
                    p_swap = cut_dest;
                    cut_dest = 0;
                    b = swap_now();
                    ratio = (float)b->rate / (float)BRK_SR * (p_tempo * 100.0f / (float)b->bpm_x100);
                    ly_cut = 0.0f;       /* fade the destination in, not a stale sample from the overwritten buffer */
                    cut_done = 0u;
                    cut_shot_active = -1;
                }
                if (ov_out) {            /* the layer: the loops on their bars, the shots; STOP fades it */
                    float kl = (1.0f / 32768.0f) * mute_amp * (tape < 0.02f ? tape * 50.0f : 1.0f);
                    if (sh_out) {        /* (ROUTE: the shots on their own bus) */
                        sh_out[i] = ly_ys * kl;
                        layer -= ly_ys;
                    }
                    ov_out[i] = layer * kl;
                }
            }
            if (ly_cut < 1.0f) {         /* a CUT shot sounding: the break silent under it (a fill) */
                out[i] *= ly_cut;
                ea *= ly_cut;
                va *= ly_cut;
            }
            if (send_echo)               /* the slices' throws, for the effects' delay and reverb */
                send_echo[i] = ea * k;
            if (send_verb)
                send_verb[i] = va * k;
        }
    }
    ly_status();
    status.step = step;
    status.slice = v[cur].active ? v[cur].slice : -1;
    status.bar = bar;
    status.pos = v[cur].pos;
    status.pads = pads_now;
    status.playing = (uint8_t)playing;
    status.roll_div = (uint8_t)(roll_pad >= 0 ? p_ps.roll_div[roll_pad] % BRK_ROLL_DIVS : 0u);
    status.roll_n = (uint16_t)roll_n;
    status.roll_slice = roll_slice;
    status.tape = tape;
    status.scr = scr_on;
    status.scr_pos = scr_pos;
    status.scr_speed = scr_speed;
    status.scr_cut = (uint8_t)(scr_on && p_cut);
    status.dbl = (uint8_t)(DBL_HELD() ? 2u + p_ps.dbl_rate % BRK_DBL_RATES : 0u);
    status.glt = glt_on;
    status.glt_kind = glt_kind;
    status.glt_part = glt_part;
    status.glt_phase = glt_len > 1.0f ? brk_clampf(glt_age / glt_len, 0.0f, 1.0f) : 0.0f;
    status.gate = gate_amp;
    status.phase = step_in_len ? brk_clampf(step_age / (float)step_in_len, 0.0f, 1.0f) : 0.0f;
    status.key = K0->slice;
    status.key_lo = K0->lo;
    status.key_w = K0->w;
    status.key_phase = K0->slice >= 0 && K0->steps > 0.0f
                       ? brk_clampf(1.0f - K0->left / (K0->steps * sl), 0.0f, 1.0f) : 0.0f;
    status.key_n = (uint16_t)K0->n;
    status.layer = K1->slice;
    status.layer_lo = K1->lo;
    status.layer_w = K1->w;
    status.layer_phase = K1->slice >= 0 && K1->steps > 0.0f
                         ? brk_clampf(1.0f - K1->left / (K1->steps * sl), 0.0f, 1.0f) : 0.0f;
    status.layer_pos = lv[lcur].active ? lv[lcur].pos : -1.0f;
    status.half = (int8_t)half_on;
    status.key_rev = (uint8_t)(v[cur].dir < 0.0f);
    status.bar16 = steps_total ? (int8_t)((steps_total - 1u) & 15u) : (int8_t)-1;
    status.steps = steps_total;
    status.silent_at = chg_silent;
    status.to_next = to_next > 0.0f ? (uint32_t)to_next : 0u;
    read_span(b, &status.read_lo, &status.read_hi);
    status.rnd_at = rnd_at;
    status.rnd_grid = rnd_grid;
    status.rnd_slice = rnd_sl;
    status.rnd_pitch = rnd_pt;
    status.rnd_twist = rnd_tw;
    status.role_missing = role_miss;
}

/* -------------------------------------------------------------- main loop --- */
BRK_COLD static void pattern_defaults(void)
{
    uint32_t i;
    for (i = 0; i < BRK_MAX_STEPS; i++) {
        pat[i].slice = BRK_NO_SLICE;
        pat[i].on = 1u;
        pat[i].pitch = 0;
        pat[i].flags = 0u;
        pat[i].ratchet = 1u;
        pat[i].prob = 100u;
    }
}

/* boot (and the tests): everything back to the start, the render's state too (call it with no render running) */
BRK_COLD void brk_init(void)
{
    uint32_t j;
    pattern_defaults();
    for (j = 0; j < BRK_LY_LOOPS; j++) { /* the layer: nothing on, nothing sounding */
        ly_l[j].vox = -1;
        ly_l[j].on = ly_l[j].pend = 0u;
        ly_src[j].d = 0;
        lwant_seen[j] = p_lwant[j] >> 8;
    }
    for (j = 0; j < BRK_LY_LV; j++)
        ly_lv_loop[j] = -1;
    for (j = 0; j < BRK_LY_SV; j++) {
        ly_s[j].shot = -1;
        sh_pend[j].shot = -1;
    }
    for (j = 0; j < BRK_LY_SHOTS; j++)
        sh_src[j].d = 0;
    sq_r = sq_w;
    ly_cut = 1.0f;
    v[0].active = v[1].active = lv[0].active = lv[1].active = 0u;
    v[0].loop = v[1].loop = lv[0].loop = lv[1].loop = 0u;
    {
        uint32_t l;
        for (l = 0; l < BRK_MAX_SLICES; l++)
            p_roles[l] = 0u;
        p_dl[0] = p_dl[1] = p_dl[2] = 0u;
        role_miss = 0u;
        for (l = 0; l < N_ROLES; l++)
            rhit_seen[l] = p_rhit[l];
    }
    step = -1;
    last_slice = -1;
    {
        uint32_t j;
        for (j = 0; j < 2u; j++) {
            kl[j].slice = -1;
            kl[j].pending = BRK_NO_SLICE;
            kl[j].pending_wait = -1.0f;
            kl[j].pitch = 0.0f;
            kl[j].n = 0u;
        }
    }
    p_half = half_on = -1;
    bar = held_mask = pads_now = p_pads = 0u;
    p_playing = 0;
    to_next = 0.0f;
    tape = gate_amp = 1.0f;
    roll_slice = -1;
    roll_arm = 0u;
    roll_pad = -1;
    roll_n = 0u;
    roll_gain = 1.0f;
    gate_pos = 0.0f;
    rat_count = 0u;
    step_pitch = 0.0f;
    steps_total = 0u;
    rnd_at = 0u;
    rnd_last = -1;
    was_playing = 0;
    clk_cnt = 0u;
    clk_k = 12u;
    ev_cnt = 0u;
    rev_cnt = 0u;
    {
        brk_keyset_t d;
        uint32_t k;
        brk_keyset_defaults(&d);
        brk_slicefx_t f;
        for (k = 0; k < BRK_KEYS; k++)
            brk_keyset(k, &d);
        brk_slicefx_defaults(&f);
        for (k = 0; k < BRK_KEYS; k++)
            brk_slicefx(k, &f);
    }
    q_r = q_w;
    chrom_r = chrom_w;
    p_chrom_sample = -1;
    chrom_active = 0u;
    chrom_key = -1;
    p_gen.complexity = 0.0f;
    p_gen.anchor = 0.7f;
    p_gen.roll = 0.3f;
    p_gen.fill = 0.5f;
    p_gen.phrase_bars = 4u;
    brk_padset_defaults(&p_ps);
}

BRK_COLD void brk_padset_defaults(brk_padset_t *p)
{
    p->roll_div[0] = 1u;                 /* the three roll pads: 1/8, 1/16, 1/32 */
    p->roll_div[1] = 2u;
    p->roll_div[2] = 3u;
    p->dbl_mode = DBL_CHOP;
    p->gate_div = 1u;
    p->roll_level = 100u;
    p->dbl_rate = 0u;                    /* 2X */
    p->stop_mode = STOP_TAPE;
    p->roll_decay = 0.0f;
    p->roll_pitch = 0.0f;
    p->rev_speed = 1.0f;
    p->dbl_pitch = 0.0f;
    p->half_speed = 0.5f;
    p->stop_beats = 1.0f;
    p->spin_steps = 1.0f;
    p->gate_len = 0.5f;
    p->rnd_amount = 1.0f;
    p->rnd_pitch = 0.0f;
}

BRK_COLD void brk_padset(const brk_padset_t *p) { p_ps = *p; }

BRK_COLD void brk_slicefx_defaults(brk_slicefx_t *f)
{
    f->type = SLX_OFF;
    f->amount = 50u;
    f->tone = 30u;
    f->level = 100u;
}

BRK_COLD void brk_slicefx(uint32_t slice, const brk_slicefx_t *f)
{
    slxword_t u;
    if (slice >= BRK_KEYS)
        return;
    u.f = *f;
    p_slx[slice] = u.w;                  /* one word */
}

void brk_sends(float *echo, float *verb)
{
    send_echo = echo;
    send_verb = verb;
}

BRK_COLD void brk_keyset_defaults(brk_keyset_t *k)
{
    k->len = 3u;                         /* one slice */
    k->pitch = 0;
    k->start = 0u;
    k->mode = KEY_LOOP;
}

BRK_COLD void brk_keyset(uint32_t key, const brk_keyset_t *k)
{
    keyword_t u;
    if (key >= BRK_KEYS)
        return;
    u.k = *k;
    p_keys[key] = u.w;                   /* one word: the render never sees half of it */
}

BRK_COLD void brk_set_break(const brk_break_t *b)
{
    brk_now = b;
    p_cut_req = 0u;
    p_cut_dest = 0;
    cut_dest = 0;
    cut_shot_active = -1;
    cut_done = 0u;
}
BRK_COLD void brk_mute(int on) { p_mute = on; }
BRK_COLD void brk_change_lead(uint32_t samples) { p_chg_lead = samples; }
BRK_COLD void brk_window(const brk_break_t *b, uint32_t lo, uint32_t hi, const brk_break_t *head)
{
    p_gw_b = 0;
    p_gw_lo = lo;
    p_gw_hi = hi;
    p_gw_hb = head;
    p_gw_b = b;
}
BRK_COLD void brk_rebase(const brk_break_t *from, const brk_break_t *to)
{
    p_rb_to = to;
    p_rb_from = from;                    /* (last: the render takes both) */
}
BRK_COLD void brk_guard(uint32_t k, const brk_break_t *b, uint32_t lo, uint32_t hi)
{
    if (k >= 2u)
        return;
    p_gd_b[k] = 0;                       /* (the range first, the break last: never half of it) */
    p_gd_lo[k] = lo;
    p_gd_hi[k] = hi;
    p_gd_b[k] = b;
}
BRK_COLD void brk_swap_break(const brk_break_t *b)
{
    p_cut_req = 0u;
    p_cut_dest = 0;
    cut_dest = 0;
    cut_shot_active = -1;
    cut_done = 0u;
    p_swap = b;
}
BRK_COLD int brk_cut_swap(uint32_t shot, const brk_break_t *b)
{
    if (!b || shot >= BRK_LY_SHOTS || !sh_src[shot].d || sh_src[shot].len < 2u ||
        !(p_scfg[shot] >> 25 & 1u) || ((p_scfg[shot] >> 18 & 3u) != SHM_ONE) || p_cut_req || cut_dest)
        return 0;
    p_cut_dest = b;
    p_cut_req = shot + 1u;               /* publish last: the render sees the pointer and request together */
    return 1;
}
int brk_cut_busy(void) { return p_cut_req != 0u || cut_dest != 0; }

/* the render: the break waiting takes over, its voices start clean and it sounds again */
static const brk_break_t *swap_now(void)
{
    brk_now = p_swap;
    p_swap = 0;
    p_chg_lead = 0u;                     /* (the change is in: the next bar plays on) */
    v[0].active = v[1].active = lv[0].active = lv[1].active = 0u;
    if (kl[0].slice >= 0)
        kl[0].left = 0.0f;               /* a key held across the change: its window again at once, on the new one */
    if (kl[1].slice >= 0)
        kl[1].left = 0.0f;
    p_mute = 0;
    mute_amp = 1.0f;
    return brk_now;
}
const brk_break_t *brk_get_break(void) { return brk_now; }
BRK_COLD void brk_play(int on)
{
    if (on && !p_playing)
        p_reset++;                       /* play starts at the pattern's first step */
    p_playing = on ? 1 : 0;
}
BRK_COLD void brk_reset(void) { p_reset++; }
BRK_COLD void brk_tempo(float bpm) { p_tempo = brk_clampf(bpm, 40.0f, 300.0f); }
float brk_get_tempo(void) { return p_tempo; }
BRK_COLD void brk_pitch(float st) { p_pitch = brk_clampf(st, -24.0f, 24.0f); }
BRK_COLD void brk_pitch_mode(int keep_length, float grain_ms)
{
    p_grain = brk_clampf(grain_ms, 10.0f, 80.0f) * ((float)BRK_SR / 1000.0f);
    p_keep = keep_length != 0;
}
BRK_COLD void brk_half(int h) { p_half = h < 0 || h > 1 ? -1 : h; }
BRK_COLD void brk_phrase(uint32_t bits, uint32_t n) { p_phrase = n && n <= 16u ? (bits & 0xFFFFu) | n << 16 : 0u; }
int brk_get_half(void) { return p_half; }
BRK_COLD void brk_swing(float s) { p_swing = brk_clampf(s, 0.5f, 0.75f); }
BRK_COLD void brk_gate(float g) { p_gate = brk_clampf(g, 0.05f, 1.0f); }
BRK_COLD void brk_snap(float slices) { p_snap = brk_clampf(slices, 0.0f, 16.0f); }
BRK_COLD void brk_gen(const brk_gen_t *g) { p_gen = *g; }
BRK_COLD void brk_seed(uint32_t seed) { rng = seed ? seed : 1u; }
BRK_COLD void brk_step_set(uint32_t i, const brk_step_t *s)
{
    if (i < BRK_MAX_STEPS)
        pat[i] = *s;
}
BRK_COLD void brk_step_get(uint32_t i, brk_step_t *s)
{
    if (i < BRK_MAX_STEPS)
        *s = pat[i];
}

BRK_COLD void brk_key(int slice, int down) { brk_key_vel(slice, down, 16u); }
BRK_COLD void brk_key_vel(int slice, int down, uint32_t vel)
{
    if (q_w - q_r >= QLEN)
        return;                          /* full: the press is dropped rather than a queue overrun */
    q[q_w % QLEN].slice = (int8_t)slice;
    q[q_w % QLEN].down = (uint8_t)(down != 0);
    q[q_w % QLEN].vel = (uint8_t)(vel < 1u ? 1u : vel > 16u ? 16u : vel);
    __asm__ volatile("" ::: "memory");   /* the event before its index */
    q_w++;
}

BRK_COLD void brk_pad(int pad, int down)
{
    if (pad < 0 || pad >= BRK_NPADS)
        return;
    if (pad == PAD_TAPESTOP && down)
        p_cut = 0u;
    if (pad != PAD_TAPESTOP && down && (p_pads >> PAD_TAPESTOP) & 1u && p_ps.stop_mode == STOP_SCRATCH) {
        p_cut |= 1u << pad;              /* SCRATCH held: the other black keys are the fader */
        return;
    }
    if (!down && (p_cut >> pad) & 1u) {
        p_cut &= ~(1u << pad);
        return;
    }
    if (down)
        p_pads |= 1u << pad;
    else
        p_pads &= ~(1u << pad);
}

BRK_COLD void brk_jog(int32_t detents) { p_jog += detents; }
BRK_COLD void brk_half_mode(int dbl) { p_hmode = dbl != 0; }
BRK_COLD void brk_half_pitch(int pitch) { p_half_pitch = (int8_t)(pitch < -12 ? -12 : pitch > 12 ? 12 : pitch); }
BRK_COLD void brk_glitch(uint32_t word) { p_glt = word; }
BRK_COLD void brk_chromatic_sample(int slice) { p_chrom_sample = slice >= 0 && slice < (int)BRK_MAX_SLICES ? slice : -1; }
BRK_COLD void brk_chromatic_key(int key, int pitch, int down)
{
    chrom_ev_t *e;
    if (key < 0 || key >= 27 || chrom_w - chrom_r >= QLEN)
        return;
    e = &chrom_q[chrom_w % QLEN];
    e->key = (uint8_t)key;
    e->pitch = (int8_t)(pitch < -48 ? -48 : pitch > 48 ? 48 : pitch);
    e->down = (uint8_t)(down != 0);
    __asm__ volatile("" ::: "memory");
    chrom_w++;
}
BRK_COLD void brk_random(uint32_t word) { p_rnd = word; }

BRK_COLD void brk_randomize(void)
{
    const brk_break_t *b = brk_now;
    uint32_t i, n;
    if (!b)
        return;
    n = loop_steps(b);
    for (i = 0; i < n; i++) {
        uint32_t in_bar = i % BRK_STEPS_PER_BAR;
        int32_t f = follow_slice(b, i);
        if (in_bar % 4u == 0u)           /* the beats keep the loop's own slices */
            pat[i].slice = (int8_t)(f >= 0 ? f : BRK_NO_SLICE);
        else
            pat[i].slice = (int8_t)(brk_rand(&rng) % b->nslices);
        pat[i].on = 1u;
    }
}

void brk_status(brk_status_t *st) { *st = status; }

/* the Slice Map, heard (MM-SM): the first 60 ms of each slice's hit through three bands, a low one (under ~120 Hz:
 * a kick's body), a middle one (~250 Hz .. 4 kHz: a snare's body and crack) and a high one (over ~7 kHz: hats and
 * cymbals). A slice loud in the low band is a KICK, loud in the middle (and less so low) a SNARE, a quiet one mostly
 * high a HAT; other hits with something in them PERC. Each of KICK, SNARE and HAT gets its likeliest slice at the
 * least, so a break with hits in it always has all three. The same audio gives the same map (every load, every
 * boot): nothing to set by hand */
static float onepole(float hz, uint32_t rate) { return 1.0f - brk_exp2f(-9.0647f * hz / (float)rate); }
/* in a stream (roles_*): the audio in order, in pieces of any length, never all of it in RAM at once (a break
 * change decodes the next break piece by piece, its map heard before it plays); roles_hear is the whole at once */
static uint32_t mr_end(const roles_acc_t *a, uint32_t s)   /* slice s's window: its first 60 ms, at most to the next */
{
    const brk_break_t *b = a->b;
    uint32_t z = b->slice[s + 1], w = b->rate * 3u / 50u;
    if (z > b->slice[s] + w)
        z = b->slice[s] + w;
    if (z > b->len)
        z = b->len;
    return z;
}
static void mr_close(roles_acc_t *a)  /* the slice a->s done: its bands, and on to the next */
{
    uint32_t s = a->s;
    a->lo[s] = a->el;
    a->mid[s] = a->em;
    a->en[s] = a->et;
    a->hr[s] = a->et > 1e-9f ? a->eh / a->et : 0.0f;
    if (a->et > a->mxe)
        a->mxe = a->et;
    a->l1 = a->m1 = a->m2 = a->h1 = a->el = a->em = a->eh = a->et = 0.0f;
    a->s++;
}
BRK_COLD void roles_begin(roles_acc_t *a, const brk_break_t *b)
{
    uint8_t *z = (uint8_t *)a;
    uint32_t k;
    for (k = 0; k < sizeof *a; k++)
        z[k] = 0u;
    if (!b || !b->nslices || !b->rate)
        return;                          /* (n 0: no roles) */
    a->b = b;
    a->n = b->nslices < BRK_MAX_SLICES ? b->nslices : BRK_MAX_SLICES;
    a->a_l = onepole(120.0f, b->rate);
    a->a_m1 = onepole(250.0f, b->rate);
    a->a_m2 = onepole(4000.0f, b->rate);
    a->a_h = onepole(7000.0f, b->rate);
}
BRK_COLD void roles_feed(roles_acc_t *a, const int16_t *x, uint32_t at, uint32_t cnt)   /* x: the samples
                                          * at..at+cnt-1 of the break, in order after the last piece */
{
    uint32_t i, end = at + cnt;
    for (i = at; i < end && a->s < a->n; i++) {
        float v, m, h;
        while (a->s < a->n && i >= mr_end(a, a->s))
            mr_close(a);
        if (a->s >= a->n || i < a->b->slice[a->s])
            continue;
        v = (float)x[i - at] * (1.0f / 32768.0f);
        a->l1 += (v - a->l1) * a->a_l;
        a->m1 += (v - a->m1) * a->a_m1;
        a->m2 += (v - a->m2) * a->a_m2;
        a->h1 += (v - a->h1) * a->a_h;
        m = a->m2 - a->m1;
        h = v - a->h1;
        a->el += a->l1 * a->l1;
        a->em += m * m;
        a->eh += h * h;
        a->et += v * v;
    }
}
BRK_COLD void roles_hear(const brk_break_t *b, uint8_t *roles)
{
    roles_acc_t a;
    uint32_t s;
    for (s = 0; s < BRK_MAX_SLICES; s++)
        roles[s] = 0u;
    if (!b || !b->pcm || !b->nslices || !b->rate)
        return;
    roles_begin(&a, b);
    roles_feed(&a, b->pcm, 0u, b->len);
    roles_end(&a, roles);
}
BRK_COLD void roles_end(roles_acc_t *a, uint8_t *roles)
{
    float *lo = a->lo, *mid = a->mid, *hr = a->hr, *en = a->en;
    float mxl = 0.0f, mxm = 0.0f, mxh = 0.0f, mxe;
    uint32_t n = a->n, s, best[3] = {0u, 0u, 0u};
    float bs[3] = {-1.0f, -1.0f, -1.0f};
    for (s = 0; s < BRK_MAX_SLICES; s++)
        roles[s] = 0u;
    if (!n)
        return;
    while (a->s < n)
        mr_close(a);                     /* (the slices the audio didn't reach: nothing in them) */
    mxe = a->mxe;
    for (s = 0; s < n; s++) {            /* (the band maxima over the slices with a hit in them) */
        if (en[s] < 0.015f * mxe)
            continue;
        if (lo[s] > mxl)
            mxl = lo[s];
        if (mid[s] > mxm)
            mxm = mid[s];
        if (hr[s] > mxh)
            mxh = hr[s];
    }
    if (mxe <= 1e-9f || mxl <= 0.0f || mxm <= 0.0f || mxh <= 0.0f)
        return;                          /* (silence: no roles) */
    for (s = 0; s < n; s++) {
        float nk = lo[s] / mxl, ns = mid[s] / mxm, nh = hr[s] / mxh, sc[3];
        uint32_t r;
        if (en[s] < 0.015f * mxe)
            continue;
        sc[0] = nk - 0.5f * ns;          /* the likeliness of each, for the best of each */
        sc[1] = ns - 0.7f * nk;
        sc[2] = nh - 0.6f * (nk > ns ? nk : ns);
        for (r = 0; r < 3u; r++)
            if (sc[r] > bs[r]) {
                bs[r] = sc[r];
                best[r] = s;
            }
        if (nk >= 0.45f && nk >= 0.8f * ns)
            roles[s] |= 1u << ROLE_KICK;
        if (ns >= 0.5f && ns > nk)
            roles[s] |= 1u << ROLE_SNARE;
        if (!roles[s] && nh >= 0.6f && nk < 0.3f && ns < 0.5f)
            roles[s] |= 1u << ROLE_HAT;
        if (!roles[s] && en[s] >= 0.08f * mxe)
            roles[s] |= 1u << ROLE_PERC;   /* (a ghost note, a tom, a rim: something to play) */
    }
    for (s = 0; s < 3u; s++)             /* each of the three at least once */
        if (bs[s] > -1.0f)
            roles[best[s]] |= (uint8_t)(1u << s);
    for (s = 0; s < n; s++)              /* PERC empty: the snares' quieter hits do */
        if (roles[s] & 1u << ROLE_PERC)
            return;
    for (s = 0; s < n; s++)
        if (roles[s] & 1u << ROLE_SNARE && s != best[1])
            roles[s] |= 1u << ROLE_PERC;
}

BRK_COLD void brk_roles(const uint8_t *roles, uint32_t n)
{
    uint32_t i;
    for (i = 0; i < BRK_MAX_SLICES; i++)
        p_roles[i] = i < n ? roles[i] : 0u;
}
BRK_COLD void brk_drum_lanes(uint16_t kick, uint16_t snare, uint16_t hat)
{
    p_dl[0] = kick;
    p_dl[1] = snare;
    p_dl[2] = hat;
}
BRK_COLD void brk_role_hit(uint32_t role)
{
    if (role < N_ROLES)
        p_rhit[role]++;
}
uint32_t brk_renders(void) { return n_renders; }

uint32_t brk_clock_ticks(uint16_t *off, uint32_t max)
{
    uint32_t i, n = clk_cnt < max ? clk_cnt : max;
    for (i = 0; i < n; i++)
        off[i] = clk_off[i];
    return n;
}

uint32_t brk_step_events(uint16_t *off, uint8_t *idx, uint32_t max)
{
    uint32_t i, n = ev_cnt < max ? ev_cnt : max;
    for (i = 0; i < n; i++) {
        off[i] = ev_off[i];
        idx[i] = ev_idx[i];
    }
    return n;
}

uint32_t brk_role_events(uint16_t *off, uint8_t *bits, uint32_t max)
{
    uint32_t i, n = rev_cnt < max ? rev_cnt : max;
    for (i = 0; i < n; i++) {
        off[i] = rev_off[i];
        bits[i] = rev_bits[i];
    }
    return n;
}

void brk_sync(uint32_t n24, float age)
{
    float sl = step_len(), len, pos, err;
    if (!p_playing || !steps_total || !step_in_len)
        return;
    len = (float)step_in_len;
    pos = (float)(steps_total - 1u) + (len - to_next) / len;   /* local position in 16ths */
    err = pos - ((float)n24 * (1.0f / 6.0f) + age / sl);       /* > 0: follower is ahead */
    if (err > 1.5f || err < -1.5f) {
        uint32_t n = loop_steps(brk_now);
        uint32_t want = n24 / 6u + (uint32_t)(age / sl) + 1u;
        step = (int32_t)((want + n - 1u) % n);
        if (half_on >= 0)
            step = (int32_t)((uint32_t)half_on * (n / 2u) + ((uint32_t)step + 1u) % (n / 2u) + n - 1u) % (int32_t)n;
        steps_total = want;
        to_next = 1.0f;
        clk_k = 12u;
        sync_rate = 1.0f;
        return;
    }

    /* Second-order digital PLL: proportional phase correction plus a bounded frequency
     * integrator. Each incoming MIDI clock edge updates the loop; corrections remain
     * continuous (no sample-position jump) and the integrator removes steady drift. */
    to_next += err * sl * 0.30f;
    sync_rate += err * 0.0015f;
    if (sync_rate < 0.985f) sync_rate = 0.985f;
    if (sync_rate > 1.015f) sync_rate = 1.015f;
    if (to_next < 1.0f)
        to_next = 1.0f;
}

uint32_t brk_step_len_samples(void) { return (uint32_t)step_len(); }
