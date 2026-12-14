/* SPDX-License-Identifier: MPL-2.0 */
#include "choppah/engine/brk.h"
#include "choppah/engine/brk_math.h"
#include "internal/brk_fx_internal.h"

#if defined(__PI32V2__)
#define BRK_AUDIO_RAM __attribute__((noinline, section(".app_ram")))
#else
#define BRK_AUDIO_RAM __attribute__((noinline))
#endif

/* Flanger delay read: d samples back from w, linearly interpolated. */
BRK_INL float fl_read(const float *buf, uint32_t w, float d)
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

/* Three-band EQ state-variable filter output mix. */
BRK_INL float eq_run(svf_t *s, const svf_c *c, const float *m, float x)
{
    float v3 = x - s->ic2, v1 = c->a1 * s->ic1 + c->a2 * v3, v2 = s->ic2 + c->a2 * s->ic1 + c->a3 * v3;
    s->ic1 = 2.0f * v1 - s->ic1;
    s->ic2 = 2.0f * v2 - s->ic2;
    return m[0] * x + m[1] * v1 + m[2] * v2;
}

/* Called from the sample renderer for each active slot; keep the complete kernel in audio RAM. */
BRK_AUDIO_RAM void brk_fx_slot_run(fx_runtime_context_t *runtime, fx_block_state_t *block, uint32_t k, float *xl, float *xr)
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
            svf_t *fs = j ? s->eq[0] : s->f;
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
        s->hph += c->b;
        if (s->hph >= 1.0f) {
            float dz = c->q[1] > 0.0f ? c->q[1] * (brk_randf(&s->rng) - 0.5f) : 0.0f;   /* (the dither, in steps) */
            s->hph -= 1.0f;
            s->hold[0] = (float)(int32_t)(soft(yl * c->g) * c->a + dz) / c->a;
            s->hold[1] = (float)(int32_t)(soft(yr * c->g) * c->a + dz) / c->a;
        }
        yl = s->hold[0];
        yr = s->hold[1];
        if (c->q[0] < 1.0f) {            /* the tone: the steps' edges rounded */
            s->lp[0] += (yl - s->lp[0]) * c->q[0];
            s->lp[1] += (yr - s->lp[1]) * c->q[0];
            yl = s->lp[0];
            yr = s->lp[1];
        }
        break;
    case FXT_DRIVE:                      /* (the low cut,) gain into its curve, a tone filter, the level */
        if (c->q[1] > 0.0f) {
            s->hp[0] += (yl - s->hp[0]) * c->q[1];
            s->hp[1] += (yr - s->hp[1]) * c->q[1];
            yl -= s->hp[0];
            yr -= s->hp[1];
        }
        s->lp[0] += (brk_drive_curve(c->qi, yl * c->g, c->q[0]) - s->lp[0]) * c->b;
        s->lp[1] += (brk_drive_curve(c->qi, yr * c->g, c->q[0]) - s->lp[1]) * c->b;
        yl = s->lp[0] * c->a;
        yr = s->lp[1] * c->a;
        break;
    case FXT_PUNCH: {                    /* a peak compressor (its ratio above the threshold), made up to full scale;
                                          * the level it follows through the side-chain's high-pass */
        float pk, want, dl_ = yl, dr = yr;
        if (c->q[2] > 0.0f) {
            s->hp[0] += (0.5f * (yl + yr) - s->hp[0]) * c->q[2];
            dl_ = dr = 0.5f * (yl + yr) - s->hp[0];
        }
        pk = brk_absf(dl_) > brk_absf(dr) ? brk_absf(dl_) : brk_absf(dr);
        s->env += (pk - s->env) * (pk > s->env ? c->b : c->g);
        want = s->env > c->a ? (c->a + (s->env - c->a) * c->q[0]) / s->env : 1.0f;
        s->gr += (want - s->gr) * 0.02f;
        yl *= s->gr * c->q[1];
        yr *= s->gr * c->q[1];
        break;
    }
    case FXT_FLANGER: {                  /* 9 samples + the depth's sweep, the right a quarter turn behind */
        float dl = c->q[0] + c->b * (0.5f + 0.5f * brk_sin_turns(s->ph));
        float dr = c->q[0] + c->b * (0.5f + 0.5f * brk_sin_turns(s->ph + c->q[1]));
        float rl = fl_read(s->fl[0], s->w, dl), rr = fl_read(s->fl[1], s->w, dr);
        s->fl[0][s->w] = yl + rl * c->g;
        s->fl[1][s->w] = yr + rr * c->g;
        s->w = (s->w + 1u) % FL_LEN;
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
            yl = eq_run(&s->eq[i][0], &c->e[i], c->m[i], yl);
            yr = eq_run(&s->eq[i][1], &c->e[i], c->m[i], yr);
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
        svf_run(&s->f[0], &c->c, yl, &lpl);
        svf_run(&s->f[1], &c->c, yr, &lpr);
        bl[0] = lpl;
        br[0] = lpr;
        bl[2] = svf_run(&s->eq[0][0], &c->e[0], yl, &hp);
        br[2] = svf_run(&s->eq[0][1], &c->e[0], yr, &hp);
        bl[1] = yl - bl[0] - bl[2];
        br[1] = yr - br[0] - br[2];
        yl = yr = 0.0f;
        for (b = 0; b < 3u; b++) {
            float pk = brk_absf(bl[b]) > brk_absf(br[b]) ? brk_absf(bl[b]) : brk_absf(br[b]);
            s->mb_env[b] += (pk - s->mb_env[b]) * (pk > s->mb_env[b] ? c->mb_att[b] : c->mb_rel[b]);
            if (!(s->mb_n & 3u)) {       /* the gain: the reduction over the threshold through the knee, in octaves */
                float over = s->mb_env[b] > 1e-6f ? brk_log2f(s->mb_env[b]) - c->m[b][0] : -20.0f;
                float red = c->m[b][1] > 0.0f ? brk_mb_reduce(over, c->m[b][1], c->mb_w) : 0.0f;
                s->mb_g[b] = red > 0.0f ? brk_exp2f(-red) : 1.0f;
            }
            if (c->mb_solo && c->mb_solo != b + 1u)
                continue;                /* (soloed: that band alone) */
            yl += bl[b] * s->mb_g[b] * c->m[b][2];
            yr += br[b] * s->mb_g[b] * c->m[b][2];
        }
        s->mb_n++;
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
        s->lp[0] += (gl - s->lp[0]) * c->q[0];
        s->lp[1] += (gr - s->lp[1]) * c->q[0];
        yl *= s->lp[0];
        yr *= s->lp[1];
        s->ph += c->a;
        if (s->ph >= 1.0f)
            s->ph -= 1.0f;
        break;
    }
    case FXT_BGATE: {                    /* split at the key band (hp + band + lp = the sound, Simper's SVF), the band
                                          * heard; the gate opens and closes on it (or on the hits), smoothly, and
                                          * closes what it gates down to its floor */
        float ll, lr, hl = svf_run(&s->f[0], &c->c, yl, &ll), hr = svf_run(&s->f[1], &c->c, yr, &lr);
        float bl = yl - hl - ll, br = yr - hr - lr, want, g;
        uint32_t trig = c->qi & 3u;
        if (trig < BG_STEP) {            /* LEVEL, DUCK: the band's peak followed (~15 ms back); open over the
                                          * threshold, held 10 ms past it, shut once it is 3 dB under */
            float pk = brk_absf(bl) > brk_absf(br) ? brk_absf(bl) : brk_absf(br);
            s->env += (pk - s->env) * (pk > s->env ? 0.5f : 0.0015f);
            if (s->env > c->a)
                s->w = 441u;
            else if (s->w && s->env < c->g)
                s->w--;
            want = s->w ? 1.0f : 0.0f;
            if (trig == BG_DUCK)
                want = 1.0f - want;
        } else {                         /* STEP, SLICE: each hit opens it for 5 ms, then it lets go */
            while (s->mb_n < c->ntg && c->tg[s->mb_n] <= block->sample_index) {
                s->mb_n++;
                s->w = 221u;
            }
            want = s->w ? 1.0f : 0.0f;
            if (s->w)
                s->w--;
        }
        s->gr += (want - s->gr) * (want > s->gr ? c->q[0] : c->q[1]);
        if (s->gr < 1e-5f)               /* (shut: no denormals creeping into the sum, they are slow) */
            s->gr = 0.0f;
        if (s->env < 1e-6f)
            s->env = 0.0f;
        g = c->b + (1.0f - c->b) * s->gr * s->gr;   /* (the square: it eases into the floor, no click at the end) */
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
