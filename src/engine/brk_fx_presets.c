/* SPDX-License-Identifier: MPL-2.0 */
/* Built-in DUB preset data and decoding. */
#include "choppah/engine/brk_fx.h"

/* DUB: two live instances, the chain's (its first DELAY slot) and the DUB pad's, each with its own parameters, history
 * and filters. The app's delay pool holds both: their state at its head, then a fixed half each (a time longer than its
 * half is capped: brk_fx_dub_capped_ms). DRIVE colours the loop without raising its small-signal gain. The throws (ROUTE's ECHO, the black keys'
 * DELAY) go into the chain's DUB when it plays, else into the pad's. */
const char *const BRK_DUB_DIV_NAME[BRK_DUB_DIVS] = {"1/8", "3/16", "1/4", "3/8"};
const char *const BRK_DUB_PRESET_NAME[BRK_DUB_PRESETS] = {
    "CLASSIC DUB", "TAPE ECHO", "SPRINGY", "AMEN THROW", "JUNGLE SPACE", "SUBTLE SLAP", "TRIPLE DROP",
    "DOTTED CHAOS", "GHOST TRAIL", "FEEDBACK RIDE", "FROZEN CLOUD", "BROKEN MACHINE"};
typedef struct { uint8_t division, filter_mode, freeze, safe, value[12]; } dub_preset_t;
#define DUB_Q(v) ((uint8_t)((v) * 255.0f + 0.5f))
#define DUB_P(div, fb, tone, mix, drive, width, input, output, rate, depth, pan, cutoff, duck, mode, freeze, safe) \
    {div, mode, freeze, safe, {DUB_Q(fb), DUB_Q(tone), DUB_Q(mix), DUB_Q(drive), DUB_Q(width), DUB_Q(input), \
                               DUB_Q(output), DUB_Q(rate), DUB_Q(depth), DUB_Q(pan), DUB_Q(cutoff), DUB_Q(duck)}}
static const dub_preset_t DUB_PRESET[BRK_DUB_PRESETS] = {
    DUB_P(2, 0.88f, 0.78f, 0.85f, 0.25f, 1.0f, 0.50f, 0.50f, 0.18f, 0.05f, 0.60f, 0.52f, 0.00f, 1, 0, 1),
    DUB_P(2, 0.76f, 0.40f, 0.82f, 0.72f, 0.86f, 0.50f, 0.50f, 0.26f, 0.16f, 0.68f, 0.38f, 0.05f, 1, 0, 1),
    DUB_P(1, 0.58f, 0.86f, 0.78f, 0.22f, 0.68f, 0.50f, 0.50f, 0.32f, 0.11f, 0.52f, 0.72f, 0.00f, 0, 0, 1),
    DUB_P(3, 0.84f, 0.74f, 0.87f, 0.32f, 1.00f, 0.50f, 0.50f, 0.12f, 0.04f, 0.62f, 0.50f, 0.10f, 1, 0, 1),
    DUB_P(4, 0.80f, 0.50f, 0.88f, 0.38f, 1.00f, 0.50f, 0.52f, 0.22f, 0.12f, 0.70f, 0.42f, 0.12f, 1, 0, 1),
    DUB_P(1, 0.30f, 0.82f, 0.38f, 0.12f, 0.58f, 0.42f, 0.48f, 0.08f, 0.00f, 0.50f, 0.68f, 0.18f, 1, 0, 1),
    DUB_P(6, 0.68f, 0.72f, 0.78f, 0.28f, 1.00f, 0.50f, 0.50f, 0.14f, 0.04f, 0.75f, 0.52f, 0.00f, 1, 0, 1),
    DUB_P(4, 0.90f, 0.66f, 0.84f, 0.58f, 0.92f, 0.50f, 0.50f, 0.62f, 0.34f, 0.92f, 0.48f, 0.08f, 1, 0, 1),
    DUB_P(3, 0.57f, 0.28f, 0.42f, 0.10f, 0.82f, 0.50f, 0.42f, 0.13f, 0.02f, 0.56f, 0.30f, 0.20f, 1, 0, 1),
    DUB_P(4, 0.94f, 0.76f, 0.88f, 0.35f, 1.00f, 0.50f, 0.50f, 0.20f, 0.08f, 0.78f, 0.55f, 0.04f, 1, 0, 1),
    DUB_P(4, 0.84f, 0.62f, 0.74f, 0.32f, 1.00f, 0.50f, 0.50f, 0.08f, 0.02f, 0.50f, 0.46f, 0.00f, 1, 0, 1),
    DUB_P(2, 0.82f, 0.68f, 0.82f, 0.82f, 0.90f, 0.54f, 0.50f, 0.48f, 0.62f, 0.88f, 0.50f, 0.02f, 1, 0, 1),
};
#undef DUB_P
#undef DUB_Q
typedef char dub_preset_fit[(sizeof(dub_preset_t) == 16u) ? 1 : -1];

void brk_fx_dub_preset(uint32_t id, brk_dub_params_t *out)
{
    if (out) {
        const dub_preset_t *p = &DUB_PRESET[id < BRK_DUB_PRESETS ? id : 0u];
        float *v = &out->feedback;
        uint32_t i;
        out->division = p->division;
        out->filter_mode = p->filter_mode;
        out->freeze = p->freeze;
        out->safe = p->safe;
        for (i = 0; i < 12u; i++)
            v[i] = (float)p->value[i] * (1.0f / 255.0f);
    }
}
