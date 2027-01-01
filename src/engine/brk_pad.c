/* SPDX-License-Identifier: MPL-2.0 */
/* Manual slice triggers, role/drum events and DOUBLE pad actions. */
#include "choppah/engine/brk.h"
#include "choppah/engine/brk_context.h"
#include "choppah/engine/brk_math.h"
#include "internal/brk_internal.h"

void brk_pad_chop_hit(brk_engine_context_t *ctx, const brk_break_t *b, int32_t s, float gain, int rev, uint32_t gate, float pitch)
{
    voice_t *n;
    if (s < 0 || (uint32_t)s >= b->nslices || ctx->voice.lanes[0].slice >= 0 || brk_voice_suppressed(ctx))
        return;
    brk_voice_role_event(ctx, s);
    brk_voice_start(ctx, b, s, rev, -1.0f, gain);
    n = &ctx->voice.voices[ctx->voice.current];
    if (!ctx->control.playing || ctx->control.gate <= 0.0f) {  /* (dry, or over a silent break: to the slice's end) */
        n->hi = (float)b->slice[s + 1];
        n->wrap = 0u;
    }
    {                                    /* the hit's gate times HOME's GATE (the loop's; at 0 only the loop is silent):
                                          * this much, then a fade */
        float gl = (gate < 100u ? (float)gate * 0.01f : 1.0f) * (ctx->control.gate > 0.0f ? ctx->control.gate : 1.0f);
        if (gl < 0.999f)
            n->gate_left = gl * (float)(b->slice[s + 1] - b->slice[s]);
    }
    ctx->voice.lanes[0].pitch = 0.0f;
    ctx->repeat.step_pitch = pitch;
}

/* a role's first slice (MIDI's drum notes): on the break's voice, at once */
static int32_t role_first(brk_engine_context_t *ctx, const brk_break_t *b, uint32_t role)
{
    uint8_t list[BRK_MAX_SLICES];
    uint32_t n = role_slices(ctx->role.roles, b->nslices, role, list);
    if (!n) {
        ctx->role.miss |= (uint8_t)(1u << role);
        return -1;
    }
    ctx->role.miss &= (uint8_t)~(1u << role);
    return list[0];
}
void brk_pad_role_hit(brk_engine_context_t *ctx, const brk_break_t *b, uint32_t role)
{
    uint32_t vel = ctx->role.hit_vel[role];
    brk_pad_chop_hit(ctx, b, role_first(ctx, b, role), (float)(vel * vel) * (1.0f / 256.0f), 0, 100u, 0.0f);
}
/* the pattern's drum lanes at this default_context.scheduler.step (bit at, the default_context.scheduler.bar's 16th): the slice they put in the loop's place, -1 none.
 * One voice, so one wins: the snare, then the kick, then the hat */
int32_t brk_pad_drum_slice(brk_engine_context_t *ctx, const brk_break_t *b, uint32_t at)
{
    static const uint8_t ORDER[3] = {1u, 0u, 2u};
    uint32_t k;
    for (k = 0; k < 3u; k++)
        if (ctx->role.drum_lanes[ORDER[k]] >> at & 1u) {
            int32_t s = role_first(ctx, b, ORDER[k]);
            if (s >= 0)
                return s;
        }
    return -1;
}

/* DOUBLE: nothing else owns the loop's voice (a roll, TAPE STOP, a key looping or waiting) */
int brk_pad_double_free(brk_engine_context_t *ctx)
{
    return !(ctx->scheduler.pads_now & (1u << PAD_ROLL8 | 1u << PAD_ROLL16 | 1u << PAD_ROLL32 | 1u << PAD_TAPESTOP)) &&
           ctx->voice.lanes[0].slice < 0 && ctx->voice.lanes[0].pending == BRK_NO_SLICE;
}

/* DOUBLE's hit at the virtual default_context.scheduler.step `dbl_vs`: the pattern's slice there, or the loop's own when one starts there (else
 * the voice runs on); the generator and the drum lanes keep to the real steps */
