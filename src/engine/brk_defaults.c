/* SPDX-License-Identifier: MPL-2.0 */
/* Stateless playback configuration defaults and glitch-pattern decoding. */
#include "choppah/engine/brk.h"
#include "choppah/engine/brk_math.h"

static uint32_t glt_hash(uint32_t x)
{
    x ^= x >> 16;
    x *= 0x7FEB352Du;
    x ^= x >> 15;
    x *= 0x846CA68Bu;
    return x ^ (x >> 16);
}
BRK_COLD uint32_t brk_glitch_parts(uint32_t w)
{
    return 16u >> ((w & 255u) % BRK_GLT_GRIDS); /* one default_context.scheduler.bar; bit 8 is MODE, not the legacy length */
}
BRK_COLD uint32_t brk_glitch_kind(uint32_t w, uint32_t part)
{
    uint32_t amt = (w >> 16) & 255u, h = glt_hash(((w >> 24) & 255u) * 0x9E3779B1u + part * 0x85EBCA77u + 0x2545F491u);
    if (h % 100u >= amt)
        return GK_CLEAN;
    return 1u + (h >> 8) % (BRK_GK - 1u);
}

BRK_COLD void brk_padset_defaults(brk_padset_t *p)
{
    p->roll_div[0] = 1u;                 /* the three roll pads: 1/8, 1/16, 1/32 */
    p->roll_div[1] = 2u;
    p->roll_div[2] = 3u;
    p->dbl_mode = DBL_CHOP;
    p->gate_div = 1u;
    p->roll_level = 100u;
    p->dbl_rate = 0u;                    /* 2X */
    p->stop_mode = STOP_TAPE;
    p->roll_decay = 0.0f;
    p->roll_pitch = 0.0f;
    p->rev_speed = 1.0f;
    p->dbl_pitch = 0.0f;
    p->half_speed = 0.5f;
    p->stop_beats = 1.0f;
    p->spin_steps = 1.0f;
    p->gate_len = 0.5f;
    p->rnd_amount = 1.0f;
    p->rnd_pitch = 0.0f;
    {
        uint32_t i;
        for (i = 0; i < 3u; i++) {
            p->roll[i].level = 100u;
            p->roll[i].rsv[0] = p->roll[i].rsv[1] = p->roll[i].rsv[2] = 0u;
            p->roll[i].decay = 0.0f;
            p->roll[i].pitch = 0.0f;
        }
    }
}
BRK_COLD void brk_slicefx_defaults(brk_slicefx_t *f)
{
    f->type = SLX_OFF;
    f->amount = 50u;
    f->tone = 30u;
    f->level = 100u;
}
BRK_COLD void brk_keyset_defaults(brk_keyset_t *k)
{
    k->len = 3u;                         /* one slice */
    k->pitch = 0;
    k->start = 0u;
    k->mode = KEY_LOOP;
}
