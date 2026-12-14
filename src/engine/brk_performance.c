/* SPDX-License-Identifier: MPL-2.0 */
/* Grid events, role hits, random/glitch parts, DOUBLE and black-key transitions. */
#include "choppah/engine/brk.h"
#include "choppah/engine/brk_context.h"
#include "choppah/engine/brk_math.h"
#include "internal/brk_internal.h"

const float BRK_ROLL_STEPS[BRK_ROLL_DIVS] = {4.0f, 2.0f, 1.0f, 0.5f, 0.25f, 4.0f / 3.0f, 2.0f / 3.0f, 1.0f / 3.0f,
                                             3.0f, 6.0f, 8.0f, 8.0f / 3.0f};

static void chop_hit(brk_engine_context_t *ctx, const brk_break_t *b, int32_t s, float gain, int rev, uint32_t gate, float pitch)
{
    voice_t *n;
    if (s < 0 || (uint32_t)s >= b->nslices || ctx->voice.lanes[0].slice >= 0 || brk_voice_suppressed(ctx))
        return;
    brk_voice_role_event(ctx, s);
    brk_voice_start(ctx, b, s, rev, -1.0f, gain);
    n = &ctx->voice.voices[ctx->voice.current];
    if (!ctx->control.playing) {  /* (dry: to the slice's end) */
        n->hi = (float)b->slice[s + 1];
        n->wrap = 0u;
    }
    {                                    /* the hit's gate times HOME's GATE (the loop's): this much, then a fade */
        float gl = (gate < 100u ? (float)gate * 0.01f : 1.0f) * ctx->control.gate;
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
void brk_role_hit(brk_engine_context_t *ctx, const brk_break_t *b, uint32_t role)
{
    chop_hit(ctx, b, role_first(ctx, b, role), 1.0f, 0, 100u, 0.0f);
}
/* the pattern's drum lanes at this default_context.scheduler.step (bit at, the default_context.scheduler.bar's 16th): the slice they put in the loop's place, -1 none.
 * One voice, so one wins: the snare, then the kick, then the hat */
static int32_t drum_slice(brk_engine_context_t *ctx, const brk_break_t *b, uint32_t at)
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
static int dbl_free(brk_engine_context_t *ctx)
{
    return !(ctx->scheduler.pads_now & (1u << PAD_ROLL8 | 1u << PAD_ROLL16 | 1u << PAD_ROLL32 | 1u << PAD_TAPESTOP)) &&
           ctx->voice.lanes[0].slice < 0 && ctx->voice.lanes[0].pending == BRK_NO_SLICE;
}

/* DOUBLE's hit at the virtual default_context.scheduler.step `dbl_vs`: the pattern's slice there, or the loop's own when one starts there (else
 * the voice runs on); the generator and the drum lanes keep to the real steps */
void brk_dbl_hit(brk_engine_context_t *ctx, const brk_break_t *b)
{
    uint32_t vs = ctx->dbl.virtual_step % brk_voice_loop_steps(b);
    const brk_step_t *p = &ctx->control.pattern[vs];
    int rev = (ctx->scheduler.pads_now >> PAD_REVERSE) & 1u;
    int32_t s;
    if (!p->on)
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
}/* GLITCH: nothing else owns the voice (a roll, TAPE STOP, DOUBLE, a key looping or waiting) */
static int glt_free(brk_engine_context_t *ctx)
{
    return !(ctx->scheduler.pads_now & (1u << PAD_ROLL8 | 1u << PAD_ROLL16 | 1u << PAD_ROLL32 | 1u << PAD_TAPESTOP)) &&
           !DBL_HELD(ctx) && ctx->voice.lanes[0].slice < 0 && ctx->voice.lanes[0].pending == BRK_NO_SLICE;
}


/* RANDOM's roll (the default_context.scheduler.step's): the slice by the MODE, its pitch, TWIST's twist; what it did kept for the screen */
BRK_COLD static int32_t rnd_roll(brk_engine_context_t *ctx, const brk_break_t *b, int *rev)
{
    uint32_t w = ctx->control.random_config, mode = (w & 255u) % BRK_RND_MODES, n = b->nslices ? b->nslices : 1u;
    int32_t g = brk_follow_slice(b, (uint32_t)ctx->scheduler.step), s;
    if (g < 0)                           /* (between the loop's own slices: the one sounding) */
        g = (int32_t)((uint32_t)ctx->scheduler.step * n / brk_voice_loop_steps(b));
    if (mode == RND_DRIFT) {             /* +-1 .. +-RANGE slices from the loop's, round the break */
        uint32_t r = (w >> 8) & 255u, o;
        r = r < 1u ? 1u : r > BRK_RND_RANGE ? BRK_RND_RANGE : r;
        uint32_t lo = 0u, m = n;
        if (ctx->split.active_half >= 0 && b->split && b->split < b->nslices) {   /* (one half in force: round that half) */
            lo = ctx->split.active_half ? b->split : 0u;
            m = ctx->split.active_half ? b->nslices - b->split : b->split;
        }
        g = brk_fold_slice(ctx, b, g);
        o = 1u + brk_rand(&ctx->scheduler.rng) % r;
        o = o < m ? o : m > 1u ? m - 1u : 0u;
        s = (int32_t)(lo + ((uint32_t)g - lo + m * BRK_RND_RANGE + ((brk_rand(&ctx->scheduler.rng) & 1u) ? o : m - o)) % m);
    } else
        s = (int32_t)(brk_rand(&ctx->scheduler.rng) % n);
    ctx->repeat.step_pitch = (float)(int32_t)((brk_randf(&ctx->scheduler.rng) * 2.0f - 1.0f) * ctx->control.padset.rnd_pitch);
    ctx->random.twist = RT_NONE;
    if (mode == RND_TWIST && brk_randf(&ctx->scheduler.rng) * 100.0f < (float)((w >> 16) & 255u)) {
        uint32_t k = brk_rand(&ctx->scheduler.rng) % 3u;
        if (k == 1u && ctx->random.last_slice < 0)
            k = 0u;
        if (k == 0u) {                   /* reversed */
            *rev ^= 1;
            ctx->random.twist = RT_REV;
        } else if (k == 1u) {            /* the last rolled slice again, a stutter */
            s = ctx->random.last_slice;
            ctx->random.twist = RT_RPT;
        } else
            ctx->random.twist = RT_RAT;
    }
    s = brk_fold_slice(ctx, b, s);
    if (ctx->random.twist == RT_RAT) {              /* two hits in the ctx->scheduler.step (as a ctx->scheduler.step's ratchet) */
        ctx->repeat.ratchet_count = 1u;
        ctx->repeat.ratchet_len = (float)ctx->repeat.step_length * 0.5f;
        ctx->repeat.ratchet_left = ctx->repeat.ratchet_len;
        ctx->repeat.ratchet_slice = s;
        ctx->repeat.ratchet_reverse = *rev;
        ctx->repeat.ratchet_pitch = ctx->repeat.step_pitch;
    }
    ctx->random.last_roll = ctx->event.steps_total + 1u;           /* (counted up after the ctx->scheduler.step: ctx->lifecycle.status.steps then) */
    ctx->random.grid_slice = (int8_t)brk_fold_slice(ctx, b, g);
    ctx->random.selected_slice = (int8_t)s;
    ctx->random.last_slice = (int8_t)s;
    ctx->random.pitch = (int8_t)ctx->repeat.step_pitch;
    return s;
}

/* GLITCH: a part begins (gs steps of the grid): its treatment, and what it does to the voice now */
static void glt_start(brk_engine_context_t *ctx, const brk_break_t *b, uint32_t w, uint32_t gs)
{
    uint32_t n = brk_voice_loop_steps(b), at = (uint32_t)ctx->scheduler.step % n, ps = brk_glitch_parts(w) * gs;
    float gp = (float)b->len * (float)at / (float)n;
    int32_t sl0 = brk_fold_slice(ctx, b, (int32_t)(at * b->nslices / n));
    ctx->glitch.on = 1u;
    ctx->glitch.part = (uint8_t)((ctx->event.steps_total % ps) / gs);
    ctx->glitch.kind = (uint8_t)brk_glitch_kind(w, ctx->glitch.part);
    ctx->glitch.age = 0.0f;
    ctx->glitch.length = (float)ctx->repeat.step_length * (float)gs;
    ctx->voice.lanes[0].pitch = 0.0f;
    ctx->repeat.step_pitch = 0.0f;
    switch (ctx->glitch.kind) {
    case GK_STUTTER:                     /* the part's first 1/32 (or 1/64), again and again */
    case GK_STUTTER2:
        ctx->glitch.repeat_interval = (float)ctx->repeat.step_length * (ctx->glitch.kind == GK_STUTTER ? 0.5f : 0.25f);
        ctx->glitch.repeat_left = ctx->glitch.repeat_interval;
        ctx->glitch.position = gp;
        ctx->glitch.slice = sl0;
        brk_voice_start(ctx, b, sl0, 0, gp, 1.0f);
        break;
    case GK_REVERSE: {                   /* the part played backwards, from its end to its start */
        float ge = (float)b->len * (float)(at + gs > n ? n : at + gs) / (float)n;
        int32_t se = (int32_t)(((at + gs > n ? n : at + gs) * b->nslices + n - 1u) / n) - 1;
        brk_voice_start(ctx, b, brk_fold_slice(ctx, b, se < 0 ? 0 : se), 1, ge - 1.0f, 1.0f);
        ctx->voice.voices[ctx->voice.current].lo = gp;
        break;
    }
    case GK_BEND_DOWN:                   /* from where the loop is, the pitch bent across the part */
    case GK_BEND_UP:
        brk_voice_trigger(ctx, b, sl0, 0);
        break;
    default: break;                      /* CLEAN, CRUSH: the loop as it plays */
    }
}

void brk_on_step(brk_engine_context_t *ctx, const brk_break_t *b)
{
    const brk_step_t *p;
    int32_t s = BRK_NO_SLICE;
    int rev = (ctx->scheduler.pads_now >> PAD_REVERSE) & 1u;
    brk_scheduler_begin_step(ctx, b);
    if (ctx->voice.lanes[1].pending != BRK_NO_SLICE && ctx->voice.lanes[1].pending_wait < 0.0f && ctx->event.steps_total >= ctx->voice.lanes[1].pending_at)
        brk_voice_key_snapped(ctx, &ctx->voice.lanes[1], b);              /* the layer's snap point (the pads leave it alone) */
    if ((ctx->dbl.arm || ctx->dbl.on) && DBL_HELD(ctx) && dbl_free(ctx)) {   /* DOUBLE: R hits a ctx->scheduler.step */
        uint32_t r = 2u + ctx->control.padset.dbl_rate % BRK_DBL_RATES;
        ctx->dbl.arm = 0u;
        ctx->dbl.on = 1u;
        ctx->dbl.virtual_step = (uint32_t)ctx->scheduler.step * r;
        ctx->dbl.remaining = r - 1u;
        ctx->dbl.hit_length = (float)ctx->repeat.step_length / (float)r;
        ctx->dbl.hit_left = ctx->dbl.hit_length;
        ctx->repeat.ratchet_count = 0u;
        brk_dbl_hit(ctx, b);
        return;
    }
    ctx->dbl.remaining = 0u;
    if (((ctx->scheduler.pads_now >> PAD_GLITCH) & 1u) && !(ctx->control.glitch_config & BRK_GLT_MODE_CHROMATIC) && glt_free(ctx)) { /* GLITCH: a part on the grid */
        uint32_t w = ctx->control.glitch_config, gs = 1u << ((w & 255u) % BRK_GLT_GRIDS);
        if (!(ctx->event.steps_total % gs))
            glt_start(ctx, b, w, gs);
        if (ctx->glitch.on && ctx->glitch.kind != GK_CLEAN && ctx->glitch.kind != GK_CRUSH)
            return;                      /* the part owns the voice */
    } else
        ctx->glitch.on = 0u;
    if (brk_voice_suppressed(ctx))
        return;
    p = &ctx->control.pattern[ctx->scheduler.step];
    if (ctx->voice.lanes[0].pending != BRK_NO_SLICE && ctx->voice.lanes[0].pending_wait < 0.0f && ctx->event.steps_total >= ctx->voice.lanes[0].pending_at) {   /* the snap */
        brk_voice_key_snapped(ctx, &ctx->voice.lanes[0], b);
        if (ctx->repeat.roll_arm)
            brk_voice_roll_begin(ctx, b);
        return;
    }
    if (ctx->voice.lanes[0].slice >= 0) {                /* a key looping owns the voice: the sequencer counts on, quiet */
        if (ctx->repeat.roll_arm)
            brk_voice_roll_begin(ctx, b);
        return;
    }
    if ((s = drum_slice(ctx, b, ctx->event.steps_total & 15u)) >= 0) {   /* the pattern's drum lanes: their slice in the loop's place */
        ctx->repeat.step_pitch = 0.0f;
    } else if (((ctx->scheduler.pads_now >> PAD_RANDOM) & 1u) && brk_randf(&ctx->scheduler.rng) < ctx->control.padset.rnd_amount) {
        s = rnd_roll(ctx, b, &rev);           /* a random slice (by the MODE), a random pitch for it */
    } else {
        s = brk_scheduler_pattern_hit(ctx, b, p, &rev);
        if (s < 0)
            return;
    }
    ctx->voice.lanes[0].pitch = 0.0f;                    /* the loop's own sound now, not a key's */
    {
        float keep = ctx->repeat.step_pitch;         /* (brk_voice_trigger leaves it; the random ctx->scheduler.step set its own) */
        brk_voice_trigger(ctx, b, s, rev);
        ctx->repeat.step_pitch = keep;
    }
    if (ctx->repeat.roll_arm)
        brk_voice_roll_begin(ctx, b);
}

/* pads pressed and let go since the last render */
void brk_pads_changed(brk_engine_context_t *ctx, const brk_break_t *b, uint32_t now, float sl)
{
    uint32_t on = now & ~ctx->scheduler.pads_now, off = ctx->scheduler.pads_now & ~now;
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
        ctx->repeat.roll_len = ROLL_STEPS[ctx->control.padset.roll_div[ctx->repeat.roll_pad] % BRK_ROLL_DIVS] * sl;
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
    if (on & 1u << PAD_HALF) {           /* HALF SPEED: HALF, or DOUBLE on the grid from the next ctx->scheduler.step (stopped: SPEED's
                                          * speed alone) */
        ctx->modifier.half_double_latched = (uint8_t)(ctx->control.half_mode != 0);
        ctx->dbl.arm = (uint8_t)(ctx->modifier.half_double_latched && ctx->control.playing);
    }
    if (off & 1u << PAD_HALF)
        ctx->dbl.arm = ctx->dbl.on = 0u, ctx->dbl.remaining = 0u;
    if (off & 1u << PAD_GLITCH)          /* GLITCH let go: the loop's from the next ctx->scheduler.step (it counted on) */
        ctx->glitch.on = 0u;
    if (on & 1u << PAD_TAPESTOP && ctx->control.padset.stop_mode == STOP_SCRATCH) {   /* SCRATCH: the hand on the record */
        if (!c->active && b->nslices) {  /* (nothing sounding: the record where the break last was) */
            brk_voice_start(ctx, b, ctx->scheduler.last_slice >= 0 && (uint32_t)ctx->scheduler.last_slice < b->nslices ? ctx->scheduler.last_slice : 0, 0, -1.0f, 1.0f);
            c = &ctx->voice.voices[ctx->voice.current];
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


