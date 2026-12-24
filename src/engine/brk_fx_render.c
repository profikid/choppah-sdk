/* SPDX-License-Identifier: MPL-2.0 */
/* Real-time FX slot rendering and routed sample processing. */
#define BRK_ENGINE 1
#include "choppah/engine/brk.h"
#include "choppah/engine/brk_math.h"
#include "internal/brk_fx_internal.h"

#if defined(__PI32V2__)
#define BRK_AUDIO_RAM __attribute__((noinline, section(".app_ram")))
#else
#define BRK_AUDIO_RAM __attribute__((noinline))
#endif

BRK_INL float fl_read(const float *buf, uint32_t w, float d)   /* d samples back from w, linear */
{
    float r = (float)w - d;
    int32_t i;
    float t;
    while (r < 0.0f)
        r += (float)FL_LEN;
    i = (int32_t)r;
    t = r - (float)i;
    return buf[(uint32_t)i % FL_LEN] * (1.0f - t) + buf[(uint32_t)(i + 1) % FL_LEN] * t;
}

/* clean below 0.8, then a soft knee that never passes 1 */
BRK_INL float knee(float x)
{
    float a = brk_absf(x);
    if (a <= 0.8f)
        return x;
    a = 0.8f + 0.2f * soft((a - 0.8f) * 5.0f);
    return x < 0.0f ? -a : a;
}BRK_INL float eq_run(svf_t *s, const svf_c *c, const float *m, float x)
{
    float v3 = x - s->ic2, v1 = c->a1 * s->ic1 + c->a2 * v3, v2 = s->ic2 + c->a2 * s->ic1 + c->a3 * v3;
    s->ic1 = 2.0f * v1 - s->ic1;
    s->ic2 = 2.0f * v2 - s->ic2;
    return m[0] * x + m[1] * v1 + m[2] * v2;
}