void brk_pad_double_hit(brk_engine_context_t *ctx, const brk_break_t *b)
{
    uint32_t vs = ctx->dbl.virtual_step % brk_voice_loop_steps(b);
    const brk_step_t *p = &ctx->control.pattern[vs];
    int rev = (ctx->scheduler.pads_now >> PAD_REVERSE) & 1u;
    int32_t s;
    if (!p->on || brk_voice_rings(ctx))
        return;
    s = p->slice >= 0 ? p->slice : brk_follow_slice(b, vs);
    if (s < 0)
        return;
    if (p->flags & STEP_REVERSE)
        rev ^= 1;
    ctx->repeat.step_pitch = (float)p->pitch;
    ctx->voice.lanes[0].pitch = 0.0f;
    brk_voice_trigger(ctx, b, brk_fold_slice(ctx, b, s), rev);
    ctx->repeat.step_pitch = (float)p->pitch;
}

/* CYCLIC's AUTO-D (main loop): the cycle the break itself repeats at. Its loudest 2048 samples against what follows
 * them, 50 to 1000 samples on: the lag that matches best, as the cycle that long at the tempo. A splice of a whole
 * period runs on, so the tone keeps its pitch and the metal goes */
#define AD_WIN 2048u
#define AD_MAX 1000u
BRK_COLD uint32_t brk_cyclic_auto_ctx(brk_engine_context_t *ctx)
{
    const brk_break_t *b = ctx->lifecycle.current_break;
    uint32_t k, i, at = 0u, lag = 0u, loud = 0u;
    float best = 0.0f;
    if (!b || !b->pcm || b->len <= AD_WIN + AD_MAX || !b->rate || !b->bpm_x100)
        return 500u;
    for (k = 0; k + AD_WIN + AD_MAX < b->len; k += 512u) {
        uint32_t s = 0u;
        for (i = 0; i < AD_WIN; i += 8u) {
            int32_t v = b->pcm[k + i];
            s += (uint32_t)(v < 0 ? -v : v);
        }
        if (s > loud) {
            loud = s;
            at = k;
        }
    }
    for (k = 50u; k <= AD_MAX; k += 2u) {
        float xy = 0.0f, yy = 1.0f;
        for (i = 0; i < AD_WIN; i += 4u) {
            float y = (float)b->pcm[at + i + k];
            xy += (float)b->pcm[at + i] * y;
            yy += y * y;
        }
        if (xy > 0.0f && xy * (xy / yy) > best) {
            best = xy * (xy / yy);
            lag = k;
        }
    }
    if (!lag)
        return 500u;
    return (uint32_t)(brk_clampf((float)lag * (float)BRK_SR / (float)b->rate * (float)b->bpm_x100 / (ctx->control.tempo * 100.0f),
                                 20.0f, 2000.0f) + 0.5f);
}

/* Shared pad roll divisions used by pad transitions and the render loop. */
const float BRK_ROLL_STEPS[BRK_ROLL_DIVS] = {4.0f, 2.0f, 1.0f, 0.5f, 0.25f, 4.0f / 3.0f, 2.0f / 3.0f, 1.0f / 3.0f,
                                             3.0f, 6.0f, 8.0f, 8.0f / 3.0f};

/* STRETCH's own steps begin where the transport's are (again after a stop or a break change) */
static void slow_steps(brk_engine_context_t *ctx)
{
    if (!ctx->control.playing)
        ctx->slow.on = 0u;
    else if (!ctx->slow.on && ctx->scheduler.step >= 0 && ctx->event.steps_total) {
        ctx->slow.on = 1u;
        ctx->slow.step = ctx->scheduler.step;
        ctx->slow.bar = ctx->scheduler.bar;
        ctx->slow.left = ctx->timing.to_next;
    }
}
/* How high it still is, `at` (0..1) of the way back: dropped from 1, a bounce to a quarter, one to a sixteenth, down */
static float bounce(float at)
{
    float u = at * 2.5f, d;
    if (u < 1.0f)
        return 1.0f - u * u;
    d = u < 2.0f ? u - 1.5f : u - 2.25f;
    return (u < 2.0f ? 0.25f : 0.0625f) - d * d;
}
/* The pad let go: another block of the way back, 0 once there is none (no release set, nothing stretched yet, the pad
 * pressed in another mode, or it has landed) */
