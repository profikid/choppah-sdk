/* SPDX-License-Identifier: MPL-2.0 */
/* Stateless FX preset and configuration defaults. */
#include "choppah/engine/brk_fx.h"
#include "choppah/engine/brk_math.h"

BRK_COLD void brk_fxx_defaults(brk_fxx_t *x, int type)
{
    /* each effect's MORE page as it always sounded (see brk_fx.h), then the MOD page: 1 bar, none, sine, K1 */
    static const float D[BRK_NFXT][4] = {
        {0.0f, 0.0f, 0.0f, 0.0f},        /* EMPTY */
        {0.0f, 0.0f, 0.0f, 0.0f},        /* FILTER: no drive, 12 dB, no spread */
        {1.0f, 0.0f, 0.0f, 0.0f},        /* CRUNCH: no tone filter, no dither */
        {0.0f, 0.0f, 0.0f, 0.0f},        /* DRIVE: soft, no bias, no low cut */
        {3.0f / 7.0f, 0.0f, 0.0f, 0.0f}, /* PUNCH: 4:1, no make-up, no side-chain filter */
        {0.0f, 0.5f, 0.0f, 0.0f},        /* FLANGER: 0.2 ms, 90 degrees, free */
        {0.0f, 0.0f, 0.0f, 0.0f},        /* RING MOD: sine, ring */
        {0.0f, 0.0f, 0.0f, 0.0f},        /* TREMOLO: sine, sharp */
        {1.0f, 0.0f, 1.0f, 1.0f},        /* REVERB: wide, no low cut, the full wobble, full diffusion */
        {1.0f, 0.0f, 0.0f, 0.0f},        /* DELAY: full ping-pong, no low cut, no ducking */
        {0.47712f, 0.42413f, 2.0f / 3.0f, 0.5f},   /* EQ: 120 Hz, Q 0.9, 8 kHz, 0 dB */
        {0.0f, 0.0f, 0.0f, 0.0f},        /* RESERVED: TAPE was removed; retain its ID only */
        {0.0f, 0.0f, 0.0f, 0.0f},        /* MB COMP (its detail is brk_mbc_t) */
        {0.0f, 1.0f, 0.0f, 0.0f},        /* CLIP: no bias, 0 dB out */
        {0.2822f, 0.6f, 0.0f, 1.0f / 3.0f},   /* BAND GATE: 0.5 ms in, 120 ms out, LEVEL, the BAND alone */
        {0.6f, 0.5f, 1.0f, 0.0f},        /* SHAPER: hears from 100 Hz up, 0 dB out, soft clip on */
    };
    uint32_t t = (uint32_t)type < BRK_NFXT ? (uint32_t)type : 0u, i;
    for (i = 0; i < 4u; i++)
        x->x[i] = D[t][i];
    x->x[FXX_RATE] = 2.0f / (float)(BRK_MOD_DIVS - 1u);
    x->x[FXX_DEPTH] = 0.5f;
    x->x[FXX_SHAPE] = 0.0f;
    x->x[FXX_TARGET] = 0.0f;
    x->type = (uint8_t)t;
    x->rsv[0] = x->rsv[1] = x->rsv[2] = 0u;
}
BRK_COLD void brk_fx_slot_defaults(brk_fxslot_t *s, int type)
{
    /* each effect's starting point: p[0..2], mix */
    static const float D[BRK_NFXT][4] = {
        {0.0f, 0.0f, 0.0f, 1.0f},        /* EMPTY */
        {0.55f, 0.3f, 0.0f, 1.0f},       /* FILTER: low-pass 1 kHz, a little resonance */
        {0.57f, 0.4f, 0.2f, 1.0f},       /* CRUNCH: 8 bits, 11 kHz */
        {0.35f, 0.6f, 0.7f, 1.0f},       /* DRIVE */
        {0.5f, 0.3f, 0.3f, 1.0f},        /* PUNCH */
        {0.4f, 0.6f, 0.75f, 0.5f},       /* FLANGER: 0.25 Hz, feedback +0.45 */
        {0.35f, 0.0f, 0.0f, 0.5f},       /* RING MOD: 100 Hz */
        {0.6f, 0.7f, 0.0f, 1.0f},        /* TREMOLO: 1/16 */
        {0.6f, 0.4f, 0.25f, 0.3f},       /* REVERB: a medium plate, 15 ms ahead */
        {2.0f / 7.0f, 0.88f, 0.78f, 0.85f}, /* DUB: 3/16, confident feedback, tone and return */
        {0.5f, 0.5f, 0.5f, 0.5f},        /* EQ: flat, the mid at 1 kHz */
        {0.0f, 0.0f, 0.0f, 0.0f},       /* RESERVED: TAPE was removed; retain its ID only */
        {0.5f, 0.35f, 0.45f, 1.0f},      /* MULTIBAND: the low held down, the rest lighter */
        {0.4f, 0.5f, 0.06f, 1.0f},       /* CLIP: +10 dB in, a middling knee, -0.7 dB */
        {1.0f / 3.0f, 0.2508f, 2.0f / 3.0f, 1.0f},   /* BAND GATE: -40 dB, keyed at 180 Hz, -40 dB closed */
        {0.7f, 0.35f, 0.53f, 1.0f},      /* SHAPER: a break tightened: +40 % front, -30 % tail, 12 ms */
    };
    uint32_t t = (uint32_t)type < BRK_NFXT ? (uint32_t)type : 0u;
    s->type = (uint8_t)t;
    s->on = 0u;
    s->rsv[0] = s->rsv[1] = 0u;
    s->p[0] = D[t][0];
    s->p[1] = D[t][1];
    s->p[2] = D[t][2];
    s->mix = D[t][3];
}
void brk_fx_defaults(brk_fx_t *p)
{
    uint32_t i;
    for (i = 0; i < BRK_FX_SAVED; i++)
        brk_fx_slot_defaults(&p->slot[i], FXT_EMPTY);
    p->wet = 1.0f;
    p->dj = 0.0f;
    p->flt_target = -0.92f;
    p->flt_res = 0.35f;
    p->flt_speed = 0.5f;
    p->dub_div = 1u;                     /* 3/16: the dub classic */
    p->rsv[0] = p->rsv[1] = p->rsv[2] = 0u;
    p->dub_fb = 0.88f;                    /* a confident, long dub tail straight out of the box */
    p->dub_tone = 0.78f;                  /* keep the first repeats present before they darken */
    p->dub_mix = 0.85f;                   /* the throw should be unmistakable */
}
BRK_COLD void brk_mbc_defaults(brk_mbc_t *m)
{
    /* what MB COMP always was: -30 dB and 8:1 at full amount, the low slow (10 ms in, 150 out), the mid 5 / 100, the
     * high fast (2 / 60), split at 200 Hz and 2.5 kHz, a hard knee, nothing added after */
    static const float ATT[3] = {0.6667f, 0.5661f, 0.4337f}, REL[3] = {0.5878f, 0.5f, 0.3890f};
    uint32_t b;
    for (b = 0; b < MB_BANDS; b++) {
        m->thr[b] = 0.375f;
        m->ratio[b] = 9.0f / (float)(BRK_MB_RATIOS - 1u);
        m->att[b] = ATT[b];
        m->rel[b] = REL[b];
        m->gain[b] = 0.5f;
    }
    m->xlo = 0.5372f;
    m->xhi = 0.3686f;
    m->knee = 0.0f;
    m->out = 0.5f;
    m->solo = 0u;
    m->rsv[0] = m->rsv[1] = m->rsv[2] = 0u;
}
