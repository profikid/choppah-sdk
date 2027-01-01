/* SPDX-License-Identifier: MPL-2.0 */

#pragma once

#include "choppah/engine/brk_context.h"

#include "choppah/engine/adpcm.h"



/* Private playback state layout shared by implementation translation units. */

#define QLEN 32u

#define CLK_MAX 32u

#define EV_MAX 8u

#define OVB 64u

#define OV_CK 4096u

#define LY_NCK 192u

#define LY_FADE (1.0f / 220.0f)

#define LY_NONE 0xFFFFFFFFu

#define SQ_LEN 16u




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
    volatile int resample;                /* 1: the tempo moves the anchor but not the pitch (pitch mode 2) */
    volatile float gate, snap, grain, stretch, stretch_steps, stretch_release;
    brk_gen_t generator;
    brk_padset_t padset;
    brk_step_t pattern[BRK_MAX_STEPS];
    volatile uint32_t keys[BRK_KEYS], slice_fx[BRK_KEYS];
    volatile int32_t jog;
    volatile uint32_t cut;
    volatile int half_mode;
    volatile float cyc_ratio, cyc_len, cyc_width;   /* CYCLIC (brk_cyclic_ctx): its ratio; the cycle, samples; how much of it fades, 0..1 */
    volatile int8_t half_pitch;
    volatile uint32_t random_config, glitch_config;
    volatile int half_request;
    volatile uint32_t phrase;
} brk_control_state_t;


typedef union { uint32_t w; brk_slicefx_t f; } slxword_t;


typedef union { uint32_t w; brk_keyset_t k; } keyword_t;



typedef struct { int8_t slice; uint8_t down; uint8_t vel; } kev_t;


typedef struct { uint8_t key; int8_t pitch; uint8_t down; } chrom_ev_t;
#define TQLEN 8u                         /* the timed keys waiting (brk_key_at_ctx): a few ms of a sequence's ahead */
typedef struct { int8_t slice; uint8_t down; uint8_t vel; uint8_t rsv; uint32_t at; } tkev_t;   /* slice < 0: a flush */



/* ----------------------------------------------------------------- render --- */
typedef struct {
    float pos, dir;                      /* dir +1 / -1 */
    float lo, hi;                        /* bounds: it stops (or loops) there */
    float amp, amp_to, amp_step;
    int32_t slice;
    uint8_t active, loop, stretch_on, grain_on;
    uint8_t choke_bypass;                /* manually played white-key slices stay audible over CHOKE */
    uint8_t late;                        /* STRETCH played it: it is behind the loop, so once let go nothing runs on from it */
    uint8_t wrap;                        /* runs on round the whole loop (playing, forwards) */
    float g_pos[2], g_age;               /* KEEP LENGTH: the two grains' read positions, samples into the cycle */
    float stretch;                        /* per-voice smoothed time expansion, 1x is bypass */
    float drift, fade;                   /* CYCLIC: how far the head (g_pos[0]) has got from pos; the old head's (g_pos[1]) share left */
    uint8_t cyc;                         /* CYCLIC plays it */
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
    float stretch_x, stretch_at;         /* STRETCH: the ratio sounding this block (1 none); how far on its way, 0..1 */
    uint8_t half_latched;                /* HALF SPEED's MODE as it plays: 0 HALF, 1 DOUBLE, 2 STRETCH, 3 CYCLIC */
    uint8_t cyclic;                      /* the stretch sounding (or the last one) is CYCLIC's, not STRETCH's grains */
    float cyc_len, cyc_fade;             /* CYCLIC this block: its cycle, samples; a splice's step a sample */
} brk_modifier_state_t;