static int stretch_back(brk_engine_context_t *ctx, uint32_t n, float sl)
{
    float steps = ctx->control.stretch_release, h;
    if (!ctx->slow.held || ctx->modifier.cyclic || steps <= 0.01f || ((ctx->scheduler.pads_now >> PAD_HALF) & 1u))
        return 0;
    if (!ctx->slow.back) {
        ctx->slow.back = 1u;
        ctx->slow.from = brk_log2f_c(ctx->modifier.stretch_x);
        ctx->slow.back_at = 0.0f;
    }
    ctx->slow.back_at += (float)n / (steps * sl);
    if (ctx->slow.back_at >= 1.0f || ctx->slow.from < 0.01f)
        return 0;
    h = ctx->slow.from * bounce(ctx->slow.back_at);
    ctx->modifier.stretch_x = brk_exp2f_c(h > 0.001f ? h : 0.001f);   /* (over 1 where it touches: the grains run on) */
    slow_steps(ctx);
    return 1;
}
/* STRETCH, once a block of n samples (sl: a 16th's): how far from 1 to its ratio, a doubling always taking as long.
 * There, it follows the ratio as it is turned; the pad let go, it bounces back (stretch_back) or is off at once. Its
 * own steps begin where the transport's are, and a key's loop goes back to the grid it left */
void brk_stretch_block(brk_engine_context_t *ctx, uint32_t n, float sl)
{
    int cyc = CYC_HELD(ctx);
    float steps = cyc ? 0.0f : ctx->control.stretch_steps, r = cyc ? ctx->control.cyc_ratio : brk_stretch_set(ctx);
    uint32_t j;
    ctx->modifier.cyc_len = ctx->control.cyc_len;
    {                                    /* a splice fades over WIDTH of the cycle, and is over by the next one */
        float w = 1.0f / (ctx->control.cyc_width * ctx->control.cyc_len + 4.0f),
              k = brk_absf(1.0f - 1.0f / (cyc ? r : 1.0f)) / ctx->control.cyc_len;
        ctx->modifier.cyc_fade = w > k ? w : k;
    }
    if (cyc || STR_HELD(ctx)) {
        if (ctx->modifier.cyclic != cyc) /* from the other one on its way back, or turned to it held: from its start */
            ctx->slow.back = 0u;
        ctx->modifier.cyclic = (uint8_t)cyc;
    }
    if (!cyc && !STR_HELD(ctx)) {
        if (stretch_back(ctx, n, sl))
            return;
        if (ctx->slow.held)
            for (j = 0; j < 2u; j++)
                if (ctx->voice.lanes[j].slice >= 0)
                    ctx->voice.lanes[j].left = ctx->slow.grid[j];
        ctx->slow.held = ctx->slow.on = ctx->slow.back = 0u;
        ctx->slow.x = 1.0f;
        ctx->modifier.stretch_at = 0.0f;
        ctx->modifier.stretch_x = 1.0f;
        return;
    }
    if (ctx->slow.back) {                /* pressed again on its way back: on from there */
        ctx->slow.back = 0u;
        ctx->modifier.stretch_at = brk_clampf(brk_log2f_c(ctx->modifier.stretch_x) / brk_log2f_c(r), 0.0f, 1.0f);
    }
    if (!ctx->slow.held) {
        ctx->slow.held = 1u;
        ctx->slow.x = 1.0f;
        for (j = 0; j < 2u; j++)
            ctx->slow.grid[j] = ctx->voice.lanes[j].left;
    }
    slow_steps(ctx);
    if (ctx->modifier.stretch_at < 1.0f)
        ctx->modifier.stretch_at = steps > 0.01f ? ctx->modifier.stretch_at + (float)n / (steps * sl) : 1.0f;
    if (ctx->modifier.stretch_at >= 1.0f) {
        ctx->modifier.stretch_at = 1.0f;
        ctx->modifier.stretch_x = r;
    } else
        ctx->modifier.stretch_x = brk_exp2f_c(brk_log2f_c(r) * ctx->modifier.stretch_at);
}

