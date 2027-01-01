/* SPDX-License-Identifier: MPL-2.0 */
/* Playback render orchestration: transport, events, voice/layer mixing and handoff. */
#include "choppah/engine/brk.h"
#include "choppah/engine/brk_context.h"
#include "choppah/engine/adpcm.h"
#include "choppah/engine/brk_math.h"
#include "choppah/engine/brk_fx.h"
#include "internal/brk_internal.h"
#include <string.h>

static const float GATE_STEPS[BRK_GATE_DIVS] = {2.0f, 1.0f, 0.5f};

static const brk_break_t *swap_now(brk_engine_context_t *ctx)
{
    ctx->lifecycle.current_break = ctx->lifecycle.pending_swap;
    ctx->lifecycle.pending_swap = 0;
    ctx->lifecycle.change_lead = 0u;                     /* (the change is in: the next ctx->scheduler.bar plays on) */
    ctx->voice.voices[0].active = ctx->voice.voices[1].active = ctx->voice.layer_voices[0].active = ctx->voice.layer_voices[1].active = 0u;
    if (ctx->voice.lanes[0].slice >= 0)
        ctx->voice.lanes[0].left = 0.0f;               /* a key held across the change: its window again at once, on the new one */
    if (ctx->voice.lanes[1].slice >= 0)
        ctx->voice.lanes[1].left = 0.0f;
    ctx->slow.grid[0] = ctx->slow.grid[1] = 0.0f;
    ctx->slow.on = 0u;                   /* (STRETCH's steps: from the transport's again, on the new one) */
    ctx->lifecycle.mute_request = 0;
    ctx->lifecycle.mute_gain = 1.0f;
    return ctx->lifecycle.current_break;
}

/* a key let go (brk_key's, a timed one's): the key looping let go, another still held takes over, or none */
static void key_up(brk_engine_context_t *ctx, const brk_break_t *b, int32_t s, int playing, float sl)
{
    uint32_t j;
    ctx->scheduler.held_mask &= ~(1u << s);
    for (j = 0; j < 2u; j++) {
        lane_t *k = &ctx->voice.lanes[j], *o = &ctx->voice.lanes[j ^ 1u];
        uint32_t m = ctx->scheduler.held_mask;
        if (s != k->slice)
            continue;
        brk_voice_key_let_go(ctx, k, b);
        if (o->slice >= 0)               /* (not the other lane's key) */
            m &= ~(1u << o->slice);
        if (o->pending >= 0)
            m &= ~(1u << o->pending);
        if (j) {                         /* the layer: a key of its own half */
            int32_t t;
            for (t = 0; t < 32; t++)
                if (brk_voice_half_of(b, t) != brk_voice_half_of(b, s))
                    m &= ~(1u << t);
        }
        if (m) {
            int32_t t = 0;
            while (!((m >> t) & 1u))
                t++;
            brk_voice_key_press(ctx, k, b, t, playing, sl);
        }
    }
}

/* samples from this block's start to the transport's tick at (BRK_KEY_TPS a 16th), 0 when it is behind or a bar or more
 * ahead (stale): the rest of this step, then steps at the straight 16th the swing shares with this one (2 sl - this
 * step's). Only while playing and begun */
static float tick_wait(brk_engine_context_t *ctx, uint32_t at, float sl)
{
    float len = (float)ctx->repeat.step_length, into = len - ctx->timing.to_next, t16, left = ctx->timing.to_next / len, other;
    int32_t d = (int32_t)(at - (ctx->event.steps_total - 1u) * BRK_KEY_TPS);   /* (ticks from the step's start) */
    into = into < 0.0f ? 0.0f : into > len ? len : into;   /* (how far into it, in samples) */
    t16 = (float)d / (float)BRK_KEY_TPS - into / len;
    if (t16 <= 0.0f || d > (int32_t)(32u * BRK_KEY_TPS))
        return 0.0f;
    if (t16 <= left)
        return t16 * len;
    other = 2.0f * sl - len;
    return ctx->timing.to_next + (t16 - left) * (other > 0.0f ? other : sl);
}
/* the timed shot (brk_ly_hit_at_ctx): in the block it falls in, on its own sample there */
static void timed_shot(brk_engine_context_t *ctx, int playing, float sl, uint32_t n)
{
    uint32_t w = ctx->layer.timed;
    float wait;
    ctx->layer.timed_in = 0u;
    if (!w)
        return;
    if (!playing || !ctx->event.steps_total || !ctx->repeat.step_length) {
        ctx->layer.timed = 0u;
        return;
    }
    wait = tick_wait(ctx, w >> 4, sl);
    if (wait < (float)n) {
        ctx->layer.timed_in = (uint32_t)wait + 1u;
        ctx->layer.timed_shot = (uint8_t)(w & 15u);
        ctx->layer.timed = 0u;
    }
}

/* the timed keys (brk_key_at_ctx): each in the block it falls in, a down on its own sample there, never snapped.
 * Behind a flush, stopped or not begun: the ups applied, the downs dropped. One a bar or more ahead is stale too. */