BRK_INL void slot_run(fx_runtime_context_t *runtime, fx_block_state_t *block, uint32_t k, float *xl, float *xr)
{
    fx_slot_state_pool_t *pool = runtime->slots;
    reverb_state_t *r = runtime->reverb;
    dub_pool_t *dub = runtime->dub;
    slot_st_t *s = slot_state(pool, k);
    const slot_c_t *c = &pool->config[k];
    float yl = *xl, yr = *xr, lp;
    uint32_t i;
    switch (c->type) {
    case FXT_FILTER: {                   /* (the drive into it; 24 dB: the same again) */
        uint32_t j, n2 = c->qi ? 2u : 1u;
        if (c->q[0] > 1.001f) {
            yl = soft(yl * c->q[0]) * c->q[1];
            yr = soft(yr * c->q[0]) * c->q[1];
        }
        for (j = 0; j < n2; j++) {
            svf_t *fs = j ? s->fx.filter.eq : s->fx.filter.f;
            float il = yl, ir = yr;
            float hl = svf_run(&fs[0], &c->c, il, &lp), lpl = lp;
            float hr = svf_run(&fs[1], &c->e[0], ir, &lp), lpr = lp;
            if (c->mode == 0u) {
                yl = lpl;
                yr = lpr;
            } else if (c->mode == 2u) {
                yl = hl;
                yr = hr;
            } else {                     /* band-pass: what is neither */
                yl = il - hl - lpl;
                yr = ir - hr - lpr;
            }
        }
        break;
    }
    case FXT_CRUNCH:                     /* sample and hold at the lower rate, then fewer bits */
        s->fx.crunch.hph += c->b;
        if (s->fx.crunch.hph >= 1.0f) {
            float dz = c->q[1] > 0.0f ? c->q[1] * (brk_randf(&s->fx.crunch.rng) - 0.5f) : 0.0f;   /* (the dither, in steps) */
            s->fx.crunch.hph -= 1.0f;
            s->fx.crunch.hold[0] = (float)(int32_t)(soft(yl * c->g) * c->a + dz) / c->a;
            s->fx.crunch.hold[1] = (float)(int32_t)(soft(yr * c->g) * c->a + dz) / c->a;
        }
        yl = s->fx.crunch.hold[0];
        yr = s->fx.crunch.hold[1];
        if (c->q[0] < 1.0f) {            /* the tone: the steps' edges rounded */
            s->fx.crunch.lp[0] += (yl - s->fx.crunch.lp[0]) * c->q[0];
            s->fx.crunch.lp[1] += (yr - s->fx.crunch.lp[1]) * c->q[0];
            yl = s->fx.crunch.lp[0];
            yr = s->fx.crunch.lp[1];
        }
        break;
    case FXT_DRIVE:                      /* (the low cut,) gain into its curve, a tone filter, the level */
        if (c->q[1] > 0.0f) {
            s->fx.drive.hp[0] += (yl - s->fx.drive.hp[0]) * c->q[1];
            s->fx.drive.hp[1] += (yr - s->fx.drive.hp[1]) * c->q[1];
            yl -= s->fx.drive.hp[0];
            yr -= s->fx.drive.hp[1];
        }
        s->fx.drive.lp[0] += (brk_drive_curve(c->qi, yl * c->g, c->q[0]) - s->fx.drive.lp[0]) * c->b;
        s->fx.drive.lp[1] += (brk_drive_curve(c->qi, yr * c->g, c->q[0]) - s->fx.drive.lp[1]) * c->b;
        yl = s->fx.drive.lp[0] * c->a;
        yr = s->fx.drive.lp[1] * c->a;
        break;
    case FXT_PUNCH: {                    /* a peak compressor (its ratio above the threshold), made up to full scale;
                                          * the level it follows through the side-chain's high-pass */
        float pk, want, dl_ = yl, dr = yr;
        if (c->q[2] > 0.0f) {
            s->fx.punch.hp[0] += (0.5f * (yl + yr) - s->fx.punch.hp[0]) * c->q[2];
            dl_ = dr = 0.5f * (yl + yr) - s->fx.punch.hp[0];
        }
        pk = brk_absf(dl_) > brk_absf(dr) ? brk_absf(dl_) : brk_absf(dr);
        s->fx.punch.env += (pk - s->fx.punch.env) * (pk > s->fx.punch.env ? c->b : c->g);
        want = s->fx.punch.env > c->a ? (c->a + (s->fx.punch.env - c->a) * c->q[0]) / s->fx.punch.env : 1.0f;
        s->fx.punch.gr += (want - s->fx.punch.gr) * 0.02f;
        yl *= s->fx.punch.gr * c->q[1];
        yr *= s->fx.punch.gr * c->q[1];
        break;
    }
    case FXT_FLANGER: {                  /* 9 samples + the depth's sweep, the right a quarter turn behind */
        float dl = c->q[0] + c->b * (0.5f + 0.5f * brk_sin_turns(s->ph));
        float dr = c->q[0] + c->b * (0.5f + 0.5f * brk_sin_turns(s->ph + c->q[1]));
        float rl = fl_read(s->fx.flanger.fl[0], s->fx.flanger.w, dl), rr = fl_read(s->fx.flanger.fl[1], s->fx.flanger.w, dr);
        s->fx.flanger.fl[0][s->fx.flanger.w] = yl + rl * c->g;
        s->fx.flanger.fl[1][s->fx.flanger.w] = yr + rr * c->g;
        s->fx.flanger.w = (s->fx.flanger.w + 1u) % FL_LEN;
        yl = 0.5f * (yl + rl);
        yr = 0.5f * (yr + rr);
        s->ph += c->a;
        if (s->ph >= 1.0f)
            s->ph -= 1.0f;
        break;
    }
    case FXT_RING: {                     /* the carrier's wave; AM: lifted to 0..1 */
        float cl = c->qi & 3u ? brk_mod_wave((c->qi & 3u) == 1u ? MOD_TRI : MOD_SQUARE, s->ph) : brk_sin_turns(s->ph);
        float cr = c->qi & 3u ? brk_mod_wave((c->qi & 3u) == 1u ? MOD_TRI : MOD_SQUARE, s->ph2) : brk_sin_turns(s->ph2);
        if (c->qi & 4u) {
            cl = 0.5f + 0.5f * cl;
            cr = 0.5f + 0.5f * cr;
        }
        yl *= cl;
        yr *= cr;
        s->ph += c->a;
        s->ph2 += c->b;
        if (s->ph >= 1.0f)
            s->ph -= 1.0f;
        if (s->ph2 >= 1.0f)
            s->ph2 -= 1.0f;
        break;
    }
    case FXT_EQ:                         /* (no mix: the bands are the sound) */
        for (i = 0; i < 3u; i++) {
            yl = eq_run(&s->fx.eq.eq[i][0], &c->e[i], c->m[i], yl);
            yr = eq_run(&s->fx.eq.eq[i][1], &c->e[i], c->m[i], yr);
        }
        *xl = yl * c->q[0];
        *xr = yr * c->q[0];
        return;
    case FXT_TAPE:                      /* reserved legacy ID: bypassed by configuration */
        break;
    case FXT_MBCOMP: {                   /* split (low and high by their filters, mid what is left), each band's level
                                          * followed (left and right together), pressed, made up, summed */
        float bl[3], br[3], hp, lpl, lpr;
        uint32_t b;
        svf_run(&s->fx.mbcomp.f[0], &c->c, yl, &lpl);
        svf_run(&s->fx.mbcomp.f[1], &c->c, yr, &lpr);
        bl[0] = lpl;
        br[0] = lpr;
        bl[2] = svf_run(&s->fx.mbcomp.eq[0], &c->e[0], yl, &hp);
        br[2] = svf_run(&s->fx.mbcomp.eq[1], &c->e[0], yr, &hp);
        bl[1] = yl - bl[0] - bl[2];
        br[1] = yr - br[0] - br[2];
        yl = yr = 0.0f;
        for (b = 0; b < 3u; b++) {
            float pk = brk_absf(bl[b]) > brk_absf(br[b]) ? brk_absf(bl[b]) : brk_absf(br[b]);
            s->fx.mbcomp.mb_env[b] += (pk - s->fx.mbcomp.mb_env[b]) * (pk > s->fx.mbcomp.mb_env[b] ? c->mb_att[b] : c->mb_rel[b]);
            if (!(s->fx.mbcomp.mb_n & 3u)) {       /* the gain: the reduction over the threshold through the knee, in octaves */
                float over = s->fx.mbcomp.mb_env[b] > 1e-6f ? brk_log2f(s->fx.mbcomp.mb_env[b]) - c->m[b][0] : -20.0f;
                float red = c->m[b][1] > 0.0f ? brk_mb_reduce(over, c->m[b][1], c->mb_w) : 0.0f;
                s->fx.mbcomp.mb_g[b] = red > 0.0f ? brk_exp2f(-red) : 1.0f;
            }
            if (c->mb_solo && c->mb_solo != b + 1u)
                continue;                /* (soloed: that band alone) */
            yl += bl[b] * s->fx.mbcomp.mb_g[b] * c->m[b][2];
            yr += br[b] * s->fx.mbcomp.mb_g[b] * c->m[b][2];
        }
        s->fx.mbcomp.mb_n++;
        if (c->mb_solo) {                /* a band alone: heard as it is, no dry under it */
            *xl = yl;
            *xr = yr;
            return;
        }
        break;
    }
    case FXT_CLIP: {                     /* a cubic's soft curve (flat at 1.5) and a hard edge at 1, blended by the
                                          * knee; both start at a slope of 1: below the edge the drive is the gain */
        float u[2];
        uint32_t j;
        u[0] = yl * c->g + c->q[0];
        u[1] = yr * c->g + c->q[0];
        for (j = 0; j < 2u; j++)         /* (the bias taken back off: no offset left) */
            u[j] = (brk_clip_curve(u[j], c->b) - c->q[2]) * c->a * c->q[1];
        yl = u[0];
        yr = u[1];
        break;
    }
    case FXT_DELAY: {                    /* the chain's DUB: its SEND into its own history, the throws in, the echoes
                                          * back at full over the untouched sound */
        dub_t *d = &dub->lines[BRK_DUB_CHAIN];
        float el, er;
        brk_fx_delay_run(&d->c, &d->s, d->buf, d->n, 0.5f * (yl + yr) * d->s.mix_s + block->cur_throw, &el, &er);
        *xl = yl + el;
        *xr = yr + er;
        return;
    }
    case FXT_REVERB: {                   /* the plate at half the rate: a new pair of outputs every other sample */
        float in = 0.5f * (yl + yr) + block->cur_verb, ol, or_;
        if (r->odd) {
            r->yo_l = r->y_l;
            r->yo_r = r->y_r;
            brk_fx_reverb_tick(r, 0.5f * (in + r->in_prev), c->a, c->b, (uint32_t)c->g, &r->y_l, &r->y_r);
            ol = 0.5f * (r->yo_l + r->y_l);
            or_ = 0.5f * (r->yo_r + r->y_r);
        } else {
            ol = r->y_l;
            or_ = r->y_r;
        }
        r->in_prev = in;
        r->odd ^= 1u;
        if (r->width < 0.995f) {        /* width: the plate's sides toward the middle */
            float m = 0.5f * (ol + or_);
            ol = m + (ol - m) * r->width;
            or_ = m + (or_ - m) * r->width;
        }
        yl += ol;                        /* the dry sound and the plate: MIX is the plate's level */
        yr += or_;
        break;
    }
    case FXT_TREMOLO: {                  /* its shape on the tempo: both sides together, or across (pan), the edges
                                          * smoothed */
        static const uint8_t SH[4] = {MOD_SINE, MOD_TRI, MOD_SQUARE, MOD_SAW};
        float m = 0.5f + 0.5f * brk_mod_wave(SH[c->qi & 3u], s->ph), gl, gr;
        gl = 1.0f - c->b * m;
        gr = 1.0f - c->b * (c->g * (1.0f - m) + (1.0f - c->g) * m);
        s->fx.tremolo.lp[0] += (gl - s->fx.tremolo.lp[0]) * c->q[0];
        s->fx.tremolo.lp[1] += (gr - s->fx.tremolo.lp[1]) * c->q[0];
        yl *= s->fx.tremolo.lp[0];
        yr *= s->fx.tremolo.lp[1];
        s->ph += c->a;
        if (s->ph >= 1.0f)
            s->ph -= 1.0f;
        break;
    }
    case FXT_BGATE: {                    /* split at the key band (hp + band + lp = the sound, Simper's SVF), the band
                                          * heard; the gate opens and closes on it (or on the hits), smoothly, and
                                          * closes what it gates down to its floor */
        float ll, lr, hl = svf_run(&s->fx.bgate.f[0], &c->c, yl, &ll), hr = svf_run(&s->fx.bgate.f[1], &c->c, yr, &lr);
        float bl = yl - hl - ll, br = yr - hr - lr, want, g;
        uint32_t trig = c->qi & 3u;
        if (trig < BG_STEP) {            /* LEVEL, DUCK: the band's peak followed (~15 ms back); open over the
                                          * threshold, held 10 ms past it, shut once it is 3 dB under */
            float pk = brk_absf(bl) > brk_absf(br) ? brk_absf(bl) : brk_absf(br);
            s->fx.bgate.env += (pk - s->fx.bgate.env) * (pk > s->fx.bgate.env ? 0.5f : 0.0015f);
            if (s->fx.bgate.env > c->a)
                s->fx.bgate.w = 441u;
            else if (s->fx.bgate.w && s->fx.bgate.env < c->g)
                s->fx.bgate.w--;
            want = s->fx.bgate.w ? 1.0f : 0.0f;
            if (trig == BG_DUCK)
                want = 1.0f - want;
        } else {                         /* STEP, SLICE: each hit opens it for 5 ms, then it lets go */
            while (s->fx.bgate.mb_n < c->ntg && c->tg[s->fx.bgate.mb_n] <= block->sample_index) {
                s->fx.bgate.mb_n++;
                s->fx.bgate.w = 221u;
            }
            want = s->fx.bgate.w ? 1.0f : 0.0f;
            if (s->fx.bgate.w)
                s->fx.bgate.w--;
        }
        s->fx.bgate.gr += (want - s->fx.bgate.gr) * (want > s->fx.bgate.gr ? c->q[0] : c->q[1]);
        if (s->fx.bgate.gr < 1e-5f)               /* (shut: no denormals creeping into the sum, they are slow) */
            s->fx.bgate.gr = 0.0f;
        if (s->fx.bgate.env < 1e-6f)
            s->fx.bgate.env = 0.0f;
        g = c->b + (1.0f - c->b) * s->fx.bgate.gr * s->fx.bgate.gr;   /* (the square: it eases into the floor, no click at the end) */
        switch (c->qi >> 2) {
        case BG_ALL: yl *= g; yr *= g; break;
        case BG_BAND: yl = hl + ll + bl * g; yr = hr + lr + br * g; break;
        case BG_BELOW: yl = hl + bl + ll * g; yr = hr + br + lr * g; break;
        default: yl = ll + bl + hl * g; yr = lr + br + hr * g; break;
        }
        break;
    }
    default:
        return;
    }
    *xl += (yl - *xl) * c->mix;
    *xr += (yr - *xr) * c->mix;
}


