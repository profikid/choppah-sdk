/* SPDX-License-Identifier: MPL-2.0 */
/* Says everything chpk_read() finds in a file, a fact a line. tools/make_test_packs.mjs says the same of the same files
 * from the JavaScript module the hub and the pack builder use; the two must be equal. */
#include "dump.h"
#include <stdlib.h>
#include <string.h>

static uint32_t crc(const void *data, uint32_t n)
{
    const uint8_t *p = (const uint8_t *)data;
    uint32_t c = 0xFFFFFFFFu, k;
    while (n--)
        for (c ^= *p++, k = 0; k < 8u; k++)
            c = c & 1u ? 0xEDB88320u ^ c >> 1 : c >> 1;
    return ~c;
}
static uint32_t sound(const uint8_t *adpcm, uint32_t n)
{
    int16_t *pcm = (int16_t *)malloc(n * sizeof *pcm);
    uint8_t *le = (uint8_t *)malloc(n * 2u);
    uint32_t i, c;
    chpk_decode(adpcm, pcm, n);
    for (i = 0; i < n; i++) {
        le[2u * i] = (uint8_t)pcm[i];
        le[2u * i + 1u] = (uint8_t)((uint16_t)pcm[i] >> 8);
    }
    c = crc(le, 2u * n);
    free(pcm);
    free(le);
    return c;
}
static void view(FILE *f, const char *name, chpk_view_t v)
{
    if (v.data)
        fprintf(f, "%s %u %08x\n", name, (unsigned)v.len, (unsigned)crc(v.data, v.len));
}

void chpk_dump(FILE *f, const void *data, uint32_t len)
{
    chpk_t *p = (chpk_t *)malloc(sizeof *p);
    chpk_err_t e = chpk_read(p, data, len);
    uint32_t i, k;
    if (e != CHPK_OK) {
        fprintf(f, "refused: %s", chpk_why(e));
        fprintf(f, p->at ? " (%u)\n" : "\n", (unsigned)p->at);
        free(p);
        return;
    }
    fprintf(f, "id ");
    for (i = 0; i < 16u; i++)
        fprintf(f, "%02x", p->id[i]);
    fprintf(f, "\nname [%s]\nauthor [%s] [%s]\ntime %u %u\n", p->name, p->author, p->author_full, (unsigned)p->created, (unsigned)p->updated);
    for (i = 0; i < p->nthemes; i++) {
        fprintf(f, "theme %u [%s]", (unsigned)i + 1u, p->themes[i].name);
        for (k = 0; k < CHPK_COLOURS; k++)
            fprintf(f, " %06x", (unsigned)p->themes[i].rgb[k]);
        fprintf(f, "\n");
    }
    for (i = 0; i < p->nbreaks; i++) {
        const chpk_break_t *b = &p->breaks[i];
        fprintf(f, "break %u [%s] bpm %u rate %u len %u bars %u sound %08x\n  slices", (unsigned)i + 1u, b->name, (unsigned)b->bpm_x100,
                (unsigned)b->rate, (unsigned)b->len, b->bars, (unsigned)sound(b->adpcm, b->len));
        for (k = 0; k <= b->nslices; k++)
            fprintf(f, " %u", (unsigned)b->slice[k]);
        fprintf(f, "\n  loop %u from %u pitch %d gain %d bpm %u swing %u roles ", b->loop_steps, b->loop_start, b->pitch, b->gain_db,
                (unsigned)b->bpm_set_x100, b->swing);
        for (k = 0; k < BRK_MAX_SLICES; k++)
            fprintf(f, "%c", b->roles[k] == 0xFFu ? '.' : "0123456789abcdef"[b->roles[k] & 15u]);
        fprintf(f, "\n");
    }
    for (i = 0; i < p->nloops; i++) {
        const chpk_loop_t *l = &p->loops[i];
        fprintf(f, "loop %u [%s] bpm %u rate %u len %u bars %u sound %08x level %u filter %d quant %u window %u %u auto %u group %u\n",
                (unsigned)i + 1u, l->name, (unsigned)l->bpm_x100, (unsigned)l->rate, (unsigned)l->len, l->bars,
                (unsigned)sound(l->adpcm, l->len), l->level, l->filter, l->quant, l->wstart, l->wbars, l->autoplay, l->group);
    }
    for (i = 0; i < p->nshots; i++) {
        const chpk_shot_t *s = &p->shots[i];
        fprintf(f, "shot %u [%s] bpm %u rate %u len %u sound %08x level %u mode %u choke %u quant %u pitch %d decay %u cut %u "
                "notes %u %u env %u %u %u %u\n", (unsigned)i + 1u, s->name, (unsigned)s->bpm_x100, (unsigned)s->rate, (unsigned)s->len,
                (unsigned)sound(s->adpcm, s->len), s->level, s->mode, s->choke, s->quant, s->pitch, s->decay, s->cut, s->chromatic,
                s->root, s->attack, s->env_decay, s->sustain, s->release);
    }
    view(f, "pads", p->pads);
    view(f, "keys", p->keys);
    view(f, "fx", p->fx);
    view(f, "slicefx", p->slices);
    view(f, "patterns", p->patterns);
    view(f, "midi", p->midi);
    view(f, "picture", p->picture);
    if (p->nunknown) {
        fprintf(f, "unknown %u:", (unsigned)p->nunknown);
        for (i = 0; i < p->nunknown && i < CHPK_UNKNOWN; i++)
            fprintf(f, " %s", p->unknown[i]);
        fprintf(f, "\n");
    }
    free(p);
}
