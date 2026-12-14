/* SPDX-License-Identifier: MPL-2.0 */
/* DUB delay DSP and block-rate configuration. */
#define BRK_ENGINE 1
#include "choppah/engine/brk.h"
#include "choppah/engine/brk_math.h"
#include "internal/brk_fx_internal.h"

#define c_exp2 brk_exp2f_c
#define c_tan_pi brk_tan_pi_c
#if defined(__PI32V2__)
#define BRK_AUDIO_RAM __attribute__((noinline, section(".app_ram")))
#else
#define BRK_AUDIO_RAM __attribute__((noinline))
#endif
#if defined(__clang__)
#define BRK_SIZE_OPT __attribute__((minsize))
#define BRK_COLD __attribute__((noinline, minsize))
#else
#define BRK_SIZE_OPT
#define BRK_COLD __attribute__((noinline, cold))
#endif

static const float DLY_STEPS[BRK_DLY_DIVS] = {1.0f, 2.0f, 3.0f, 4.0f, 6.0f, 8.0f, 4.0f / 3.0f, 8.0f / 3.0f};

BRK_INL float dl_read(const int16_t *buf, uint32_t n, const dl_state_t *s, uint32_t ch, float d)
{
    float r = (float)s->w - d, t;
    uint32_t i;
    if (d + 1.0f > (float)s->fill)       /* (not written since the line was placed: silence) */
        return 0.0f;
    if (r < 0.0f)
        r += (float)n;
    i = (uint32_t)r;
    t = r - (float)i;
    return ((float)buf[2u * (i % n) + ch] * (1.0f - t) + (float)buf[2u * ((i + 1u) % n) + ch] * t) * (1.0f / 32000.0f);
}

/* the loop's saturation: soft(x * drive) * makeup blended in by w (a quarter of DRIVE at most) over the clean x: its
 * small-signal gain 1, never above |x|, a loud repeat losing a few dB at most; frozen (f 1) the loop passes untouched */
BRK_INL float dl_sat(float x, float drive, float makeup, float w, float f)
{
    float y = x + (soft(x * drive) * makeup - x) * w;
    return brk_clampf(y + (x - y) * f, -1.0f, 1.0f);
}

BRK_INL void dl_tick(const dl_c_t *c, dl_state_t *s, int16_t *buf, uint32_t n, float x, float *yl, float *yr)
{
    float ol, or_, mid, side, fb, pan, drive, makeup, input, rl, rr, fr, lp;
    if (!buf || n < 64u) {
        *yl = *yr = 0.0f;
        return;
    }
    s->time_s += (c->time - s->time_s) * 0.0005f;
    s->fb_s += (c->fb - s->fb_s) * 0.0015f;
    s->tone_s += (c->tone - s->tone_s) * 0.0015f;
    s->drive_s += (c->drive - s->drive_s) * 0.0015f;
    s->width_s += (c->width - s->width_s) * 0.0015f;
    s->freeze_s += ((float)c->freeze - s->freeze_s) * 0.0015f;
    ol = dl_read(buf, n, s, 0u, brk_clampf(s->time_s + brk_sin_turns(s->phase) * c->time * c->mod_depth * 0.08f,
                                          DL_MIN_FRAMES, (float)(n - 4u)));
    or_ = dl_read(buf, n, s, 1u, brk_clampf(s->time_s + brk_sin_turns(s->phase) * c->time * c->mod_depth * 0.08f,
                                          DL_MIN_FRAMES, (float)(n - 4u)));
    s->phase += c->mod_rate / 22050.0f;
    if (s->phase >= 1.0f)
        s->phase -= (float)(int32_t)s->phase;
    mid = 0.5f * (ol + or_);
    side = 0.5f * (ol - or_) * s->width_s;
    ol = rl = mid + side;
    or_ = rr = mid - side;
    s->lp_l += (ol - s->lp_l) * s->tone_s;
    s->lp_r += (or_ - s->lp_r) * s->tone_s;
    ol = s->lp_l + (rl - s->lp_l) * s->freeze_s;   /* (frozen: the loop as it was caught, its colour no longer taking
                                                     * from it) */
    or_ = s->lp_r + (rr - s->lp_r) * s->freeze_s;
    fr = or_;                            /* the filter in the feedback (right into left): each round darker or thinner */
    if (c->filter_mode) {
        float hp = svf_run(&s->filter, &c->filter, or_, &lp);
        fr = c->filter_mode == 1u ? lp : hp;
        fr += (or_ - fr) * s->freeze_s;
    } else
        s->filter = (svf_t){0};
    fb = s->fb_s + (0.9992f - s->fb_s) * s->freeze_s;
    if (c->safe && s->freeze_s < 0.5f && fb > 0.95f)
        fb = 0.95f;
    pan = (2.0f * c->feedback_pan - 1.0f) * 0.45f + brk_sin_turns(s->phase) * c->mod_depth * 0.25f;
    drive = 1.0f + 6.0f * s->drive_s;
    makeup = 1.0f / drive;
    input = x * (1.0f - s->freeze_s);
    buf[2u * s->w] = (int16_t)(dl_sat(input + dl_sat(fr * fb * (1.0f - pan), drive, makeup, 0.25f * s->drive_s,
                                             s->freeze_s), 1.0f, 1.0f, 1.0f, s->freeze_s) * 32000.0f);
    buf[2u * s->w + 1u] = (int16_t)(dl_sat(dl_sat(ol * fb * (1.0f + pan), drive, makeup, 0.25f * s->drive_s, s->freeze_s),
                                           1.0f, 1.0f, 1.0f, s->freeze_s) * 32000.0f);
    if (buf[2u * s->w] | buf[2u * s->w + 1u])
        s->quiet = 0u;
    else if (s->quiet < n)
        s->quiet++;
    s->w = (s->w + 1u) % n;
    if (s->fill < n)
        s->fill++;
    if (brk_absf(ol) > s->meter)
        s->meter = brk_absf(ol);
    if (brk_absf(or_) > s->meter)
        s->meter = brk_absf(or_);
    *yl = ol;
    *yr = or_;
}

