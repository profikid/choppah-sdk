/* SPDX-License-Identifier: MPL-2.0 */
/* CHOPPAH: the split's sample work (PRD S-035..S-040), done once when a split loads, in the break's own buffer and
 * nothing besides (a few words of stack): break A repitched to the bar the two share, B's bar slice by slice, the
 * BEAT and ROLES layouts, B's level and the seams. Platform-free: app.c's split_load drives it, the engine tests
 * check it (tests/engine/test_engine.c test_split_layouts). */
#ifndef BRK_SPLIT_H
#define BRK_SPLIT_H
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif
#include "choppah/engine/brk.h"

#define BRK_SP_FADE 48u                  /* a seam: ~1 ms faded out before each place A and B meet */
#define BRK_SP_AUTO (-128)               /* brk_sp_level: B matched to A's level */

/* n samples to m in place, 4-point Hermite as the voices read: shorter forwards, longer backwards (the samples read
 * are kept aside: none is read after it is written) */
void brk_sp_resample(int16_t *p, uint32_t n, uint32_t m);
/* n samples faded to silence (out) or in from it */
void brk_sp_fade(int16_t *p, uint32_t n, int out);
/* B's bar slice by slice into out: slice j read from src[j] of raw at inc samples a sample into its place from
 * dst[j]; cut short with a fade where the place ends first, faded to silence where the slice does. n slices;
 * src[n] the bar's samples, dst[n] its place's */
void brk_sp_chop(int16_t *out, const int16_t *raw, const uint32_t *src, const uint32_t *dst, uint32_t n, float inc);
/* B's level, samples [L, 2L): db (-12..6), or BRK_SP_AUTO: the mean level of A's [0, L) */
void brk_sp_level(int16_t *pcm, uint32_t L, int32_t db);
/* BEAT: the bar (L samples, two of them in pcm) in g parts, the odd ones swapped between the bars (bar 1 A B A B,
 * bar 2 B A B A); d's markers go with their audio, each part starting on one, the seams faded. Returns the slices in
 * bar 1 (d->split) */
uint32_t brk_sp_beats(int16_t *pcm, brk_break_t *d, uint32_t L, uint32_t g);
/* ROLES: d's slices below na are A's bar, the rest B's; for each role in mask (1 << ROLE_*), the k-th of it in A
 * swaps with the k-th in B (each keeping the shorter's length, the longer's rest faded out), the ones left over take
 * a swapped one of their bar round-robin. roles: d's Slice Map (roles_hear) */
void brk_sp_roles(int16_t *pcm, const brk_break_t *d, uint32_t na, uint32_t mask, const uint8_t *roles);
#ifdef __cplusplus
}
#endif

#endif