void brk_pad_state_changed(brk_engine_context_t *ctx, const brk_break_t *b, uint32_t now, float sl)
{
    uint32_t on = now & ~ctx->scheduler.pads_now, off = ctx->scheduler.pads_now & ~now;
    int32_t previous_roll_pad = ctx->repeat.roll_pad;
    voice_t *c = &ctx->voice.voices[ctx->voice.current];
    uint32_t rolls = now & (1u << PAD_ROLL8 | 1u << PAD_ROLL16 | 1u << PAD_ROLL32), k;
    ctx->scheduler.pads_now = now;
    for (k = 0; k < 3u; k++)             /* the roll pad pressed last sets the rate */
        if ((on >> k) & 1u)
            ctx->repeat.roll_pad = (int32_t)k;
    if (ctx->repeat.roll_pad < 0 || !((rolls >> ctx->repeat.roll_pad) & 1u))
        for (ctx->repeat.roll_pad = -1, k = 0; k < 3u; k++)
            if ((rolls >> k) & 1u)
                ctx->repeat.roll_pad = (int32_t)k;
    if (rolls) {
        if (ctx->repeat.roll_slice >= 0 && ctx->repeat.roll_pad != previous_roll_pad) {
            uint8_t level = ctx->control.padset.roll[ctx->repeat.roll_pad].level;
            ctx->repeat.roll_gain = (float)(level ? level : 100u) * 0.01f;
        }
        ctx->repeat.roll_len = BRK_ROLL_STEPS[ctx->control.padset.roll_div[ctx->repeat.roll_pad] % BRK_ROLL_DIVS] * sl;
        if (ctx->repeat.roll_slice < 0 && !ctx->repeat.roll_arm) {
            if (ctx->control.playing)
                ctx->repeat.roll_arm = 1u;           /* on the grid: from the next ctx->scheduler.step */
            else if (c->active) {        /* free play: from the slice's start, now */
                brk_voice_roll_begin(ctx, b);
                ctx->repeat.roll_left = 0.0f;
            }
        }
    } else {
        ctx->repeat.roll_slice = -1;
        ctx->repeat.roll_arm = 0u;
    }
    if (on & 1u << PAD_REVERSE && c->active) {   /* reverse flips the voice playing now */
        c->dir = -1.0f;
        c->lo = (float)b->slice[c->slice];
    }
    if (off & 1u << PAD_REVERSE && c->active) {
        c->dir = 1.0f;
        c->hi = (float)b->len;
    }
    if (on & 1u << PAD_HALF) {           /* HALF SPEED: HALF, DOUBLE, STRETCH or CYCLIC */
        ctx->modifier.half_latched = (uint8_t)ctx->control.half_mode;
        ctx->dbl.arm = (uint8_t)(ctx->control.half_mode == 1 && ctx->control.playing);
    }
    if (off & 1u << PAD_HALF) {
        ctx->dbl.arm = ctx->dbl.on = 0u;
        ctx->dbl.remaining = 0u;
    }
    if (off & 1u << PAD_GLITCH)          /* GLITCH let go: the loop's from the next ctx->scheduler.step (it counted on) */
        ctx->glitch.on = 0u;
    if (on & 1u << PAD_TAPESTOP && ctx->control.padset.stop_mode == STOP_SCRATCH) {   /* SCRATCH: the hand on the record */
        if (!c->active && b->nslices) {  /* (nothing sounding: the record where the break last was) */
            brk_voice_start(ctx, b, ctx->scheduler.last_slice >= 0 && (uint32_t)ctx->scheduler.last_slice < b->nslices ? ctx->scheduler.last_slice : 0, 0, -1.0f, 1.0f);
            c = &ctx->voice.voices[ctx->voice.current];
        }
        if (ctx->control.gate <= 0.0f && c->amp_to <= 0.0f) {   /* (over a silent break the record is heard) */
            c->amp_to = 1.0f;
            c->amp_step = 1.0f / FADE_IN;
        }
        c->lo = 0.0f;
        c->hi = (float)b->len;
        c->dir = 1.0f;
        c->loop = 0;
        c->wrap = 1u;
        c->gate_left = -1.0f;
        ctx->scratch.on = 1u;
        ctx->scratch.initializing = 1u;
        ctx->scratch.jog_origin = ctx->control.jog;
        ctx->scratch.target = ctx->scratch.position = ctx->scratch.record_position = 0.0f;
        ctx->modifier.tape_speed = 1.0f;
    }
    if (off & 1u << PAD_TAPESTOP && ctx->scratch.on) {   /* let go: it spins back up; stopped, it fades away */
        ctx->scratch.on = 2u;
        if (!ctx->control.playing && c->active) {
            c->amp_to = 0.0f;
            c->amp_step = c->amp / FADE_OUT + 1e-6f;
        }
    }
}


