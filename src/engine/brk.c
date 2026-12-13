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
typedef struct {
    const brk_break_t * volatile current_break;
    const brk_break_t * volatile pending_swap;
    volatile int mute_request;
    float mute_gain;
    volatile uint32_t change_lead;
    uint32_t change_silent_render;
    brk_status_t status;
    volatile uint32_t overlay_enable;
    brk_ly_status_t layer_status;
    volatile uint32_t render_count;
} brk_lifecycle_state_t;
typedef struct {
    volatile float tempo, pitch, swing;
    volatile int playing;
    volatile uint32_t pads, reset;
    volatile int keep;
    volatile float gate, snap, grain;
    brk_gen_t generator;
    brk_padset_t padset;
    brk_step_t pattern[BRK_MAX_STEPS];
    volatile uint32_t keys[BRK_KEYS], slice_fx[BRK_KEYS];
    volatile int32_t jog;
    volatile uint32_t cut;
    volatile int half_mode;
    volatile int8_t half_pitch;
    volatile uint32_t random_config, glitch_config;
    volatile int half_request;
    volatile uint32_t phrase;
} brk_control_state_t;
typedef union { uint32_t w; brk_slicefx_t f; } slxword_t;
const char *const BRK_SLX_NAME[BRK_SLX] = {"OFF", "LO-PASS", "HI-PASS", "CRUNCH", "DRIVE", "RING MOD", "ECHO", "VERB"};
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
typedef struct { uint8_t key; int8_t pitch; uint8_t down; } chrom_ev_t;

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
    float fq, fstep, fph, fhold;         /* CRUNCH: levels, the rate's default_context.scheduler.step, phase, held; RING: fstep, fph, fq = mix */
    float fg;                            /* DRIVE: gain */
} voice_t;

typedef struct {
    int32_t step, last_slice;
    uint32_t bar, held_mask, reset_seen, pads_now, rng;
} brk_scheduler_state_t;
typedef struct {
    float tape_speed;
    uint8_t half_double_latched;
} brk_modifier_state_t;
typedef struct {
    float to_next;                       /* samples to the next default_context.scheduler.step */
    float sync_rate;                      /* the MIDI PLL's small frequency correction */
    float gate_amp;
    float step_age;
    int was_playing;                      /* the transport at the last render: a stop fades the break out */
} brk_timing_state_t;
/* Beat-repeat, ratchet and gate-cycle runtime. */
typedef struct {
    float roll_len, roll_left, roll_pos;
    int32_t roll_slice;
    uint8_t roll_arm;
    int32_t roll_pad;
    uint32_t roll_count;
    float roll_gain;
    float gate_pos;
    float ratchet_len, ratchet_left;
    uint32_t ratchet_count;
    int32_t ratchet_slice;
    int ratchet_reverse;
    float ratchet_pitch, step_pitch;
    uint32_t step_length;
} brk_repeat_state_t;
/* DOUBLE (1.10): the loop read R times as fast on the grid. The default_context.scheduler.step's own hit, then R-1 more inside it, each the
 * slice the loop (or the pattern) has at the virtual default_context.scheduler.step `dbl_vs`: twice as many steps in the same time */
typedef struct {
    uint8_t arm, on;
    uint32_t remaining, virtual_step;
    float hit_length, hit_left;
} brk_double_state_t;
/* SCRATCH (1.10, TAPE STOP's MODE): the hand on the record. ALGORITHM's detents (default_context.control.jog, a count) are where the hand
 * wants the record; it follows through two one-poles (no steps: the knob clicks, the record glides), plus what is
 * left of its own spin (scratch velocity: stopped by the hand in ~25 ms, back to speed when let go). The loop's voices read at
 * that speed, either way round the break, quiet as the record crawls (a stopped record is silent) and cut by the
 * fader (default_context.control.cut: the other black keys held) */
typedef struct {
    int32_t jog_origin;
    float target, position, velocity, gain, record_position, speed;
    uint8_t on, initializing;
} brk_scratch_state_t;
/* HALF SPEED's MODE (1.10): DOUBLE lives there. default_context.control.half_mode as set; default_context.modifier.half_double_latched as it was when the pad went down */
#define DBL_HELD() (((default_context.scheduler.pads_now >> PAD_HALF) & 1u) && default_context.modifier.half_double_latched)
/* GLITCH (1.10): the part playing, its treatment, and the treatments' state */
typedef struct {
    uint32_t last_roll;
    int8_t grid_slice, selected_slice, pitch, last_slice;
    uint8_t twist;
} brk_random_state_t;
typedef struct {
    uint8_t on, kind, part, chromatic_active;
    int8_t chromatic_key;
    float age, length, repeat_interval, repeat_left, position, held_sample;
    int32_t slice;
    uint32_t crush_counter;
} brk_glitch_state_t;
/* the key loops (brk_keyset), two lanes. Lane 0: the key held last loops its window on the loop's own voices
 * (the sequencer quiet meanwhile), restarting every steps 16ths. Lane 1, the layer (PRD S-032): with a split
 * (brk_split), a key held in the half lane 0's key isn't in loops on voices of its own, on top; one a half, the last
 * key pressed in a half winning */
typedef struct {
    voice_t *pv;                         /* its two voices */
    int *pc;                             /* which of them plays */
    int32_t slice;                       /* the key looping, -1 none */
    int32_t pending;                     /* a key pressed while playing, waiting for its snap point (BRK_NO_SLICE) */
    uint32_t pending_at;                 /* the snap: the default_context.scheduler.step (counted from the reset) it begins on */
    float pending_wait;                  /* or, less than a default_context.scheduler.step apart, the samples until it does (< 0: a default_context.scheduler.step) */
    brk_keyset_t set;                    /* its settings, as the repeat playing began */
    float steps;                         /* its length in 16ths of the tempo */
    float left;                          /* samples to the next repeat */
    float lo, w;                         /* its window in the break's samples */
    float pitch;                         /* semitones, while its sound plays */
    uint32_t n;                          /* repeats since the key went down */
    float vel;                           /* its hit's level (the velocity it was played at), 0..1 */
} lane_t;
/* The key lanes point into this same voice graph. Keep voice arrays, active indices, lane pointers and
 * per-render send buffers in one owner so an eventual playback context cannot split their lifetimes. */
