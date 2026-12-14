/* SPDX-License-Identifier: MPL-2.0 */
/* Key, pad, voice-trigger and performance state machine. */
#include "choppah/engine/brk.h"
#include "choppah/engine/brk_context.h"
#include "choppah/engine/adpcm.h"
#include "choppah/engine/brk_math.h"
#include "choppah/engine/brk_fx.h"
#include "internal/brk_internal.h"

static const float ROLL_STEPS[BRK_ROLL_DIVS] = {4.0f, 2.0f, 1.0f, 0.5f, 0.25f, 4.0f / 3.0f, 2.0f / 3.0f, 1.0f / 3.0f,
                                                3.0f, 6.0f, 8.0f, 8.0f / 3.0f};

uint32_t brk_loop_steps(const brk_break_t *b)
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
    /* playing, a slice runs on into the next until the next brk_trigger; stopped (free play) it stops at its end */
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
void brk_voice_start(brk_engine_context_t *ctx, const brk_break_t *b, int32_t s, int rev, float at, float gain)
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
void brk_trigger(brk_engine_context_t *ctx, const brk_break_t *b, int32_t s, int rev)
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
        brk_voice_start(ctx, b, s, rev, -1.0f, 1.0f);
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
void brk_key_refresh(brk_engine_context_t *ctx, lane_t *k, const brk_break_t *b, int32_t s)
{
    k->set = keyset_of(ctx, s);
    k->steps = BRK_KEY_SLICES[k->set.len] * (float)(b->bars * BRK_STEPS_PER_BAR) / (float)b->nslices;
}

