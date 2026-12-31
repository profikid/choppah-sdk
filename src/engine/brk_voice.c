/* SPDX-License-Identifier: MPL-2.0 */
/* Playback voice lifecycle, slice effects, key lanes and manual triggering. */
#include "choppah/engine/brk.h"
#include "choppah/engine/brk_context.h"
#include "choppah/engine/brk_math.h"
#include "internal/brk_internal.h"

float brk_voice_step_len(const brk_engine_context_t *ctx)              /* a 16th at the tempo, in samples */
{
    float t = brk_clampf(ctx->control.tempo, 40.0f, 300.0f);
    return (float)BRK_SR * 60.0f / (t * 4.0f) * ctx->timing.sync_rate;
}

uint32_t brk_voice_loop_steps(const brk_break_t *b)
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
        float hz = n->fxt == SLX_LOPASS ? 16000.0f * brk_exp2f_c(-a * 6.74f) : 30.0f * brk_exp2f_c(a * 7.38f);
        float g = brk_tan_pi_c(hz / (float)BRK_SR);
        n->fk = 2.0f - 1.9f * t;
        n->fa1 = 1.0f / (1.0f + g * (g + n->fk));
        n->fa2 = g * n->fa1;
        n->fa3 = g * n->fa2;
        break;
    }
    case SLX_CRUNCH:                     /* 16 bits at 44.1 kHz down to 3 bits at 2.8 kHz */
        n->fq = brk_exp2f_c(15.0f - 12.0f * a);
        n->fstep = brk_exp2f_c(-a * 4.0f);
        break;
    case SLX_DRIVE:
        n->fg = 1.0f + 24.0f * a * a;
        break;
    case SLX_RING:                       /* 40 Hz .. 2 kHz, mixed by tone (0: half) */
        n->fstep = 40.0f * brk_exp2f_c(a * 5.64f) / (float)BRK_SR;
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
    n->choke_bypass = 0u;
    n->lo = (float)b->slice[s];
    /* playing, a slice runs on into the next until the next brk_voice_trigger; stopped (free play) it stops at its end */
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
    n->grain_on = 0u;
    n->stretch = ctx->slow.held ? ctx->slow.x : 1.0f;
    n->stretch_on = 0u;
    n->cyc = 0u;
    n->late = 0u;
    n->gate_left = -1.0f;
    voice_fx(ctx, n, b, s);
    n->active = 1;
    if (pv == ctx->voice.voices)
        ctx->scheduler.last_slice = s;
}
void brk_voice_start(brk_engine_context_t *ctx, const brk_break_t *b, int32_t s, int rev, float at, float gain)
{
    voice_start_in(ctx, ctx->voice.voices, &ctx->voice.current, b, s, rev, at, gain);
}