typedef struct {
    voice_t voices[2];
    int current;
    voice_t layer_voices[2];
    int layer_current;
    lane_t lanes[2];
    float *send_echo, *send_verb;
} brk_voice_state_t;
#define K0 (&default_context.voice.lanes[0])
#define K1 (&default_context.voice.lanes[1])
/* the split (PRD S-030): brk_break_t.split */
typedef struct {
    int active_half;
    uint32_t phrase_bar;
} brk_split_state_t;
/* MIDI clock */
#define CLK_MAX 32u
#define EV_MAX 8u
typedef struct {
    kev_t keys[QLEN];
    volatile uint32_t key_write, key_read;
    chrom_ev_t chromatic[QLEN];
    volatile uint32_t chromatic_write, chromatic_read;
    volatile int chromatic_sample;
    uint16_t clock_offsets[CLK_MAX];
    uint32_t clock_count;
    float clock_left;
    uint32_t clock_phase;
    uint16_t step_offsets[EV_MAX];
    uint8_t step_indices[EV_MAX];
    uint32_t step_count;
    uint16_t role_offsets[EV_MAX];
    uint8_t role_bits[EV_MAX];
    uint32_t role_count, block_sample;
    uint32_t steps_total;
} brk_event_state_t;
/* the layer (docs/PRD_LAYER.md): the loops (the overlay is loop 0) and the one-shots, read from the flash as they
 * play. Each voice decodes two blocks of OVB ahead (ly_dec_t), so a sample and the next are always in hand; a loop's
 * jump starts from the mark before it (every OV_CK, all the loops' marks in default_context.layer.checkpoints) */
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
    uint32_t len, bars, ck0;             /* ck0: its first mark in default_context.layer.checkpoints */
} ly_src_t;
typedef struct {
    float pos, amp, lp;                  /* its place (samples), its fade, its filter */
    uint32_t age;                        /* when it came on (renders): the oldest gives up its voice */
    uint8_t on, pend, pon, pq, restart; /* on; a change waiting (pon at quantise pq); restart at default_context.scheduler.bar 1 */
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
#define SQ_LEN 16u
typedef struct {
    ly_src_t source[BRK_LY_LOOPS];
    adpcm_state_t checkpoints[LY_NCK];
    volatile uint32_t generation, stop, loop_config[BRK_LY_LOOPS], loop_want[BRK_LY_LOOPS], loop_restart[BRK_LY_LOOPS], shot_config[BRK_LY_SHOTS];
    volatile uint32_t voice_config;
    volatile float loop_gain, shot_gain;
    uint32_t generation_seen, loop_want_seen[BRK_LY_LOOPS], loop_restart_seen[BRK_LY_LOOPS];
    ly_loop_t loops[BRK_LY_LOOPS];
    ly_dec_t loop_decoders[BRK_LY_LV];
    int8_t loop_voice_map[BRK_LY_LV];
    struct { const uint8_t *d; uint32_t len, rate, bpm_x100; } shot_sources[BRK_LY_SHOTS];
    ly_shot_t shots[BRK_LY_SV];
    volatile ly_sinst_t instruments[BRK_LY_SHOTS];
    struct { int8_t shot; uint8_t q, note; } pending_shots[BRK_LY_SV];
    volatile uint16_t shot_queue[SQ_LEN];
    volatile uint32_t shot_queue_write, shot_queue_read;
    float cut, loop_level, shot_level, *overlay_output, *shot_output, overlay_sample;
} brk_layer_state_t;
/* Break handoff and sample-guard publication. These fields share one ownership domain:
 * control publishes pending ranges/requests; the render snapshots guards and completes handoffs. */
typedef struct {
    const brk_break_t * volatile cut_request_dest;
    volatile uint32_t cut_request;
    const brk_break_t * volatile cut_active_dest;
    int32_t cut_active_shot;
    uint8_t cut_complete;
    const brk_break_t * volatile guard_break[2];
    volatile uint32_t guard_lo[2], guard_hi[2];
    const brk_break_t *guard_snapshot_break[2];
    int32_t guard_snapshot_lo[2], guard_snapshot_hi[2];
    const brk_break_t * volatile window_break, * volatile window_head;
    volatile uint32_t window_lo, window_hi;
    const brk_break_t *window_snapshot_break, *window_snapshot_head;
    int32_t window_snapshot_lo, window_snapshot_hi;
    const brk_break_t * volatile rebase_from, * volatile rebase_to;
} brk_handoff_state_t;
/* the Slice Map: the roles, the drum lanes, the role hits */
typedef struct {
    uint8_t roles[BRK_MAX_SLICES];       /* slice i's role bits (the Slice Map) */
    volatile uint16_t drum_lanes[3];     /* kick, snare, hat */
    volatile uint32_t hit_requests[N_ROLES];
    uint32_t hit_seen[N_ROLES];
    uint8_t miss;                        /* bit r: role r found no slice (a drum lane or a role hit silent) */
} brk_role_state_t;

typedef struct {
    brk_lifecycle_state_t lifecycle;
    brk_control_state_t control;
    brk_scheduler_state_t scheduler;
    brk_modifier_state_t modifier;
    brk_timing_state_t timing;
    brk_repeat_state_t repeat;
    brk_double_state_t dbl;
    brk_scratch_state_t scratch;
    brk_random_state_t random;
    brk_glitch_state_t glitch;
    brk_voice_state_t voice;
    brk_split_state_t split;
    brk_event_state_t event;
    brk_layer_state_t layer;
    brk_handoff_state_t handoff;
    brk_role_state_t role;
} brk_engine_context_t;

/* Transitional default context. The legacy API still targets this single instance; no public context API yet. */
static brk_engine_context_t default_context = {
    .lifecycle = {.mute_gain = 1.0f},
    .control = {
        .tempo = 136.9f, .swing = 0.5f, .gate = 1.0f, .snap = 0.5f, .grain = 1323.0f,
        .random_config = RND_SHUFFLE | 2u << 8 | 50u << 16,
        .glitch_config = 1u | 0u << 8 | 60u << 16 | 1u << 24,
        .half_request = -1
    },
    .scheduler = {.step = -1, .last_slice = -1, .rng = 0x1234567u},
    .modifier = {.tape_speed = 1.0f},
    .timing = {.sync_rate = 1.0f, .gate_amp = 1.0f},
    .repeat = {.roll_slice = -1, .roll_pad = -1, .roll_gain = 1.0f},
    .random = {.last_slice = -1},
    .glitch = {.chromatic_key = -1},
    .voice = {
        .lanes = {
            {.pv = default_context.voice.voices, .pc = &default_context.voice.current, .slice = -1,
             .pending = BRK_NO_SLICE, .pending_wait = -1.0f, .set = {3u, 0u, 0u, 0u}, .vel = 1.0f},
            {.pv = default_context.voice.layer_voices, .pc = &default_context.voice.layer_current, .slice = -1,
             .pending = BRK_NO_SLICE, .pending_wait = -1.0f, .set = {3u, 0u, 0u, 0u}, .vel = 1.0f}
        }
    },
    .split = {.active_half = -1},
    .event = {.chromatic_sample = -1, .clock_phase = 12u},
    .layer = {
        .voice_config = 1u | 3u << 4,
        .loop_gain = 1.0f, .shot_gain = 1.0f,
        .loop_voice_map = {-1, -1},
        .cut = 1.0f, .loop_level = 1.0f, .shot_level = 1.0f
    },
    .handoff = {.cut_active_shot = -1}
};

static inline float pcm_at(const brk_break_t *b, int32_t i)
{
    if (i < 0)
        i = 0;
    else if ((uint32_t)i >= b->len)
        i = (int32_t)b->len - 1;
    return (float)b->pcm[i];
}

/* Guard and rebase fields are part of default_context.handoff above. */

/* 4-point Hermite (PRD E-1) */
static inline float hermite(brk_engine_context_t *ctx, const brk_break_t *b, float pos)
{
    int32_t i = (int32_t)pos;
    float t = pos - (float)i;
    if ((b == ctx->handoff.guard_snapshot_break[0] && i + 2 >= ctx->handoff.guard_snapshot_lo[0] && i - 1 < ctx->handoff.guard_snapshot_hi[0]) ||
        (b == ctx->handoff.guard_snapshot_break[1] && i + 2 >= ctx->handoff.guard_snapshot_lo[1] && i - 1 < ctx->handoff.guard_snapshot_hi[1]))
        return 0.0f;
    if (b == ctx->handoff.window_snapshot_break && (i - 1 < ctx->handoff.window_snapshot_lo || i + 2 >= ctx->handoff.window_snapshot_hi)) {
        if (!ctx->handoff.window_snapshot_head || i + 2 >= (int32_t)ctx->handoff.window_snapshot_head->len)
            return 0.0f;
        b = ctx->handoff.window_snapshot_head;                       /* (round the loop's end: its head, from beside the window) */
    }
    float xm1 = pcm_at(b, i - 1), x0 = pcm_at(b, i), x1 = pcm_at(b, i + 1), x2 = pcm_at(b, i + 2);
    float c1 = 0.5f * (x1 - xm1);
    float c2 = xm1 - 2.5f * x0 + 2.0f * x1 - 0.5f * x2;
    float c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
    return ((c3 * t + c2) * t + c1) * t + x0;
}

static float step_len(const brk_engine_context_t *ctx)              /* a 16th at the tempo, in samples */
{
    float t = brk_clampf(ctx->control.tempo, 40.0f, 300.0f);
    return (float)BRK_SR * 60.0f / (t * 4.0f) * ctx->timing.sync_rate;
}

static uint32_t loop_steps(const brk_break_t *b)
{
    uint32_t n = (b ? b->bars : 1u) * BRK_STEPS_PER_BAR;
    return n < 1u ? 1u : n > BRK_MAX_STEPS ? BRK_MAX_STEPS : n;
}

/* slice s's effect word (off, level 100 past the keys) */
static uint32_t slx_of(brk_engine_context_t *ctx, int32_t s)
{
    return (s >= 0 && (uint32_t)s < BRK_KEYS) ? ctx->control.slice_fx[s] : 0x64000000u;
}

/* a voice's slice effect, from the slice's settings as it starts */
static void voice_fx(brk_engine_context_t *ctx, voice_t *n, const brk_break_t *b, int32_t s)
{
    slxword_t u;
    float a, t;
    (void)b;
    u.w = slx_of(ctx, s);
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
static void voice_start_in(brk_engine_context_t *ctx, voice_t *pv, int *pc, const brk_break_t *b, int32_t s, int rev, float at, float gain)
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
    n->hi = (float)(ctx->control.playing ? b->len : b->slice[s + 1]);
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
    n->wrap = (uint8_t)(ctx->control.playing && !rev);
    n->g_pos[0] = n->g_pos[1] = n->pos;  /* the grains start on the hit (the second at full: the attack whole) */
    n->g_age = 0.0f;
    n->gate_left = -1.0f;
    voice_fx(ctx, n, b, s);
    n->active = 1;
    if (pv == ctx->voice.voices)
        ctx->scheduler.last_slice = s;
}
static void voice_start(brk_engine_context_t *ctx, const brk_break_t *b, int32_t s, int rev, float at, float gain)
{
    voice_start_in(ctx, ctx->voice.voices, &ctx->voice.current, b, s, rev, at, gain);
}

static void role_ev(brk_engine_context_t *ctx, int32_t s)            /* slice s begins now: its roles, for the effects (brk_role_events) */
{
    if (ctx->event.role_count < EV_MAX && s >= 0 && s < (int32_t)BRK_MAX_SLICES && ctx->role.roles[s]) {
        ctx->event.role_offsets[ctx->event.role_count] = (uint16_t)ctx->event.block_sample;
        ctx->event.role_bits[ctx->event.role_count++] = ctx->role.roles[s];
    }
}
static void trigger(brk_engine_context_t *ctx, const brk_break_t *b, int32_t s, int rev)
{
    voice_t *c = &ctx->voice.voices[ctx->voice.current];
    if (!b || s < 0 || (uint32_t)s >= b->nslices)
        return;
    role_ev(ctx, s);
    /* the sound playing is already where slice s begins (the slices in order): it runs on, so 1..16 is the record as
     * it is, its timing and all (PRD A-10). The markers sit on the hits, up to 2/3 of a 16th off the grid: a jump
     * there would skip a bit or play a hit twice */
    if (c->active && !rev && c->dir > 0.0f && c->wrap && !c->loop && c->amp_to > 0.0f && c->slice >= 0 &&
        c->slice != s && slx_of(ctx, s) == slx_of(ctx, c->slice)) {
        float d = c->pos - (float)b->slice[s], n = (float)b->len;
        if (d > 0.5f * n)
            d -= n;
        else if (d < -0.5f * n)
            d += n;
        if (d * d < 0.49f * (n * n) / (float)(b->bars * b->bars * BRK_STEPS_PER_BAR * BRK_STEPS_PER_BAR)) {
            c->slice = s;
            ctx->scheduler.last_slice = s;
            c->gate_left = -1.0f;
            c = 0;
        }
    }
    if (c)
        voice_start(ctx, b, s, rev, -1.0f, 1.0f);
    if (ctx->control.gate < 0.999f)                 /* the gate: this much of the slice, then a short fade */
        ctx->voice.voices[ctx->voice.current].gate_left = ctx->control.gate * (float)(b->slice[s + 1] - b->slice[s]);
}

static brk_keyset_t keyset_of(brk_engine_context_t *ctx, int32_t s)
{
    keyword_t u;
    u.w = (s >= 0 && (uint32_t)s < BRK_KEYS) ? ctx->control.keys[s] : 0x00000003u;   /* (the defaults: one slice, LOOP) */
    if (u.k.len >= BRK_KEY_LENS)
        u.k.len = 3u;
    if (u.k.mode >= BRK_KEY_MODES)
        u.k.mode = KEY_LOOP;
    return u.k;
}

/* key s's settings as they are now: its length in 16ths */
static void key_refresh(brk_engine_context_t *ctx, lane_t *k, const brk_break_t *b, int32_t s)
{
    k->set = keyset_of(ctx, s);
    k->steps = BRK_KEY_SLICES[k->set.len] * (float)(b->bars * BRK_STEPS_PER_BAR) / (float)b->nslices;
}

/* a repeat of key s's loop: its window from the start, forwards or backwards (the mode, the REVERSE pad) */
static void key_begin(brk_engine_context_t *ctx, lane_t *k, const brk_break_t *b, int32_t s)
{
    float ns = (float)b->len / (float)(b->bars * BRK_STEPS_PER_BAR);         /* a 16th in the break's samples */
    float hi;
    int rev;
    voice_t *n;
    if (s < 0 || (uint32_t)s >= b->nslices)
        return;
    key_refresh(ctx, k, b, s);
    k->lo = (float)b->slice[s] + (float)(k->set.start & 15u) * (1.0f / 16.0f) * (float)(b->slice[s + 1] - b->slice[s]);
    k->w = k->steps * ns;
    if (k->w < 32.0f)
        k->w = 32.0f;
    rev = k->set.mode == KEY_REVERSE || (k->set.mode == KEY_PINGPONG && (k->n & 1u));
    rev ^= (int)((ctx->scheduler.pads_now >> PAD_REVERSE) & 1u);
    hi = k->lo + k->w > (float)b->len ? (float)b->len : k->lo + k->w;
    voice_start_in(ctx, k->pv, k->pc, b, s, rev, rev ? hi - 1.0f : k->lo, k->vel);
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
static void key_let_go(brk_engine_context_t *ctx, lane_t *k, const brk_break_t *b)
{
    voice_t *c = &k->pv[*k->pc];
    int run = ctx->control.playing && k == &ctx->voice.lanes[0];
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
static void chrom_start(brk_engine_context_t *ctx, const brk_break_t *b, int32_t s, int32_t pitch)
{
    voice_t *o;
    if (!b || s < 0 || (uint32_t)s >= b->nslices)
        return;
    if (ctx->voice.lanes[1].slice >= 0)
        key_let_go(ctx, &ctx->voice.lanes[1], b);              /* the old note finishes its current slice under the new one */
    ctx->voice.lanes[1].pending = BRK_NO_SLICE;
    ctx->voice.lanes[1].pending_wait = -1.0f;
    ctx->voice.lanes[1].slice = s;
    ctx->voice.lanes[1].set = keyset_of(ctx, s);
    ctx->voice.lanes[1].lo = (float)b->slice[s];
    ctx->voice.lanes[1].w = (float)(b->slice[s + 1u] - b->slice[s]);
    ctx->voice.lanes[1].pitch = (float)pitch;
    ctx->voice.lanes[1].vel = 1.0f;
    ctx->voice.lanes[1].n = 0u;
    voice_start_in(ctx, ctx->voice.lanes[1].pv, ctx->voice.lanes[1].pc, b, s, 0, ctx->voice.lanes[1].lo, 1.0f);
    o = &ctx->voice.lanes[1].pv[*ctx->voice.lanes[1].pc];
    o->lo = ctx->voice.lanes[1].lo;
    o->hi = ctx->voice.lanes[1].lo + ctx->voice.lanes[1].w;
    o->loop = 1u;
    o->wrap = 0u;
}

static int half_of(const brk_break_t *b, int32_t s) { return b->split && (uint32_t)s >= b->split; }

/* the lane a key pressed goes to: the layer when lane 0 has a key of the other half (or the layer one of this
 * half), else lane 0 */
static lane_t *lane_for(brk_engine_context_t *ctx, const brk_break_t *b, int32_t s)
{
    int32_t a = ctx->voice.lanes[0].slice >= 0 ? ctx->voice.lanes[0].slice : ctx->voice.lanes[0].pending, l = ctx->voice.lanes[1].slice >= 0 ? ctx->voice.lanes[1].slice : ctx->voice.lanes[1].pending;
    if (!b->split)
        return &ctx->voice.lanes[0];
    if (l >= 0 && half_of(b, l) == half_of(b, s))
        return &ctx->voice.lanes[1];
    return a >= 0 && half_of(b, a) != half_of(b, s) ? &ctx->voice.lanes[1] : &ctx->voice.lanes[0];
}

/* the half in force keeps the loop's own slices in it: one of the other half folds over */
static int32_t fold(const brk_break_t *b, int32_t s)
{
    uint32_t lo = default_context.split.active_half ? b->split : 0u, hi = default_context.split.active_half ? b->nslices : b->split;
    if (default_context.split.active_half < 0 || s < 0 || hi <= lo || b->split >= b->nslices)
        return s;
    return (uint32_t)s >= lo && (uint32_t)s < hi ? s : (int32_t)(lo + (uint32_t)s % (hi - lo));
}

/* the slice the loop itself plays at default_context.scheduler.step i, or -1 (no slice starts there) */
static int32_t follow_slice(const brk_break_t *b, uint32_t i)
{
    uint32_t steps = b->bars * BRK_STEPS_PER_BAR, p = i % steps;
    int32_t f = (int32_t)(p * b->nslices / steps);
    int32_t prev = p ? (int32_t)((p - 1u) * b->nslices / steps) : -1;
    return f != prev ? f : -1;
}

/* the generator (PRD A-10): f is the loop's own slice at this default_context.scheduler.step */
static int32_t generate(const brk_break_t *b, int32_t f)
{
    brk_gen_t g = default_context.control.generator;
    float cx = g.complexity;
    uint32_t in_bar = (uint32_t)default_context.scheduler.step % BRK_STEPS_PER_BAR;
    if (g.phrase_bars && default_context.scheduler.bar % g.phrase_bars == g.phrase_bars - 1u)
        cx += g.fill * (1.0f - cx);      /* the phrase's last default_context.scheduler.bar breaks the rules */
    if (cx <= 0.0f)
        return f;                        /* straight: the loop as it is */
    if ((in_bar == 0u || in_bar == 8u || in_bar == 4u || in_bar == 12u) && brk_randf(&default_context.scheduler.rng) < g.anchor)
        return f;                        /* kick on 1 and 3, snare on 2 and 4 */
    if (brk_randf(&default_context.scheduler.rng) >= cx)
        return f;
    if (default_context.scheduler.last_slice >= 0 && brk_randf(&default_context.scheduler.rng) < g.roll) {   /* a repeat, or the slice next door */
        float r = brk_randf(&default_context.scheduler.rng);
        int32_t s = r < 0.5f ? default_context.scheduler.last_slice : default_context.scheduler.last_slice + (r < 0.75f ? -1 : 1);
        return s < 0 ? 0 : (uint32_t)s >= b->nslices ? (int32_t)b->nslices - 1 : s;
    }
    return (int32_t)(brk_rand(&default_context.scheduler.rng) % b->nslices);
}

static int suppressed(void)              /* pads that own the voice: the sequencer counts on but stays quiet */
{
    if (default_context.repeat.roll_arm)
        return DBL_HELD() || (default_context.scheduler.pads_now & 1u << PAD_TAPESTOP) != 0u;
    return DBL_HELD() || (default_context.scheduler.pads_now & (1u << PAD_ROLL8 | 1u << PAD_ROLL16 | 1u << PAD_ROLL32 |
                                      1u << PAD_TAPESTOP)) != 0u;
}

static void roll_begin(const brk_break_t *b)   /* the roll repeats the slice sounding, from its start */
{
    const voice_t *c = &default_context.voice.voices[default_context.voice.current];
    default_context.repeat.roll_arm = 0u;
    if (!c->active || c->slice < 0)
        return;
    default_context.repeat.roll_slice = c->slice;
    default_context.repeat.roll_pos = c->dir > 0.0f ? (float)b->slice[c->slice] : (float)b->slice[c->slice + 1] - 1.0f;
    default_context.repeat.roll_left = default_context.repeat.roll_len;                /* this hit has just started: the next one a roll's length on */
    default_context.repeat.roll_count = 0u;
    default_context.repeat.roll_gain = (float)(default_context.control.padset.roll_level ? default_context.control.padset.roll_level : 100u) * 0.01f;   /* the repeats begin at the level */
    if (default_context.repeat.roll_gain > 1.0f)
        default_context.repeat.roll_gain = 1.0f;
}

/* a key pressed while playing, at its snap point: its loop starts here (released already: one hit) */
static void key_snapped(brk_engine_context_t *ctx, lane_t *k, const brk_break_t *b)
{
    int32_t s = k->pending;
    k->pending = BRK_NO_SLICE;
    k->pending_wait = -1.0f;
    k->n = 0u;
    key_begin(ctx, k, b, s);
    k->left = k->steps * step_len(ctx);
    if ((ctx->scheduler.held_mask >> s) & 1u)
        k->slice = s;
    else
        key_let_go(ctx, k, b);                /* a tap: one hit */
}

/* a key pressed while playing: where it begins (brk_snap). Whole steps wait for that default_context.scheduler.step (the swing's); less than a
 * default_context.scheduler.step counts samples, straight. now_len: the default_context.scheduler.step playing's length */
static void key_snap(brk_engine_context_t *ctx, lane_t *k, const brk_break_t *b, int32_t s)
{
    float sps = (float)(b->bars * BRK_STEPS_PER_BAR) / (float)b->nslices, snap = ctx->control.snap * sps, pos, target;
    k->pending = s;
    k->pending_wait = -1.0f;
    if (!ctx->event.steps_total || !ctx->repeat.step_length) {  /* not begun yet: the first default_context.scheduler.step */
        k->pending_at = ctx->event.steps_total;
        return;
    }
    pos = (float)(ctx->event.steps_total - 1u) + ((float)ctx->repeat.step_length - ctx->timing.to_next) / (float)ctx->repeat.step_length;   /* in 16ths */
    if (snap <= 0.0f) {                  /* OFF: now */
        k->pending_wait = 0.0f;
        return;
    }
    target = snap * (float)((uint32_t)(pos / snap) + 1u);    /* the next grid point after now */
    if (snap >= 0.999f && target - (float)(uint32_t)(target + 0.001f) < 0.002f)
        k->pending_at = (uint32_t)(target + 0.5f);   /* a whole default_context.scheduler.step: on_step begins it */
    else
        k->pending_wait = (target - pos) * step_len(ctx);
}

/* a key down on lane k: playing, at its snap point; stopped (free play), now, looping while held */
static void key_press(brk_engine_context_t *ctx, lane_t *k, const brk_break_t *b, int32_t s, int playing, float sl)
{
    if (playing)
        key_snap(ctx, k, b, s);
    else {
        k->n = 0u;
        key_begin(ctx, k, b, s);
        k->left = k->steps * sl;
        k->slice = s;
    }
}

/* ---- the Slice Map: a role's slices */
/* slice s on the break's voice (the one sound playing, its fade the cut): at gain, backwards, gate % of it (and of
 * HOME's GATE, as the loop's slices), at pitch semitones; playing, it runs on into the break; stopped, it ends with its slice. A key looping
 * or a pad holding the voice (a roll, a freeze, the tape stop) keeps it: the hit is counted, not heard */
static void chop_hit(const brk_break_t *b, int32_t s, float gain, int rev, uint32_t gate, float pitch)
{
    voice_t *n;
    if (s < 0 || (uint32_t)s >= b->nslices || K0->slice >= 0 || suppressed())
        return;
    role_ev(&default_context, s);
    voice_start(&default_context, b, s, rev, -1.0f, gain);
    n = &default_context.voice.voices[default_context.voice.current];
    if (!default_context.control.playing) {  /* (dry: to the slice's end) */
        n->hi = (float)b->slice[s + 1];
        n->wrap = 0u;
    }
    {                                    /* the hit's gate times HOME's GATE (the loop's): this much, then a fade */
        float gl = (gate < 100u ? (float)gate * 0.01f : 1.0f) * default_context.control.gate;
        if (gl < 0.999f)
            n->gate_left = gl * (float)(b->slice[s + 1] - b->slice[s]);
    }
    K0->pitch = 0.0f;
    default_context.repeat.step_pitch = pitch;
}

/* a role's first slice (MIDI's drum notes): on the break's voice, at once */
static int32_t role_first(const brk_break_t *b, uint32_t role)
{
    uint8_t list[BRK_MAX_SLICES];
    uint32_t n = role_slices(default_context.role.roles, b->nslices, role, list);
    if (!n) {
        default_context.role.miss |= (uint8_t)(1u << role);
        return -1;
    }
    default_context.role.miss &= (uint8_t)~(1u << role);
    return list[0];
}
static void role_hit(const brk_break_t *b, uint32_t role)
{
    chop_hit(b, role_first(b, role), 1.0f, 0, 100u, 0.0f);
}
/* the pattern's drum lanes at this default_context.scheduler.step (bit at, the default_context.scheduler.bar's 16th): the slice they put in the loop's place, -1 none.
 * One voice, so one wins: the snare, then the kick, then the hat */
static int32_t drum_slice(const brk_break_t *b, uint32_t at)
{
    static const uint8_t ORDER[3] = {1u, 0u, 2u};
    uint32_t k;
    for (k = 0; k < 3u; k++)
        if (default_context.role.drum_lanes[ORDER[k]] >> at & 1u) {
            int32_t s = role_first(b, ORDER[k]);
            if (s >= 0)
                return s;
        }
    return -1;
}

/* DOUBLE: nothing else owns the loop's voice (a roll, TAPE STOP, a key looping or waiting) */
static int dbl_free(void)
{
    return !(default_context.scheduler.pads_now & (1u << PAD_ROLL8 | 1u << PAD_ROLL16 | 1u << PAD_ROLL32 | 1u << PAD_TAPESTOP)) &&
           K0->slice < 0 && K0->pending == BRK_NO_SLICE;
}

/* DOUBLE's hit at the virtual default_context.scheduler.step `dbl_vs`: the pattern's slice there, or the loop's own when one starts there (else
 * the voice runs on); the generator and the drum lanes keep to the real steps */
static void dbl_hit(const brk_break_t *b)
{
    uint32_t vs = default_context.dbl.virtual_step % loop_steps(b);
    const brk_step_t *p = &default_context.control.pattern[vs];
    int rev = (default_context.scheduler.pads_now >> PAD_REVERSE) & 1u;
    int32_t s;
    if (!p->on)
        return;
    s = p->slice >= 0 ? p->slice : follow_slice(b, vs);
    if (s < 0)
        return;
    if (p->flags & STEP_REVERSE)
        rev ^= 1;
    default_context.repeat.step_pitch = (float)p->pitch;
    K0->pitch = 0.0f;
    trigger(&default_context, b, fold(b, s), rev);
    default_context.repeat.step_pitch = (float)p->pitch;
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
    return 16u >> ((w & 255u) % BRK_GLT_GRIDS); /* one default_context.scheduler.bar; bit 8 is MODE, not the legacy length */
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
    return !(default_context.scheduler.pads_now & (1u << PAD_ROLL8 | 1u << PAD_ROLL16 | 1u << PAD_ROLL32 | 1u << PAD_TAPESTOP)) &&
           !DBL_HELD() && K0->slice < 0 && K0->pending == BRK_NO_SLICE;
}


/* RANDOM's roll (the default_context.scheduler.step's): the slice by the MODE, its pitch, TWIST's twist; what it did kept for the screen */
BRK_COLD static int32_t rnd_roll(const brk_break_t *b, int *rev)
{
    uint32_t w = default_context.control.random_config, mode = (w & 255u) % BRK_RND_MODES, n = b->nslices ? b->nslices : 1u;
    int32_t g = follow_slice(b, (uint32_t)default_context.scheduler.step), s;
    if (g < 0)                           /* (between the loop's own slices: the one sounding) */
        g = (int32_t)((uint32_t)default_context.scheduler.step * n / loop_steps(b));
    if (mode == RND_DRIFT) {             /* +-1 .. +-RANGE slices from the loop's, round the break */
        uint32_t r = (w >> 8) & 255u, o;
        r = r < 1u ? 1u : r > BRK_RND_RANGE ? BRK_RND_RANGE : r;
        uint32_t lo = 0u, m = n;
        if (default_context.split.active_half >= 0 && b->split && b->split < b->nslices) {   /* (one half in force: round that half) */
            lo = default_context.split.active_half ? b->split : 0u;
            m = default_context.split.active_half ? b->nslices - b->split : b->split;
        }
        g = fold(b, g);
        o = 1u + brk_rand(&default_context.scheduler.rng) % r;
        o = o < m ? o : m > 1u ? m - 1u : 0u;
        s = (int32_t)(lo + ((uint32_t)g - lo + m * BRK_RND_RANGE + ((brk_rand(&default_context.scheduler.rng) & 1u) ? o : m - o)) % m);
    } else
        s = (int32_t)(brk_rand(&default_context.scheduler.rng) % n);
    default_context.repeat.step_pitch = (float)(int32_t)((brk_randf(&default_context.scheduler.rng) * 2.0f - 1.0f) * default_context.control.padset.rnd_pitch);
    default_context.random.twist = RT_NONE;
    if (mode == RND_TWIST && brk_randf(&default_context.scheduler.rng) * 100.0f < (float)((w >> 16) & 255u)) {
        uint32_t k = brk_rand(&default_context.scheduler.rng) % 3u;
        if (k == 1u && default_context.random.last_slice < 0)
            k = 0u;
        if (k == 0u) {                   /* reversed */
            *rev ^= 1;
            default_context.random.twist = RT_REV;
        } else if (k == 1u) {            /* the last rolled slice again, a stutter */
            s = default_context.random.last_slice;
            default_context.random.twist = RT_RPT;
        } else
            default_context.random.twist = RT_RAT;
    }
    s = fold(b, s);
    if (default_context.random.twist == RT_RAT) {              /* two hits in the default_context.scheduler.step (as a default_context.scheduler.step's ratchet) */
        default_context.repeat.ratchet_count = 1u;
        default_context.repeat.ratchet_len = (float)default_context.repeat.step_length * 0.5f;
        default_context.repeat.ratchet_left = default_context.repeat.ratchet_len;
        default_context.repeat.ratchet_slice = s;
        default_context.repeat.ratchet_reverse = *rev;
        default_context.repeat.ratchet_pitch = default_context.repeat.step_pitch;
    }
    default_context.random.last_roll = default_context.event.steps_total + 1u;           /* (counted up after the default_context.scheduler.step: default_context.lifecycle.status.steps then) */
    default_context.random.grid_slice = (int8_t)fold(b, g);
    default_context.random.selected_slice = (int8_t)s;
    default_context.random.last_slice = (int8_t)s;
    default_context.random.pitch = (int8_t)default_context.repeat.step_pitch;
    return s;
}

/* GLITCH: a part begins (gs steps of the grid): its treatment, and what it does to the voice now */
static void glt_start(const brk_break_t *b, uint32_t w, uint32_t gs)
{
    uint32_t n = loop_steps(b), at = (uint32_t)default_context.scheduler.step % n, ps = brk_glitch_parts(w) * gs;
    float gp = (float)b->len * (float)at / (float)n;
    int32_t sl0 = fold(b, (int32_t)(at * b->nslices / n));
    default_context.glitch.on = 1u;
    default_context.glitch.part = (uint8_t)((default_context.event.steps_total % ps) / gs);
    default_context.glitch.kind = (uint8_t)brk_glitch_kind(w, default_context.glitch.part);
    default_context.glitch.age = 0.0f;
    default_context.glitch.length = (float)default_context.repeat.step_length * (float)gs;
    K0->pitch = 0.0f;
    default_context.repeat.step_pitch = 0.0f;
    switch (default_context.glitch.kind) {
    case GK_STUTTER:                     /* the part's first 1/32 (or 1/64), again and again */
    case GK_STUTTER2:
        default_context.glitch.repeat_interval = (float)default_context.repeat.step_length * (default_context.glitch.kind == GK_STUTTER ? 0.5f : 0.25f);
        default_context.glitch.repeat_left = default_context.glitch.repeat_interval;
        default_context.glitch.position = gp;
        default_context.glitch.slice = sl0;
        voice_start(&default_context, b, sl0, 0, gp, 1.0f);
        break;
    case GK_REVERSE: {                   /* the part played backwards, from its end to its start */
        float ge = (float)b->len * (float)(at + gs > n ? n : at + gs) / (float)n;
        int32_t se = (int32_t)(((at + gs > n ? n : at + gs) * b->nslices + n - 1u) / n) - 1;
        voice_start(&default_context, b, fold(b, se < 0 ? 0 : se), 1, ge - 1.0f, 1.0f);
        default_context.voice.voices[default_context.voice.current].lo = gp;
        break;
    }
    case GK_BEND_DOWN:                   /* from where the loop is, the pitch bent across the part */
    case GK_BEND_UP:
        trigger(&default_context, b, sl0, 0);
        break;
    default: break;                      /* CLEAN, CRUSH: the loop as it plays */
    }
}

static void on_step(brk_engine_context_t *ctx, const brk_break_t *b)
{
    uint32_t n = loop_steps(b), hl = n / 2u;
    const brk_step_t *p;
    int32_t s = BRK_NO_SLICE;
    int rev = (default_context.scheduler.pads_now >> PAD_REVERSE) & 1u;
    if (default_context.scheduler.step < 0)
        default_context.split.phrase_bar = 0u;                    /* (PLAY: the phrase from its first default_context.scheduler.bar) */
    default_context.scheduler.step = (int32_t)(((uint32_t)(default_context.scheduler.step + 1)) % n);
    if (hl && !((uint32_t)default_context.scheduler.step % hl)) {  /* a default_context.scheduler.bar line (a split's halves are its bars): the half asked for */
        uint32_t ph = default_context.control.phrase, pn = ph >> 16;
        default_context.split.active_half = b->split ? default_context.control.half_request : -1;
        if (b->split && default_context.split.active_half < 0 && pn)   /* no half latched: the PHRASE's half for this default_context.scheduler.bar */
            default_context.split.active_half = (int)((ph >> (default_context.split.phrase_bar % pn)) & 1u);
        default_context.split.phrase_bar++;
        if (default_context.split.active_half >= 0 && (uint32_t)default_context.scheduler.step / hl != (uint32_t)default_context.split.active_half)
            default_context.scheduler.step = (int32_t)((uint32_t)default_context.split.active_half * hl);   /* one half alone: round that default_context.scheduler.bar again */
    }
    if (default_context.scheduler.step == (default_context.split.active_half > 0 ? (int32_t)hl : 0))
        default_context.scheduler.bar++;
    default_context.timing.step_age = 0.0f;
    default_context.repeat.ratchet_count = 0u;
    default_context.repeat.step_pitch = 0.0f;
    if (default_context.control.padset.gate_div != 0u || !(default_context.scheduler.step & 1))
        default_context.repeat.gate_pos = 0.0f;                 /* the gate starts with the default_context.scheduler.step (1/8: every other default_context.scheduler.step) */
    if (K1->pending != BRK_NO_SLICE && K1->pending_wait < 0.0f && default_context.event.steps_total >= K1->pending_at)
        key_snapped(ctx, K1, b);              /* the layer's snap point (the pads leave it alone) */
    if ((default_context.dbl.arm || default_context.dbl.on) && DBL_HELD() && dbl_free()) {   /* DOUBLE: R hits a default_context.scheduler.step */
        uint32_t r = 2u + default_context.control.padset.dbl_rate % BRK_DBL_RATES;
        default_context.dbl.arm = 0u;
        default_context.dbl.on = 1u;
        default_context.dbl.virtual_step = (uint32_t)default_context.scheduler.step * r;
        default_context.dbl.remaining = r - 1u;
        default_context.dbl.hit_length = (float)default_context.repeat.step_length / (float)r;
        default_context.dbl.hit_left = default_context.dbl.hit_length;
        default_context.repeat.ratchet_count = 0u;
        dbl_hit(b);
        return;
    }
    default_context.dbl.remaining = 0u;
    if (((default_context.scheduler.pads_now >> PAD_GLITCH) & 1u) && !(default_context.control.glitch_config & BRK_GLT_MODE_CHROMATIC) && glt_free()) { /* GLITCH: a part on the grid */
        uint32_t w = default_context.control.glitch_config, gs = 1u << ((w & 255u) % BRK_GLT_GRIDS);
        if (!(default_context.event.steps_total % gs))
            glt_start(b, w, gs);
        if (default_context.glitch.on && default_context.glitch.kind != GK_CLEAN && default_context.glitch.kind != GK_CRUSH)
            return;                      /* the part owns the voice */
    } else
        default_context.glitch.on = 0u;
    if (suppressed())
        return;
    p = &default_context.control.pattern[default_context.scheduler.step];
    if (K0->pending != BRK_NO_SLICE && K0->pending_wait < 0.0f && default_context.event.steps_total >= K0->pending_at) {   /* the snap */
        key_snapped(ctx, K0, b);
        if (default_context.repeat.roll_arm)
            roll_begin(b);
        return;
    }
    if (K0->slice >= 0) {                /* a key looping owns the voice: the sequencer counts on, quiet */
        if (default_context.repeat.roll_arm)
            roll_begin(b);
        return;
    }
    if ((s = drum_slice(b, default_context.event.steps_total & 15u)) >= 0) {   /* the pattern's drum lanes: their slice in the loop's place */
        default_context.repeat.step_pitch = 0.0f;
    } else if (((default_context.scheduler.pads_now >> PAD_RANDOM) & 1u) && brk_randf(&default_context.scheduler.rng) < default_context.control.padset.rnd_amount) {
        s = rnd_roll(b, &rev);           /* a random slice (by the MODE), a random pitch for it */
    } else {
        int32_t f;
        if (!p->on)
            return;
        if (p->prob < 100u && brk_randf(&default_context.scheduler.rng) * 100.0f >= (float)p->prob)
            return;
        f = follow_slice(b, (uint32_t)default_context.scheduler.step);
        if (p->slice >= 0)
            s = p->slice;
        else if (f >= 0)
            s = generate(b, f);
        else
            return;
        s = fold(b, s);
        if (p->flags & STEP_REVERSE)
            rev ^= 1;
        default_context.repeat.step_pitch = (float)p->pitch;
        if (p->ratchet > 1u) {           /* the default_context.scheduler.step's ratchet: the rest of the hits inside the default_context.scheduler.step */
            default_context.repeat.ratchet_count = p->ratchet - 1u;
            default_context.repeat.ratchet_len = (float)default_context.repeat.step_length / (float)p->ratchet;
            default_context.repeat.ratchet_left = default_context.repeat.ratchet_len;
            default_context.repeat.ratchet_slice = s;
            default_context.repeat.ratchet_reverse = rev;
            default_context.repeat.ratchet_pitch = default_context.repeat.step_pitch;
        }
    }
    K0->pitch = 0.0f;                    /* the loop's own sound now, not a key's */
    {
        float keep = default_context.repeat.step_pitch;         /* (trigger leaves it; the random default_context.scheduler.step set its own) */
        trigger(&default_context, b, s, rev);
        default_context.repeat.step_pitch = keep;
    }
    if (default_context.repeat.roll_arm)
        roll_begin(b);
}

/* pads pressed and let go since the last render */
static void pads_changed(const brk_break_t *b, uint32_t now, float sl)
{
    uint32_t on = now & ~default_context.scheduler.pads_now, off = default_context.scheduler.pads_now & ~now;
    voice_t *c = &default_context.voice.voices[default_context.voice.current];
    uint32_t rolls = now & (1u << PAD_ROLL8 | 1u << PAD_ROLL16 | 1u << PAD_ROLL32), k;
    default_context.scheduler.pads_now = now;
    for (k = 0; k < 3u; k++)             /* the roll pad pressed last sets the rate */
        if ((on >> k) & 1u)
            default_context.repeat.roll_pad = (int32_t)k;
    if (default_context.repeat.roll_pad < 0 || !((rolls >> default_context.repeat.roll_pad) & 1u))
        for (default_context.repeat.roll_pad = -1, k = 0; k < 3u; k++)
            if ((rolls >> k) & 1u)
                default_context.repeat.roll_pad = (int32_t)k;
    if (rolls) {
        default_context.repeat.roll_len = ROLL_STEPS[default_context.control.padset.roll_div[default_context.repeat.roll_pad] % BRK_ROLL_DIVS] * sl;
        if (default_context.repeat.roll_slice < 0 && !default_context.repeat.roll_arm) {
            if (default_context.control.playing)
                default_context.repeat.roll_arm = 1u;           /* on the grid: from the next default_context.scheduler.step */
            else if (c->active) {        /* free play: from the slice's start, now */
                roll_begin(b);
                default_context.repeat.roll_left = 0.0f;
            }
        }
    } else {
        default_context.repeat.roll_slice = -1;
        default_context.repeat.roll_arm = 0u;
    }
    if (on & 1u << PAD_REVERSE && c->active) {   /* reverse flips the voice playing now */
        c->dir = -1.0f;
        c->lo = (float)b->slice[c->slice];
    }
    if (off & 1u << PAD_REVERSE && c->active) {
        c->dir = 1.0f;
        c->hi = (float)b->len;
    }
    if (on & 1u << PAD_HALF) {           /* HALF SPEED: HALF, or DOUBLE on the grid from the next default_context.scheduler.step (stopped: SPEED's
                                          * speed alone) */
        default_context.modifier.half_double_latched = (uint8_t)(default_context.control.half_mode != 0);
        default_context.dbl.arm = (uint8_t)(default_context.modifier.half_double_latched && default_context.control.playing);
    }
    if (off & 1u << PAD_HALF)
        default_context.dbl.arm = default_context.dbl.on = 0u, default_context.dbl.remaining = 0u;
    if (off & 1u << PAD_GLITCH)          /* GLITCH let go: the loop's from the next default_context.scheduler.step (it counted on) */
        default_context.glitch.on = 0u;
    if (on & 1u << PAD_TAPESTOP && default_context.control.padset.stop_mode == STOP_SCRATCH) {   /* SCRATCH: the hand on the record */
        if (!c->active && b->nslices) {  /* (nothing sounding: the record where the break last was) */
            voice_start(&default_context, b, default_context.scheduler.last_slice >= 0 && (uint32_t)default_context.scheduler.last_slice < b->nslices ? default_context.scheduler.last_slice : 0, 0, -1.0f, 1.0f);
            c = &default_context.voice.voices[default_context.voice.current];
        }
        c->lo = 0.0f;
        c->hi = (float)b->len;
        c->dir = 1.0f;
        c->loop = 0;
        c->wrap = 1u;
        c->gate_left = -1.0f;
        default_context.scratch.on = 1u;
        default_context.scratch.initializing = 1u;
        default_context.scratch.jog_origin = default_context.control.jog;
        default_context.scratch.target = default_context.scratch.position = default_context.scratch.record_position = 0.0f;
        default_context.modifier.tape_speed = 1.0f;
    }
    if (off & 1u << PAD_TAPESTOP && default_context.scratch.on) {   /* let go: it spins back up; stopped, it fades away */
        default_context.scratch.on = 2u;
        if (!default_context.control.playing && c->active) {
            c->amp_to = 0.0f;
            c->amp_step = c->amp / FADE_OUT + 1e-6f;
        }
    }
}

static inline float grain_at(brk_engine_context_t *ctx, const brk_break_t *b, float p)   /* (round the break: a loop's grains run on) */
{
    float n = (float)b->len;
    if (p >= n)
        p -= n;
    else if (p < 0.0f)
        p += n;
    return hermite(ctx, b, p);
}

/* one sample of a voice: inc its speed, pf the pitch to read it at (1: as it runs). KEEP LENGTH with a pitch: two
 * grains half a cycle apart, each a triangle (the two sum to one), each reading pf times as fast from where the voice
 * was when it began; a grain begins again at the foot of its triangle, so nothing clicks */
static void voice_tick(brk_engine_context_t *ctx, const brk_break_t *b, voice_t *o, float inc, float pf, float *acc, float *ea, float *va)
{
    float x;
    if (!o->active)
        return;
    if (pf > 0.9999f && pf < 1.0001f)
        x = hermite(ctx, b, o->pos);
    else {
        float g = ctx->control.grain, half = 0.5f * g, ph0 = o->g_age / g, ph1 = ph0 + 0.5f, grain_step = inc * pf * o->dir;
        float w0, w1, age;
        if (ph1 >= 1.0f)
            ph1 -= 1.0f;
        w0 = 1.0f - (ph0 > 0.5f ? 2.0f * ph0 - 1.0f : 1.0f - 2.0f * ph0);
        w1 = 1.0f - (ph1 > 0.5f ? 2.0f * ph1 - 1.0f : 1.0f - 2.0f * ph1);
        x = grain_at(ctx, b, o->g_pos[0]) * w0 + grain_at(ctx, b, o->g_pos[1]) * w1;
        o->g_pos[0] += grain_step;
        o->g_pos[1] += grain_step;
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
    default_context.layer.source[i].d = 0;                     /* (the render lets go first) */
    default_context.layer.generation++;
    for (k = 0; k < BRK_LY_LOOPS; k++)   /* its marks after the other loops' */
        if (k != i && default_context.layer.source[k].d)
            ck0 = ck0 > default_context.layer.source[k].ck0 + (default_context.layer.source[k].len + OV_CK - 1u) / OV_CK ? ck0
                  : default_context.layer.source[k].ck0 + (default_context.layer.source[k].len + OV_CK - 1u) / OV_CK;
    if (!adpcm || len < OVB || !bars || ck0 + (len + OV_CK - 1u) / OV_CK > LY_NCK)
        return;
    for (at = 0; at < len; at += OVB) {
        if (!(at % OV_CK))
            default_context.layer.checkpoints[ck0 + at / OV_CK] = st;
        adpcm_decode(&st, adpcm + at / 2u, tmp, len - at < OVB ? len - at : OVB);
    }
    default_context.layer.source[i].len = len;
    default_context.layer.source[i].bars = bars;
    default_context.layer.source[i].ck0 = ck0;
    default_context.layer.source[i].d = adpcm;
    default_context.layer.generation++;
}
BRK_COLD void brk_ly_loop_cfg(uint32_t i, uint32_t cfg) { if (i < BRK_LY_LOOPS) default_context.layer.loop_config[i] = cfg; }
void brk_ly_want(uint32_t i, int on, uint32_t q)
{
    if (i < BRK_LY_LOOPS)
        default_context.layer.loop_want[i] = ((default_context.layer.loop_want[i] >> 8) + 1u) << 8 | (q & 3u) << 1 | (on != 0);
}
void brk_ly_restart(uint32_t i)
{
    if (i < BRK_LY_LOOPS)
        default_context.layer.loop_restart[i]++;
}
BRK_COLD void brk_ly_shot(uint32_t i, const uint8_t *adpcm, uint32_t len, uint32_t rate, uint32_t bpm_x100)
{
    if (i >= BRK_LY_SHOTS)
        return;
    default_context.layer.shot_sources[i].d = 0;
    default_context.layer.shot_sources[i].len = len;
    default_context.layer.shot_sources[i].rate = rate >= 4000u && rate <= 48000u ? rate : 22050u;
    default_context.layer.shot_sources[i].bpm_x100 = bpm_x100;
    if (adpcm && len >= 2u)
        default_context.layer.shot_sources[i].d = adpcm;
}
BRK_COLD void brk_ly_shot_cfg(uint32_t i, uint32_t cfg) { if (i < BRK_LY_SHOTS) default_context.layer.shot_config[i] = cfg; }
BRK_COLD void brk_ly_shot_instrument(uint32_t i, int chromatic, uint8_t root, uint8_t attack, uint8_t decay, uint8_t sustain, uint8_t release)
{
    if (i >= BRK_LY_SHOTS) return;
    default_context.layer.instruments[i].chromatic = chromatic ? 1u : 0u; default_context.layer.instruments[i].root = root & 127u;
    default_context.layer.instruments[i].attack = attack & 127u; default_context.layer.instruments[i].decay = decay & 127u;
    default_context.layer.instruments[i].sustain = sustain & 127u; default_context.layer.instruments[i].release = release & 127u;
}
void brk_ly_note(uint32_t i, uint8_t note, int down)
{
    if (i >= BRK_LY_SHOTS || default_context.layer.shot_queue_write - default_context.layer.shot_queue_read >= SQ_LEN) return;
    default_context.layer.shot_queue[default_context.layer.shot_queue_write % SQ_LEN] = (uint16_t)(i | (down ? 16u : 0u) | ((uint16_t)(note & 127u) << 5));
    default_context.layer.shot_queue_write++;
}
void brk_ly_hit(uint32_t i, int down)
{
    if (i >= BRK_LY_SHOTS || default_context.layer.shot_queue_write - default_context.layer.shot_queue_read >= SQ_LEN)
        return;
    default_context.layer.shot_queue[default_context.layer.shot_queue_write % SQ_LEN] = (uint16_t)(i | (down ? 16u : 0u) | ((uint16_t)(default_context.layer.instruments[i].root & 127u) << 5));
    default_context.layer.shot_queue_write++;
}
BRK_COLD void brk_ly_voices(uint32_t loops, uint32_t shots)
{
    loops = loops < 1u ? 1u : loops > BRK_LY_LV ? BRK_LY_LV : loops;
    shots = shots < 1u ? 1u : shots > BRK_LY_SV ? BRK_LY_SV : shots;
    default_context.layer.voice_config = loops | shots << 4;
}
BRK_COLD void brk_ly_gain(float loops, float shots) { default_context.layer.loop_gain = loops; default_context.layer.shot_gain = shots; }
BRK_COLD void brk_ly_stop(void) { default_context.layer.stop = 1u; }
BRK_COLD void brk_ly_clear(void)
{
    uint32_t i;
    for (i = 0; i < BRK_LY_LOOPS; i++)
        default_context.layer.source[i].d = 0;
    for (i = 0; i < BRK_LY_SHOTS; i++)
        default_context.layer.shot_sources[i].d = 0;
    default_context.layer.generation++;
}
void brk_ly_status(brk_ly_status_t *s) { *s = default_context.lifecycle.layer_status; }

/* the overlay of 1.7 (PRD_PACKS 7): loop 0, all of it on its bars, on whenever PLAY plays */
BRK_COLD void brk_overlay(const uint8_t *adpcm, uint32_t len, uint32_t bars)
{
    brk_ly_loop_cfg(0u, BRK_LY_LCFG(100u, 0, 0u, 16u, LYQ_NOW, 1u));
    brk_ly_loop(0u, adpcm, len, bars);
    brk_ly_want(0u, 1, LYQ_NOW);
}
void brk_overlay_on(int on) { default_context.lifecycle.overlay_enable = on != 0; }
void brk_overlay_out(float *o) { default_context.layer.overlay_output = o; }
void brk_shots_out(float *o) { default_context.layer.shot_output = o; }

/* a loop's window: its first default_context.scheduler.bar and its bars (cfg), inside the loop */
static uint32_t ly_win(uint32_t i, uint32_t *wl)
{
    uint32_t c = default_context.layer.loop_config[i], bars = default_context.layer.source[i].bars, ws = c >> 14 & 15u, w = (c >> 18 & 15u) + 1u;
    if (ws >= bars)
        ws = 0u;
    if (w > bars - ws)
        w = bars - ws;
    *wl = w;
    return ws;
}
/* loop i's place at the default_context.scheduler.bar line beginning now: its window's default_context.scheduler.bar for the transport's default_context.scheduler.bar */
static void ly_bar(uint32_t i, uint32_t bar_n)
{
    uint32_t wl, ws = ly_win(i, &wl);
    if (default_context.layer.source[i].d)
        default_context.layer.loops[i].pos = (float)(ws + bar_n % wl) * (float)default_context.layer.source[i].len / (float)default_context.layer.source[i].bars;
}
static ly_shot_t *ly_start_shot(uint32_t s, uint32_t note)
{
    uint32_t c = default_context.layer.shot_config[s], nv = default_context.layer.voice_config >> 4, v, best = 0u, ch = c >> 20 & 7u;
    ly_shot_t *o;
    float sec;
    if (!default_context.layer.shot_sources[s].d)
        return 0;
    best = nv < BRK_LY_SV ? nv : BRK_LY_SV;
    for (v = 0; v < nv && v < BRK_LY_SV; v++) {   /* a transition fill owns its voice until its last sample */
        ly_shot_t *x = &default_context.layer.shots[v];
        if (default_context.handoff.cut_active_shot >= 0 && x->shot == default_context.handoff.cut_active_shot)
            continue;
        if (x->shot >= 0 && ((x->shot == (int8_t)s && (!default_context.layer.instruments[s].chromatic || x->note == (uint8_t)note)) ||
            (ch && (default_context.layer.shot_config[x->shot] >> 20 & 7u) == ch)))
            x->rel = 1u;
    }
    for (v = 0; v < nv && v < BRK_LY_SV; v++) {   /* a free voice, else the oldest non-transition voice */
        if (default_context.handoff.cut_active_shot >= 0 && default_context.layer.shots[v].shot == default_context.handoff.cut_active_shot)
            continue;
        if (default_context.layer.shots[v].shot < 0) {
            best = v;
            break;
        }
        if (best >= BRK_LY_SV || (int32_t)(default_context.layer.shots[v].age - default_context.layer.shots[best].age) < 0)
            best = v;
    }
    if (best >= BRK_LY_SV)
        return 0;                         /* the fill is the only allowed shot voice */
    o = &default_context.layer.shots[best];
    default_context.lifecycle.layer_status.starts++;
    o->shot = (int8_t)s;
    o->pos = 0.0f;
    o->amp = 0.0f;
    o->chromatic = default_context.layer.instruments[s].chromatic ? 1u : 0u;
    o->root = default_context.layer.instruments[s].root & 127u;
    o->note = (uint8_t)(note & 127u);
    o->sustain = default_context.layer.instruments[s].sustain & 127u;
    o->env_stage = o->chromatic ? 1u : 0u;
    o->env = o->chromatic ? 0.0f : 1.0f;
    o->env_a = 1.0f / (float)((uint32_t)(1u + default_context.layer.instruments[s].attack * default_context.layer.instruments[s].attack * 2000u / 16129u) * BRK_SR / 1000u);
    o->env_d = (1.0f - (float)o->sustain / 127.0f) / (float)((uint32_t)(1u + default_context.layer.instruments[s].decay * default_context.layer.instruments[s].decay * 2000u / 16129u) * BRK_SR / 1000u);
    o->env_r = 1.0f / (float)((uint32_t)(5u + default_context.layer.instruments[s].release * default_context.layer.instruments[s].release * 3000u / 16129u) * BRK_SR / 1000u);
    o->held = 1u;
    o->rel = 0u;
    o->cut = (uint8_t)(c >> 25 & 1u);
    o->age = default_context.lifecycle.render_count;
    o->dec.b0 = LY_NONE;
    sec = (c >> 13 & 31u) ? 0.03f * brk_exp2f_c((float)(31u - (c >> 13 & 31u)) * 0.25f) : 0.0f;
    o->dk = sec > 0.0f ? brk_exp2f_c(-1.4427f / (sec * (float)BRK_SR)) : 1.0f;
    o->inc = (float)default_context.layer.shot_sources[s].rate / (float)BRK_SR * brk_exp2f_c((float)((int32_t)(c >> 7 & 63u) - 24 + (o->chromatic ? (int32_t)o->note - (int32_t)o->root : 0)) * (1.0f / 12.0f));
    if (default_context.layer.shot_sources[s].bpm_x100 >= 4000u)     /* a tempo: it follows the tempo (a fill) */
        o->inc *= default_context.control.tempo * 100.0f / (float)default_context.layer.shot_sources[s].bpm_x100;
    return o;
}
/* the keys of the shots, and the voices for the loops: at each render's start */
static void ly_block(int playing)
{
    uint32_t i, v, nlv = default_context.layer.voice_config & 15u, nsv = default_context.layer.voice_config >> 4;
    if (default_context.layer.stop) {                      /* flash write requested: stop new triggers, then let the render fade */
        default_context.layer.stop = 0u;
        default_context.layer.shot_queue_read = default_context.layer.shot_queue_write;
        for (i = 0; i < BRK_LY_LOOPS; i++) {
            default_context.layer.loops[i].on = default_context.layer.loops[i].pon = default_context.layer.loops[i].pend = 0u;
        }
        for (v = 0; v < BRK_LY_SV; v++) {
            default_context.layer.pending_shots[v].shot = -1;
            if (default_context.layer.shots[v].shot >= 0) {
                default_context.layer.shots[v].held = 0u;
                default_context.layer.shots[v].rel = 1u;
            }
        }
    }
    if (default_context.layer.generation != default_context.layer.generation_seen) {       /* new sources: every voice from its mark again */
        default_context.layer.generation_seen = default_context.layer.generation;
        for (v = 0; v < BRK_LY_LV; v++)
            default_context.layer.loop_decoders[v].b0 = LY_NONE;
        for (i = 0; i < BRK_LY_LOOPS; i++)
            ly_bar(i, default_context.event.steps_total ? (default_context.event.steps_total - 1u) >> 4 : 0u);
        for (v = 0; v < BRK_LY_SV; v++)
            if (default_context.layer.shots[v].shot >= 0 && (!default_context.layer.shot_sources[default_context.layer.shots[v].shot].d || default_context.layer.shots[v].shot == default_context.handoff.cut_active_shot)) {
                if (default_context.layer.shots[v].shot == default_context.handoff.cut_active_shot)
                    default_context.handoff.cut_complete = 1u;        /* a pack/source refresh completes the handoff instead of stranding it */
                default_context.layer.shots[v].shot = -1;
            }
    }
    for (i = 0; i < BRK_LY_LOOPS; i++) { /* the main loop's wants: at once, or at their point (stopped: at once) */
        uint32_t w = default_context.layer.loop_want[i];
        if (w >> 8 != default_context.layer.loop_want_seen[i]) {
            uint32_t j, q;
            default_context.layer.loop_want_seen[i] = w >> 8;
            default_context.layer.loops[i].pon = (uint8_t)(w & 1u);
            default_context.layer.loops[i].pq = (uint8_t)(w >> 1 & 3u);
            default_context.layer.loops[i].pend = 1u;
            if (default_context.layer.loops[i].pon) {
                uint32_t group = default_context.layer.loop_config[i] >> 26 & 3u;
                for (j = 0; j < BRK_LY_LOOPS; j++) {
                    if (j == i || (default_context.layer.loop_config[j] >> 26 & 3u) != group ||
                        (!default_context.layer.loops[j].on && !(default_context.layer.loops[j].pend && default_context.layer.loops[j].pon)))
                        continue;
                    q = default_context.layer.loops[i].pq;
                    if (!playing || !q)
                        default_context.layer.loops[j].on = default_context.layer.loops[j].pon = default_context.layer.loops[j].pend = 0u;
                    else {
                        default_context.layer.loops[j].pon = 0u;
                        default_context.layer.loops[j].pq = (uint8_t)q;
                        default_context.layer.loops[j].pend = 1u;
                    }
                }
            }
            if (!playing || !default_context.layer.loops[i].pq || default_context.layer.loops[i].pon == default_context.layer.loops[i].on) {
                default_context.layer.loops[i].pend = 0u;
                if (default_context.layer.loops[i].pon && !default_context.layer.loops[i].on)
                    default_context.layer.loops[i].age = default_context.lifecycle.render_count;
                default_context.layer.loops[i].on = default_context.layer.loops[i].pon;
            }
        }
        if (default_context.layer.loop_restart[i] != default_context.layer.loop_restart_seen[i]) {
            default_context.layer.loop_restart_seen[i] = default_context.layer.loop_restart[i];
            default_context.layer.loops[i].pon = 1u;
            default_context.layer.loops[i].pq = LYQ_BAR;
            default_context.layer.loops[i].pend = (uint8_t)playing;
            default_context.layer.loops[i].restart = 1u;
            if (!playing) {
                default_context.layer.loops[i].on = 1u;
                default_context.layer.loops[i].restart = 0u;
                ly_bar(i, 0u);
            }
        }
    }
    for (v = 0; v < BRK_LY_LV; v++)      /* a voice quiet whose loop is off (or beyond the voices allowed): free */
        if (default_context.layer.loop_voice_map[v] >= 0) {
            ly_loop_t *l = &default_context.layer.loops[default_context.layer.loop_voice_map[v]];
            if ((!l->on || !default_context.layer.source[default_context.layer.loop_voice_map[v]].d || v >= nlv) && l->amp <= 0.0f) {
                l->vox = -1;
                default_context.layer.loop_voice_map[v] = -1;
            } else if (v >= nlv)
                l->on = 0u;
        }
    for (i = 0; i < BRK_LY_LOOPS; i++) { /* a loop on without a voice: a free one, else the oldest gives its up */
        ly_loop_t *l = &default_context.layer.loops[i];
        int32_t old = -1;
        if (!l->on || l->vox >= 0 || !default_context.layer.source[i].d)
            continue;
        for (v = 0; v < nlv; v++)
            if (default_context.layer.loop_voice_map[v] < 0)
                break;
        if (v < nlv) {
            default_context.layer.loop_voice_map[v] = (int8_t)i;
            l->vox = (int8_t)v;
            l->amp = 0.0f;
            default_context.layer.loop_decoders[v].b0 = LY_NONE;
            continue;
        }
        for (v = 0; v < nlv; v++)
            if (default_context.layer.loops[default_context.layer.loop_voice_map[v]].on &&
                (old < 0 || (int32_t)(default_context.layer.loops[default_context.layer.loop_voice_map[v]].age - default_context.layer.loops[default_context.layer.loop_voice_map[old]].age) < 0))
                old = (int32_t)v;
        if (old >= 0 && (int32_t)(default_context.layer.loops[default_context.layer.loop_voice_map[old]].age - l->age) < 0)
            default_context.layer.loops[default_context.layer.loop_voice_map[old]].on = 0u;   /* (it fades, then its voice is this one's) */
    }
    while (default_context.layer.shot_queue_read != default_context.layer.shot_queue_write) {               /* the shots' keys */
        uint32_t e = default_context.layer.shot_queue[default_context.layer.shot_queue_read % SQ_LEN], s = e & 15u, note = e >> 5 & 127u, q = default_context.layer.shot_config[s] >> 23 & 3u, md = default_context.layer.shot_config[s] >> 18 & 3u;
        default_context.layer.shot_queue_read++;
        if (e & 16u) {
            if (!playing || q == SHQ_NOW)
                ly_start_shot(s, note);
            else {
                for (v = 0; v < BRK_LY_SV; v++)
                    if (default_context.layer.pending_shots[v].shot < 0 || (default_context.layer.pending_shots[v].shot == (int8_t)s && default_context.layer.pending_shots[v].note == (uint8_t)note))
                        break;
                if (v < BRK_LY_SV) {
                    default_context.layer.pending_shots[v].shot = (int8_t)s;
                    default_context.layer.pending_shots[v].q = (uint8_t)q;
                    default_context.layer.pending_shots[v].note = (uint8_t)note;
                }
            }
        } else {
            for (v = 0; v < BRK_LY_SV; v++) {
                if (default_context.layer.shots[v].shot == (int8_t)s && (!default_context.layer.shots[v].chromatic || default_context.layer.shots[v].note == (uint8_t)note))
                    default_context.layer.shots[v].held = 0u;
                if (default_context.layer.pending_shots[v].shot == (int8_t)s && default_context.layer.pending_shots[v].note == (uint8_t)note && (md != SHM_ONE || default_context.layer.instruments[s].chromatic))
                    default_context.layer.pending_shots[v].shot = -1;   /* (let go before its point: never heard) */
            }
        }
    }
    for (v = nsv; v < BRK_LY_SV; v++)    /* the voices beyond those allowed: quiet */
        if (default_context.layer.shots[v].shot >= 0)
            default_context.layer.shots[v].rel = 1u;
}
/* a default_context.scheduler.step begins (playing): the loops' and shots' points, the loops on their bars */
static void ly_step(uint32_t st)
{
    uint32_t i, wl, e = default_context.scheduler.step >= 0 && default_context.scheduler.step < (int32_t)BRK_MAX_STEPS ? default_context.control.pattern[default_context.scheduler.step].rsv[0] : 0u;
    for (i = 0; i < BRK_LY_SV; i++)      /* the pattern's last hit (GATE, LOOP): a default_context.scheduler.step long */
        if (default_context.layer.shots[i].held == 2u)
            default_context.layer.shots[i].held = 0u;
    if (e > BRK_EV_SHOT0 + BRK_LY_SHOTS && e <= BRK_EV_OFF0 + BRK_LY_LOOPS) {   /* a loop on (its group's others
                                          * off) or off, here: the default_context.scheduler.step is its point */
        uint32_t j = (e - BRK_EV_SHOT0 - BRK_LY_SHOTS - 1u) % BRK_LY_LOOPS, on = e <= BRK_EV_ON0 + BRK_LY_LOOPS,
                 g = default_context.layer.loop_config[j] >> 26 & 3u;
        if (on)
            for (i = 0; i < BRK_LY_LOOPS; i++)
                if (i != j && (default_context.layer.loop_config[i] >> 26 & 3u) == g)
                    default_context.layer.loops[i].on = default_context.layer.loops[i].pon = default_context.layer.loops[i].pend = 0u;
        if (on && !default_context.layer.loops[j].on)
            default_context.layer.loops[j].age = default_context.lifecycle.render_count;
        default_context.layer.loops[j].on = default_context.layer.loops[j].pon = (uint8_t)on;
        default_context.layer.loops[j].pend = 0u;
    }
    for (i = 0; i < BRK_LY_LOOPS; i++) {
        ly_loop_t *l = &default_context.layer.loops[i];
        if (l->pend) {
            uint32_t q = l->pq;
            ly_win(i, &wl);
            if ((q == LYQ_BEAT && !(st & 3u)) || (q == LYQ_BAR && !(st & 15u)) ||
                (q == LYQ_LOOP && !(st % (16u * (default_context.layer.source[i].d ? wl : 1u))))) {
                l->pend = 0u;
                if (l->pon && !l->on)
                    l->age = default_context.lifecycle.render_count;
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
        if (default_context.layer.pending_shots[i].shot >= 0 && (default_context.layer.pending_shots[i].q == SHQ_16 || !(st & 3u))) {
            ly_start_shot((uint32_t)default_context.layer.pending_shots[i].shot, default_context.layer.pending_shots[i].note);
            default_context.layer.pending_shots[i].shot = -1;
        }
    if (e > BRK_EV_SHOT0 && e <= BRK_EV_SHOT0 + BRK_LY_SHOTS) {   /* the pattern's shot: at once (the default_context.scheduler.step is its
                                          * point), let go at the next default_context.scheduler.step */
        ly_shot_t *o = ly_start_shot(e - BRK_EV_SHOT0 - 1u, default_context.layer.instruments[e - BRK_EV_SHOT0 - 1u].root);
        if (o)
            o->held = 2u;
    }
}
/* one sample of the layer (and the break's cut), the transport's speed sp (HALF and the tape) */
static float ly_sample(int playing, float sl, float half, float tape_speed)
{
    float y = 0.0f, ys = 0.0f, cut = 1.0f;
    uint32_t i, v, nsv = default_context.layer.voice_config >> 4;
    for (i = 0; i < BRK_LY_LOOPS; i++) {
        ly_loop_t *l = &default_context.layer.loops[i];
        const uint8_t *d = default_context.layer.source[i].d;
        uint32_t c = default_context.layer.loop_config[i];
        if (!d)
            continue;
        if (l->vox >= 0) {
            float want = l->on && playing && default_context.lifecycle.overlay_enable ? (float)(c & 127u) * 0.01f : 0.0f, x;
            int32_t f = (int32_t)(c >> 7 & 127u) - 50;
            uint32_t len = default_context.layer.source[i].len, ip;
            l->amp += l->amp < want ? LY_FADE : l->amp > want ? -LY_FADE : 0.0f;
            if (l->amp < 0.0f || (want <= 0.0f && l->amp < LY_FADE))
                l->amp = l->amp < 0.0f || want <= 0.0f ? 0.0f : l->amp;
            if (l->amp > 0.0f) {
                ly_dec_t *dv = &default_context.layer.loop_decoders[l->vox];
                const adpcm_state_t *ck = default_context.layer.checkpoints + default_context.layer.source[i].ck0;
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
            l->pos += (float)default_context.layer.source[i].len / ((float)default_context.layer.source[i].bars * 16.0f * sl) * half * tape_speed;
    }
    for (v = 0; v < BRK_LY_SV; v++) {
        ly_shot_t *o = &default_context.layer.shots[v];
        if (v >= nsv && o->shot != default_context.handoff.cut_active_shot)
            continue;                /* keep a transition fill alive if the user lowers the shot voice count */
        uint32_t c, len, ip, md;
        const uint8_t *d;
        float x, fr;
        if (o->shot < 0)
            continue;
        c = default_context.layer.shot_config[o->shot];
        d = default_context.layer.shot_sources[o->shot].d;
        len = default_context.layer.shot_sources[o->shot].len;
        md = c >> 18 & 3u;
        if (!d) {
            if (default_context.handoff.cut_active_shot == o->shot)
                default_context.handoff.cut_complete = 1u;            /* pack removal cannot strand a muted break transition */
            o->shot = -1;
            continue;
        }
        if (o->shot == default_context.handoff.cut_active_shot)
            o->rel = 0u;                  /* a queued break handoff must not be stranded by STOP / choke */
        if (o->chromatic) {
            if ((o->rel || !o->held) && o->env_stage != 3u) {
                uint32_t rs = (uint32_t)(5u + default_context.layer.instruments[(uint32_t)o->shot].release * default_context.layer.instruments[(uint32_t)o->shot].release * 3000u / 16129u) * BRK_SR / 1000u;
                o->env_stage = 3u; o->env_r = o->env / (float)(rs ? rs : 1u);
            }
            if (o->env_stage == 1u) { o->env += o->env_a; if (o->env >= 1.0f) { o->env = 1.0f; o->env_stage = 2u; } }
            else if (o->env_stage == 2u) { o->env -= o->env_d; if (o->env <= (float)o->sustain / 127.0f) { o->env = (float)o->sustain / 127.0f; o->env_stage = 0u; } }
            else if (o->env_stage == 3u) { o->env -= o->env_r; if (o->env <= 0.0f) { o->env = 0.0f; if (default_context.handoff.cut_active_shot == o->shot) default_context.handoff.cut_complete = 1u; o->shot = -1; continue; } }
            if (o->amp < 1.0f) o->amp = o->amp + 0.05f > 1.0f ? 1.0f : o->amp + 0.05f;
        } else if (o->rel || (!o->held && md != SHM_ONE)) {
            o->amp -= LY_FADE;
            if (o->amp <= 0.0f) {
                if (default_context.handoff.cut_active_shot == o->shot)
                    default_context.handoff.cut_complete = 1u;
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
        o->pos += o->inc * default_context.modifier.tape_speed * (default_context.layer.shot_sources[o->shot].bpm_x100 >= 4000u ? half : 1.0f);
        if (o->pos >= (float)len) {
            if (md == SHM_LOOP && (o->held || (o->chromatic && o->env_stage == 3u)) && !o->rel) {
                o->pos -= (float)len;
                o->dec.b0 = LY_NONE;
                if (!o->chromatic) o->env = 1.0f;
                else if (o->env_stage == 0u) o->env = (float)o->sustain / 127.0f;
            } else {
                if (default_context.handoff.cut_active_shot == o->shot)
                    default_context.handoff.cut_complete = 1u;
                o->shot = -1;
            }
        }
    }
    default_context.layer.cut += cut > default_context.layer.cut ? LY_FADE : cut < default_context.layer.cut ? -LY_FADE : 0.0f;
    if (default_context.layer.cut < 0.0f)
        default_context.layer.cut = 0.0f;
    if (default_context.layer.cut > 1.0f)
        default_context.layer.cut = 1.0f;
    default_context.layer.loop_level += (default_context.layer.loop_gain - default_context.layer.loop_level) * 0.002f;
    default_context.layer.shot_level += (default_context.layer.shot_gain - default_context.layer.shot_level) * 0.002f;
    default_context.layer.overlay_sample = ys * default_context.layer.shot_level;               /* (the shots alone, for brk_shots_out) */
    return y * default_context.layer.loop_level + default_context.layer.overlay_sample;
}
static void ly_status(void)
{
    uint32_t i, wl, v;
    default_context.lifecycle.layer_status.on = default_context.lifecycle.layer_status.pend = default_context.lifecycle.layer_status.busy = 0u;
    for (i = 0; i < BRK_LY_LOOPS; i++) {
        uint32_t ws = ly_win(i, &wl);
        float a = default_context.layer.source[i].d ? (float)default_context.layer.source[i].len / (float)default_context.layer.source[i].bars : 1.0f;
        default_context.lifecycle.layer_status.on |= (uint8_t)((default_context.layer.loops[i].on && default_context.layer.source[i].d) << i);
        default_context.lifecycle.layer_status.pend |= (uint8_t)(default_context.layer.loops[i].pend << i);
        if (default_context.layer.loops[i].amp > 0.0001f)
            default_context.lifecycle.layer_status.busy = 1u;
        default_context.lifecycle.layer_status.ph[i] = (uint8_t)brk_clampf((default_context.layer.loops[i].pos / a - (float)ws) / (float)wl * 256.0f, 0.0f, 255.0f);
    }
    default_context.lifecycle.layer_status.shots = 0u;
    for (v = 0; v < BRK_LY_SV; v++)
        if (default_context.layer.shots[v].shot >= 0) {
            default_context.lifecycle.layer_status.shots |= (uint16_t)(1u << default_context.layer.shots[v].shot);
            default_context.lifecycle.layer_status.busy = 1u;
        }
    default_context.lifecycle.layer_status.cut = default_context.layer.cut < 0.5f;
}

/* SCRATCH, a sample: the record where the hand has it (norm: the record's own speed, the break's samples a sample) */
static void scr_tick(brk_engine_context_t *ctx, const brk_break_t *b, float norm, float sl, float *acc, float *ea, float *va)
{
    const float A = 1.0f / (0.008f * (float)BRK_SR), STOP = 1.0f - 1.0f / (0.025f * (float)BRK_SR);
    int held = (int)((ctx->scheduler.pads_now >> PAD_TAPESTOP) & 1u);
    float T = (float)(ctx->control.jog - ctx->scratch.jog_origin) * norm * sl * 0.5f;   /* a detent: half a 16th of the record */
    float dxf, dx, a = 0.0f, e = 0.0f, w = 0.0f, sp, gt, n = (float)b->len;
    uint32_t k;
    if (ctx->scratch.initializing) {                      /* the record's own spin when the hand came down */
        ctx->scratch.initializing = 0u;
        ctx->scratch.velocity = norm * ctx->modifier.tape_speed;
        ctx->scratch.gain = 1.0f;
    }
    ctx->scratch.target += (T - ctx->scratch.target) * A;
    dxf = (ctx->scratch.target - ctx->scratch.position) * A;
    ctx->scratch.position += dxf;
    if (held && ctx->scratch.on == 1u)
        ctx->scratch.velocity *= STOP;                  /* the hand stops the record */
    else {                               /* let go: back to its speed in the SPIN UP setting's time */
        float k2 = 3.0f / (brk_clampf(ctx->control.padset.spin_steps, 0.25f, 8.0f) * sl);
        ctx->scratch.velocity += (norm - ctx->scratch.velocity) * (k2 > 1.0f ? 1.0f : k2);
    }
    dx = dxf + ctx->scratch.velocity;
    for (k = 0; k < 2u; k++) {
        voice_t *o = &ctx->voice.voices[k];
        voice_tick(ctx, b, o, dx, 1.0f, &a, &e, &w);
        while (o->pos < 0.0f)            /* round the break, either way */
            o->pos += n;
        while (o->pos >= n)
            o->pos -= n;
    }
    sp = brk_absf(dx) / (norm > 1e-6f ? norm : 1e-6f);
    gt = (sp - 0.04f) * 4.5f;            /* quiet as it crawls, silent nearly stopped; the fader */
    gt = held && ctx->control.cut ? 0.0f : gt < 0.0f ? 0.0f : gt > 1.0f ? 1.0f : gt;
    ctx->scratch.gain += (gt - ctx->scratch.gain) * 0.02f;
    *acc += a * ctx->scratch.gain;
    *ea += e * ctx->scratch.gain;
    *va += w * ctx->scratch.gain;
    ctx->scratch.record_position += dx;
    ctx->scratch.speed = dx / (norm > 1e-6f ? norm : 1e-6f);
    if (!held && brk_absf(T - ctx->scratch.position) < 1.0f && brk_absf(ctx->scratch.velocity - norm) < 0.002f * norm)
        ctx->scratch.on = 0u;                     /* back at speed: the sequencer has it again (it counted on) */
}

/* where in b the voices read now and until the next default_context.scheduler.bar line or so: from the lowest sample a voice reads (its window's
 * start, if it loops or plays backwards) to the highest (its window's end then; a voice running forwards, a 16th of
 * the break's two bars ahead of it); [len, len) when none is. What a break change mustn't write over while b plays */
static void read_span_of(brk_engine_context_t *ctx, const voice_t *o, float ahead, float *lo, float *hi)
{
    float x = o->pos, y;
    if (!o->active)
        return;
    if ((o->loop || o->dir < 0.0f) && o->lo < x)
        x = o->lo;                       /* (it turns back to its window's start) */
    if (ctx->control.keep) {                        /* KEEP LENGTH's grains (pitched) lag the voice by a grain at most; left
                                          * further behind they're idle (no pitch: the voice reads at pos) */
        if (o->g_pos[0] < x && o->g_pos[0] > o->pos - 2.0f * ctx->control.grain)
            x = o->g_pos[0];
        if (o->g_pos[1] < x && o->g_pos[1] > o->pos - 2.0f * ctx->control.grain)
            x = o->g_pos[1];
    }
    y = o->loop || o->dir < 0.0f ? o->hi : o->pos + ahead + 2.0f * ctx->control.grain;
    if (x < *lo)
        *lo = x;
    if (y > *hi)
        *hi = y;
}
static void read_span(brk_engine_context_t *ctx, const brk_break_t *b, uint32_t *lo, uint32_t *hi)
{
    float l, h, ahead;
    *lo = *hi = b ? b->len : 0u;
    if (!b || !b->len)
        return;
    l = (float)b->len;
    h = 0.0f;
    ahead = (float)b->len / 16.0f;       /* (two of its 16ths: the rest of this one at any tempo, and some) */
    read_span_of(ctx, &ctx->voice.voices[0], ahead, &l, &h);
    read_span_of(ctx, &ctx->voice.voices[1], ahead, &l, &h);
    read_span_of(ctx, &ctx->voice.layer_voices[0], ahead, &l, &h);
    read_span_of(ctx, &ctx->voice.layer_voices[1], ahead, &l, &h);
    if (h <= 0.0f)
        return;                          /* (none) */
    l -= 4.0f;                           /* (Hermite's reach) */
    h += 4.0f;
    *lo = l > 0.0f ? (uint32_t)l : 0u;
    *hi = h < (float)b->len ? (uint32_t)h : b->len;
}

void brk_render(float *out, uint32_t n)
{
    brk_engine_context_t *ctx = &default_context;
    const brk_break_t *b;
    uint32_t i, pads = default_context.control.pads, chg_at = n;
    float sl = step_len(ctx), inc, pf, half, ratio, sw = brk_clampf(default_context.control.swing, 0.5f, 0.75f);
    int playing = default_context.control.playing, keep = default_context.control.keep;
    default_context.lifecycle.render_count++;
    for (i = 0; i < 2u; i++) {
        default_context.handoff.guard_snapshot_break[i] = default_context.handoff.guard_break[i];
        default_context.handoff.guard_snapshot_lo[i] = (int32_t)default_context.handoff.guard_lo[i];
        default_context.handoff.guard_snapshot_hi[i] = (int32_t)default_context.handoff.guard_hi[i];
    }
    default_context.handoff.window_snapshot_break = default_context.handoff.window_break;
    default_context.handoff.window_snapshot_head = default_context.handoff.window_head;
    default_context.handoff.window_snapshot_lo = (int32_t)default_context.handoff.window_lo;
    default_context.handoff.window_snapshot_hi = (int32_t)default_context.handoff.window_hi;
    if (default_context.handoff.rebase_from) {                     /* brk_rebase: the same break read from elsewhere, nothing restarted */
        if (default_context.lifecycle.current_break == default_context.handoff.rebase_from)
            default_context.lifecycle.current_break = default_context.handoff.rebase_to;
        default_context.handoff.rebase_from = 0;
    }
    b = default_context.lifecycle.current_break;
    default_context.event.role_count = default_context.event.block_sample = 0u;
    if (default_context.lifecycle.pending_swap && (!playing || !b))      /* stopped: a break waiting takes over at once */
        b = swap_now();
    if (!b || !b->len || !b->nslices) {
        for (i = 0; i < n; i++) {
            out[i] = 0.0f;
            if (default_context.layer.overlay_output)
                default_context.layer.overlay_output[i] = 0.0f;
            if (default_context.layer.shot_output)
                default_context.layer.shot_output[i] = 0.0f;
            if (default_context.voice.send_echo)
                default_context.voice.send_echo[i] = 0.0f;
            if (default_context.voice.send_verb)
                default_context.voice.send_verb[i] = 0.0f;
        }
        return;
    }
    {                                    /* role hits asked (MIDI's drum notes): now */
        uint32_t r;
        for (r = 0; r < N_ROLES; r++)
            if (default_context.role.hit_requests[r] != default_context.role.hit_seen[r]) {
                default_context.role.hit_seen[r] = default_context.role.hit_requests[r];
                role_hit(b, r);
            }
    }
    default_context.lifecycle.change_silent_render = default_context.lifecycle.mute_request && default_context.lifecycle.mute_gain < 0.001f ? (default_context.lifecycle.change_silent_render ? default_context.lifecycle.change_silent_render : default_context.lifecycle.render_count) : 0u;
    ly_block(playing);
    if (default_context.control.reset != default_context.scheduler.reset_seen) {
        for (i = 0; i < BRK_LY_LOOPS; i++)
            default_context.layer.loops[i].pos = 0.0f;
        default_context.scheduler.reset_seen = default_context.control.reset;
        default_context.scheduler.step = -1;
        default_context.scheduler.bar = 0u;
        default_context.timing.to_next = 0.0f;
        default_context.timing.sync_rate = 1.0f;
        default_context.event.steps_total = 0u;
        default_context.random.last_roll = 0u;
        default_context.random.last_slice = -1;
    }
    default_context.event.clock_count = 0u;
    default_context.event.step_count = 0u;
    if (default_context.timing.was_playing && !playing) {       /* stopped: the break fades out (2 ms), but a key held loops on */
        uint32_t k, j;
        default_context.repeat.roll_slice = -1;
        default_context.repeat.roll_arm = 0u;
        default_context.repeat.ratchet_count = 0u;
        for (j = 0; j < BRK_LY_LOOPS; j++)   /* (the loops too: PLAY starts the AUTO ones again) */
            default_context.layer.loops[j].on = default_context.layer.loops[j].pend = 0u;
        for (j = 0; j < 2u; j++) {
            default_context.voice.lanes[j].pending = BRK_NO_SLICE;
            if (default_context.voice.lanes[j].slice < 0)
                for (k = 0; k < 2u; k++) {
                    voice_t *o = &default_context.voice.lanes[j].pv[k];
                    if (o->active) {
                        o->amp_to = 0.0f;
                        o->amp_step = o->amp / FADE_OUT + 1e-6f;
                        o->loop = o->wrap = 0u;
                    }
                }
        }
    }
    if (!default_context.timing.was_playing && playing) {       /* started: the AUTO loops on (the overlay of 1.7 is one) */
        uint32_t j;
        for (j = 0; j < BRK_LY_LOOPS; j++)
            if (default_context.layer.loop_config[j] >> 25 & 1u && default_context.layer.source[j].d && !default_context.layer.loops[j].on) {
                default_context.layer.loops[j].on = 1u;
                default_context.layer.loops[j].age = default_context.lifecycle.render_count;
            }
    }
    default_context.timing.was_playing = playing;
    while (default_context.event.key_read != default_context.event.key_write) {                 /* the keys */
        kev_t e = default_context.event.keys[default_context.event.key_read % QLEN];
        default_context.event.key_read++;
        if (e.slice < 0 || (uint32_t)e.slice >= b->nslices || e.slice >= 32)
            continue;
        if (e.down) {                    /* playing: quantised, the next snap point; stopped: now */
            lane_t *k = lane_for(&default_context, b, e.slice);
            default_context.scheduler.held_mask |= 1u << e.slice;
            k->vel = (float)(e.vel * e.vel) * (1.0f / 256.0f);   /* (its velocity, squared: 8 of 16 is -12 dB) */
            key_press(ctx, k, b, e.slice, playing, sl);
        } else {
            uint32_t j;
            default_context.scheduler.held_mask &= ~(1u << e.slice);
            for (j = 0; j < 2u; j++) {   /* the key looping let go: another still held takes over, or none */
                lane_t *k = &default_context.voice.lanes[j], *o = &default_context.voice.lanes[j ^ 1u];
                uint32_t m = default_context.scheduler.held_mask;
                if (e.slice != k->slice)
                    continue;
                key_let_go(&default_context, k, b);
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
                    key_press(ctx, k, b, t, playing, sl);
                }
            }
        }
    }
    if (pads != default_context.scheduler.pads_now)
        pads_changed(b, pads, sl);
    {
        int want_chromatic = ((default_context.scheduler.pads_now >> PAD_GLITCH) & 1u) && (default_context.control.glitch_config & BRK_GLT_MODE_CHROMATIC);
        if (want_chromatic && !default_context.glitch.chromatic_active) {
            default_context.glitch.on = 0u;                 /* a mode change during GLITCH drops the old part's treatment */
            if (K1->slice >= 0)
                key_let_go(&default_context, &default_context.voice.lanes[1], b);      /* CHROMATIC temporarily owns the layer lane */
            K1->pending = BRK_NO_SLICE;
            K1->pending_wait = -1.0f;
            default_context.glitch.chromatic_active = 1u;
            default_context.glitch.chromatic_key = -1;
        } else if (!want_chromatic && default_context.glitch.chromatic_active) {
            if (K1->slice >= 0)
                key_let_go(&default_context, &default_context.voice.lanes[1], b);      /* releasing the pad leaves the sample's short tail */
            K1->pending = BRK_NO_SLICE;
            K1->pending_wait = -1.0f;
            default_context.glitch.chromatic_active = 0u;
            default_context.glitch.chromatic_key = -1;
            default_context.event.chromatic_read = default_context.event.chromatic_write;          /* discard any stale key-ups after an immediate mode change */
        }
        if (default_context.glitch.chromatic_active) {
            while (default_context.event.chromatic_read != default_context.event.chromatic_write) {
                chrom_ev_t e = default_context.event.chromatic[default_context.event.chromatic_read % QLEN];
                int32_t s = default_context.event.chromatic_sample;
                default_context.event.chromatic_read++;
                if (e.down) {
                    if (e.key >= 27u || s < 0 || (uint32_t)s >= b->nslices)
                        continue;
                    chrom_start(&default_context, b, s, e.pitch);
                    default_context.glitch.chromatic_key = (int8_t)e.key;
                } else if (default_context.glitch.chromatic_key == (int8_t)e.key) {
                    key_let_go(&default_context, &default_context.voice.lanes[1], b);
                    default_context.glitch.chromatic_key = -1;
                }
            }
        } else
            default_context.event.chromatic_read = default_context.event.chromatic_write;
    }
    if (default_context.repeat.roll_pad >= 0 && default_context.repeat.roll_slice >= 0)    /* the settings, followed while the pads are held */
        default_context.repeat.roll_len = ROLL_STEPS[default_context.control.padset.roll_div[default_context.repeat.roll_pad] % BRK_ROLL_DIVS] * sl;
    half = (pads >> PAD_HALF) & 1u && !default_context.modifier.half_double_latched ? brk_clampf(default_context.control.padset.half_speed, 0.25f, 0.75f) : 1.0f;
    if (!playing)
        default_context.glitch.on = 0u;
    if ((pads >> PAD_REVERSE) & 1u)
        half *= brk_clampf(default_context.control.padset.rev_speed, 0.5f, 2.0f);
    ratio = (float)b->rate / (float)BRK_SR * (default_context.control.tempo * 100.0f / (float)b->bpm_x100);
    chg_at = n;                          /* a break change on its way: go silent just in time for the default_context.scheduler.bar line */
    if (default_context.lifecycle.change_lead && playing && !default_context.lifecycle.mute_request && default_context.event.steps_total && default_context.repeat.step_length) {
        uint32_t r = 15u - ((default_context.event.steps_total - 1u) & 15u);   /* whole 16ths left in the default_context.scheduler.bar after this one */
        float left = default_context.timing.to_next + (float)r * sl - ((r & 1u) ? (2.0f * sw - 1.0f) * sl : 0.0f);   /* (never over) */
        float lead = (float)default_context.lifecycle.change_lead;
        if (left >= lead && left - lead < (float)n)
            chg_at = (uint32_t)(left - lead);    /* (armed too late for this default_context.scheduler.bar: the next one) */
    }
    for (i = 0; i < n; i++) {
        float acc = 0.0f, ea = 0.0f, va = 0.0f, g;
        default_context.event.block_sample = i;
        if (i == chg_at)
            default_context.lifecycle.mute_request = 1;
        if (playing) {
            default_context.timing.to_next -= 1.0f;
            if (default_context.timing.to_next <= 0.0f) {
                /* swing: the even 16th takes sw of the pair, the odd one the rest */
                float len = 2.0f * sl * ((((uint32_t)(default_context.scheduler.step + 1)) & 1u) ? 1.0f - sw : sw);
                default_context.repeat.step_length = (uint32_t)len;
                if (default_context.lifecycle.pending_swap) {            /* a break waiting: in on this default_context.scheduler.step (the main loop asks at a default_context.scheduler.bar's end) */
                    b = swap_now();
                    ratio = (float)b->rate / (float)BRK_SR * (default_context.control.tempo * 100.0f / (float)b->bpm_x100);
                }
                if (default_context.handoff.cut_request && !(default_context.event.steps_total & 15u)) { /* fill-assisted break: begin on a default_context.scheduler.bar boundary */
                    uint32_t fs = default_context.handoff.cut_request - 1u;
                    const brk_break_t *dest = default_context.handoff.cut_request_dest;
                    default_context.handoff.cut_active_dest = dest;     /* publish busy before clearing the pending request */
                    default_context.handoff.cut_request = 0u;
                    default_context.handoff.cut_request_dest = 0;
                    if (dest && fs < BRK_LY_SHOTS && ly_start_shot(fs, default_context.layer.instruments[fs].root)) {
                        default_context.handoff.cut_active_shot = (int32_t)fs;
                        default_context.handoff.cut_complete = 0u;
                        default_context.layer.cut = 0.0f;     /* the old PCM buffer is already the destination: never leak it */
                        default_context.lifecycle.mute_request = 0;
                    } else if (dest) {
                        default_context.handoff.cut_active_dest = 0;
                        default_context.lifecycle.pending_swap = dest;
                        b = swap_now();   /* a late/missing fill fails safely to a clean break change */
                        ratio = (float)b->rate / (float)BRK_SR * (default_context.control.tempo * 100.0f / (float)b->bpm_x100);
                    } else
                        default_context.handoff.cut_active_dest = 0;
                }
                on_step(ctx, b);
                if (default_context.event.step_count < EV_MAX) {
                    default_context.event.step_offsets[default_context.event.step_count] = (uint16_t)i;
                    default_context.event.step_indices[default_context.event.step_count++] = (uint8_t)(default_context.event.steps_total & 15u);
                }
                ly_step(default_context.event.steps_total);   /* the layer's points; the loops on their bars (no drift, ever) */
                default_context.event.steps_total++;
                default_context.timing.to_next += len;
                if (!(default_context.scheduler.step & 1)) {       /* MIDI clock: twelve straight ticks over each pair of 16ths */
                    default_context.event.clock_left = 0.0f;
                    default_context.event.clock_phase = 0u;
                }
            }
            if (default_context.event.clock_phase < 12u) {
                if (default_context.event.clock_left <= 0.0f) {
                    if (default_context.event.clock_count < CLK_MAX)
                        default_context.event.clock_offsets[default_context.event.clock_count++] = (uint16_t)i;
                    default_context.event.clock_left += sl / 6.0f;
                    default_context.event.clock_phase++;
                }
                default_context.event.clock_left -= 1.0f;
            }
            default_context.timing.step_age += 1.0f;
            if (default_context.glitch.on) {                /* GLITCH: the part's age; a stutter's repeats */
                default_context.glitch.age += 1.0f;
                if (default_context.glitch.kind == GK_STUTTER || default_context.glitch.kind == GK_STUTTER2) {
                    default_context.glitch.repeat_left -= 1.0f;
                    if (default_context.glitch.repeat_left <= 0.0f) {
                        default_context.glitch.repeat_left += default_context.glitch.repeat_interval;
                        voice_start(&default_context, b, default_context.glitch.slice, 0, default_context.glitch.position, 1.0f);
                    }
                }
            }
            if (default_context.dbl.remaining && default_context.dbl.on) {       /* DOUBLE: the default_context.scheduler.step's other hits */
                default_context.dbl.hit_left -= 1.0f;
                if (default_context.dbl.hit_left <= 0.0f) {
                    default_context.dbl.hit_left += default_context.dbl.hit_length;
                    default_context.dbl.remaining--;
                    default_context.dbl.virtual_step++;
                    dbl_hit(b);
                }
            }
            if (default_context.repeat.ratchet_count) {             /* the default_context.scheduler.step's ratchet hits */
                default_context.repeat.ratchet_left -= 1.0f;
                if (default_context.repeat.ratchet_left <= 0.0f) {
                    default_context.repeat.ratchet_left += default_context.repeat.ratchet_len;
                    default_context.repeat.ratchet_count--;
                    trigger(&default_context, b, default_context.repeat.ratchet_slice, default_context.repeat.ratchet_reverse);
                    default_context.repeat.step_pitch = default_context.repeat.ratchet_pitch;
                }
            }
        }
        {
            uint32_t j;
            for (j = 0; j < 2u; j++) {   /* (the pads that own the loop's voice hold lane 0, not the layer) */
                lane_t *k = &default_context.voice.lanes[j];
                int go = j || !suppressed();
                if (j && default_context.glitch.chromatic_active)
                    continue;            /* its layer voice is the chromatic keyboard, not the split key */
                if (k->pending != BRK_NO_SLICE && k->pending_wait >= 0.0f && playing && go) {
                    k->pending_wait -= 1.0f;   /* a snap less than a default_context.scheduler.step (or OFF): its moment */
                    if (k->pending_wait <= 0.0f)
                        key_snapped(ctx, k, b);
                }
                if (k->slice >= 0 && go) {   /* the key loop: its window again, every steps 16ths */
                    k->left -= 1.0f;
                    if (k->left <= 0.0f) {   /* (the settings as they are now: a one shot turned back to a loop
                                              * loops again) */
                        key_refresh(&default_context, k, b, k->slice);
                        if (k->set.mode != KEY_ONESHOT) {
                            k->n++;
                            key_begin(&default_context, k, b, k->slice);
                        }
                        k->left += k->steps * sl;
                    }
                }
            }
        }
        if (default_context.repeat.roll_slice >= 0) {           /* the roll: the captured spot again, every default_context.repeat.roll_len */
            default_context.repeat.roll_left -= 1.0f;
            if (default_context.repeat.roll_left <= 0.0f) {
                default_context.repeat.roll_left += default_context.repeat.roll_len;
                float dc = brk_clampf(default_context.control.padset.roll_decay, -0.9f, 0.9f);
                default_context.repeat.roll_count++;                /* each repeat at the level, then quieter (the decay) or louder (a swell) */
                voice_start(&default_context, b, default_context.repeat.roll_slice, (default_context.scheduler.pads_now >> PAD_REVERSE) & 1u, default_context.repeat.roll_pos, default_context.repeat.roll_gain);
                if (dc >= 0.0f)
                    default_context.repeat.roll_gain *= 1.0f - dc;
                else
                    default_context.repeat.roll_gain += (1.0f - default_context.repeat.roll_gain) * -dc;
                if (default_context.repeat.roll_gain < 0.02f)
                    default_context.repeat.roll_gain = 0.02f;
            }
        }
        /* tape stop: stop_beats down to nothing, spin_steps back up */
        if ((default_context.scheduler.pads_now >> PAD_TAPESTOP) & 1u && default_context.control.padset.stop_mode != STOP_SCRATCH) {
            default_context.modifier.tape_speed -= 1.0f / (brk_clampf(default_context.control.padset.stop_beats, 0.25f, 4.0f) * 4.0f * sl);
            if (default_context.modifier.tape_speed < 0.0f)
                default_context.modifier.tape_speed = 0.0f;
        } else if (default_context.modifier.tape_speed < 1.0f) {
            default_context.modifier.tape_speed += 1.0f / (brk_clampf(default_context.control.padset.spin_steps, 0.25f, 8.0f) * sl);
            if (default_context.modifier.tape_speed > 1.0f)
                default_context.modifier.tape_speed = 1.0f;
        }
        {
            float fxp = 0.0f;            /* the pads' own pitch: HALF, DOUBLE, GLITCH and the roll's ramp */
            if (default_context.repeat.roll_slice >= 0)
                fxp += brk_clampf((float)default_context.repeat.roll_count * default_context.control.padset.roll_pitch, -36.0f, 36.0f);
            if (DBL_HELD())
                fxp += default_context.control.padset.dbl_pitch;
            else if ((default_context.scheduler.pads_now >> PAD_HALF) & 1u)
                fxp += (float)default_context.control.half_pitch;
            if (default_context.glitch.on && (default_context.glitch.kind == GK_BEND_DOWN || default_context.glitch.kind == GK_BEND_UP))   /* GLITCH's bend: an octave */
                fxp += (default_context.glitch.kind == GK_BEND_DOWN ? -12.0f : 12.0f) * brk_clampf(default_context.glitch.age / (default_context.glitch.length > 1.0f ? default_context.glitch.length : 1.0f), 0.0f, 1.0f);
            fxp += K0->pitch;
            pf = brk_exp2f((default_context.control.pitch + default_context.repeat.step_pitch + fxp) * (1.0f / 12.0f));
            inc = ratio * half * default_context.modifier.tape_speed;
            if (!keep) {                 /* SPEED: the pitch is the speed */
                inc *= pf;
                pf = 1.0f;
            }
        }
        if (default_context.scratch.on)                      /* SCRATCH: the record under the hand */
            scr_tick(&default_context, b, ratio * half, sl, &acc, &ea, &va);
        else {
            float di = inc, dp = pf;
            if (DBL_HELD() && default_context.control.padset.dbl_mode % BRK_DBL_MODES == DBL_SPEED) {   /* DOUBLE's SPEED */
                float r = (float)(2u + default_context.control.padset.dbl_rate % BRK_DBL_RATES);
                di *= r;
                if (keep)
                    dp *= r;
            }
            if (default_context.glitch.on && default_context.glitch.kind == GK_CRUSH) {   /* GLITCH's crush: held ~7 kHz, 4 bits and the sign */
                float a = 0.0f;
                voice_tick(&default_context, b, &default_context.voice.voices[0], di, dp, &a, &ea, &va);
                voice_tick(&default_context, b, &default_context.voice.voices[1], di, dp, &a, &ea, &va);
                if (++default_context.glitch.crush_counter >= 6u) {
                    default_context.glitch.crush_counter = 0u;
                    default_context.glitch.held_sample = (float)(int32_t)(a * (1.0f / 2048.0f)) * 2048.0f;
                }
                acc += default_context.glitch.held_sample;
            } else {
                voice_tick(&default_context, b, &default_context.voice.voices[0], di, dp, &acc, &ea, &va);
                voice_tick(&default_context, b, &default_context.voice.voices[1], di, dp, &acc, &ea, &va);
            }
        }
        if (default_context.voice.layer_voices[0].active | default_context.voice.layer_voices[1].active) {   /* the layer: the tempo, HALF, REVERSE's speed, the tape, its own pitch */
            float lpf = brk_exp2f((default_context.control.pitch + K1->pitch) * (1.0f / 12.0f)), linc = ratio * half * default_context.modifier.tape_speed;
            if (!keep) {
                linc *= lpf;
                lpf = 1.0f;
            }
            voice_tick(&default_context, b, &default_context.voice.layer_voices[0], linc, lpf, &acc, &ea, &va);
            voice_tick(&default_context, b, &default_context.voice.layer_voices[1], linc, lpf, &acc, &ea, &va);
        }
        /* the gate pad: open for gate_len of each 1/8, 1/16 or 1/32 */
        g = 1.0f;
        default_context.repeat.gate_pos += 1.0f;
        if (((default_context.scheduler.pads_now >> PAD_GATE) & 1u) && playing) {
            float per = GATE_STEPS[default_context.control.padset.gate_div % BRK_GATE_DIVS] * sl, ph = default_context.repeat.gate_pos;
            while (ph >= per)
                ph -= per;
            g = ph < brk_clampf(default_context.control.padset.gate_len, 0.1f, 0.9f) * per ? 1.0f : 0.0f;
        }
        default_context.timing.gate_amp += (g - default_context.timing.gate_amp) * 0.02f;
        default_context.lifecycle.mute_gain += ((default_context.lifecycle.mute_request ? 0.0f : 1.0f) - default_context.lifecycle.mute_gain) * 0.02f;   /* (-60 dB in 8 ms) */
        {
            float k = (1.0f / 32768.0f) * default_context.timing.gate_amp * default_context.lifecycle.mute_gain * (default_context.modifier.tape_speed < 0.02f ? default_context.modifier.tape_speed * 50.0f : 1.0f);
            out[i] = acc * k;
            {
                float layer = ly_sample(playing, sl, half, default_context.modifier.tape_speed);
                if (default_context.handoff.cut_complete) {         /* the fill's final sample has rendered: land on this exact sample */
                    default_context.lifecycle.pending_swap = default_context.handoff.cut_active_dest;
                    default_context.handoff.cut_active_dest = 0;
                    b = swap_now();
                    ratio = (float)b->rate / (float)BRK_SR * (default_context.control.tempo * 100.0f / (float)b->bpm_x100);
                    default_context.layer.cut = 0.0f;       /* fade the destination in, not a stale sample from the overwritten buffer */
                    default_context.handoff.cut_complete = 0u;
                    default_context.handoff.cut_active_shot = -1;
                }
                if (default_context.layer.overlay_output) {            /* the layer: the loops on their bars, the shots; STOP fades it */
                    float kl = (1.0f / 32768.0f) * default_context.lifecycle.mute_gain * (default_context.modifier.tape_speed < 0.02f ? default_context.modifier.tape_speed * 50.0f : 1.0f);
                    if (default_context.layer.shot_output) {        /* (ROUTE: the shots on their own bus) */
                        default_context.layer.shot_output[i] = default_context.layer.overlay_sample * kl;
                        layer -= default_context.layer.overlay_sample;
                    }
                    default_context.layer.overlay_output[i] = layer * kl;
                }
            }
            if (default_context.layer.cut < 1.0f) {         /* a CUT shot sounding: the break silent under it (a fill) */
                out[i] *= default_context.layer.cut;
                ea *= default_context.layer.cut;
                va *= default_context.layer.cut;
            }
            if (default_context.voice.send_echo)               /* the slices' throws, for the effects' delay and reverb */
                default_context.voice.send_echo[i] = ea * k;
            if (default_context.voice.send_verb)
                default_context.voice.send_verb[i] = va * k;
        }
    }
    ly_status();
    default_context.lifecycle.status.step = default_context.scheduler.step;
    default_context.lifecycle.status.slice = default_context.voice.voices[default_context.voice.current].active ? default_context.voice.voices[default_context.voice.current].slice : -1;
    default_context.lifecycle.status.bar = default_context.scheduler.bar;
    default_context.lifecycle.status.pos = default_context.voice.voices[default_context.voice.current].pos;
    default_context.lifecycle.status.pads = default_context.scheduler.pads_now;
    default_context.lifecycle.status.playing = (uint8_t)playing;
    default_context.lifecycle.status.roll_div = (uint8_t)(default_context.repeat.roll_pad >= 0 ? default_context.control.padset.roll_div[default_context.repeat.roll_pad] % BRK_ROLL_DIVS : 0u);
    default_context.lifecycle.status.roll_n = (uint16_t)default_context.repeat.roll_count;
    default_context.lifecycle.status.roll_slice = default_context.repeat.roll_slice;
    default_context.lifecycle.status.tape = default_context.modifier.tape_speed;
    default_context.lifecycle.status.scr = default_context.scratch.on;
    default_context.lifecycle.status.scr_pos = default_context.scratch.record_position;
    default_context.lifecycle.status.scr_speed = default_context.scratch.speed;
    default_context.lifecycle.status.scr_cut = (uint8_t)(default_context.scratch.on && default_context.control.cut);
    default_context.lifecycle.status.dbl = (uint8_t)(DBL_HELD() ? 2u + default_context.control.padset.dbl_rate % BRK_DBL_RATES : 0u);
    default_context.lifecycle.status.glt = default_context.glitch.on;
    default_context.lifecycle.status.glt_kind = default_context.glitch.kind;
    default_context.lifecycle.status.glt_part = default_context.glitch.part;
    default_context.lifecycle.status.glt_phase = default_context.glitch.length > 1.0f ? brk_clampf(default_context.glitch.age / default_context.glitch.length, 0.0f, 1.0f) : 0.0f;
    default_context.lifecycle.status.gate = default_context.timing.gate_amp;
    default_context.lifecycle.status.phase = default_context.repeat.step_length ? brk_clampf(default_context.timing.step_age / (float)default_context.repeat.step_length, 0.0f, 1.0f) : 0.0f;
    default_context.lifecycle.status.key = K0->slice;
    default_context.lifecycle.status.key_lo = K0->lo;
    default_context.lifecycle.status.key_w = K0->w;
    default_context.lifecycle.status.key_phase = K0->slice >= 0 && K0->steps > 0.0f
                       ? brk_clampf(1.0f - K0->left / (K0->steps * sl), 0.0f, 1.0f) : 0.0f;
    default_context.lifecycle.status.key_n = (uint16_t)K0->n;
    default_context.lifecycle.status.layer = K1->slice;
    default_context.lifecycle.status.layer_lo = K1->lo;
    default_context.lifecycle.status.layer_w = K1->w;
    default_context.lifecycle.status.layer_phase = K1->slice >= 0 && K1->steps > 0.0f
                         ? brk_clampf(1.0f - K1->left / (K1->steps * sl), 0.0f, 1.0f) : 0.0f;
    default_context.lifecycle.status.layer_pos = default_context.voice.layer_voices[default_context.voice.layer_current].active ? default_context.voice.layer_voices[default_context.voice.layer_current].pos : -1.0f;
    default_context.lifecycle.status.half = (int8_t)default_context.split.active_half;
    default_context.lifecycle.status.key_rev = (uint8_t)(default_context.voice.voices[default_context.voice.current].dir < 0.0f);
    default_context.lifecycle.status.bar16 = default_context.event.steps_total ? (int8_t)((default_context.event.steps_total - 1u) & 15u) : (int8_t)-1;
    default_context.lifecycle.status.steps = default_context.event.steps_total;
    default_context.lifecycle.status.silent_at = default_context.lifecycle.change_silent_render;
    default_context.lifecycle.status.to_next = default_context.timing.to_next > 0.0f ? (uint32_t)default_context.timing.to_next : 0u;
    read_span(&default_context, b, &default_context.lifecycle.status.read_lo, &default_context.lifecycle.status.read_hi);
    default_context.lifecycle.status.rnd_at = default_context.random.last_roll;
    default_context.lifecycle.status.rnd_grid = default_context.random.grid_slice;
    default_context.lifecycle.status.rnd_slice = default_context.random.selected_slice;
    default_context.lifecycle.status.rnd_pitch = default_context.random.pitch;
    default_context.lifecycle.status.rnd_twist = default_context.random.twist;
    default_context.lifecycle.status.role_missing = default_context.role.miss;
}

/* -------------------------------------------------------------- main loop --- */
BRK_COLD static void pattern_defaults(void)
{
    uint32_t i;
    for (i = 0; i < BRK_MAX_STEPS; i++) {
        default_context.control.pattern[i].slice = BRK_NO_SLICE;
        default_context.control.pattern[i].on = 1u;
        default_context.control.pattern[i].pitch = 0;
        default_context.control.pattern[i].flags = 0u;
        default_context.control.pattern[i].ratchet = 1u;
        default_context.control.pattern[i].prob = 100u;
    }
}

/* boot (and the tests): everything back to the start, the render's state too (call it with no render running) */
BRK_COLD void brk_init(void)
{
    uint32_t j;
    pattern_defaults();
    for (j = 0; j < BRK_LY_LOOPS; j++) { /* the layer: nothing on, nothing sounding */
        default_context.layer.loops[j].vox = -1;
        default_context.layer.loops[j].on = default_context.layer.loops[j].pend = 0u;
        default_context.layer.source[j].d = 0;
        default_context.layer.loop_want_seen[j] = default_context.layer.loop_want[j] >> 8;
    }
    for (j = 0; j < BRK_LY_LV; j++)
        default_context.layer.loop_voice_map[j] = -1;
    for (j = 0; j < BRK_LY_SV; j++) {
        default_context.layer.shots[j].shot = -1;
        default_context.layer.pending_shots[j].shot = -1;
    }
    for (j = 0; j < BRK_LY_SHOTS; j++)
        default_context.layer.shot_sources[j].d = 0;
    default_context.layer.shot_queue_read = default_context.layer.shot_queue_write;
    default_context.layer.cut = 1.0f;
    default_context.voice.voices[0].active = default_context.voice.voices[1].active = default_context.voice.layer_voices[0].active = default_context.voice.layer_voices[1].active = 0u;
    default_context.voice.voices[0].loop = default_context.voice.voices[1].loop = default_context.voice.layer_voices[0].loop = default_context.voice.layer_voices[1].loop = 0u;
    {
        uint32_t l;
        for (l = 0; l < BRK_MAX_SLICES; l++)
            default_context.role.roles[l] = 0u;
        default_context.role.drum_lanes[0] = default_context.role.drum_lanes[1] = default_context.role.drum_lanes[2] = 0u;
        default_context.role.miss = 0u;
        for (l = 0; l < N_ROLES; l++)
            default_context.role.hit_seen[l] = default_context.role.hit_requests[l];
    }
    default_context.scheduler.step = -1;
    default_context.scheduler.last_slice = -1;
    {
        uint32_t j;
        for (j = 0; j < 2u; j++) {
            default_context.voice.lanes[j].slice = -1;
            default_context.voice.lanes[j].pending = BRK_NO_SLICE;
            default_context.voice.lanes[j].pending_wait = -1.0f;
            default_context.voice.lanes[j].pitch = 0.0f;
            default_context.voice.lanes[j].n = 0u;
        }
    }
    default_context.control.half_request = default_context.split.active_half = -1;
    default_context.scheduler.bar = default_context.scheduler.held_mask = default_context.scheduler.pads_now = default_context.control.pads = 0u;
    default_context.control.playing = 0;
    default_context.timing.to_next = 0.0f;
    default_context.modifier.tape_speed = default_context.timing.gate_amp = 1.0f;
    default_context.repeat.roll_slice = -1;
    default_context.repeat.roll_arm = 0u;
    default_context.repeat.roll_pad = -1;
    default_context.repeat.roll_count = 0u;
    default_context.repeat.roll_gain = 1.0f;
    default_context.repeat.gate_pos = 0.0f;
    default_context.repeat.ratchet_count = 0u;
    default_context.repeat.step_pitch = 0.0f;
    default_context.event.steps_total = 0u;
    default_context.random.last_roll = 0u;
    default_context.random.last_slice = -1;
    default_context.timing.was_playing = 0;
    default_context.event.clock_count = 0u;
    default_context.event.clock_phase = 12u;
    default_context.event.step_count = 0u;
    default_context.event.role_count = 0u;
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
    default_context.event.key_read = default_context.event.key_write;
    default_context.event.chromatic_read = default_context.event.chromatic_write;
    default_context.event.chromatic_sample = -1;
    default_context.glitch.chromatic_active = 0u;
    default_context.glitch.chromatic_key = -1;
    default_context.control.generator.complexity = 0.0f;
    default_context.control.generator.anchor = 0.7f;
    default_context.control.generator.roll = 0.3f;
    default_context.control.generator.fill = 0.5f;
    default_context.control.generator.phrase_bars = 4u;
    brk_padset_defaults(&default_context.control.padset);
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

BRK_COLD void brk_padset(const brk_padset_t *p) { default_context.control.padset = *p; }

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
    default_context.control.slice_fx[slice] = u.w;                  /* one word */
}

void brk_sends(float *echo, float *verb)
{
    default_context.voice.send_echo = echo;
    default_context.voice.send_verb = verb;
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
    default_context.control.keys[key] = u.w;                   /* one word: the render never sees half of it */
}

BRK_COLD void brk_set_break(const brk_break_t *b)
{
    default_context.lifecycle.current_break = b;
    default_context.handoff.cut_request = 0u;
    default_context.handoff.cut_request_dest = 0;
    default_context.handoff.cut_active_dest = 0;
    default_context.handoff.cut_active_shot = -1;
    default_context.handoff.cut_complete = 0u;
}
BRK_COLD void brk_mute(int on) { default_context.lifecycle.mute_request = on; }
BRK_COLD void brk_change_lead(uint32_t samples) { default_context.lifecycle.change_lead = samples; }
BRK_COLD void brk_window(const brk_break_t *b, uint32_t lo, uint32_t hi, const brk_break_t *head)
{
    default_context.handoff.window_break = 0;
    default_context.handoff.window_lo = lo;
    default_context.handoff.window_hi = hi;
    default_context.handoff.window_head = head;
    default_context.handoff.window_break = b;
}
BRK_COLD void brk_rebase(const brk_break_t *from, const brk_break_t *to)
{
    default_context.handoff.rebase_to = to;
    default_context.handoff.rebase_from = from;                    /* (last: the render takes both) */
}
BRK_COLD void brk_guard(uint32_t k, const brk_break_t *b, uint32_t lo, uint32_t hi)
{
    if (k >= 2u)
        return;
    default_context.handoff.guard_break[k] = 0;                       /* (the range first, the break last: never half of it) */
    default_context.handoff.guard_lo[k] = lo;
    default_context.handoff.guard_hi[k] = hi;
    default_context.handoff.guard_break[k] = b;
}
BRK_COLD void brk_swap_break(const brk_break_t *b)
{
    default_context.handoff.cut_request = 0u;
    default_context.handoff.cut_request_dest = 0;
    default_context.handoff.cut_active_dest = 0;
    default_context.handoff.cut_active_shot = -1;
    default_context.handoff.cut_complete = 0u;
    default_context.lifecycle.pending_swap = b;
}
BRK_COLD int brk_cut_swap(uint32_t shot, const brk_break_t *b)
{
    if (!b || shot >= BRK_LY_SHOTS || !default_context.layer.shot_sources[shot].d || default_context.layer.shot_sources[shot].len < 2u ||
        !(default_context.layer.shot_config[shot] >> 25 & 1u) || ((default_context.layer.shot_config[shot] >> 18 & 3u) != SHM_ONE) || default_context.handoff.cut_request || default_context.handoff.cut_active_dest)
        return 0;
    default_context.handoff.cut_request_dest = b;
    default_context.handoff.cut_request = shot + 1u;               /* publish last: the render sees the pointer and request together */
    return 1;
}
int brk_cut_busy(void) { return default_context.handoff.cut_request != 0u || default_context.handoff.cut_active_dest != 0; }

/* the render: the break waiting takes over, its voices start clean and it sounds again */
static const brk_break_t *swap_now(void)
{
    default_context.lifecycle.current_break = default_context.lifecycle.pending_swap;
    default_context.lifecycle.pending_swap = 0;
    default_context.lifecycle.change_lead = 0u;                     /* (the change is in: the next default_context.scheduler.bar plays on) */
    default_context.voice.voices[0].active = default_context.voice.voices[1].active = default_context.voice.layer_voices[0].active = default_context.voice.layer_voices[1].active = 0u;
    if (default_context.voice.lanes[0].slice >= 0)
        default_context.voice.lanes[0].left = 0.0f;               /* a key held across the change: its window again at once, on the new one */
    if (default_context.voice.lanes[1].slice >= 0)
        default_context.voice.lanes[1].left = 0.0f;
    default_context.lifecycle.mute_request = 0;
    default_context.lifecycle.mute_gain = 1.0f;
    return default_context.lifecycle.current_break;
}
const brk_break_t *brk_get_break(void) { return default_context.lifecycle.current_break; }
BRK_COLD void brk_play(int on)
{
    if (on && !default_context.control.playing)
        default_context.control.reset++;                       /* play starts at the pattern's first default_context.scheduler.step */
    default_context.control.playing = on ? 1 : 0;
}
BRK_COLD void brk_reset(void) { default_context.control.reset++; }
BRK_COLD void brk_tempo(float bpm) { default_context.control.tempo = brk_clampf(bpm, 40.0f, 300.0f); }
float brk_get_tempo(void) { return default_context.control.tempo; }
BRK_COLD void brk_pitch(float st) { default_context.control.pitch = brk_clampf(st, -24.0f, 24.0f); }
BRK_COLD void brk_pitch_mode(int keep_length, float grain_ms)
{
    default_context.control.grain = brk_clampf(grain_ms, 10.0f, 80.0f) * ((float)BRK_SR / 1000.0f);
    default_context.control.keep = keep_length != 0;
}
BRK_COLD void brk_half(int h) { default_context.control.half_request = h < 0 || h > 1 ? -1 : h; }
BRK_COLD void brk_phrase(uint32_t bits, uint32_t n) { default_context.control.phrase = n && n <= 16u ? (bits & 0xFFFFu) | n << 16 : 0u; }
int brk_get_half(void) { return default_context.control.half_request; }
BRK_COLD void brk_swing(float s) { default_context.control.swing = brk_clampf(s, 0.5f, 0.75f); }
BRK_COLD void brk_gate(float g) { default_context.control.gate = brk_clampf(g, 0.05f, 1.0f); }
BRK_COLD void brk_snap(float slices) { default_context.control.snap = brk_clampf(slices, 0.0f, 16.0f); }
BRK_COLD void brk_gen(const brk_gen_t *g) { default_context.control.generator = *g; }
BRK_COLD void brk_seed(uint32_t seed) { default_context.scheduler.rng = seed ? seed : 1u; }
BRK_COLD void brk_step_set(uint32_t i, const brk_step_t *s)
{
    if (i < BRK_MAX_STEPS)
        default_context.control.pattern[i] = *s;
}
BRK_COLD void brk_step_get(uint32_t i, brk_step_t *s)
{
    if (i < BRK_MAX_STEPS)
        *s = default_context.control.pattern[i];
}

BRK_COLD void brk_key(int slice, int down) { brk_key_vel(slice, down, 16u); }
BRK_COLD void brk_key_vel(int slice, int down, uint32_t vel)
{
    if (default_context.event.key_write - default_context.event.key_read >= QLEN)
        return;                          /* full: the press is dropped rather than a queue overrun */
    default_context.event.keys[default_context.event.key_write % QLEN].slice = (int8_t)slice;
    default_context.event.keys[default_context.event.key_write % QLEN].down = (uint8_t)(down != 0);
    default_context.event.keys[default_context.event.key_write % QLEN].vel = (uint8_t)(vel < 1u ? 1u : vel > 16u ? 16u : vel);
    __asm__ volatile("" ::: "memory");   /* the event before its index */
    default_context.event.key_write++;
}

BRK_COLD void brk_pad(int pad, int down)
{
    if (pad < 0 || pad >= BRK_NPADS)
        return;
    if (pad == PAD_TAPESTOP && down)
        default_context.control.cut = 0u;
    if (pad != PAD_TAPESTOP && down && (default_context.control.pads >> PAD_TAPESTOP) & 1u && default_context.control.padset.stop_mode == STOP_SCRATCH) {
        default_context.control.cut |= 1u << pad;              /* SCRATCH held: the other black keys are the fader */
        return;
    }
    if (!down && (default_context.control.cut >> pad) & 1u) {
        default_context.control.cut &= ~(1u << pad);
        return;
    }
    if (down)
        default_context.control.pads |= 1u << pad;
    else
        default_context.control.pads &= ~(1u << pad);
}

BRK_COLD void brk_jog(int32_t detents) { default_context.control.jog += detents; }
BRK_COLD void brk_half_mode(int dbl) { default_context.control.half_mode = dbl != 0; }
BRK_COLD void brk_half_pitch(int pitch) { default_context.control.half_pitch = (int8_t)(pitch < -12 ? -12 : pitch > 12 ? 12 : pitch); }
BRK_COLD void brk_glitch(uint32_t word) { default_context.control.glitch_config = word; }
BRK_COLD void brk_chromatic_sample(int slice) { default_context.event.chromatic_sample = slice >= 0 && slice < (int)BRK_MAX_SLICES ? slice : -1; }
BRK_COLD void brk_chromatic_key(int key, int pitch, int down)
{
    chrom_ev_t *e;
    if (key < 0 || key >= 27 || default_context.event.chromatic_write - default_context.event.chromatic_read >= QLEN)
        return;
    e = &default_context.event.chromatic[default_context.event.chromatic_write % QLEN];
    e->key = (uint8_t)key;
    e->pitch = (int8_t)(pitch < -48 ? -48 : pitch > 48 ? 48 : pitch);
    e->down = (uint8_t)(down != 0);
    __asm__ volatile("" ::: "memory");
    default_context.event.chromatic_write++;
}
BRK_COLD void brk_random(uint32_t word) { default_context.control.random_config = word; }

BRK_COLD void brk_randomize(void)
{
    const brk_break_t *b = default_context.lifecycle.current_break;
    uint32_t i, n;
    if (!b)
        return;
    n = loop_steps(b);
    for (i = 0; i < n; i++) {
        uint32_t in_bar = i % BRK_STEPS_PER_BAR;
        int32_t f = follow_slice(b, i);
        if (in_bar % 4u == 0u)           /* the beats keep the loop's own slices */
            default_context.control.pattern[i].slice = (int8_t)(f >= 0 ? f : BRK_NO_SLICE);
        else
            default_context.control.pattern[i].slice = (int8_t)(brk_rand(&default_context.scheduler.rng) % b->nslices);
        default_context.control.pattern[i].on = 1u;
    }
}

void brk_status(brk_status_t *st) { *st = default_context.lifecycle.status; }

/* the Slice Map, heard (MM-SM): the first 60 ms of each slice's hit through three bands, a low one (under ~120 Hz:
 * a kick's body), a middle one (~250 Hz .. 4 kHz: a snare's body and crack) and a high one (over ~7 kHz: hats and
 * cymbals). A slice loud in the low band is a KICK, loud in the middle (and less so low) a SNARE, a quiet one mostly
 * high a HAT; other hits with something in them PERC. Each of KICK, SNARE and HAT gets its likeliest slice at the
 * least, so a break with hits in it always has all three. The same audio gives the same map (every load, every
 * boot): nothing to set by hand */
BRK_COLD void brk_roles(const uint8_t *roles, uint32_t n)
{
    uint32_t i;
    for (i = 0; i < BRK_MAX_SLICES; i++)
        default_context.role.roles[i] = i < n ? roles[i] : 0u;
}
BRK_COLD void brk_drum_lanes(uint16_t kick, uint16_t snare, uint16_t hat)
{
    default_context.role.drum_lanes[0] = kick;
    default_context.role.drum_lanes[1] = snare;
    default_context.role.drum_lanes[2] = hat;
}
BRK_COLD void brk_role_hit(uint32_t role)
{
    if (role < N_ROLES)
        default_context.role.hit_requests[role]++;
}
uint32_t brk_renders(void) { return default_context.lifecycle.render_count; }

uint32_t brk_clock_ticks(uint16_t *off, uint32_t max)
{
    uint32_t i, n = default_context.event.clock_count < max ? default_context.event.clock_count : max;
    for (i = 0; i < n; i++)
        off[i] = default_context.event.clock_offsets[i];
    return n;
}

uint32_t brk_step_events(uint16_t *off, uint8_t *idx, uint32_t max)
{
    uint32_t i, n = default_context.event.step_count < max ? default_context.event.step_count : max;
    for (i = 0; i < n; i++) {
        off[i] = default_context.event.step_offsets[i];
        idx[i] = default_context.event.step_indices[i];
    }
    return n;
}

uint32_t brk_role_events(uint16_t *off, uint8_t *bits, uint32_t max)
{
    uint32_t i, n = default_context.event.role_count < max ? default_context.event.role_count : max;
    for (i = 0; i < n; i++) {
        off[i] = default_context.event.role_offsets[i];
        bits[i] = default_context.event.role_bits[i];
    }
    return n;
}

void brk_sync(uint32_t n24, float age)
{
    float sl = step_len(&default_context), len, pos, err;
    if (!default_context.control.playing || !default_context.event.steps_total || !default_context.repeat.step_length)
        return;
    len = (float)default_context.repeat.step_length;
    pos = (float)(default_context.event.steps_total - 1u) + (len - default_context.timing.to_next) / len;   /* local position in 16ths */
    err = pos - ((float)n24 * (1.0f / 6.0f) + age / sl);       /* > 0: follower is ahead */
    if (err > 1.5f || err < -1.5f) {
        uint32_t n = loop_steps(default_context.lifecycle.current_break);
        uint32_t want = n24 / 6u + (uint32_t)(age / sl) + 1u;
        default_context.scheduler.step = (int32_t)((want + n - 1u) % n);
        if (default_context.split.active_half >= 0)
            default_context.scheduler.step = (int32_t)((uint32_t)default_context.split.active_half * (n / 2u) + ((uint32_t)default_context.scheduler.step + 1u) % (n / 2u) + n - 1u) % (int32_t)n;
        default_context.event.steps_total = want;
        default_context.timing.to_next = 1.0f;
        default_context.event.clock_phase = 12u;
        default_context.timing.sync_rate = 1.0f;
        return;
    }

    /* Second-order digital PLL: proportional phase correction plus a bounded frequency
     * integrator. Each incoming MIDI clock edge updates the loop; corrections remain
     * continuous (no sample-position jump) and the integrator removes steady drift. */
    default_context.timing.to_next += err * sl * 0.30f;
    default_context.timing.sync_rate += err * 0.0015f;
    if (default_context.timing.sync_rate < 0.985f) default_context.timing.sync_rate = 0.985f;
    if (default_context.timing.sync_rate > 1.015f) default_context.timing.sync_rate = 1.015f;
    if (default_context.timing.to_next < 1.0f)
        default_context.timing.to_next = 1.0f;
}

uint32_t brk_step_len_samples(void) { return (uint32_t)step_len(&default_context); }