BRK_AUDIO_RAM void brk_fx_samples(const fx_q_t *q, const float *in, const float *thru, const float *echo, const float *verb,
                               const float *post, float *l, float *r, uint32_t n)
{
    uint32_t i, k;
    for (i = 0; i < n; i++) {
        float x = thru ? thru[i] : 0.0f, xl = 0.0f, xr = 0.0f, il = 0.0f, ir = 0.0f, lp, ec = echo ? echo[i] : 0.0f,
              vb = verb ? verb[i] : 0.0f, dry = 0.0f, lys = 0.0f, bus[BRK_BUSES + 1u][2];
        uint32_t s, j;
        (void)in;                        /* (the break comes in as ROUTE's first source) */
        q->block->sample_index = i;
        for (s = 1; s <= BRK_BUSES; s++)
            bus[s][0] = bus[s][1] = 0.0f;
        bus[0][0] = bus[0][1] = x;
        for (s = 0; s < BRK_SRC; s++) {  /* ROUTE: each source's share onto its bus, the rest around */
            float v, w;
            if (!q->sp[s])
                continue;
            v = q->sp[s][i];
            if (s >= 2u)                 /* (LOOPS + SHOTS: a pad's LAYER) */
                lys += v;
            if (q->sf[s]) {              /* the DJ filter, on the sources that take it */
                float h = svf_run(q->sf[s], &q->djc, v, &lp);
                v = q->dj_hp ? h : lp;
            }
            w = v * q->sw[s];
            x += w;                      /* (all that goes in: the dry sound the chain's wet is set against) */
            dry += v - w;
            bus[q->sb[s]][0] += w;
            bus[q->sb[s]][1] += w;
            w = v * q->sn[s];            /* (its SEND to a second bus) */
            bus[q->st[s]][0] += w;
            bus[q->st[s]][1] += w;
        }
        if (q->djb) {                    /* (the break's throws with it) */
            float h = svf_run(&q->runtime->master->dj_echo, &q->djc, ec, &lp);
            ec = q->dj_hp ? h : lp;
            h = svf_run(&q->runtime->master->dj_reverb, &q->djc, vb, &lp);
            vb = q->dj_hp ? h : lp;
        }
        q->block->cur_throw = ec + q->runtime->dub->vsend;      /* the throws: ECHO, and the black keys' DELAY (from the sample before) */
        q->runtime->dub->vsend = 0.0f;
        q->block->cur_verb = vb;
        for (j = 0; j < q->nseq; j++) {  /* the buses, each with its slots; MASTER; then the pads' voices on the whole mix */
            float dl0, dr0, ul = 0.0f, ur = 0.0f, gw = 1.0f;
            uint32_t tr;
            k = q->seq[j];
            if (k == FXO_POST) {
                if (q->wet < 0.999f) {      /* the MIXER's FX: the chain against the dry sound */
                    xl = x + (xl - x) * q->wet;
                    xr = x + (xr - x) * q->wet;
                }
                xl += dry;               /* ROUTE: each source's share around the chain */
                xr += dry;
                if (post) {                  /* the drums around the chain join here, clean */
                    xl += post[i];
                    xr += post[i];
                }
                if (q->runtime->dub->lines) {               /* the DUB pad's own line after the chain: its send, the throws without a
                                          * chain DUB */
                    dub_t *d = &q->runtime->dub->lines[BRK_DUB_PAD];
                    float el, er, gate = q->runtime->dub->pad_gate += ((q->dub_on ? 1.0f : 0.0f) - q->runtime->dub->pad_gate) * 0.002f;
                    float send;
                    if (gate < 1e-6f)
                        gate = q->runtime->dub->pad_gate = 0.0f;
                    send = x * gate + (q->dub_chain ? 0.0f : q->block->cur_throw);
                    if (send != 0.0f || d->s.quiet < d->n) {   /* (nothing in, its whole line silent: idle) */
                        brk_fx_delay_run(&d->c, &d->s, d->buf, d->n, send, &el, &er);
                        xl += el * d->s.mix_s;
                        xr += er * d->s.mix_s;
                    }
                }
                continue;
            }
            if (k == FXO_MUTE) {
                xl = xr = 0.0f;
                continue;
            }
            if (k >= FXO_END) {          /* a bus done: its effects against what went in, its level, on into the next */
                k -= FXO_END;
                bus[q->into[k]][0] += (il + (xl - il) * q->bw[k]) * q->bl[k];
                bus[q->into[k]][1] += (ir + (xr - ir) * q->bw[k]) * q->bl[k];
                continue;
            }
            if (k >= FXO_BUS) {
                xl = il = bus[k - FXO_BUS][0];
                xr = ir = bus[k - FXO_BUS][1];
                continue;
            }
            dl0 = xl;
            dr0 = xr;
            if (k >= BRK_FX_SLOTS) {     /* a pad: its gate eased (~5 ms); REVERB and DELAY gate what goes in */
                uint32_t v = k - BRK_FX_SLOTS;
                float g = q->runtime->slots->pad_gate[v] += (q->pad_on[v] - q->runtime->slots->pad_gate[v]) * 0.005f, ly = q->lay ? q->lay[i] : lys;
                if (q->pad_to[v] == 1u)  /* its TARGET (LY-035): the layer alone, or all but the layer; what it adds
                                          * (or takes) joins the whole mix below */
                    xl = xr = ly;
                else if (q->pad_to[v] == 2u) {
                    xl -= ly;
                    xr -= ly;
                }
                if (q->pad_send[v]) {
                    xl *= g;
                    xr *= g;
                } else
                    gw = g;
                ul = xl;
                ur = xr;
                if (q->runtime->slots->config[k].type == FXT_DELAY) {   /* a black key's DELAY: what it lets in, thrown into the DUB */
                    q->runtime->dub->vsend += 0.5f * (xl + xr) * q->runtime->slots->config[k].mix * q->pads;
                    xl = dl0;
                    xr = dr0;
                    continue;
                }
            }
            tr = q->runtime->slots->mod[k].track && !(i & 3u);   /* (its peaks: the screen's slot, every 4th sample) */
            if (tr) {
                float a = brk_absf(xl) > brk_absf(xr) ? brk_absf(xl) : brk_absf(xr);
                if (a > q->runtime->slots->mod[k].pk_in)
                    q->runtime->slots->mod[k].pk_in = a;
            }
            slot_run(q->runtime, q->block, k, &xl, &xr);
            if (k >= BRK_FX_SLOTS) {     /* the dry sound and what the pad adds (its wet, followed for its tail) */
                float wl = (xl - ul) * gw * q->pads, wr = (xr - ur) * gw * q->pads, a = brk_absf(wl) + brk_absf(wr);
                uint32_t v = k - BRK_FX_SLOTS;
                if (a > q->runtime->slots->pad_peak[v])
                    q->runtime->slots->pad_peak[v] = a;
                xl = dl0 + wl;
                xr = dr0 + wr;
            } else if (q->apart[k]) {    /* the slot's own sound apart from what went in: on down the bus, or to another */
                xl -= dl0 * q->kd[k];
                xr -= dr0 * q->kd[k];
                if (q->to[k]) {
                    bus[q->to[k] - 1u][0] += xl;
                    bus[q->to[k] - 1u][1] += xr;
                    xl = q->nodry[k] ? 0.0f : dl0;
                    xr = q->nodry[k] ? 0.0f : dr0;
                }
            }
            if (tr) {
                float a = brk_absf(xl) > brk_absf(xr) ? brk_absf(xl) : brk_absf(xr);
                if (a > q->runtime->slots->mod[k].pk_out)
                    q->runtime->slots->mod[k].pk_out = a;
            }
        }
        if (q->out != 1.0f) {            /* (ROUTE's OUT: a trim into it) */
            xl *= q->out;
            xr *= q->out;
        }
        {   /* the limiter: a fast attack, a slow release, then a soft clip for what gets past */
            float pk = brk_absf(xl) > brk_absf(xr) ? brk_absf(xl) : brk_absf(xr);
            float want = pk * q->runtime->master->limiter_gain > 0.95f ? 0.95f / pk : 1.0f;
            q->runtime->master->limiter_gain += (want - q->runtime->master->limiter_gain) * (want < q->runtime->master->limiter_gain ? 0.5f : 0.0002f);
            /* q->sp's sample i is already consumed: the left output may alias the break input. */
            l[i] = knee(xl * q->runtime->master->limiter_gain);
            r[i] = knee(xr * q->runtime->master->limiter_gain);
        }
    }
}