static void timed_keys(brk_engine_context_t *ctx, const brk_break_t *b, int playing, float sl, uint32_t n)
{
    uint32_t r = ctx->event.timed_read, w = ctx->event.timed_write, f = r, j;
    int begun = playing && ctx->event.steps_total && ctx->repeat.step_length;
    for (j = r; j != w; j++)             /* (the last flush: what is before it no longer comes) */
        if (ctx->event.timed[j % TQLEN].slice < 0)
            f = j + 1u;
    for (; r != w; r++) {
        tkev_t e = ctx->event.timed[r % TQLEN];
        float wait = 0.0f;
        if (e.slice < 0)
            continue;
        if ((uint32_t)e.slice >= b->nslices || e.slice >= 32)
            continue;
        if (begun && r >= f) {
            wait = tick_wait(ctx, e.at, sl);
            if (wait >= (float)n)
                break;                   /* a later block's (they come in order) */
        } else if (e.down)
            continue;                    /* (flushed, stopped: the down never comes) */
        if (e.down) {
            lane_t *k = brk_voice_lane_for(ctx, b, e.slice);
            ctx->scheduler.held_mask |= 1u << e.slice;
            k->vel = (float)(e.vel * e.vel) * (1.0f / 256.0f);
            brk_voice_key_press_at(ctx, k, e.slice, wait);
        } else
            key_up(ctx, b, e.slice, playing, sl);
    }
    __asm__ volatile("" ::: "memory");
    ctx->event.timed_read = r;
}