BRK_AUDIO_RAM BRK_SIZE_OPT void brk_fx_delay_run(const dl_c_t *c, dl_state_t *s, int16_t *buf, uint32_t n, float x, float *yl,
                                                 float *yr)
{
    float in, out_l, out_r, duck = 1.0f;
    s->mix_s += (c->mix - s->mix_s) * 0.002f;
    s->input_s += (c->input - s->input_s) * 0.002f;
    s->output_s += (c->output - s->output_s) * 0.002f;
    in = x * s->input_s;
    if (c->duck > 0.0f) {
        float a = brk_absf(x);
        s->duck += (a - s->duck) * (a > s->duck ? 0.01f : 0.0003f);
        duck = 1.0f - c->duck * brk_clampf(s->duck * 4.0f, 0.0f, 1.0f);
    }
    if (s->odd) {
        s->yo_l = s->y_l;
        s->yo_r = s->y_r;
        dl_tick(c, s, buf, n, 0.5f * (in + s->in_prev), &s->y_l, &s->y_r);
        out_l = 0.5f * (s->yo_l + s->y_l);
        out_r = 0.5f * (s->yo_r + s->y_r);
    } else {
        out_l = s->y_l;
        out_r = s->y_r;
    }
    s->in_prev = in;
    s->odd ^= 1u;
    *yl = out_l * s->output_s * duck;
    *yr = out_r * s->output_s * duck;
}

BRK_COLD static float dub_want(const brk_dub_params_t *p, float bpm)   /* the time asked for, frames at 22.05 kHz */
{
    if (p->division >= BRK_DLY_DIVS)
        return p->division < BRK_DUB_DIV_CHOICES ? (float)BRK_DUB_MS[p->division - BRK_DLY_DIVS] * 2.205f :
               22050.0f * 60.0f / (bpm * 4.0f);
    return DLY_STEPS[p->division] * 22050.0f * 60.0f / (bpm * 4.0f);
}
BRK_COLD void brk_fx_delay_settings(dl_c_t *c, const brk_dub_params_t *p, uint32_t n, float bpm)
{
    float want = dub_want(p, bpm), tone = brk_clampf(p->tone, 0.0f, 1.0f);
    float cutoff = 40.0f * c_exp2(brk_clampf(p->cutoff, 0.0f, 1.0f) * 7.6439f);
    c->time = brk_clampf(want, DL_MIN_FRAMES, n > 36u ? (float)(n - 4u) : 32.0f);
    c->capped = (uint8_t)(want > c->time + 1.0f);
    c->fb = brk_clampf(p->feedback, 0.0f, 0.98f);
    c->tone = 0.08f + 0.9f * tone * tone;
    c->mix = brk_clampf(p->mix, 0.0f, 1.0f);
    c->input = 2.0f * brk_clampf(p->input, 0.0f, 1.0f);
    c->output = 2.0f * brk_clampf(p->output, 0.0f, 1.0f);
    c->drive = brk_clampf(p->drive, 0.0f, 1.0f);
    c->width = brk_clampf(p->width, 0.0f, 1.0f);
    {
        float g = c_tan_pi(brk_clampf(cutoff, 40.0f, 10000.0f) / 22050.0f);
        c->filter.k = 2.0f - 2.0f * DL_FILTER_RESONANCE;
        c->filter.a1 = 1.0f / (1.0f + g * (g + c->filter.k));
        c->filter.a2 = g * c->filter.a1;
        c->filter.a3 = g * c->filter.a2;
    }
    c->mod_rate = 0.05f * c_exp2(brk_clampf(p->mod_rate, 0.0f, 1.0f) * 7.3219f);
    c->mod_depth = brk_clampf(p->mod_depth, 0.0f, 1.0f);
    c->feedback_pan = brk_clampf(p->feedback_pan, 0.0f, 1.0f);
    c->duck = brk_clampf(p->duck, 0.0f, 1.0f);
    c->filter_mode = p->filter_mode <= 2u ? p->filter_mode : 0u;
    c->freeze = p->freeze ? 1u : 0u;
    c->safe = p->safe ? 1u : 0u;
}
