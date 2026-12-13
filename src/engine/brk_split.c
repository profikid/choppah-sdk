/* SPDX-License-Identifier: MPL-2.0 */
/* CHOPPAH: the split's sample work (brk_split.h). Load-time only: built for size. */
#include "choppah/engine/brk_split.h"
#include "choppah/engine/brk_math.h"

static int16_t sat16(int32_t y) { return (int16_t)(y > 32767 ? 32767 : y < -32768 ? -32768 : y); }

/* 4-point Hermite on c = x[i-1], x[i], x[i+1], x[i+2] at t (0..1) */
static int16_t herm4(const int32_t *c, float t)
{
    float xm = (float)c[0], x0 = (float)c[1], x1 = (float)c[2], x2 = (float)c[3];
    float c1 = 0.5f * (x1 - xm), c2 = xm - 2.5f * x0 + 2.0f * x1 - 0.5f * x2, c3 = 0.5f * (x2 - xm) + 1.5f * (x0 - x1);
    return sat16((int32_t)(((c3 * t + c2) * t + c1) * t + x0));
}

BRK_COLD void brk_sp_resample(int16_t *p, uint32_t n, uint32_t m)
{
    float r;
    int32_t c[4];
    uint32_t j, o;
    if (m == n || n < 4u || m < 4u)
        return;
    r = (float)n / (float)m;
    if (m < n) {                         /* the reads ahead of the writes */
        j = 0u;
        c[0] = p[0], c[1] = p[0], c[2] = p[1], c[3] = p[2];
        for (o = 0; o < m; o++) {
            float pos = (float)o * r;
            uint32_t i = (uint32_t)pos;
            if (i > n - 1u)
                i = n - 1u;
            while (j < i) {
                j++;
                c[0] = c[1], c[1] = c[2], c[2] = c[3], c[3] = p[j + 2u < n ? j + 2u : n - 1u];
            }
            p[o] = herm4(c, pos - (float)i);
        }
        return;
    }
    o = m - 1u;                          /* longer: from the end, the reads behind the writes */
    j = (uint32_t)((float)o * r);
    if (j > n - 1u)
        j = n - 1u;
    c[0] = p[j ? j - 1u : 0u], c[1] = p[j], c[2] = p[j + 1u < n ? j + 1u : n - 1u];
    c[3] = p[j + 2u < n ? j + 2u : n - 1u];
    for (;; o--) {
        float pos = (float)o * r;
        uint32_t i = (uint32_t)pos;
        if (i > n - 1u)
            i = n - 1u;
        while (j > i) {
            j--;
            c[3] = c[2], c[2] = c[1], c[1] = c[0], c[0] = p[j ? j - 1u : 0u];
        }
        p[o] = herm4(c, pos - (float)i);
        if (!o)
            break;
    }
}

BRK_COLD void brk_sp_fade(int16_t *p, uint32_t n, int out)
{
    uint32_t k;
    for (k = 0; k < n; k++) {
        float g = (float)(out ? n - k : k) / (float)n;
        p[k] = (int16_t)((float)p[k] * g);
    }
}

static void fade_tail(int16_t *p, uint32_t n)   /* the last BRK_SP_FADE (or fewer) of n to silence */
{
    uint32_t f = n < BRK_SP_FADE ? n : BRK_SP_FADE;
    brk_sp_fade(p + n - f, f, 1);
}

BRK_COLD void brk_sp_chop(int16_t *out, const int16_t *raw, const uint32_t *src, const uint32_t *dst, uint32_t n,
                          float inc)
{
    uint32_t j, o;
    for (j = 0; j < n; j++) {
        uint32_t room = dst[j + 1u] - dst[j], have = src[j + 1u] - src[j], got;
        int16_t *w = out + dst[j];
        float pos = (float)src[j];
        got = have > 2u ? (uint32_t)((float)(have - 2u) / inc) : 0u;
        if (got > room)
            got = room;
        for (o = 0; o < got; o++, pos += inc) {
            uint32_t i = (uint32_t)pos;
            int32_t c[4];
            if (i + 1u >= src[n])
                i = src[n] - 2u;
            c[0] = raw[i ? i - 1u : 0u], c[1] = raw[i], c[2] = raw[i + 1u];
            c[3] = raw[i + 2u < src[n] ? i + 2u : i + 1u];
            w[o] = herm4(c, pos - (float)i);
        }
        fade_tail(w, got);
        for (o = got; o < room; o++)
            w[o] = 0;
    }
}

BRK_COLD void brk_sp_level(int16_t *pcm, uint32_t L, int32_t db)
{
    float g;
    uint32_t o;
    if (!db)
        return;
    if (db == BRK_SP_AUTO) {
        float a = 0.0f, b = 0.0f;
        for (o = 0; o < L; o++) {
            a += (float)(pcm[o] < 0 ? -pcm[o] : pcm[o]);
            b += (float)(pcm[L + o] < 0 ? -pcm[L + o] : pcm[L + o]);
        }
        g = b > 1.0f ? a / b : 1.0f;
        g = g < 0.25f ? 0.25f : g > 4.0f ? 4.0f : g;
    } else
        g = brk_exp2f_c((float)db * 0.16609640f);
    for (o = 0; o < L; o++)
        pcm[L + o] = sat16((int32_t)((float)pcm[L + o] * g));
}

