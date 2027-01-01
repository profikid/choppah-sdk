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
}

BRK_INL float eq_run(svf_t *s, const svf_c *c, const float *m, float x)
{
    float v3 = x - s->ic2, v1 = c->a1 * s->ic1 + c->a2 * v3, v2 = s->ic2 + c->a2 * s->ic1 + c->a3 * v3;
    s->ic1 = 2.0f * v1 - s->ic1;
    s->ic2 = 2.0f * v2 - s->ic2;
    return m[0] * x + m[1] * v1 + m[2] * v2;
}



BRK_INL float peak2(float a, float b)
{
    a = brk_absf(a);
    b = brk_absf(b);
    return a > b ? a : b;
}

/* SHAPER's followers' falls: ~5 ms, ~8 ms (a sample), ~200 ms (every 4th) */
#define SHP_ENV 0.0045f
#define SHP_FRONT 0.0028f
#define SHP_TAIL 0.00045f
#define SHP_FLOOR 0.001f

/* slot k over m samples of w (left, right), from the block's sample o on; thr, vrb: their throws. The effect is looked
 * up once and has a loop of its own: EACH starts one sample's yl, yr, MIXED ends it with the slot's mix */
#define EACH for (i = 0; i < m; i++) { float yl = w[i][0], yr = w[i][1];
#define MIXED w[i][0] += (yl - w[i][0]) * mix; w[i][1] += (yr - w[i][1]) * mix; }
/* (a loop over the two sides kept as one: its body once in the audio RAM, not twice) */
#if defined(__clang__)
#define ONE_COPY _Pragma("clang loop unroll(disable)")
#else
#define ONE_COPY
#endif
BRK_INL void slot_run(fx_runtime_context_t *runtime, uint32_t k, float (*w)[2], uint32_t m, uint32_t o, const float *thr,
                      const float *vrb)
{
    fx_slot_state_pool_t *pool = runtime->slots;
    slot_st_t *s = slot_state(pool, k);
    const slot_c_t *c = &pool->config[k];
    const float mix = c->mix;
    float lp;
    uint32_t i, j;
    switch (c->type) {
    case FXT_FILTER:                     /* (the drive into it; 24 dB: the same again) */
        EACH
        if (c->q[0] > 1.001f) {
            yl = soft(yl * c->q[0]) * c->q[1];
            yr = soft(yr * c->q[0]) * c->q[1];
        }
        for (j = 0; j <= c->qi; j++) {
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
        MIXED
        break;
    case FXT_CRUNCH: {                   /* sample and hold at the lower rate, then fewer bits */
        float step = 1.0f / c->a;        /* (a power of two or near it: once a block, not a division a sample) */
        EACH
        s->fx.crunch.hph += c->b;
        if (s->fx.crunch.hph >= 1.0f) {
            float dz = c->q[1] > 0.0f ? c->q[1] * (brk_randf(&s->fx.crunch.rng) - 0.5f) : 0.0f;   /* (the dither, in steps) */
            s->fx.crunch.hph -= 1.0f;
            s->fx.crunch.hold[0] = (float)(int32_t)(soft(yl * c->g) * c->a + dz) * step;
            s->fx.crunch.hold[1] = (float)(int32_t)(soft(yr * c->g) * c->a + dz) * step;
        }
        yl = s->fx.crunch.hold[0];
        yr = s->fx.crunch.hold[1];
        if (c->q[0] < 1.0f) {            /* the tone: the steps' edges rounded */
            yl = s->fx.crunch.lp[0] += (yl - s->fx.crunch.lp[0]) * c->q[0];
            yr = s->fx.crunch.lp[1] += (yr - s->fx.crunch.lp[1]) * c->q[0];
        }
        MIXED
        break;
    }
    case FXT_DRIVE:                      /* (the low cut,) gain into its curve, a tone filter, the level */
        for (i = 0; i < m; i++)
            ONE_COPY
            for (j = 0; j < 2u; j++) {
                float y = w[i][j];
                if (c->q[1] > 0.0f)
                    y -= s->fx.drive.hp[j] += (y - s->fx.drive.hp[j]) * c->q[1];
                s->fx.drive.lp[j] += (brk_drive_curve(c->qi, y * c->g, c->q[0]) - s->fx.drive.lp[j]) * c->b;
                w[i][j] += (s->fx.drive.lp[j] * c->a - w[i][j]) * mix;
            }
        break;
    case FXT_PUNCH:                      /* a peak compressor (its ratio above the threshold), made up to full scale;
                                          * the level it follows through the side-chain's high-pass */
        EACH
        float pk, want, dl_ = yl, dr = yr;
        if (c->q[2] > 0.0f) {
            s->fx.punch.hp[0] += (0.5f * (yl + yr) - s->fx.punch.hp[0]) * c->q[2];
            dl_ = dr = 0.5f * (yl + yr) - s->fx.punch.hp[0];
        }
        pk = peak2(dl_, dr);
        s->fx.punch.env += (pk - s->fx.punch.env) * (pk > s->fx.punch.env ? c->b : c->g);
        want = s->fx.punch.env > c->a ? (c->a + (s->fx.punch.env - c->a) * c->q[0]) / s->fx.punch.env : 1.0f;
        s->fx.punch.gr += (want - s->fx.punch.gr) * 0.02f;
        yl *= s->fx.punch.gr * c->q[1];
        yr *= s->fx.punch.gr * c->q[1];
        MIXED
        break;
    case FXT_FLANGER:                    /* 9 samples + the depth's sweep, the right a quarter turn behind */
        EACH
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
        MIXED
        break;
    case FXT_RING: {                     /* the carrier's wave; AM: lifted to 0..1; the right its own frequency */
        uint32_t wave = c->qi & 3u ? (c->qi & 3u) == 1u ? MOD_TRI : MOD_SQUARE : MOD_SINE;
        ONE_COPY
        for (j = 0; j < 2u; j++) {
            float ph = j ? s->ph2 : s->ph, step = j ? c->b : c->a;
            for (i = 0; i < m; i++) {
                float v = brk_mod_wave(wave, ph);
                if (c->qi & 4u)
                    v = 0.5f + 0.5f * v;
                w[i][j] += (w[i][j] * v - w[i][j]) * mix;
                ph += step;
                if (ph >= 1.0f)
                    ph -= 1.0f;
            }
            *(j ? &s->ph2 : &s->ph) = ph;
        }
        break;
    }
    case FXT_EQ:                         /* (no mix: the bands are the sound) */
        EACH
        for (j = 0; j < 3u; j++) {
            yl = eq_run(&s->fx.eq.eq[j][0], &c->e[j], c->m[j], yl);
            yr = eq_run(&s->fx.eq.eq[j][1], &c->e[j], c->m[j], yr);
        }
        w[i][0] = yl * c->q[0];
        w[i][1] = yr * c->q[0];
        }
        break;
    case FXT_MBCOMP:                     /* split (low and high by their filters, mid what is left), each band's level
                                          * followed (left and right together), pressed, made up, summed */
        EACH
        float bl[3], br[3], hp, lpl, lpr;
        svf_run(&s->fx.mbcomp.f[0], &c->c, yl, &lpl);
        svf_run(&s->fx.mbcomp.f[1], &c->c, yr, &lpr);
        bl[0] = lpl;
        br[0] = lpr;
        bl[2] = svf_run(&s->fx.mbcomp.eq[0], &c->e[0], yl, &hp);
        br[2] = svf_run(&s->fx.mbcomp.eq[1], &c->e[0], yr, &hp);
        bl[1] = yl - bl[0] - bl[2];
        br[1] = yr - br[0] - br[2];
        yl = yr = 0.0f;
        for (j = 0; j < 3u; j++) {
            float pk = peak2(bl[j], br[j]), g;
            s->fx.mbcomp.mb_env[j] += (pk - s->fx.mbcomp.mb_env[j]) * (pk > s->fx.mbcomp.mb_env[j] ? c->mb_att[j] : c->mb_rel[j]);
            if (!(s->fx.mbcomp.mb_n & 3u)) {       /* the gain: the reduction over the threshold through the knee, in octaves */
                float over = s->fx.mbcomp.mb_env[j] > 1e-6f ? brk_log2f(s->fx.mbcomp.mb_env[j]) - c->m[j][0] : -20.0f;
                float red = c->m[j][1] > 0.0f ? brk_mb_reduce(over, c->m[j][1], c->mb_w) : 0.0f;
                s->fx.mbcomp.mb_g[j] = red > 0.0f ? brk_exp2f(-red) : 1.0f;
            }
            if (c->mb_solo && c->mb_solo != j + 1u)
                continue;                /* (soloed: that band alone) */
            g = s->fx.mbcomp.mb_g[j] * c->m[j][2];
            yl += bl[j] * g;
            yr += br[j] * g;
        }
        s->fx.mbcomp.mb_n++;
        if (c->mb_solo) {                /* a band alone: heard as it is, no dry under it */
            w[i][0] = yl;
            w[i][1] = yr;
            continue;
        }
        MIXED
        break;
    case FXT_CLIP:                       /* a cubic's soft curve (flat at 1.5) and a hard edge at 1, blended by the
                                          * knee; both start at a slope of 1: below the edge the drive is the gain
                                          * (the bias taken back off: no offset left) */
        EACH
        yl = (brk_clip_curve(yl * c->g + c->q[0], c->b) - c->q[2]) * c->a * c->q[1];
        yr = (brk_clip_curve(yr * c->g + c->q[0], c->b) - c->q[2]) * c->a * c->q[1];
        MIXED
        break;
    case FXT_DELAY: {                    /* the chain's DUB: its SEND into its own history, the throws in, the echoes
                                          * back at full over the untouched sound */
        dub_t *d = &runtime->dub->lines[BRK_DUB_CHAIN];
        EACH
        float el, er;
        brk_fx_delay_run(&d->c, &d->s, d->buf, d->n, 0.5f * (yl + yr) * d->s.mix_s + thr[i], &el, &er);
        w[i][0] = yl + el;
        w[i][1] = yr + er;
        }
        break;
    }
    case FXT_REVERB: {                   /* the plate at half the rate: a new pair of outputs every other sample; the
                                          * dry sound and the plate: MIX is the plate's level */
        reverb_state_t *r = runtime->reverb;
        for (i = 0; i < m; i++) {
            float in = 0.5f * (w[i][0] + w[i][1]) + vrb[i], ol = r->y_l, or_ = r->y_r;
            if (r->odd) {
                r->yo_l = ol;
                r->yo_r = or_;
                brk_fx_reverb_tick(r, 0.5f * (in + r->in_prev), c->a, c->b, (uint32_t)c->g, &r->y_l, &r->y_r);
                ol = 0.5f * (r->yo_l + r->y_l);
                or_ = 0.5f * (r->yo_r + r->y_r);
            }
            r->in_prev = in;
            r->odd ^= 1u;
            if (r->width < 0.995f) {     /* width: the plate's sides toward the middle */
                float mid = 0.5f * (ol + or_);
                ol = mid + (ol - mid) * r->width;
                or_ = mid + (or_ - mid) * r->width;
            }
            w[i][0] += ol * mix;
            w[i][1] += or_ * mix;
        }
        break;
    }
    case FXT_TREMOLO: {                  /* its shape on the tempo: both sides together, or across (pan), the edges
                                          * smoothed */
        static const uint8_t SH[4] = {MOD_SINE, MOD_TRI, MOD_SQUARE, MOD_SAW};
        uint32_t wave = SH[c->qi & 3u];
        EACH
        float v = 0.5f + 0.5f * brk_mod_wave(wave, s->ph), gl, gr;
        gl = 1.0f - c->b * v;
        gr = 1.0f - c->b * (c->g * (1.0f - v) + (1.0f - c->g) * v);
        yl *= s->fx.tremolo.lp[0] += (gl - s->fx.tremolo.lp[0]) * c->q[0];
        yr *= s->fx.tremolo.lp[1] += (gr - s->fx.tremolo.lp[1]) * c->q[0];
        s->ph += c->a;
        if (s->ph >= 1.0f)
            s->ph -= 1.0f;
        MIXED
        break;
    }
    case FXT_BGATE: {                    /* split at the key band (hp + band + lp = the sound, Simper's SVF), the band
                                          * heard; the gate opens and closes on it (or on the hits), smoothly, and
                                          * closes what it gates down to its floor */
        uint32_t trig = c->qi & 3u;
        EACH
        float ll, lr, hl = svf_run(&s->fx.bgate.f[0], &c->c, yl, &ll), hr = svf_run(&s->fx.bgate.f[1], &c->c, yr, &lr);
        float bl = yl - hl - ll, br = yr - hr - lr, want, g;
        if (trig < BG_STEP) {            /* LEVEL, DUCK: the band's peak followed (~15 ms back); open over the
                                          * threshold, held 10 ms past it, shut once it is 3 dB under */
            float pk = peak2(bl, br);
            s->fx.bgate.env += (pk - s->fx.bgate.env) * (pk > s->fx.bgate.env ? 0.5f : 0.0015f);
            if (s->fx.bgate.env > c->a)
                s->fx.bgate.w = 441u;
            else if (s->fx.bgate.w && s->fx.bgate.env < c->g)
                s->fx.bgate.w--;
            want = s->fx.bgate.w ? 1.0f : 0.0f;
            if (trig == BG_DUCK)
                want = 1.0f - want;
        } else {                         /* STEP, SLICE: each hit opens it for 5 ms, then it lets go */
            while (s->fx.bgate.mb_n < c->ntg && c->tg[s->fx.bgate.mb_n] <= o + i) {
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
        MIXED
        break;
    }
    case FXT_SHAPER:                     /* three followers of the level (left and right together). env jumps to each peak
                                          * and falls in ~5 ms; front climbs after it over LENGTH and falls a little
                                          * slower: env over front is a hit's front (over 3 dB: a low note's own swing
                                          * is less). tail falls slowly: tail over the level is what rings after. A front
                                          * pulls the tail to itself, so every hit, a ghost too, has a tail of its own
                                          * and is not taken for the last one's */
        EACH
        float pk;
        if (c->q[0] > 0.0f) {
            float mid = 0.5f * (yl + yr);
            s->fx.shaper.hp += (mid - s->fx.shaper.hp) * c->q[0];
            pk = brk_absf(mid - s->fx.shaper.hp);
        } else
            pk = peak2(yl, yr);
        pk += SHP_FLOOR;                 /* (under -60 dB nothing is a hit; and no denormals) */
        s->fx.shaper.env = pk > s->fx.shaper.env ? pk : s->fx.shaper.env + (pk - s->fx.shaper.env) * SHP_ENV;
        s->fx.shaper.front += (s->fx.shaper.env - s->fx.shaper.front) *
                              (s->fx.shaper.env > s->fx.shaper.front ? c->g : SHP_FRONT);
        if (!(s->fx.shaper.n++ & 3u)) {  /* the tail and the gain, every 4th sample, in octaves */
            float up = brk_log2f(s->fx.shaper.env) - brk_log2f(s->fx.shaper.front) - 0.5f;
            float now = s->fx.shaper.env > s->fx.shaper.front ? s->fx.shaper.env : s->fx.shaper.front, ring;
            s->fx.shaper.tail += (now - s->fx.shaper.tail) * (now > s->fx.shaper.tail ? 1.0f : up > 0.2f ? 0.2f : SHP_TAIL);
            ring = brk_log2f(s->fx.shaper.tail) - brk_log2f(now) - 0.15f;
            s->fx.shaper.rate = up > 0.0f ? 0.08f : 0.01f;   /* (0.3 ms on a front, 2 ms after it: no clicks) */
            s->fx.shaper.want = brk_exp2f(c->a * brk_clampf(2.0f * up, 0.0f, BRK_SHP_ATT_OCT) +
                                          c->b * brk_clampf(ring, 0.0f, c->b > 0.0f ? BRK_SHP_UP_OCT : BRK_SHP_DOWN_OCT));
        }
        s->fx.shaper.gain += (s->fx.shaper.want - s->fx.shaper.gain) * s->fx.shaper.rate;
        yl *= s->fx.shaper.gain * c->q[1];
        yr *= s->fx.shaper.gain * c->q[1];
        if (c->qi) {
            yl = knee(yl);
            yr = knee(yr);
        }
        MIXED
        break;
    default:                             /* (FXT_TAPE, a reserved ID: bypassed) */
        break;
    }
}


/* FXC samples at a time: the buses, the slots and the pads are each looked up once for them, not for every sample (the
 * chain's cost with little on was mostly that). Every effect still runs sample by sample on its own state, so the sound
 * is the same; only a black key's DELAY reaches the DUB up to FXC samples (0.36 ms) later instead of one */

/* a slot's peaks for its meter (the screen's slot, or one whose modulator follows it), every 4th sample */
BRK_INL void peaks(const fx_mod_state_t *mod, float *pk, float (*w)[2], uint32_t m)
{
    uint32_t i;
    if (mod->track)
        for (i = 0; i < m; i += 4u) {
            float a = peak2(w[i][0], w[i][1]);
            if (a > *pk)
                *pk = a;
        }
}

BRK_AUDIO_RAM void brk_fx_samples(const fx_q_t *q, const float *in, const float *thru, const float *echo, const float *verb,
                               const float *post, float *l, float *r, uint32_t n)
{
    fx_slot_state_pool_t *pool = q->runtime->slots;
    dub_pool_t *dub = q->runtime->dub;
    fx_master_state_t *master = q->runtime->master;
    uint32_t o, m, i, k;
    (void)in;                            /* (the break comes in as ROUTE's first source) */
    for (o = 0; o < n; o += m) {
        float bus[BRK_BUSES + 1u][FXC][2], w2[FXC][2], d2[FXC][2], u2[FXC][2], gate[FXC], x[FXC], dry[FXC], lys[FXC], thr[FXC], vrb[FXC], lp;
        uint32_t s, j;
        m = n - o < FXC ? n - o : FXC;
        for (i = 0; i < m; i++) {
            x[i] = thru ? thru[o + i] : 0.0f;
            dry[i] = lys[i] = 0.0f;
            for (s = 1; s <= BRK_BUSES; s++)
                bus[s][i][0] = bus[s][i][1] = 0.0f;
            bus[0][i][0] = bus[0][i][1] = x[i];
        }
        for (s = 0; s < BRK_SRC; s++) {  /* ROUTE: each source's share onto its bus, the rest around */
            const float *sp = q->sp[s];
            svf_t *sf = q->sf[s];
            float sw = q->sw[s], sn = q->sn[s], (*bt)[2] = bus[q->sb[s]], (*bs)[2] = bus[q->st[s]];
            if (!sp)
                continue;
            for (i = 0; i < m; i++) {
                float v = sp[o + i], w;
                if (s >= 2u)             /* (LOOPS + SHOTS: a pad's LAYER) */
                    lys[i] += v;
                if (sf) {                /* the DJ filter, on the sources that take it */
                    float h = svf_run(sf, &q->djc, v, &lp);
                    v = q->dj_hp ? h : lp;
                }
                w = v * sw;
                x[i] += w;               /* (all that goes in: the dry sound the chain's wet is set against) */
                dry[i] += v - w;
                bt[i][0] += w;
                bt[i][1] += w;
                w = v * sn;              /* (its SEND to a second bus) */
                bs[i][0] += w;
                bs[i][1] += w;
            }
        }
        for (i = 0; i < m; i++) {        /* the throws: ECHO, and the black keys' DELAY (from the samples before) */
            float ec = echo ? echo[o + i] : 0.0f, vb = verb ? verb[o + i] : 0.0f;
            if (q->djb) {                /* (the break's throws with it) */
                float h = svf_run(&master->dj_echo, &q->djc, ec, &lp);
                ec = q->dj_hp ? h : lp;
                h = svf_run(&master->dj_reverb, &q->djc, vb, &lp);
                vb = q->dj_hp ? h : lp;
            }
            thr[i] = ec + dub->vsend[i];
            dub->vsend[i] = 0.0f;
            vrb[i] = vb;
        }
        for (j = 0; j < q->nseq; j++) {  /* the buses, each with its slots; MASTER; then the pads' voices on the whole mix */
            uint32_t v, pad, fade;
            k = q->seq[j];
            if (k == FXO_POST) {
                for (i = 0; i < m; i++) {
                    float xl = w2[i][0], xr = w2[i][1];
                    if (q->wet < 0.999f) {  /* the MIXER's FX: the chain against the dry sound */
                        xl = x[i] + (xl - x[i]) * q->wet;
                        xr = x[i] + (xr - x[i]) * q->wet;
                    }
                    xl += dry[i];        /* ROUTE: each source's share around the chain */
                    xr += dry[i];
                    if (post) {          /* the drums around the chain join here, clean */
                        xl += post[o + i];
                        xr += post[o + i];
                    }
                    if (dub->lines) {    /* the DUB pad's own line after the chain: its send, the throws without a chain
                                          * DUB */
                        dub_t *d = &dub->lines[BRK_DUB_PAD];
                        float el, er, gate = dub->pad_gate += ((q->dub_on ? 1.0f : 0.0f) - dub->pad_gate) * 0.002f, send;
                        if (gate < 1e-6f)
                            gate = dub->pad_gate = 0.0f;
                        send = x[i] * gate + (q->dub_chain ? 0.0f : thr[i]);
                        if (send != 0.0f || d->s.quiet < d->n) {   /* (nothing in, its whole line silent: idle) */
                            brk_fx_delay_run(&d->c, &d->s, d->buf, d->n, send, &el, &er);
                            xl += el * d->s.mix_s;
                            xr += er * d->s.mix_s;
                        }
                    }
                    w2[i][0] = xl;
                    w2[i][1] = xr;
                }
                continue;
            }
            if (k == FXO_MUTE) {
                for (i = 0; i < m; i++)
                    w2[i][0] = w2[i][1] = 0.0f;
                continue;
            }
            if (k >= FXO_END) {          /* a bus done: its effects against what went in, its level, on into the next */
                float bw, bl, (*bi)[2], (*bt)[2];
                k -= FXO_END;
                bw = q->bw[k];
                bl = q->bl[k];
                bi = bus[k];
                bt = bus[q->into[k]];
                for (i = 0; i < m; i++)
                    for (s = 0; s < 2u; s++)
                        bt[i][s] += (bi[i][s] + (w2[i][s] - bi[i][s]) * bw) * bl;
                continue;
            }
            if (k >= FXO_BUS) {
                for (i = 0; i < m; i++) {
                    w2[i][0] = bus[k - FXO_BUS][i][0];
                    w2[i][1] = bus[k - FXO_BUS][i][1];
                }
                continue;
            }
            v = k - BRK_FX_SLOTS;        /* (a pad's voice) */
            pad = k >= BRK_FX_SLOTS;
            fade = (q->fade_in | q->fade_out) >> k & 1u;
            if (pad || q->apart[k] || fade)      /* (what went in, kept beside) */
                for (i = 0; i < m; i++) {
                    float g = 1.0f, xl = d2[i][0] = w2[i][0], xr = d2[i][1] = w2[i][1], ly;
                    if (!pad)
                        continue;
                    /* a pad: its gate eased (~5 ms); REVERB and DELAY gate what goes in */
                    gate[i] = pool->pad_gate[v] += (q->pad_on[v] - pool->pad_gate[v]) * 0.005f;
                    if (q->pad_send[v]) {
                        g = gate[i];
                        gate[i] = 1.0f;
                    }
                    ly = q->lay ? q->lay[o + i] : lys[i];
                    if (q->pad_to[v] == 1u)      /* its TARGET (LY-035): the layer alone, or all but the layer; what it adds
                                          * (or takes) joins the whole mix below */
                        xl = xr = ly;
                    else if (q->pad_to[v] == 2u) {
                        xl -= ly;
                        xr -= ly;
                    }
                    w2[i][0] = u2[i][0] = xl * g;
                    w2[i][1] = u2[i][1] = xr * g;
                }
            if (pad && pool->config[k].type == FXT_DELAY) {   /* a black key's DELAY: what it lets in, thrown into the DUB */
                for (i = 0; i < m; i++) {
                    dub->vsend[i] += 0.5f * (w2[i][0] + w2[i][1]) * pool->config[k].mix * q->pads;
                    w2[i][0] = d2[i][0];
                    w2[i][1] = d2[i][1];
                }
                continue;
            }
            peaks(&pool->mod[k], &pool->mod[k].pk_in, w2, m);
            slot_run(q->runtime, k, w2, m, o, thr, vrb);
            if (fade) {                  /* (the overload guard: over this block, against what went in) */
                float (*dr)[2] = pad ? u2 : d2, g = (float)o / (float)n;
                for (i = 0; i < m; i++) {
                    float a = q->fade_out >> k & 1u ? 1.0f - g : g;
                    for (s = 0; s < 2u; s++)
                        w2[i][s] = dr[i][s] + (w2[i][s] - dr[i][s]) * a;
                    g += 1.0f / (float)n;
                }
            }
            if (pad)                     /* the dry sound and what the pad adds (its wet, followed for its tail) */
                for (i = 0; i < m; i++) {
                    float g = gate[i], wl = (w2[i][0] - u2[i][0]) * g * q->pads, wr = (w2[i][1] - u2[i][1]) * g * q->pads;
                    float a = brk_absf(wl) + brk_absf(wr);
                    if (a > pool->pad_peak[v])
                        pool->pad_peak[v] = a;
                    w2[i][0] = d2[i][0] + wl;
                    w2[i][1] = d2[i][1] + wr;
                }
            else if (q->apart[k])        /* the slot's own sound apart from what went in: on down the bus, or to another */
                for (i = 0; i < m; i++)
                    for (s = 0; s < 2u; s++) {
                        w2[i][s] -= d2[i][s] * q->kd[k];
                        if (q->to[k]) {
                            bus[q->to[k] - 1u][i][s] += w2[i][s];
                            w2[i][s] = q->nodry[k] ? 0.0f : d2[i][s];
                        }
                    }
            peaks(&pool->mod[k], &pool->mod[k].pk_out, w2, m);
        }
        for (i = 0; i < m; i++) {        /* the limiter: a fast attack, a slow release, then a soft clip for what gets past */
            float xl = w2[i][0] * q->out, xr = w2[i][1] * q->out, pk = peak2(xl, xr), g = master->limiter_gain;   /* (ROUTE's OUT: a trim into it) */
            float want = pk * g > 0.95f ? 0.95f / pk : 1.0f;
            master->limiter_gain = g += (want - g) * (want < g ? 0.5f : 0.0002f);
            /* q->sp's samples up to o + m are already consumed: the left output may alias the break input. */
            l[o + i] = knee(xl * g);
            r[o + i] = knee(xr * g);
        }
    }
}