void brk_render_context(brk_engine_context_t *ctx, float *out, uint32_t n)
{
    const brk_break_t *b;
    uint32_t i, pads = ctx->control.pads, chg_at = n;
    float sl = brk_voice_step_len(ctx), inc, pf, half, ratio, sw = brk_clampf(ctx->control.swing, 0.5f, 0.75f);
    int playing = ctx->control.playing, keep = ctx->control.keep, resample = ctx->control.resample;
    ctx->lifecycle.render_count++;
    for (i = 0; i < 2u; i++) {
        ctx->handoff.guard_snapshot_break[i] = ctx->handoff.guard_break[i];
        ctx->handoff.guard_snapshot_lo[i] = (int32_t)ctx->handoff.guard_lo[i];
        ctx->handoff.guard_snapshot_hi[i] = (int32_t)ctx->handoff.guard_hi[i];
    }
    ctx->handoff.window_snapshot_break = ctx->handoff.window_break;
    ctx->handoff.window_snapshot_head = ctx->handoff.window_head;
    ctx->handoff.window_snapshot_lo = (int32_t)ctx->handoff.window_lo;
    ctx->handoff.window_snapshot_hi = (int32_t)ctx->handoff.window_hi;
    if (ctx->handoff.rebase_from) {                     /* brk_rebase: the same break read from elsewhere, nothing restarted */
        if (ctx->lifecycle.current_break == ctx->handoff.rebase_from)
            ctx->lifecycle.current_break = ctx->handoff.rebase_to;
        ctx->handoff.rebase_from = 0;
    }
    b = ctx->lifecycle.current_break;
    ctx->event.role_count = ctx->event.block_sample = 0u;
    if (ctx->lifecycle.pending_swap && (!playing || !b))      /* stopped: a break waiting takes over at once */
        b = swap_now(ctx);
    if (!b || !b->len || !b->nslices) {
        for (i = 0; i < n; i++) {
            out[i] = 0.0f;
            if (ctx->layer.overlay_output)
                ctx->layer.overlay_output[i] = 0.0f;
            if (ctx->layer.shot_output)
                ctx->layer.shot_output[i] = 0.0f;
            if (ctx->voice.send_echo)
                ctx->voice.send_echo[i] = 0.0f;
            if (ctx->voice.send_verb)
                ctx->voice.send_verb[i] = 0.0f;
        }
        return;
    }
    {                                    /* role hits asked (MIDI's drum notes): now */
        uint32_t r;
        for (r = 0; r < N_ROLES; r++)
            if (ctx->role.hit_requests[r] != ctx->role.hit_seen[r]) {
                ctx->role.hit_seen[r] = ctx->role.hit_requests[r];
                brk_pad_role_hit(ctx, b, r);
            }
    }
    ctx->lifecycle.change_silent_render = ctx->lifecycle.mute_request && ctx->lifecycle.mute_gain < 0.001f ? (ctx->lifecycle.change_silent_render ? ctx->lifecycle.change_silent_render : ctx->lifecycle.render_count) : 0u;
    brk_layer_block(ctx, playing);
    if (ctx->control.reset != ctx->scheduler.reset_seen) {
        for (i = 0; i < BRK_LY_LOOPS; i++)
            ctx->layer.loops[i].at = 0u, ctx->layer.loops[i].rest = 0.0f;
        ctx->scheduler.reset_seen = ctx->control.reset;
        ctx->scheduler.step = -1;
        ctx->slow.on = 0u;
        ctx->scheduler.bar = 0u;
        ctx->timing.to_next = 0.0f;
        ctx->timing.sync_rate = 1.0f;
        ctx->event.steps_total = 0u;
        ctx->random.last_roll = 0u;
        ctx->random.last_slice = -1;
    }
    ctx->event.clock_count = 0u;
    ctx->event.step_count = 0u;
    if (ctx->timing.was_playing && !playing) {       /* stopped: the break fades out (2 ms), but a key held loops on */
        uint32_t k, j;
        ctx->repeat.roll_slice = -1;
        ctx->repeat.roll_arm = 0u;
        ctx->repeat.ratchet_count = 0u;
        for (j = 0; j < BRK_LY_LOOPS; j++)   /* (the loops too: PLAY starts the AUTO ones again) */
            ctx->layer.loops[j].on = ctx->layer.loops[j].pend = 0u;
        for (j = 0; j < 2u; j++) {
            ctx->voice.lanes[j].pending = BRK_NO_SLICE;
            if (ctx->voice.lanes[j].slice < 0)
                for (k = 0; k < 2u; k++) {
                    voice_t *o = &ctx->voice.lanes[j].pv[k];
                    if (o->active) {
                        o->amp_to = 0.0f;
                        o->amp_step = o->amp / FADE_OUT + 1e-6f;
                        o->loop = o->wrap = 0u;
                    }
                }
        }
    }
    if (!ctx->timing.was_playing && playing) {       /* started: the AUTO loops on (the overlay of 1.7 is one) */
        uint32_t j;
        for (j = 0; j < BRK_LY_LOOPS; j++)
            if (ctx->layer.loop_config[j] >> 25 & 1u && ctx->layer.source[j].d && !ctx->layer.loops[j].on) {
                ctx->layer.loops[j].on = 1u;
                ctx->layer.loops[j].age = ctx->lifecycle.render_count;
            }
    }
    ctx->timing.was_playing = playing;
    while (ctx->event.key_read != ctx->event.key_write) {                 /* the keys */
        kev_t e = ctx->event.keys[ctx->event.key_read % QLEN];
        ctx->event.key_read++;
        if (e.slice < 0 || (uint32_t)e.slice >= b->nslices || e.slice >= 32)
            continue;
        if (e.down) {                    /* playing: quantised, the next snap point; stopped: now */
            lane_t *k = brk_voice_lane_for(ctx, b, e.slice);
            ctx->scheduler.held_mask |= 1u << e.slice;
            k->vel = (float)(e.vel * e.vel) * (1.0f / 256.0f);   /* (its velocity, squared: 8 of 16 is -12 dB) */
            brk_voice_key_press(ctx, k, b, e.slice, playing, sl);
        } else
            key_up(ctx, b, e.slice, playing, sl);
    }
    timed_keys(ctx, b, playing, sl, n);
    timed_shot(ctx, playing, sl, n);
    if (pads != ctx->scheduler.pads_now)
        brk_pad_state_changed(ctx, b, pads, sl);
    brk_stretch_block(ctx, n, sl);
    {
        int want_chromatic = ((ctx->scheduler.pads_now >> PAD_GLITCH) & 1u) && (ctx->control.glitch_config & BRK_GLT_MODE_CHROMATIC);
        if (want_chromatic && !ctx->glitch.chromatic_active) {
            ctx->glitch.on = 0u;                 /* a mode change during GLITCH drops the old part's treatment */
            if (ctx->voice.lanes[1].slice >= 0)
                brk_voice_key_let_go(ctx, &ctx->voice.lanes[1], b);      /* CHROMATIC temporarily owns the layer lane */
            ctx->voice.lanes[1].pending = BRK_NO_SLICE;
            ctx->voice.lanes[1].pending_wait = -1.0f;
            ctx->glitch.chromatic_active = 1u;
            ctx->glitch.chromatic_key = -1;
        } else if (!want_chromatic && ctx->glitch.chromatic_active) {
            if (ctx->voice.lanes[1].slice >= 0)
                brk_voice_key_let_go(ctx, &ctx->voice.lanes[1], b);      /* releasing the pad leaves the sample's short tail */
            ctx->voice.lanes[1].pending = BRK_NO_SLICE;
            ctx->voice.lanes[1].pending_wait = -1.0f;
            ctx->glitch.chromatic_active = 0u;
            ctx->glitch.chromatic_key = -1;
            ctx->event.chromatic_read = ctx->event.chromatic_write;          /* discard any stale key-ups after an immediate mode change */
        }
        if (ctx->glitch.chromatic_active) {
            while (ctx->event.chromatic_read != ctx->event.chromatic_write) {
                chrom_ev_t e = ctx->event.chromatic[ctx->event.chromatic_read % QLEN];
                int32_t s = ctx->event.chromatic_sample;
                ctx->event.chromatic_read++;
                if (e.down) {
                    if (e.key >= 27u || s < 0 || (uint32_t)s >= b->nslices)
                        continue;
                    brk_voice_chromatic_start(ctx, b, s, e.pitch);
                    ctx->glitch.chromatic_key = (int8_t)e.key;
                } else if (ctx->glitch.chromatic_key == (int8_t)e.key) {
                    brk_voice_key_let_go(ctx, &ctx->voice.lanes[1], b);
                    ctx->glitch.chromatic_key = -1;
                }
            }
        } else
            ctx->event.chromatic_read = ctx->event.chromatic_write;
    }
    if (ctx->repeat.roll_pad >= 0 && ctx->repeat.roll_slice >= 0)    /* the settings, followed while the pads are held */
        ctx->repeat.roll_len = BRK_ROLL_STEPS[ctx->control.padset.roll_div[ctx->repeat.roll_pad] % BRK_ROLL_DIVS] * sl;
    half = HALF_IS(ctx, 0u) ? brk_clampf(ctx->control.padset.half_speed, 0.25f, 0.75f) : 1.0f;
    if (!playing)
        ctx->glitch.on = 0u;
    if ((pads >> PAD_REVERSE) & 1u)
        half *= brk_clampf(ctx->control.padset.rev_speed, 0.5f, 2.0f);
    ratio = (float)b->rate / (float)BRK_SR * (ctx->control.tempo * 100.0f / (float)b->bpm_x100);
    chg_at = n;                          /* a break change on its way: go silent just in time for the ctx->scheduler.bar line */
    if (ctx->lifecycle.change_lead && playing && !ctx->lifecycle.mute_request && ctx->event.steps_total && ctx->repeat.step_length) {
        uint32_t r = 15u - ((ctx->event.steps_total - 1u) & 15u);   /* whole 16ths left in the ctx->scheduler.bar after this one */
        float left = ctx->timing.to_next + (float)r * sl - ((r & 1u) ? (2.0f * sw - 1.0f) * sl : 0.0f);   /* (never over) */
        float lead = (float)ctx->lifecycle.change_lead;
        if (left >= lead && left - lead < (float)n)
            chg_at = (uint32_t)(left - lead);    /* (armed too late for this ctx->scheduler.bar: the next one) */
    }
    for (i = 0; i < n; i++) {
        float acc = 0.0f, ea = 0.0f, va = 0.0f, g, slow = 1.0f;   /* (slow: how much of a sample passes for the break) */
        ctx->event.block_sample = i;
        if (i == chg_at)
            ctx->lifecycle.mute_request = 1;
        if (ctx->slow.held) {
            float x = brk_stretch_now(ctx);
            ctx->slow.x += (x - ctx->slow.x) * 0.005f;   /* (as brk_voice_tick eases each voice's) */
            if (brk_absf(x - ctx->slow.x) < 0.001f)
                ctx->slow.x = x;
            slow = 1.0f / ctx->slow.x;
        }
        if (playing) {
            ctx->timing.to_next -= 1.0f;
            if (ctx->timing.to_next <= 0.0f) {
                /* swing: the even 16th takes sw of the pair, the odd one the rest */
                float len = 2.0f * sl * ((((uint32_t)(ctx->scheduler.step + 1)) & 1u) ? 1.0f - sw : sw);
                ctx->repeat.step_length = (uint32_t)len;
                if (ctx->lifecycle.pending_swap) {            /* a break waiting: in on this ctx->scheduler.step (the main loop asks at a ctx->scheduler.bar's end) */
                    b = swap_now(ctx);
                    ratio = (float)b->rate / (float)BRK_SR * (ctx->control.tempo * 100.0f / (float)b->bpm_x100);
                }
                if (ctx->handoff.cut_request && !(ctx->event.steps_total & 15u)) { /* fill-assisted break: begin on a ctx->scheduler.bar boundary */
                    uint32_t fs = ctx->handoff.cut_request - 1u;
                    const brk_break_t *dest = ctx->handoff.cut_request_dest;
                    ctx->handoff.cut_active_dest = dest;     /* publish busy before clearing the pending request */
                    ctx->handoff.cut_request = 0u;
                    ctx->handoff.cut_request_dest = 0;
                    if (dest && fs < BRK_LY_SHOTS && brk_layer_start_shot(ctx, fs, ctx->layer.instruments[fs].root)) {
                        ctx->handoff.cut_active_shot = (int32_t)fs;
                        ctx->handoff.cut_complete = 0u;
                        ctx->layer.cut = 0.0f;     /* the old PCM buffer is already the destination: never leak it */
                        ctx->lifecycle.mute_request = 0;
                    } else if (dest) {
                        ctx->handoff.cut_active_dest = 0;
                        ctx->lifecycle.pending_swap = dest;
                        b = swap_now(ctx);   /* a late/missing fill fails safely to a clean break change */
                        ratio = (float)b->rate / (float)BRK_SR * (ctx->control.tempo * 100.0f / (float)b->bpm_x100);
                    } else
                        ctx->handoff.cut_active_dest = 0;
                }
                brk_scheduler_on_step(ctx, b);
                if (ctx->event.step_count < EV_MAX) {
                    ctx->event.step_offsets[ctx->event.step_count] = (uint16_t)i;
                    ctx->event.step_indices[ctx->event.step_count++] = (uint8_t)(ctx->event.steps_total & 15u);
                }
                brk_layer_step(ctx, ctx->event.steps_total);   /* the layer's points; the loops on their bars (no drift, ever) */
                ctx->event.steps_total++;
                ctx->timing.to_next += len;
                if (!(ctx->scheduler.step & 1)) {       /* MIDI clock: twelve straight ticks over each pair of 16ths */
                    ctx->event.clock_left = 0.0f;
                    ctx->event.clock_phase = 0u;
                }
            }
            if (ctx->slow.on) {
                ctx->slow.left -= slow;
                if (ctx->slow.left <= 0.0f)
                    brk_scheduler_slow_step(ctx, b, sl, sw);
            }
            if (ctx->event.clock_phase < 12u) {
                if (ctx->event.clock_left <= 0.0f) {
                    if (ctx->event.clock_count < CLK_MAX)
                        ctx->event.clock_offsets[ctx->event.clock_count++] = (uint16_t)i;
                    ctx->event.clock_left += sl / 6.0f;
                    ctx->event.clock_phase++;
                }
                ctx->event.clock_left -= 1.0f;
            }
            ctx->timing.step_age += 1.0f;
            if (ctx->glitch.on) {                /* GLITCH: the part's age; a stutter's repeats */
                ctx->glitch.age += 1.0f;
                if (ctx->glitch.kind == GK_STUTTER || ctx->glitch.kind == GK_STUTTER2) {
                    ctx->glitch.repeat_left -= 1.0f;
                    if (ctx->glitch.repeat_left <= 0.0f) {
                        ctx->glitch.repeat_left += ctx->glitch.repeat_interval;
                        brk_voice_start(ctx, b, ctx->glitch.slice, 0, ctx->glitch.position, 1.0f);
                    }
                }
            }
            if (ctx->dbl.remaining && ctx->dbl.on) {       /* DOUBLE: the ctx->scheduler.step's other hits */
                ctx->dbl.hit_left -= 1.0f;
                if (ctx->dbl.hit_left <= 0.0f) {
                    ctx->dbl.hit_left += ctx->dbl.hit_length;
                    ctx->dbl.remaining--;
                    ctx->dbl.virtual_step++;
                    brk_pad_double_hit(ctx, b);
                }
            }
            if (ctx->repeat.ratchet_count) {             /* the ctx->scheduler.step's ratchet hits */
                ctx->repeat.ratchet_left -= 1.0f;
                if (ctx->repeat.ratchet_left <= 0.0f) {
                    ctx->repeat.ratchet_left += ctx->repeat.ratchet_len;
                    ctx->repeat.ratchet_count--;
                    brk_voice_trigger(ctx, b, ctx->repeat.ratchet_slice, ctx->repeat.ratchet_reverse);
                    ctx->repeat.step_pitch = ctx->repeat.ratchet_pitch;
                }
            }
        }
        {
            uint32_t j;
            for (j = 0; j < 2u; j++) {   /* (the pads that own the loop's voice hold lane 0, not the layer) */
                lane_t *k = &ctx->voice.lanes[j];
                int go = j || !brk_voice_suppressed(ctx);
                if (j && ctx->glitch.chromatic_active)
                    continue;            /* its layer voice is the chromatic keyboard, not the split key */
                if (k->pending != BRK_NO_SLICE && k->pending_wait >= 0.0f && playing && go) {
                    k->pending_wait -= 1.0f;   /* a snap less than a ctx->scheduler.step (or OFF): its moment */
                    if (k->pending_wait <= 0.0f)
                        brk_voice_key_snapped(ctx, k, b);
                }
                if (k->slice >= 0 && go) {   /* the key loop: its window again, every steps 16ths */
                    k->left -= slow;
                    if (ctx->slow.held) {
                        ctx->slow.grid[j] -= 1.0f;
                        if (ctx->slow.grid[j] <= 0.0f)
                            ctx->slow.grid[j] += k->steps * sl;
                    }
                    if (k->left <= 0.0f) {   /* (the settings as they are now: a one shot turned back to a loop
                                              * loops again) */
                        brk_voice_key_refresh(ctx, k, b, k->slice);
                        if (k->set.mode != KEY_ONESHOT) {
                            k->n++;
                            brk_voice_key_begin(ctx, k, b, k->slice);
                        }
                        k->left += k->steps * sl;
                    }
                }
            }
        }
        if (ctx->repeat.roll_slice >= 0) {           /* the roll: the captured spot again, every ctx->repeat.roll_len */
            ctx->repeat.roll_left -= 1.0f;
            if (ctx->repeat.roll_left <= 0.0f) {
                ctx->repeat.roll_left += ctx->repeat.roll_len;
                const brk_roll_params_t *rp = &ctx->control.padset.roll[ctx->repeat.roll_pad >= 0 ? ctx->repeat.roll_pad : 0];
                float dc = brk_clampf(rp->decay, -0.9f, 0.9f);
                ctx->repeat.roll_count++;                /* each repeat at the level, then quieter (the decay) or louder (a swell) */
                brk_voice_start(ctx, b, ctx->repeat.roll_slice, (ctx->scheduler.pads_now >> PAD_REVERSE) & 1u, ctx->repeat.roll_pos, ctx->repeat.roll_gain);
                if (dc >= 0.0f)
                    ctx->repeat.roll_gain *= 1.0f - dc;
                else
                    ctx->repeat.roll_gain += (1.0f - ctx->repeat.roll_gain) * -dc;
                if (ctx->repeat.roll_gain < 0.02f)
                    ctx->repeat.roll_gain = 0.02f;
            }
        }
        /* tape stop: stop_beats down to nothing, spin_steps back up */
        if ((ctx->scheduler.pads_now >> PAD_TAPESTOP) & 1u && ctx->control.padset.stop_mode == STOP_TAPE) { /* CHOKE leaves transport and read heads untouched. */
            ctx->modifier.tape_speed -= 1.0f / (brk_clampf(ctx->control.padset.stop_beats, 0.25f, 4.0f) * 4.0f * sl);
            if (ctx->modifier.tape_speed < 0.0f)
                ctx->modifier.tape_speed = 0.0f;
        } else if (ctx->modifier.tape_speed < 1.0f) {
            ctx->modifier.tape_speed += 1.0f / (brk_clampf(ctx->control.padset.spin_steps, 0.25f, 8.0f) * sl);
            if (ctx->modifier.tape_speed > 1.0f)
                ctx->modifier.tape_speed = 1.0f;
        }
        {
            float fxp = 0.0f;            /* the pads' own pitch: HALF, DOUBLE, GLITCH and the roll's ramp */
            if (ctx->repeat.roll_slice >= 0) {
                int32_t pad = ctx->repeat.roll_pad >= 0 && ctx->repeat.roll_pad < 3 ? ctx->repeat.roll_pad : 0;
                const brk_roll_params_t *rp = &ctx->control.padset.roll[pad];
                fxp += brk_clampf((float)ctx->repeat.roll_count * rp->pitch, -36.0f, 36.0f);
            }
            if (DBL_HELD(ctx))
                fxp += ctx->control.padset.dbl_pitch;
            else if (HALF_IS(ctx, 0u))
                fxp += (float)ctx->control.half_pitch;
            if (ctx->glitch.on && (ctx->glitch.kind == GK_BEND_DOWN || ctx->glitch.kind == GK_BEND_UP))   /* GLITCH's bend: an octave */
                fxp += (ctx->glitch.kind == GK_BEND_DOWN ? -12.0f : 12.0f) * brk_clampf(ctx->glitch.age / (ctx->glitch.length > 1.0f ? ctx->glitch.length : 1.0f), 0.0f, 1.0f);
            fxp += ctx->voice.lanes[0].pitch;
            pf = brk_exp2f((ctx->control.pitch + ctx->repeat.step_pitch + fxp) * (1.0f / 12.0f));
            inc = ratio * half * ctx->modifier.tape_speed;
            if (!keep && !BRK_STRETCHED(brk_stretch_now(ctx))) { /* SPEED: Stretch keeps pitch, even in SPEED mode */
                inc *= pf;
                pf = 1.0f;
            }
        }
        if (ctx->scratch.on)                      /* SCRATCH: the record under the hand */
            brk_scratch_tick(ctx, b, ratio * half, sl, &acc, &ea, &va);
        else {
            float di = inc, dp = pf;
            if (DBL_HELD(ctx) && ctx->control.padset.dbl_mode % BRK_DBL_MODES == DBL_SPEED) {   /* DOUBLE's SPEED */
                float r = (float)brk_dbl_hits(ctx);
                di *= r;
                if (keep)
                    dp *= r;
            }
            if (ctx->glitch.on && ctx->glitch.kind == GK_CRUSH) {   /* GLITCH's crush: held ~7 kHz, 4 bits and the sign */
                float a = 0.0f;
                brk_voice_tick(ctx, b, &ctx->voice.voices[0], di, dp, resample, &a, &ea, &va);
                brk_voice_tick(ctx, b, &ctx->voice.voices[1], di, dp, resample, &a, &ea, &va);
                if (++ctx->glitch.crush_counter >= 6u) {
                    ctx->glitch.crush_counter = 0u;
                    ctx->glitch.held_sample = (float)(int32_t)(a * (1.0f / 2048.0f)) * 2048.0f;
                }
                acc += ctx->glitch.held_sample;
            } else {
                brk_voice_tick(ctx, b, &ctx->voice.voices[0], di, dp, resample, &acc, &ea, &va);
                brk_voice_tick(ctx, b, &ctx->voice.voices[1], di, dp, resample, &acc, &ea, &va);
            }
        }
        if (ctx->voice.layer_voices[0].active | ctx->voice.layer_voices[1].active) {   /* the layer: the tempo, HALF, REVERSE's speed, the tape, its own pitch */
            float lpf = brk_exp2f((ctx->control.pitch + ctx->voice.lanes[1].pitch) * (1.0f / 12.0f)), linc = ratio * half * ctx->modifier.tape_speed;
            if (!keep && !BRK_STRETCHED(brk_stretch_now(ctx))) {
                linc *= lpf;
                lpf = 1.0f;
            }
            brk_voice_tick(ctx, b, &ctx->voice.layer_voices[0], linc, lpf, resample, &acc, &ea, &va);
            brk_voice_tick(ctx, b, &ctx->voice.layer_voices[1], linc, lpf, resample, &acc, &ea, &va);
        }
        /* the gate pad: open for gate_len of each 1/8, 1/16 or 1/32 */
        g = 1.0f;
        ctx->repeat.gate_pos += 1.0f;
        if (((ctx->scheduler.pads_now >> PAD_GATE) & 1u) && playing) {
            float per = GATE_STEPS[ctx->control.padset.gate_div % BRK_GATE_DIVS] * sl, ph = ctx->repeat.gate_pos;
            while (ph >= per)
                ph -= per;
            g = ph < brk_clampf(ctx->control.padset.gate_len, 0.1f, 0.9f) * per ? 1.0f : 0.0f;
        }
        ctx->timing.gate_amp += (g - ctx->timing.gate_amp) * 0.02f;
        ctx->lifecycle.mute_gain += ((ctx->lifecycle.mute_request ? 0.0f : 1.0f) - ctx->lifecycle.mute_gain) * 0.02f;   /* (-60 dB in 8 ms) */
        /* (a white key held doesn't choke: its loop takes the break's own voice at the snap point, and until then
         * the break must play on, or every key played leaves a hole in front of it) */
        ctx->timing.choke_amp += (((((ctx->scheduler.pads_now >> PAD_TAPESTOP) & 1u) &&
                                    ctx->control.padset.stop_mode == STOP_CHOKE) ? 0.0f : 1.0f) -
                                  ctx->timing.choke_amp) * 0.02f;
        {
            float k = (1.0f / 32768.0f) * ctx->timing.gate_amp * ctx->lifecycle.mute_gain * (ctx->modifier.tape_speed < 0.02f ? ctx->modifier.tape_speed * 50.0f : 1.0f);
            out[i] = acc * k;
            {
                float layer = brk_layer_sample(ctx, playing, sl, half, ctx->modifier.tape_speed);
                if (ctx->handoff.cut_complete) {         /* the fill's final sample has rendered: land on this exact sample */
                    ctx->lifecycle.pending_swap = ctx->handoff.cut_active_dest;
                    ctx->handoff.cut_active_dest = 0;
                    b = swap_now(ctx);
                    ratio = (float)b->rate / (float)BRK_SR * (ctx->control.tempo * 100.0f / (float)b->bpm_x100);
                    ctx->layer.cut = 0.0f;       /* fade the destination in, not a stale sample from the overwritten buffer */
                    ctx->handoff.cut_complete = 0u;
                    ctx->handoff.cut_active_shot = -1;
                }
                if (ctx->layer.overlay_output) {            /* the layer: the loops on their bars, the shots; STOP fades it */
                    float kl = (1.0f / 32768.0f) * ctx->lifecycle.mute_gain * (ctx->modifier.tape_speed < 0.02f ? ctx->modifier.tape_speed * 50.0f : 1.0f);
                    if (ctx->layer.shot_output) {        /* (ROUTE: the shots on their own bus) */
                        ctx->layer.shot_output[i] = ctx->layer.overlay_sample * kl;
                        layer -= ctx->layer.overlay_sample;
                    }
                    ctx->layer.overlay_output[i] = layer * kl;
                }
            }
            if (ctx->layer.cut < 1.0f) {         /* a CUT shot sounding: the break silent under it (a fill) */
                out[i] *= ctx->layer.cut;
                ea *= ctx->layer.cut;
                va *= ctx->layer.cut;
            }
            if (ctx->voice.send_echo)               /* the slices' throws, for the effects' delay and reverb */
                ctx->voice.send_echo[i] = ea * k;
            if (ctx->voice.send_verb)
                ctx->voice.send_verb[i] = va * k;
        }
    }
    brk_layer_status(ctx);
    ctx->lifecycle.status.step = ctx->scheduler.step;
    ctx->lifecycle.status.slice = ctx->voice.voices[ctx->voice.current].active ? ctx->voice.voices[ctx->voice.current].slice : -1;
    ctx->lifecycle.status.bar = ctx->scheduler.bar;
    ctx->lifecycle.status.pos = ctx->voice.voices[ctx->voice.current].pos;
    ctx->lifecycle.status.pads = ctx->scheduler.pads_now;
    ctx->lifecycle.status.playing = (uint8_t)playing;
    ctx->lifecycle.status.roll_div = (uint8_t)(ctx->repeat.roll_pad >= 0 ? ctx->control.padset.roll_div[ctx->repeat.roll_pad] % BRK_ROLL_DIVS : 0u);
    ctx->lifecycle.status.roll_n = (uint16_t)ctx->repeat.roll_count;
    ctx->lifecycle.status.roll_slice = ctx->repeat.roll_slice;
    ctx->lifecycle.status.tape = ctx->modifier.tape_speed;
    ctx->lifecycle.status.scr = ctx->scratch.on;
    ctx->lifecycle.status.scr_pos = ctx->scratch.record_position;
    ctx->lifecycle.status.scr_speed = ctx->scratch.speed;
    ctx->lifecycle.status.scr_cut = (uint8_t)(ctx->scratch.on && ctx->control.cut);
    ctx->lifecycle.status.dbl = (uint8_t)(DBL_HELD(ctx) ? brk_dbl_hits(ctx) : 0u);
    ctx->lifecycle.status.glt = ctx->glitch.on;
    ctx->lifecycle.status.glt_kind = ctx->glitch.kind;
    ctx->lifecycle.status.glt_part = ctx->glitch.part;
    ctx->lifecycle.status.glt_phase = ctx->glitch.length > 1.0f ? brk_clampf(ctx->glitch.age / ctx->glitch.length, 0.0f, 1.0f) : 0.0f;
    ctx->lifecycle.status.stretch = ctx->modifier.stretch_x;
    ctx->lifecycle.status.gate = ctx->timing.gate_amp;
    ctx->lifecycle.status.phase = ctx->repeat.step_length ? brk_clampf(ctx->timing.step_age / (float)ctx->repeat.step_length, 0.0f, 1.0f) : 0.0f;
    ctx->lifecycle.status.key = ctx->voice.lanes[0].slice;
    ctx->lifecycle.status.key_lo = ctx->voice.lanes[0].lo;
    ctx->lifecycle.status.key_w = ctx->voice.lanes[0].w;
    ctx->lifecycle.status.key_phase = ctx->voice.lanes[0].slice >= 0 && ctx->voice.lanes[0].steps > 0.0f
                       ? brk_clampf(1.0f - ctx->voice.lanes[0].left / (ctx->voice.lanes[0].steps * sl), 0.0f, 1.0f) : 0.0f;
    ctx->lifecycle.status.key_n = (uint16_t)ctx->voice.lanes[0].n;
    ctx->lifecycle.status.layer = ctx->voice.lanes[1].slice;
    ctx->lifecycle.status.layer_lo = ctx->voice.lanes[1].lo;
    ctx->lifecycle.status.layer_w = ctx->voice.lanes[1].w;
    ctx->lifecycle.status.layer_phase = ctx->voice.lanes[1].slice >= 0 && ctx->voice.lanes[1].steps > 0.0f
                         ? brk_clampf(1.0f - ctx->voice.lanes[1].left / (ctx->voice.lanes[1].steps * sl), 0.0f, 1.0f) : 0.0f;
    ctx->lifecycle.status.layer_pos = ctx->voice.layer_voices[ctx->voice.layer_current].active ? ctx->voice.layer_voices[ctx->voice.layer_current].pos : -1.0f;
    ctx->lifecycle.status.half = (int8_t)ctx->split.active_half;
    ctx->lifecycle.status.key_rev = (uint8_t)(ctx->voice.voices[ctx->voice.current].dir < 0.0f);
    ctx->lifecycle.status.bar16 = ctx->event.steps_total ? (int8_t)((ctx->event.steps_total - 1u) & 15u) : (int8_t)-1;
    ctx->lifecycle.status.steps = ctx->event.steps_total;
    ctx->lifecycle.status.silent_at = ctx->lifecycle.change_silent_render;
    ctx->lifecycle.status.to_next = ctx->timing.to_next > 0.0f ? (uint32_t)ctx->timing.to_next : 0u;
    brk_handoff_read_span(ctx, b, &ctx->lifecycle.status.read_lo, &ctx->lifecycle.status.read_hi);
    ctx->lifecycle.status.rnd_at = ctx->random.last_roll;
    ctx->lifecycle.status.rnd_grid = ctx->random.grid_slice;
    ctx->lifecycle.status.rnd_slice = ctx->random.selected_slice;
    ctx->lifecycle.status.rnd_pitch = ctx->random.pitch;
    ctx->lifecycle.status.rnd_twist = ctx->random.twist;
    ctx->lifecycle.status.role_missing = ctx->role.miss;
}