typedef struct {
    float to_next;                       /* samples to the next default_context.scheduler.step */
    float sync_rate;                      /* the MIDI PLL's small frequency correction */
    float gate_amp;
    float choke_amp;                    /* TAPE STOP's CHOKE: fade the break bus, not transport or layer buses */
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


/* STRETCH's own time. Held, the break goes by in slow motion: its steps, its slices and a key's loop last the ratio
 * times as long, and go round as ever. The transport's steps count on underneath (the clock, the patterns, the pack's
 * loops), so let go, the loop and the key's are where they would have been. */
typedef struct {
    uint8_t held, on, now;               /* the pad down in STRETCH; its steps running; a step of its own sounding */
    int32_t step;                        /* the loop's step in slow motion */
    uint32_t bar;                        /* the loops begun, in slow motion (the generator's phrase) */
    float left;                          /* samples of its own time to the next */
    float x;                             /* the ratio, eased as the voices ease it */
    float grid[2];                       /* each key lane: samples to its repeat had STRETCH not been held */
    uint8_t back;                        /* let go and on its way back (brk_stretch_release_ctx); held stays 1 until there */
    float from, back_at;                 /* the doublings it was let go at; how far back, 0..1 */
} brk_slow_state_t;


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


/* the split (PRD S-030): brk_break_t.split */
typedef struct {
    int active_half;
    uint32_t phrase_bar;
} brk_split_state_t;


typedef struct {
    kev_t keys[QLEN];
    volatile uint32_t key_write, key_read;
    chrom_ev_t chromatic[QLEN];
    volatile uint32_t chromatic_write, chromatic_read;
    tkev_t timed[TQLEN];                 /* brk_key_at_ctx's keys, in time order, each taken in the block it falls in */
    volatile uint32_t timed_write, timed_read;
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
    uint32_t at;                         /* its place: whole samples, */
    float rest, amp, lp;                 /* and what is left (0 .. 1: one float has too few bits for a long loop: from
                                          * 65,536 samples on it holds 128ths, and a step of 0.3628 (16 kHz) became 0.3594,
                                          * 16 cents flat); its fade, its filter */
    uint32_t age;                        /* when it came on (renders): the oldest gives up its voice */
    uint8_t on, pend, pon, pq, restart; /* on; a change waiting (pon at quantise pq); restart at default_context.scheduler.bar 1 */
    int8_t vox;                          /* its voice, or -1 */
} ly_loop_t;


typedef struct { uint8_t chromatic, root, attack, decay, sustain, release; } ly_sinst_t;


typedef struct {
    float pos, inc, amp, env, dk, env_a, env_d, env_r;
    float gain;                          /* its velocity, squared */
    uint32_t age;
    int8_t shot;                         /* -1: free */
    uint8_t held, rel, cut, chromatic, env_stage, root, note, sustain;
    ly_dec_t dec;
} ly_shot_t;


/* STRETCH on a layer voice (brk_stretch_layer_buffer_ctx): two grains reading at the tempo's own speed, sown in turn where the
 * voice has slowly got to. Each has a decoder of its own, copied from the voice's, so nothing is decoded again from a mark */
typedef struct {
    ly_dec_t dec[2];
    float g[2], age;                     /* their places; samples into the cycle */
    union {
        float at;                        /* a loop's slow place (its pos stays on the bars; a shot's pos is its slow place) */
        float tick;                      /* a shot's envelope, in slow motion too */
    };
    float mix;                           /* leaving: how much of the grains is left */
    float fade;                          /* CYCLIC: the old head's (g[1]) share left; age is then the drift */
    uint8_t on;                          /* 0 none, 1 stretched, 2 leaving */
    uint8_t cyc;                         /* CYCLIC's heads, not STRETCH's grains */
} ly_grain_t;
typedef struct { ly_grain_t loop[BRK_LY_LV], shot[BRK_LY_SV]; } ly_stretch_t;


typedef struct {
    ly_stretch_t *stretch;               /* the caller's, 0: STRETCH leaves the layer alone */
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
    struct { int8_t shot; uint8_t q, note, vel; } pending_shots[BRK_LY_SV];
    volatile uint16_t shot_queue[SQ_LEN];
    volatile uint32_t shot_queue_write, shot_queue_read;
    volatile uint32_t timed;             /* brk_ly_hit_at_ctx: the tick << 4 | the shot, 0 none waits */
    uint32_t timed_in;                   /* it starts this many samples into the block, 0 not in this one */
    uint8_t timed_shot;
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
    volatile uint8_t hit_vel[N_ROLES];   /* the last hit's velocity, 1..16 */
    uint8_t miss;                        /* bit r: role r found no slice (a drum lane or a role hit silent) */
} brk_role_state_t;





struct brk_engine_context {
    brk_lifecycle_state_t lifecycle;
    brk_control_state_t control;
    brk_scheduler_state_t scheduler;
    brk_modifier_state_t modifier;
    brk_timing_state_t timing;
    brk_repeat_state_t repeat;
    brk_double_state_t dbl;
    brk_slow_state_t slow;
    brk_scratch_state_t scratch;
    brk_random_state_t random;
    brk_glitch_state_t glitch;
    brk_voice_state_t voice;
    brk_split_state_t split;
    brk_event_state_t event;
    brk_layer_state_t layer;
    brk_handoff_state_t handoff;
    brk_role_state_t role;
};



/* STRETCH's ratio as set: brk_stretch_ctx's, or without one the pad's own rate (dbl_rate, 2X..8X) */
static inline float brk_stretch_set(const brk_engine_context_t *ctx)
{
    float r = ctx->control.stretch;
    uint32_t d = ctx->control.padset.dbl_rate;
    return r > 1.0001f ? r : (float)(2u + (d > 6u ? 6u : d));
}
/* The time stretch sounding now: 1 (none) unless HALF SPEED is held in STRETCH, then that ratio, or with a time set
 * (brk_stretch_time_ctx) as far as it has got towards it; let go with a release set, on its way back. Worked out once a block (brk_stretch_block). */
static inline float brk_stretch_now(const brk_engine_context_t *ctx) { return ctx->modifier.stretch_x; }
static inline uint32_t brk_dbl_hits(const brk_engine_context_t *ctx)   /* DOUBLE's hits a step */
{
    return 2u + ctx->control.padset.dbl_rate % BRK_DBL_RATES;
}

/* HALF SPEED held, by the MODE it is in (half_latched): the modes share the pad and no setting. DOUBLE takes the
 * loop's voice over; STRETCH slows the break's time (brk_slow_state_t) */
#define HALF_IS(ctx, m) ((((ctx)->scheduler.pads_now >> PAD_HALF) & 1u) && (ctx)->modifier.half_latched == (m))
#define DBL_HELD(ctx) HALF_IS(ctx, 1u)
#define STR_HELD(ctx) HALF_IS(ctx, 2u)
#define CYC_HELD(ctx) HALF_IS(ctx, 3u)   /* CYCLIC: STRETCH's slow time (or a quick one, under 1x), its own sound and settings */
#define BRK_STRETCHED(x) ((x) > 1.0001f || (x) < 0.9999f)



void brk_scheduler_slow_step(brk_engine_context_t *ctx, const brk_break_t *b, float sl, float sw);
void brk_stretch_block(brk_engine_context_t *ctx, uint32_t n, float sl);
void brk_context_bind(brk_engine_context_t *ctx);
void brk_context_defaults(brk_engine_context_t *ctx);

void brk_layer_block(brk_engine_context_t *ctx, int playing);
void brk_layer_step(brk_engine_context_t *ctx, uint32_t st);
float brk_layer_sample(brk_engine_context_t *ctx, int playing, float sl, float half, float tape_speed);
void brk_layer_status(brk_engine_context_t *ctx);
int brk_layer_start_shot(brk_engine_context_t *ctx, uint32_t s, uint32_t note);

float brk_hermite(brk_engine_context_t *ctx, const brk_break_t *b, float pos);
void brk_scratch_tick(brk_engine_context_t *ctx, const brk_break_t *b, float norm, float sl, float *acc, float *ea, float *va);
void brk_voice_tick(brk_engine_context_t *ctx, const brk_break_t *b, voice_t *o, float inc, float pf, int resample, float *acc, float *ea, float *va);

void brk_handoff_read_span(brk_engine_context_t *ctx, const brk_break_t *b, uint32_t *lo, uint32_t *hi);
void brk_scheduler_begin_step(brk_engine_context_t *ctx, const brk_break_t *b);
int32_t brk_scheduler_pattern_hit(brk_engine_context_t *ctx, const brk_break_t *b, const brk_step_t *step, int *reverse);


int32_t brk_fold_slice(brk_engine_context_t *ctx, const brk_break_t *b, int32_t s);
int32_t brk_follow_slice(const brk_break_t *b, uint32_t i);
int32_t brk_generate_slice(brk_engine_context_t *ctx, const brk_break_t *b, int32_t f);

/* Shared playback envelope constants and private voice/key module interfaces. */
#define FADE_IN 44.0f
#define FADE_OUT 88.0f
#define GATE_FADE 132.0f
float brk_voice_step_len(const brk_engine_context_t *context);
uint32_t brk_voice_loop_steps(const brk_break_t *break_data);
void brk_voice_start(brk_engine_context_t *context, const brk_break_t *break_data, int32_t slice, int reverse, float at, float gain);
void brk_voice_role_event(brk_engine_context_t *context, int32_t slice);
void brk_voice_trigger(brk_engine_context_t *context, const brk_break_t *break_data, int32_t slice, int reverse);
void brk_voice_key_refresh(brk_engine_context_t *context, lane_t *lane, const brk_break_t *break_data, int32_t slice);
void brk_voice_key_begin(brk_engine_context_t *context, lane_t *lane, const brk_break_t *break_data, int32_t slice);
void brk_voice_key_let_go(brk_engine_context_t *context, lane_t *lane, const brk_break_t *break_data);
void brk_voice_chromatic_start(brk_engine_context_t *context, const brk_break_t *break_data, int32_t slice, int32_t pitch);
int brk_voice_half_of(const brk_break_t *break_data, int32_t slice);
int brk_voice_suppressed(brk_engine_context_t *context);
int brk_voice_rings(const brk_engine_context_t *context);
void brk_voice_roll_begin(brk_engine_context_t *context, const brk_break_t *break_data);
void brk_voice_key_snapped(brk_engine_context_t *context, lane_t *lane, const brk_break_t *break_data);
void brk_voice_key_press(brk_engine_context_t *context, lane_t *lane, const brk_break_t *break_data, int32_t slice, int playing, float slice_length);
void brk_voice_key_press_at(brk_engine_context_t *context, lane_t *lane, int32_t slice, float wait);

lane_t *brk_voice_lane_for(brk_engine_context_t *context, const brk_break_t *break_data, int32_t slice);

void brk_pad_chop_hit(brk_engine_context_t *context, const brk_break_t *break_data, int32_t slice, float gain, int reverse, uint32_t gate, float pitch);
void brk_pad_role_hit(brk_engine_context_t *context, const brk_break_t *break_data, uint32_t role);
int32_t brk_pad_drum_slice(brk_engine_context_t *context, const brk_break_t *break_data, uint32_t step);
int brk_pad_double_free(brk_engine_context_t *context);
void brk_pad_double_hit(brk_engine_context_t *context, const brk_break_t *break_data);
int brk_modifier_glitch_free(brk_engine_context_t *context);
int32_t brk_modifier_random_roll(brk_engine_context_t *context, const brk_break_t *break_data, int *reverse);
void brk_modifier_glitch_start(brk_engine_context_t *context, const brk_break_t *break_data, uint32_t config, uint32_t grid_steps);

void brk_scheduler_on_step(brk_engine_context_t *context, const brk_break_t *break_data);


void brk_pad_state_changed(brk_engine_context_t *ctx, const brk_break_t *break_info,
                           uint32_t pads, float step_samples);
extern const float BRK_ROLL_STEPS[BRK_ROLL_DIVS];


/* Private top-level sample render entry point, called by the public process API. */
void brk_render_context(brk_engine_context_t *ctx, float *out, uint32_t samples);