void brk_voice_role_event(brk_engine_context_t *ctx, int32_t s)            /* slice s begins now: its roles, for the effects (brk_role_events) */
{
    if (ctx->event.role_count < EV_MAX && s >= 0 && s < (int32_t)BRK_MAX_SLICES && ctx->role.roles[s]) {
        ctx->event.role_offsets[ctx->event.role_count] = (uint16_t)ctx->event.block_sample;
        ctx->event.role_bits[ctx->event.role_count++] = ctx->role.roles[s];
    }
}
void brk_voice_trigger(brk_engine_context_t *ctx, const brk_break_t *b, int32_t s, int rev)
{
    voice_t *c = &ctx->voice.voices[ctx->voice.current];
    if (!b || s < 0 || (uint32_t)s >= b->nslices)
        return;
    brk_voice_role_event(ctx, s);
    /* the sound playing is already where slice s begins (the slices in order): it runs on, so 1..16 is the record as
     * it is, its timing and all (PRD A-10). The markers sit on the hits, up to 2/3 of a 16th off the grid: a jump
     * there would skip a bit or play a hit twice. Not from one STRETCH played, once it is let go (late): it is
     * behind, and running on would leave the loop behind the tempo */
    if ((!c->late || ctx->slow.now) && c->active && !rev && c->dir > 0.0f && c->wrap && !c->loop && c->amp_to > 0.0f && c->slice >= 0 &&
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
        brk_voice_start(ctx, b, s, rev, -1.0f, 1.0f);
    if (ctx->control.gate < 0.999f)                 /* the gate: this much of the slice, then a short fade */
        ctx->voice.voices[ctx->voice.current].gate_left = ctx->control.gate * (float)(b->slice[s + 1] - b->slice[s]);
}

/* the gate at 0: a hit played by hand (a key let go, a role's) still sounding to its end, which the silent loop leaves
 * alone. The loop's own voices, a roll's too, run on round the break (wrap) or are faded out already */
int brk_voice_rings(const brk_engine_context_t *ctx)
{
    const voice_t *c = &ctx->voice.voices[ctx->voice.current];
    return ctx->control.gate <= 0.0f && c->active && !c->wrap && c->amp_to > 0.0f;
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
void brk_voice_key_refresh(brk_engine_context_t *ctx, lane_t *k, const brk_break_t *b, int32_t s)
{
    k->set = keyset_of(ctx, s);
    k->steps = BRK_KEY_SLICES[k->set.len] * (float)(b->bars * BRK_STEPS_PER_BAR) / (float)b->nslices;
}

/* a repeat of key s's loop: its window from the start, forwards or backwards (the mode, the REVERSE pad) */
void brk_voice_key_begin(brk_engine_context_t *ctx, lane_t *k, const brk_break_t *b, int32_t s)
{
    float ns = (float)b->len / (float)(b->bars * BRK_STEPS_PER_BAR);         /* a 16th in the break's samples */
    float hi;
    int rev;
    voice_t *n;
    if (s < 0 || (uint32_t)s >= b->nslices)
        return;
    brk_voice_key_refresh(ctx, k, b, s);
    k->lo = (float)b->slice[s] + (float)(k->set.start & 15u) * (1.0f / 16.0f) * (float)(b->slice[s + 1] - b->slice[s]);
    k->w = k->steps * ns;
    if (k->w < 32.0f)
        k->w = 32.0f;
    rev = k->set.mode == KEY_REVERSE || (k->set.mode == KEY_PINGPONG && (k->n & 1u));
    rev ^= (int)((ctx->scheduler.pads_now >> PAD_REVERSE) & 1u);
    hi = k->lo + k->w > (float)b->len ? (float)b->len : k->lo + k->w;
    voice_start_in(ctx, k->pv, k->pc, b, s, rev, rev ? hi - 1.0f : k->lo, k->vel);
    n = &k->pv[*k->pc];
    n->choke_bypass = 1u;               /* white-key slice hits are live over the muted break */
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
void brk_voice_key_let_go(brk_engine_context_t *ctx, lane_t *k, const brk_break_t *b)
{
    voice_t *c = &k->pv[*k->pc];
    int run = ctx->control.playing && k == &ctx->voice.lanes[0] && ctx->control.gate > 0.0f;   /* (a silent break: no loop to run into) */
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
void brk_voice_chromatic_start(brk_engine_context_t *ctx, const brk_break_t *b, int32_t s, int32_t pitch)
{
    voice_t *o;
    if (!b || s < 0 || (uint32_t)s >= b->nslices)
        return;
    if (ctx->voice.lanes[1].slice >= 0)
        brk_voice_key_let_go(ctx, &ctx->voice.lanes[1], b);              /* the old note finishes its current slice under the new one */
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

int brk_voice_half_of(const brk_break_t *b, int32_t s) { return b->split && (uint32_t)s >= b->split; }

/* the lane a key pressed goes to: the layer when lane 0 has a key of the other half (or the layer one of this
 * half), else lane 0 */
lane_t *brk_voice_lane_for(brk_engine_context_t *ctx, const brk_break_t *b, int32_t s)
{
    int32_t a = ctx->voice.lanes[0].slice >= 0 ? ctx->voice.lanes[0].slice : ctx->voice.lanes[0].pending, l = ctx->voice.lanes[1].slice >= 0 ? ctx->voice.lanes[1].slice : ctx->voice.lanes[1].pending;
    if (!b->split)
        return &ctx->voice.lanes[0];
    if (l >= 0 && brk_voice_half_of(b, l) == brk_voice_half_of(b, s))
        return &ctx->voice.lanes[1];
    return a >= 0 && brk_voice_half_of(b, a) != brk_voice_half_of(b, s) ? &ctx->voice.lanes[1] : &ctx->voice.lanes[0];
}



int brk_voice_suppressed(brk_engine_context_t *ctx)              /* pads that own the voice: the sequencer counts on but stays quiet */
{
    int tapestop_owns_voice = (ctx->scheduler.pads_now & (1u << PAD_TAPESTOP)) != 0u &&
                              ctx->control.padset.stop_mode != STOP_CHOKE;
    if (ctx->repeat.roll_arm)
        return DBL_HELD(ctx) || tapestop_owns_voice;
    return DBL_HELD(ctx) || tapestop_owns_voice ||
           (ctx->scheduler.pads_now & (1u << PAD_ROLL8 | 1u << PAD_ROLL16 | 1u << PAD_ROLL32)) != 0u;
}

void brk_voice_roll_begin(brk_engine_context_t *ctx, const brk_break_t *b)   /* the roll repeats the slice sounding, from its start */
{
    const voice_t *c = &ctx->voice.voices[ctx->voice.current];
    ctx->repeat.roll_arm = 0u;
    if (!c->active || c->slice < 0)
        return;
    ctx->repeat.roll_slice = c->slice;
    ctx->repeat.roll_pos = c->dir > 0.0f ? (float)b->slice[c->slice] : (float)b->slice[c->slice + 1] - 1.0f;
    ctx->repeat.roll_left = ctx->repeat.roll_len;                /* this hit has just started: the next one a roll's length on */
    ctx->repeat.roll_count = 0u;
    {
        uint32_t pad = ctx->repeat.roll_pad >= 0 && ctx->repeat.roll_pad < 3 ? (uint32_t)ctx->repeat.roll_pad : 0u;
        uint8_t level = ctx->control.padset.roll[pad].level;
        ctx->repeat.roll_gain = (float)(level ? level : 100u) * 0.01f;   /* this roll's repeats begin at its own level */
    }
    if (ctx->repeat.roll_gain > 1.0f)
        ctx->repeat.roll_gain = 1.0f;
    if (ctx->control.gate <= 0.0f && (c->gate_left >= 0.0f || c->amp_to <= 0.0f))   /* over a silent break its first hit is its own */
        brk_voice_start(ctx, b, ctx->repeat.roll_slice, c->dir < 0.0f, ctx->repeat.roll_pos, ctx->repeat.roll_gain);
}

/* a key pressed while playing, at its snap point: its loop starts here (released already: one hit) */
void brk_voice_key_snapped(brk_engine_context_t *ctx, lane_t *k, const brk_break_t *b)
{
    int32_t s = k->pending;
    k->pending = BRK_NO_SLICE;
    k->pending_wait = -1.0f;
    k->n = 0u;
    brk_voice_key_begin(ctx, k, b, s);
    k->left = k->steps * brk_voice_step_len(ctx);
    ctx->slow.grid[k - ctx->voice.lanes] = k->left;
    if ((ctx->scheduler.held_mask >> s) & 1u)
        k->slice = s;
    else
        brk_voice_key_let_go(ctx, k, b);                /* a tap: one hit */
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
        k->pending_wait = (target - pos) * brk_voice_step_len(ctx);
}

/* a timed key down on lane k (brk_key_at_ctx): no snap, it begins wait samples into this block */
void brk_voice_key_press_at(brk_engine_context_t *ctx, lane_t *k, int32_t s, float wait)
{
    (void)ctx;
    k->pending = s;
    k->pending_wait = wait > 0.0f ? wait : 0.0f;
}

/* a key down on lane k: playing, at its snap point; stopped (free play), now, looping while held */
void brk_voice_key_press(brk_engine_context_t *ctx, lane_t *k, const brk_break_t *b, int32_t s, int playing, float sl)
{
    if (playing)
        key_snap(ctx, k, b, s);
    else {
        k->n = 0u;
        brk_voice_key_begin(ctx, k, b, s);
        k->left = k->steps * sl;
        ctx->slow.grid[k - ctx->voice.lanes] = k->left;
        k->slice = s;
    }
}

/* ---- the Slice Map: a role's slices */
/* slice s on the break's voice (the one sound playing, its fade the cut): at gain, backwards, gate % of it (and of
 * HOME's GATE, as the loop's slices), at pitch semitones; playing, it runs on into the break; stopped, it ends with its slice. A key looping
 * or a pad holding the voice (a roll, a freeze, the tape stop) keeps it: the hit is counted, not heard */