/* a repeat of key s's loop: its window from the start, forwards or backwards (the mode, the REVERSE pad) */
void brk_key_begin(brk_engine_context_t *ctx, lane_t *k, const brk_break_t *b, int32_t s)
{
    float ns = (float)b->len / (float)(b->bars * BRK_STEPS_PER_BAR);         /* a 16th in the break's samples */
    float hi;
    int rev;
    voice_t *n;
    if (s < 0 || (uint32_t)s >= b->nslices)
        return;
    brk_key_refresh(ctx, k, b, s);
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
void brk_key_let_go(brk_engine_context_t *ctx, lane_t *k, const brk_break_t *b)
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
void brk_chrom_start(brk_engine_context_t *ctx, const brk_break_t *b, int32_t s, int32_t pitch)
{
    voice_t *o;
    if (!b || s < 0 || (uint32_t)s >= b->nslices)
        return;
    if (ctx->voice.lanes[1].slice >= 0)
        brk_key_let_go(ctx, &ctx->voice.lanes[1], b);              /* the old note finishes its current slice under the new one */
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

int brk_half_of(const brk_break_t *b, int32_t s) { return b->split && (uint32_t)s >= b->split; }

/* the lane a key pressed goes to: the layer when lane 0 has a key of the other half (or the layer one of this
 * half), else lane 0 */
lane_t *brk_lane_for(brk_engine_context_t *ctx, const brk_break_t *b, int32_t s)
{
    int32_t a = ctx->voice.lanes[0].slice >= 0 ? ctx->voice.lanes[0].slice : ctx->voice.lanes[0].pending, l = ctx->voice.lanes[1].slice >= 0 ? ctx->voice.lanes[1].slice : ctx->voice.lanes[1].pending;
    if (!b->split)
        return &ctx->voice.lanes[0];
    if (l >= 0 && brk_half_of(b, l) == brk_half_of(b, s))
        return &ctx->voice.lanes[1];
    return a >= 0 && brk_half_of(b, a) != brk_half_of(b, s) ? &ctx->voice.lanes[1] : &ctx->voice.lanes[0];
}



int brk_suppressed(brk_engine_context_t *ctx)              /* pads that own the voice: the sequencer counts on but stays quiet */
{
    int tapestop_owns_voice = (ctx->scheduler.pads_now & (1u << PAD_TAPESTOP)) != 0u &&
                              ctx->control.padset.stop_mode != STOP_CHOKE;
    if (ctx->repeat.roll_arm)
        return DBL_HELD(ctx) || tapestop_owns_voice;
    return DBL_HELD(ctx) || tapestop_owns_voice ||
           (ctx->scheduler.pads_now & (1u << PAD_ROLL8 | 1u << PAD_ROLL16 | 1u << PAD_ROLL32)) != 0u;
}

static void roll_begin(brk_engine_context_t *ctx, const brk_break_t *b)   /* the roll repeats the slice sounding, from its start */
{
    const voice_t *c = &ctx->voice.voices[ctx->voice.current];
    ctx->repeat.roll_arm = 0u;
    if (!c->active || c->slice < 0)
        return;
    ctx->repeat.roll_slice = c->slice;
    ctx->repeat.roll_pos = c->dir > 0.0f ? (float)b->slice[c->slice] : (float)b->slice[c->slice + 1] - 1.0f;
    ctx->repeat.roll_left = ctx->repeat.roll_len;                /* this hit has just started: the next one a roll's length on */
    ctx->repeat.roll_count = 0u;
    ctx->repeat.roll_gain = (float)(ctx->control.padset.roll_level ? ctx->control.padset.roll_level : 100u) * 0.01f;   /* the repeats begin at the level */
    if (ctx->repeat.roll_gain > 1.0f)
        ctx->repeat.roll_gain = 1.0f;
}

/* a key pressed while playing, at its snap point: its loop starts here (released already: one hit) */
void brk_key_snapped(brk_engine_context_t *ctx, lane_t *k, const brk_break_t *b)
{
    int32_t s = k->pending;
    k->pending = BRK_NO_SLICE;
    k->pending_wait = -1.0f;
    k->n = 0u;
    brk_key_begin(ctx, k, b, s);
    k->left = k->steps * brk_step_len(ctx);
    if ((ctx->scheduler.held_mask >> s) & 1u)
        k->slice = s;
    else
        brk_key_let_go(ctx, k, b);                /* a tap: one hit */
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
        k->pending_at = (uint32_t)(target + 0.5f);   /* a whole default_context.scheduler.step: brk_on_step begins it */
    else
        k->pending_wait = (target - pos) * brk_step_len(ctx);
}

/* a key down on lane k: playing, at its snap point; stopped (free play), now, looping while held */
void brk_key_press(brk_engine_context_t *ctx, lane_t *k, const brk_break_t *b, int32_t s, int playing, float sl)
{
    if (playing)
        key_snap(ctx, k, b, s);
    else {
        k->n = 0u;
        brk_key_begin(ctx, k, b, s);
        k->left = k->steps * sl;
        k->slice = s;
    }
}

/* ---- the Slice Map: a role's slices */
/* slice s on the break's voice (the one sound playing, its fade the cut): at gain, backwards, gate % of it (and of
 * HOME's GATE, as the loop's slices), at pitch semitones; playing, it runs on into the break; stopped, it ends with its slice. A key looping
 * or a pad holding the voice (a roll, a freeze, the tape stop) keeps it: the hit is counted, not heard */
static void chop_hit(brk_engine_context_t *ctx, const brk_break_t *b, int32_t s, float gain, int rev, uint32_t gate, float pitch)
{
    voice_t *n;
    if (s < 0 || (uint32_t)s >= b->nslices || ctx->voice.lanes[0].slice >= 0 || brk_suppressed(ctx))
        return;
    role_ev(ctx, s);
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
    uint32_t vs = ctx->dbl.virtual_step % brk_loop_steps(b);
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
    brk_trigger(ctx, b, brk_fold_slice(ctx, b, s), rev);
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
        g = (int32_t)((uint32_t)ctx->scheduler.step * n / brk_loop_steps(b));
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
    uint32_t n = brk_loop_steps(b), at = (uint32_t)ctx->scheduler.step % n, ps = brk_glitch_parts(w) * gs;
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
        brk_trigger(ctx, b, sl0, 0);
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
        brk_key_snapped(ctx, &ctx->voice.lanes[1], b);              /* the layer's snap point (the pads leave it alone) */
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
    if (brk_suppressed(ctx))
        return;
    p = &ctx->control.pattern[ctx->scheduler.step];
    if (ctx->voice.lanes[0].pending != BRK_NO_SLICE && ctx->voice.lanes[0].pending_wait < 0.0f && ctx->event.steps_total >= ctx->voice.lanes[0].pending_at) {   /* the snap */
        brk_key_snapped(ctx, &ctx->voice.lanes[0], b);
        if (ctx->repeat.roll_arm)
            roll_begin(ctx, b);
        return;
    }
    if (ctx->voice.lanes[0].slice >= 0) {                /* a key looping owns the voice: the sequencer counts on, quiet */
        if (ctx->repeat.roll_arm)
            roll_begin(ctx, b);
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
        float keep = ctx->repeat.step_pitch;         /* (brk_trigger leaves it; the random ctx->scheduler.step set its own) */
        brk_trigger(ctx, b, s, rev);
        ctx->repeat.step_pitch = keep;
    }
    if (ctx->repeat.roll_arm)
        roll_begin(ctx, b);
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
                roll_begin(ctx, b);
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