void brk_engine_context_render(brk_engine_context_t *ctx, float *out, uint32_t n)
{
    if (ctx && out)
        brk_render_context(ctx, out, n);
}

/* -------------------------------------------------------------- main loop --- *//* boot (and the tests): everything back to the start, the render's state too (call it with no render running) */BRK_COLD void brk_padset_ctx(brk_engine_context_t *ctx, const brk_padset_t *p) { ctx->control.padset = *p; }BRK_COLD void brk_slicefx_ctx(brk_engine_context_t *ctx, uint32_t slice, const brk_slicefx_t *f)
{
    slxword_t u;
    if (slice >= BRK_KEYS)
        return;
    u.f = *f;
    ctx->control.slice_fx[slice] = u.w;                  /* one word */
}void brk_sends_ctx(brk_engine_context_t *ctx, float *echo, float *verb)
{
    ctx->voice.send_echo = echo;
    ctx->voice.send_verb = verb;
}BRK_COLD void brk_keyset_ctx(brk_engine_context_t *ctx, uint32_t key, const brk_keyset_t *k)
{
    keyword_t u;
    if (key >= BRK_KEYS)
        return;
    u.k = *k;
    ctx->control.keys[key] = u.w;                   /* one word: the render never sees half of it */
    /* Refresh a live held-key lane immediately when its settings change. */
    {
        uint32_t j;
        const brk_break_t *b = ctx->lifecycle.current_break;
        if (b && b->len && b->nslices && key < b->nslices)
            for (j = 0; j < 2u; j++)
                if (ctx->voice.lanes[j].slice == (int32_t)key)
                    brk_voice_key_refresh(ctx, &ctx->voice.lanes[j], b, (int32_t)key);
    }
}