static void swap16(int16_t *a, int16_t *b, uint32_t n)
{
    uint32_t k;
    for (k = 0; k < n; k++) {
        int16_t t = a[k];
        a[k] = b[k];
        b[k] = t;
    }
}

BRK_COLD uint32_t brk_sp_beats(int16_t *pcm, brk_break_t *d, uint32_t L, uint32_t g)
{
    uint32_t q, k, n = 0u, ns = d->nslices, mk[BRK_MAX_SLICES + 16u];
    if (g < 2u || g > 8u || L < 4u * g * BRK_SP_FADE)
        return d->split;
    for (q = 1; q < g; q += 2u) {
        uint32_t lo = L * q / g, hi = L * (q + 1u) / g;
        swap16(pcm + lo, pcm + L + lo, hi - lo);
    }
    for (k = 0; k < ns && k < BRK_MAX_SLICES; k++) {   /* every marker to where its audio went */
        uint32_t x = d->slice[k], in = x >= L, at = in ? x - L : x;
        if ((at * g / L) & 1u)
            x = in ? at : L + at;
        mk[n++] = x;
    }
    for (q = 0; q < 2u * g; q++) {       /* every part starts on a marker */
        uint32_t lo = L * (q % g) / g + (q >= g ? L : 0u), near = L / g / 4u, best = 0xFFFFFFFFu, bi = 0u;
        for (k = 0; k < n; k++)
            if (mk[k] >= lo && mk[k] - lo <= near && mk[k] - lo < best)
                best = mk[k] - lo, bi = k;
        if (best != 0xFFFFFFFFu)
            mk[bi] = lo;
        else if (n < BRK_MAX_SLICES + 16u)
            mk[n++] = lo;
    }
    for (k = 1; k < n; k++) {            /* in order (a few dozen: insertion) */
        uint32_t v = mk[k], j = k;
        while (j && mk[j - 1u] > v) {
            mk[j] = mk[j - 1u];
            j--;
        }
        mk[j] = v;
    }
    for (q = k = 0; k < n && q < BRK_MAX_SLICES; k++)
        if (!q || mk[k] > d->slice[q - 1u])
            d->slice[q++] = mk[k];
    d->nslices = q;
    d->slice[q] = 2u * L;
    for (q = 1; q <= 2u * g; q++) {      /* the seams: each part's end (the last's, round to the first) */
        uint32_t at = q == 2u * g ? 2u * L : L * (q % g) / g + (q >= g ? L : 0u);
        brk_sp_fade(pcm + at - BRK_SP_FADE, BRK_SP_FADE, 1);
    }
    for (k = 0; k < d->nslices && d->slice[k] < L; k++)
        ;
    return k;
}

/* region [xl, xh) takes the start of [yl, yh); its rest fades to silence */
static void take(int16_t *pcm, uint32_t xl, uint32_t xh, uint32_t yl, uint32_t yh)
{
    uint32_t m = xh - xl < yh - yl ? xh - xl : yh - yl, k;
    for (k = 0; k < m; k++)
        pcm[xl + k] = pcm[yl + k];
    fade_tail(pcm + xl, m);
    for (k = xl + m; k < xh; k++)
        pcm[k] = 0;
}

BRK_COLD void brk_sp_roles(int16_t *pcm, const brk_break_t *d, uint32_t na, uint32_t mask, const uint8_t *roles)
{
    uint32_t r, done = 0u;
    for (r = 0; r < N_ROLES; r++) {
        uint8_t ia[16], ib[16];
        uint32_t nA = 0u, nB = 0u, k, m;
        if (!(mask >> r & 1u))
            continue;
        for (k = 0; k < d->nslices && k < BRK_MAX_SLICES; k++)
            if (roles[k] >> r & 1u && !(done >> k & 1u)) {
                if (k < na && nA < 16u)
                    ia[nA++] = (uint8_t)k;
                else if (k >= na && nB < 16u)
                    ib[nB++] = (uint8_t)k;
            }
        if (!nA || !nB)
            continue;                    /* (one has none of the role: both keep theirs) */
        for (k = 0; k < nA && k < nB; k++) {
            uint32_t al = d->slice[ia[k]], ah = d->slice[ia[k] + 1u], bl = d->slice[ib[k]], bh = d->slice[ib[k] + 1u];
            m = ah - al < bh - bl ? ah - al : bh - bl;
            swap16(pcm + al, pcm + bl, m);
            if (ah - al > m)
                take(pcm, al, ah, al, al + m);
            if (bh - bl > m)
                take(pcm, bl, bh, bl, bl + m);
        }
        for (k = nB; k < nA; k++)        /* A's left over: one of bar 1's swapped */
            take(pcm, d->slice[ia[k]], d->slice[ia[k] + 1u], d->slice[ia[k % nB]], d->slice[ia[k % nB] + 1u]);
        for (k = nA; k < nB; k++)
            take(pcm, d->slice[ib[k]], d->slice[ib[k] + 1u], d->slice[ib[k % nA]], d->slice[ib[k % nA] + 1u]);
        for (k = 0; k < nA; k++)
            done |= 1u << ia[k];
        for (k = 0; k < nB; k++)
            done |= 1u << ib[k];
    }
}
