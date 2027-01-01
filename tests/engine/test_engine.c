/* SPDX-License-Identifier: MPL-2.0 */
/* CHOPPAH engine tests: the break engine, the effects and the ADPCM decoder on a computer, with plain gcc.
 * Writes WAV files of a few renders to OUTDIR to listen to.   tests/engine/run.sh */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "choppah/engine/adpcm.h"
#include "choppah/engine/brk.h"
#include "choppah/engine/brk_fx.h"
#include "choppah/engine/brk_context.h"
#include "brk_synth.h"
#include "choppah/engine/brk_math.h"
#include "choppah/engine/brk_split.h"
#define brk_randf_test(s) (brk_randf(s) * 2.0f - 1.0f)

static brk_engine_context_t *test_engine;
static brk_fx_context_t *test_fx_context;

#define brk_init() brk_engine_context_reset(test_engine)
#define brk_set_break(...) brk_set_break_ctx(test_engine, __VA_ARGS__)
#define brk_tempo(...) brk_tempo_ctx(test_engine, __VA_ARGS__)
#define brk_pitch(...) brk_pitch_ctx(test_engine, __VA_ARGS__)
#define brk_swing(...) brk_swing_ctx(test_engine, __VA_ARGS__)
#define brk_snap(...) brk_snap_ctx(test_engine, __VA_ARGS__)
#define brk_seed(...) brk_seed_ctx(test_engine, __VA_ARGS__)
#define brk_pad(...) brk_pad_ctx(test_engine, __VA_ARGS__)
#define brk_render(out, n) brk_engine_context_render(test_engine, (out), (n))
#define brk_status(...) brk_status_ctx(test_engine, __VA_ARGS__)
#define brk_play(...) brk_play_ctx(test_engine, __VA_ARGS__)
#define brk_key(...) brk_key_ctx(test_engine, __VA_ARGS__)
#define brk_key_vel(...) brk_key_vel_ctx(test_engine, __VA_ARGS__)
#define brk_step_len_samples() brk_step_len_samples_ctx(test_engine)
#define brk_gen(...) brk_gen_ctx(test_engine, __VA_ARGS__)
#define brk_cyclic(...) brk_cyclic_ctx(test_engine, __VA_ARGS__)
#define brk_cyclic_auto(...) brk_cyclic_auto_ctx(test_engine)
#define brk_half_mode(...) brk_half_mode_ctx(test_engine, __VA_ARGS__)
#define brk_padset(...) brk_padset_ctx(test_engine, __VA_ARGS__)
#define brk_jog(...) brk_jog_ctx(test_engine, __VA_ARGS__)
#define brk_glitch(...) brk_glitch_ctx(test_engine, __VA_ARGS__)
#define brk_fx_init() brk_fx_init_ctx(test_fx_context)
#define brk_fx_set(...) brk_fx_set_ctx(test_fx_context, __VA_ARGS__)
#define brk_fx_process(...) brk_fx_process_ctx(test_fx_context, __VA_ARGS__)
#define brk_random(...) brk_random_ctx(test_engine, __VA_ARGS__)
#define brk_fx_delay_buffer(...) brk_fx_delay_buffer_ctx(test_fx_context, __VA_ARGS__)
#define brk_fx_set_dub(...) brk_fx_set_dub_ctx(test_fx_context, __VA_ARGS__)
#define brk_fx_tempo(...) brk_fx_tempo_ctx(test_fx_context, __VA_ARGS__)
#define brk_fx_dub_available(...) brk_fx_dub_available_ctx(test_fx_context, __VA_ARGS__)
#define brk_fx_dub_level(...) brk_fx_dub_level_ctx(test_fx_context, __VA_ARGS__)
#define brk_fx_dub_capped_ms(...) brk_fx_dub_capped_ms_ctx(test_fx_context, __VA_ARGS__)
#define brk_fx_set_fxx(...) brk_fx_set_fxx_ctx(test_fx_context, __VA_ARGS__)
#define brk_fx_set_pad(...) brk_fx_set_pad_ctx(test_fx_context, __VA_ARGS__)
#define brk_half(...) brk_half_ctx(test_engine, __VA_ARGS__)
#define brk_phrase(...) brk_phrase_ctx(test_engine, __VA_ARGS__)
#define brk_keyset(...) brk_keyset_ctx(test_engine, __VA_ARGS__)
#define brk_clock_ticks(...) brk_clock_ticks_ctx(test_engine, __VA_ARGS__)
#define brk_sync(...) brk_sync_ctx(test_engine, __VA_ARGS__)
#define brk_pitch_mode(...) brk_pitch_mode_ctx(test_engine, __VA_ARGS__)
#define brk_stretch(...) brk_stretch_ctx(test_engine, __VA_ARGS__)
#define brk_stretch_release(...) brk_stretch_release_ctx(test_engine, __VA_ARGS__)
#define brk_stretch_layer_buffer(...) brk_stretch_layer_buffer_ctx(test_engine, __VA_ARGS__)
#define brk_stretch_time(...) brk_stretch_time_ctx(test_engine, __VA_ARGS__)
#define brk_gate(...) brk_gate_ctx(test_engine, __VA_ARGS__)
#define brk_mute(...) brk_mute_ctx(test_engine, __VA_ARGS__)
#define brk_swap_break(...) brk_swap_break_ctx(test_engine, __VA_ARGS__)
#define brk_get_break() brk_get_break_ctx(test_engine)
#define brk_slicefx(...) brk_slicefx_ctx(test_engine, __VA_ARGS__)
#define brk_sends(...) brk_sends_ctx(test_engine, __VA_ARGS__)
#define brk_fx_mb_meter(...) brk_fx_mb_meter_ctx(test_fx_context, __VA_ARGS__)
#define brk_fx_set_mbc(...) brk_fx_set_mbc_ctx(test_fx_context, __VA_ARGS__)
#define brk_fx_watch(...) brk_fx_watch_ctx(test_fx_context, __VA_ARGS__)
#define brk_fx_meter(...) brk_fx_meter_ctx(test_fx_context, __VA_ARGS__)
#define brk_fx_overload() brk_fx_overload_ctx(test_fx_context)
#define brk_reset() brk_reset_ctx(test_engine)
#define brk_ly_clear() brk_ly_clear_ctx(test_engine)
#define brk_fx_shed() brk_fx_shed_ctx(test_fx_context)
#define brk_roles(...) brk_roles_ctx(test_engine, __VA_ARGS__)
#define brk_drum_lanes(...) brk_drum_lanes_ctx(test_engine, __VA_ARGS__)
#define brk_role_hit(...) brk_role_hit_ctx(test_engine, __VA_ARGS__)
#define brk_fx_pad_buffer(...) brk_fx_pad_buffer_ctx(test_fx_context, __VA_ARGS__)
#define brk_fx_pad_busy() brk_fx_pad_busy_ctx(test_fx_context)
#define brk_fx_layer(...) brk_fx_layer_ctx(test_fx_context, __VA_ARGS__)
#define brk_overlay_out(...) brk_overlay_out_ctx(test_engine, __VA_ARGS__)
#define brk_overlay_on(...) brk_overlay_on_ctx(test_engine, __VA_ARGS__)
#define brk_ly_voices(...) brk_ly_voices_ctx(test_engine, __VA_ARGS__)
#define brk_ly_loop(...) brk_ly_loop_ctx(test_engine, __VA_ARGS__)
#define brk_ly_loop_cfg(...) brk_ly_loop_cfg_ctx(test_engine, __VA_ARGS__)
#define brk_ly_want(...) brk_ly_want_ctx(test_engine, __VA_ARGS__)
#define brk_ly_status(...) brk_ly_status_ctx(test_engine, __VA_ARGS__)
#define brk_ly_restart(...) brk_ly_restart_ctx(test_engine, __VA_ARGS__)
#define brk_ly_shot(...) brk_ly_shot_ctx(test_engine, __VA_ARGS__)
#define brk_ly_shot_cfg(...) brk_ly_shot_cfg_ctx(test_engine, __VA_ARGS__)
#define brk_ly_hit(...) brk_ly_hit_ctx(test_engine, __VA_ARGS__)
#define brk_ly_shot_instrument(...) brk_ly_shot_instrument_ctx(test_engine, __VA_ARGS__)
#define brk_ly_note(...) brk_ly_note_ctx(test_engine, __VA_ARGS__)
#define brk_step_get(...) brk_step_get_ctx(test_engine, __VA_ARGS__)
#define brk_step_set(...) brk_step_set_ctx(test_engine, __VA_ARGS__)
#define brk_cut_swap(...) brk_cut_swap_ctx(test_engine, __VA_ARGS__)
#define brk_cut_busy() brk_cut_busy_ctx(test_engine)
#define brk_overlay(...) brk_overlay_ctx(test_engine, __VA_ARGS__)
#define brk_fx_set_ext(...) brk_fx_set_ext_ctx(test_fx_context, __VA_ARGS__)
#define brk_fx_hits(...) brk_fx_hits_ctx(test_fx_context, __VA_ARGS__)
#define brk_fx_route(...) brk_fx_route_ctx(test_fx_context, __VA_ARGS__)
#define brk_fx_buses(...) brk_fx_buses_ctx(test_fx_context, __VA_ARGS__)
#define brk_fx_sources(...) brk_fx_sources_ctx(test_fx_context, __VA_ARGS__)
#define brk_change_lead(...) brk_change_lead_ctx(test_engine, __VA_ARGS__)
#define brk_guard(...) brk_guard_ctx(test_engine, __VA_ARGS__)
#define brk_window(...) brk_window_ctx(test_engine, __VA_ARGS__)
#define brk_rebase(...) brk_rebase_ctx(test_engine, __VA_ARGS__)

#define RATE 22050u
#define BPM 136.9f
#define BLOCK 256u

/* the state of FX slots 5 and 6 and the pads' voices: the app gives it from the pool (brk_fx_pad_buffer) */
static uint32_t fx_mem[BRK_FX_POOL_ST * BRK_PAD_ST_BYTES / 4u];
static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); \
    printf(__VA_ARGS__); printf("\n"); } } while (0)

static int16_t pcm[200000];
static brk_break_t brk;
static const char *outdir = ".";

static void fresh(uint32_t bars)
{
    brk_init();
    brk_synth_break(pcm, RATE, BPM, bars, &brk);
    brk.split = 0u;
    brk_set_break(&brk);
    brk_tempo(BPM);
    brk_pitch(0.0f);
    brk_swing(0.5f);
    brk_snap(1.0f);                      /* (keys at the next step: a slice is a step on these 1-bar breaks) */
    brk_seed(1u);
    {
        uint32_t p;
        for (p = 0; p < BRK_NPADS; p++)
            brk_pad((int)p, 0);
    }
}

/* renders n frames in blocks; slices[]: the slice sounding at the start of each step seen (may be 0) */
static float render(float *out, uint32_t n, int32_t *steps_seen, int32_t *slices, uint32_t max)
{
    uint32_t i = 0, k = 0;
    int32_t last_step = -2;
    float peak = 0.0f;
    while (i < n) {
        uint32_t m = n - i < BLOCK ? n - i : BLOCK, j;
        brk_status_t st;
        brk_render(out + i, m);
        brk_status(&st);
        if (slices && st.step != last_step && k < max) {
            slices[k++] = st.slice;
            last_step = st.step;
        }
        for (j = 0; j < m; j++)
            if (fabsf(out[i + j]) > peak)
                peak = fabsf(out[i + j]);
        i += m;
    }
    if (steps_seen)
        *steps_seen = (int32_t)k;
    return peak;
}

static void wav(const char *name, const float *l, const float *r, uint32_t n)
{
    char path[512];
    FILE *f;
    uint32_t i, bytes = n * 4u, v;
    snprintf(path, sizeof path, "%s/%s", outdir, name);
    if (!(f = fopen(path, "wb")))
        return;
    fwrite("RIFF", 1, 4, f);
    v = 36u + bytes; fwrite(&v, 4, 1, f);
    fwrite("WAVEfmt ", 1, 8, f);
    v = 16u; fwrite(&v, 4, 1, f);
    { uint16_t a = 1, c = 2; fwrite(&a, 2, 1, f); fwrite(&c, 2, 1, f); }
    v = BRK_SR; fwrite(&v, 4, 1, f);
    v = BRK_SR * 4u; fwrite(&v, 4, 1, f);
    { uint16_t a = 4, b = 16; fwrite(&a, 2, 1, f); fwrite(&b, 2, 1, f); }
    fwrite("data", 1, 4, f);
    fwrite(&bytes, 4, 1, f);
    for (i = 0; i < n; i++) {
        int16_t s[2] = {(int16_t)(l[i] * 32000.0f), (int16_t)((r ? r[i] : l[i]) * 32000.0f)};
        fwrite(s, 2, 2, f);
    }
    fclose(f);
}

static float buf[BRK_SR * 30u], bl[BRK_SR * 30u], br[BRK_SR * 30u];

static void test_straight(void)
{
    int32_t seen, sl[64], i, ok = 1;
    uint32_t bar = (uint32_t)(BRK_SR * 60.0f / BPM * 4.0f);
    fresh(1);
    brk_play(1);
    render(buf, bar, &seen, sl, 64);
    /* each step is about 19 blocks long, so every step is seen and the loop plays its slices in order */
    CHECK(seen >= 16, "steps seen %d", seen);
    for (i = 0; i < 16 && i < seen; i++)
        if (sl[i] != i)
            ok = 0;
    CHECK(ok, "straight loop plays slices 0..15 in order");
    wav("straight.wav", buf, 0, bar);
}

/* slices in order are the record as it is: markers moved onto the hits (off the grid, as --transients makes them)
 * play exactly what markers on the grid play, one voice running on, no jump, no hit twice */
static float ref_buf[BRK_SR * 4u];
static void test_in_order(void)
{
    uint32_t bar = (uint32_t)(BRK_SR * 60.0f / BPM * 4.0f), i, len, sixteenth;
    float worst = 0.0f;
    int32_t seen, sl[64], ok = 1;
    fresh(1);
    brk_play(1);
    render(ref_buf, 2u * bar, 0, 0, 0);
    fresh(1);
    len = brk.len;
    sixteenth = len / 16u;
    brk.slice[3] += sixteenth * 2u / 5u;   /* a hit late */
    brk.slice[6] -= sixteenth * 3u / 5u;   /* a hit early */
    brk.slice[11] += sixteenth / 4u;
    brk_set_break(&brk);
    brk_play(1);
    render(buf, 2u * bar, &seen, sl, 64);
    for (i = 0; i < 2u * bar; i++)
        if (fabsf(buf[i] - ref_buf[i]) > worst)
            worst = fabsf(buf[i] - ref_buf[i]);
    CHECK(worst < 1e-4f, "slices in order with markers off the grid play as on it (worst %g)", (double)worst);
    for (i = 0; i < 16 && (int32_t)i < seen; i++)
        if (sl[i] != (int32_t)i)
            ok = 0;
    CHECK(ok, "the slices still count 0..15 in order");
    brk_play(0);
}

static void test_tempo_accuracy(void)
{
    /* 64 bars at 174 BPM: the 1024th step starts within 1 sample of where it should */
    uint32_t n = 0, steps = 0, target = 64u * 16u;
    double expect = (double)BRK_SR * 60.0 / (174.0 * 4.0) * target;
    int32_t last = -1;
    brk_status_t st;
    fresh(1);
    brk_tempo(174.0f);
    brk_play(1);
    while (steps < target + 1u) {        /* one frame at a time: the exact sample a step starts */
        brk_render(buf, 1);
        brk_status(&st);
        if (st.step != last) {
            last = st.step;
            if (steps == target)
                break;
            steps++;
        }
        n++;
    }
    CHECK(fabs((double)n - expect) <= 1.0, "step %u at sample %u, expected %.1f", target, n, expect);
}

static void test_free_play(void)
{
    float peak;
    fresh(1);
    brk_play(0);
    render(buf, BLOCK, 0, 0, 0);
    CHECK(render(buf, BLOCK, 0, 0, 0) == 0.0f, "stopped and untouched: silence");
    brk_key(4, 1);
    peak = render(buf, BLOCK, 0, 0, 0);
    CHECK(peak > 0.05f, "free play sounds in the first block (peak %.3f)", peak);
    CHECK(fabsf(buf[0]) < 0.05f, "and fades in (first sample %.3f)", buf[0]);
    brk_key(4, 0);
}

/* a key's velocity (docs/PRD_TAKE_EDITOR.md RE-06): its hit's level, squared; brk_key is full */
static void test_key_velocity(void)
{
    float full, soft;
    fresh(1);
    brk_play(0);
    render(buf, BLOCK, 0, 0, 0);
    brk_key(4, 1);
    render(buf, BLOCK * 4u, 0, 0, 0);
    full = render(buf, BLOCK * 8u, 0, 0, 0);
    brk_key(4, 0);
    render(buf, BLOCK * 16u, 0, 0, 0);
    brk_key_vel(4, 1, 8u);
    render(buf, BLOCK * 4u, 0, 0, 0);
    soft = render(buf, BLOCK * 8u, 0, 0, 0);
    brk_key(4, 0);
    CHECK(full > 0.05f && soft > 0.2f * full && soft < 0.3f * full, "velocity 8 of 16: a quarter (full %.3f, soft %.3f)",
          full, soft);
}

static void test_quantised_key(void)
{
    int32_t seen, sl[8];
    uint32_t half_step = brk_step_len_samples() / 2u;
    fresh(1);
    brk_play(1);
    render(buf, half_step, 0, 0, 0); /* in the middle of step 0 */
    brk_key(9, 1);
    brk_key(9, 0);                       /* a tap */
    render(buf, brk_step_len_samples() * 2u, &seen, sl, 8);
    CHECK(seen >= 2 && sl[1] == 9, "a tap plays at the next step (got %d)", seen >= 2 ? sl[1] : -9);
    CHECK(seen >= 3 && sl[2] == 2, "then the loop goes on (got %d)", seen >= 3 ? sl[2] : -9);
}

static void test_hold_loops(void)
{
    int32_t seen, sl[8], i, ok = 1;
    fresh(1);
    brk_play(1);
    brk_key(3, 1);
    render(buf, brk_step_len_samples() * 5u, &seen, sl, 8);
    for (i = 1; i < seen; i++)
        if (sl[i] != 3)
            ok = 0;
    CHECK(ok && seen >= 4, "a held key plays its slice at every step");
    brk_key(3, 0);
}

static void test_generator(void)
{
    int32_t seen, a[64], b[64], i, same = 1, differ = 0;
    brk_gen_t g = {0.0f, 0.0f, 0.0f, 0.0f, 0};
    uint32_t bars4 = brk_step_len_samples() * 64u;
    fresh(1);
    brk_gen(&g);
    brk_play(1);
    render(buf, bars4, &seen, a, 64);
    for (i = 0; i < seen; i++)
        if (a[i] != i % 16)
            same = 0;
    CHECK(same, "complexity 0 is the straight loop");
    g.complexity = 0.8f;
    g.anchor = 0.0f;
    fresh(1);
    brk_gen(&g);
    brk_seed(42u);
    brk_play(1);
    render(buf, bars4, &seen, a, 64);
    fresh(1);
    brk_gen(&g);
    brk_seed(42u);
    brk_play(1);
    render(buf, bars4, &seen, b, 64);
    for (i = 0; i < seen; i++) {
        if (a[i] != b[i])
            same = 0;
        if (a[i] != i % 16)
            differ++;
    }
    CHECK(same, "the same seed gives the same variation");
    CHECK(differ > 16, "complexity 0.8 rearranges the loop (%d of %d steps moved)", differ, seen);
    wav("generator.wav", buf, 0, bars4);
}

static void test_pads(void)
{
    int32_t seen, sl[16], i, ok = 1;
    float peak;
    /* a roll keeps the slice it caught while the sequencer counts on */
    fresh(1);
    brk_play(1);
    render(buf, brk_step_len_samples() * 3u + 10u, 0, 0, 0);
    brk_pad(PAD_ROLL16, 1);
    render(buf, brk_step_len_samples() * 6u, &seen, sl, 16);
    /* pressed during step 3, the roll is quantised: it catches step 4's slice and repeats it */
    for (i = 2; i < seen; i++)
        if (sl[i] != sl[1])
            ok = 0;
    CHECK(ok && sl[1] == 4, "ROLL catches the next step's slice and holds it (%d)", sl[1]);
    brk_pad(PAD_ROLL16, 0);
    render(buf, brk_step_len_samples() * 2u, &seen, sl, 16);
    CHECK(seen >= 2 && sl[1] == (int32_t)((3u + 6u + 1u) % 16u), "and rejoins in phase (got %d)", sl[1]);
    /* a tape stop is silent after a beat */
    fresh(1);
    brk_play(1);
    render(buf, brk_step_len_samples() * 2u, 0, 0, 0);
    brk_pad(PAD_TAPESTOP, 1);
    render(buf, brk_step_len_samples() * 4u + 64u, 0, 0, 0);
    peak = render(buf, BLOCK, 0, 0, 0);
    CHECK(peak < 0.01f, "TAPE STOP: silent after a beat (peak %.3f)", peak);
    brk_pad(PAD_TAPESTOP, 0);
    peak = render(buf, brk_step_len_samples() * 3u, 0, 0, 0);
    CHECK(peak > 0.05f, "and back on release (peak %.3f)", peak);
    /* the mangled bounce, for the ears */
    {
        uint32_t s = brk_step_len_samples(), at = 0;
        fresh(1);
        brk_play(1);
        at += 16u * s; render(buf, 16u * s, 0, 0, 0);
        brk_pad(PAD_ROLL32, 1); render(buf + at, 4u * s, 0, 0, 0); at += 4u * s; brk_pad(PAD_ROLL32, 0);
        render(buf + at, 4u * s, 0, 0, 0); at += 4u * s;
        brk_pad(PAD_REVERSE, 1); render(buf + at, 4u * s, 0, 0, 0); at += 4u * s; brk_pad(PAD_REVERSE, 0);
        render(buf + at, 4u * s, 0, 0, 0); at += 4u * s;
        brk_pad(PAD_TAPESTOP, 1); render(buf + at, 8u * s, 0, 0, 0); at += 8u * s; brk_pad(PAD_TAPESTOP, 0);
        render(buf + at, 8u * s, 0, 0, 0); at += 8u * s;
        brk_pad(PAD_HALF, 1); render(buf + at, 8u * s, 0, 0, 0); at += 8u * s; brk_pad(PAD_HALF, 0);
        brk_pad(PAD_GATE, 1); render(buf + at, 8u * s, 0, 0, 0); at += 8u * s; brk_pad(PAD_GATE, 0);
        wav("pads.wav", buf, 0, at);
    }
}

/* DOUBLE (1.10): the loop twice as fast on the grid; SPEED faster and higher. SCRATCH (TAPE STOP's MODE): the
 * record under the hand, ALGORITHM moving it, the other black keys the fader */
static int32_t slice_changes(uint32_t n, int32_t *first, int32_t *last)
{
    uint32_t i = 0;
    int32_t prev = -2, c = 0;
    brk_status_t st;
    while (i < n) {
        uint32_t m = n - i < 64u ? n - i : 64u;
        brk_render(buf, m);
        brk_status(&st);
        if (st.slice != prev) {
            if (prev != -2)
                c++;
            else if (first)
                *first = st.slice;
            prev = st.slice;
        }
        i += m;
    }
    if (last)
        *last = prev;
    return c;
}

static float stretch_advance(float ratio)
{
    brk_status_t st;
    fresh(1);
    brk_pitch_mode(1, 40.0f);
    brk_stretch(ratio);
    brk_half_mode(2);
    brk_pad(PAD_HALF, 1);
    brk_key(0, 1);                     /* stopped: the key starts at once */
    render(buf, 4096u, 0, 0, 0);       /* stay inside the first slice while the smoothed ratio settles */
    brk_status(&st);
    return st.pos;
}

static void test_stretch_range(void)
{
    float at_2 = stretch_advance(2.0f);
    float at_2_1 = stretch_advance(2.1f);
    float at_32 = stretch_advance(32.0f);
    CHECK(at_2 > 100.0f && fabsf(at_2_1 - at_2) > 5.0f,
          "fractional stretch ratios are distinct (2X %.1f, 2.1X %.1f)", (double)at_2, (double)at_2_1);
    CHECK(at_2 > 100.0f && at_32 > 0.0f && at_32 < at_2 * 0.15f,
          "pitch-preserving stretch reaches 32X (2X advanced %.1f samples, 32X %.1f)",
          (double)at_2, (double)at_32);
    {
        float above_max = stretch_advance(64.0f);
        CHECK(fabsf(above_max - at_32) < 1.0f,
              "stretch ratios above 32X clamp to 32X (32X %.1f, 64X request %.1f)",
              (double)at_32, (double)above_max);
    }
}

static void long_key(uint32_t key)       /* key's loop the whole break: one voice, nothing starts it again meanwhile */
{
    brk_keyset_t k;
    memset(&k, 0, sizeof k);
    k.len = 7u;                          /* 16 slices */
    brk_keyset(key, &k);
}

/* How far the break's voice gets in n samples, against its own speed: 1 / the stretch heard. */
static float stretch_heard(uint32_t n)
{
    brk_status_t a, b;
    brk_status(&a);
    render(buf, n, 0, 0, 0);
    brk_status(&b);
    return (float)n * 0.5f / (b.pos - a.pos);
}

/* The ratio asked for is the one heard while HALF SPEED is held in STRETCH: DOUBLE's rate, which shares the pad, has
 * no say in it, and neither has the app sending its settings again (any knob turned). The pad let go it is off, the
 * ratio still set. */
static void test_stretch_pad_ratio(void)
{
    static const float ASK[5] = {2.0f, 5.5f, 8.0f, 16.0f, 32.0f};
    brk_padset_t ps;
    uint32_t i, sl;
    for (i = 0; i < 5u; i++) {
        float held, again, after;
        fresh(1);
        sl = brk_step_len_samples();
        brk_padset_defaults(&ps);
        ps.dbl_rate = 1u;                /* DOUBLE at 3X */
        brk_padset(&ps);
        brk_half_mode(2);
        brk_play(1);
        render(buf, sl * 2u, 0, 0, 0);
        long_key(2u);
        brk_key(2, 1);
        render(buf, sl * 2u, 0, 0, 0);
        brk_stretch(ASK[i]);
        brk_pad(PAD_HALF, 1);
        render(buf, 4096u, 0, 0, 0);
        held = stretch_heard(8192u);
        brk_padset(&ps);
        brk_half_mode(2);
        render(buf, 2048u, 0, 0, 0);
        again = stretch_heard(8192u);
        CHECK(fabsf(held - ASK[i]) < ASK[i] * 0.03f && fabsf(again - ASK[i]) < ASK[i] * 0.03f,
              "STRETCH asked for %.1fx is heard as %.2fx, %.2fx once the settings are sent again",
              (double)ASK[i], (double)held, (double)again);
        brk_pad(PAD_HALF, 0);
        brk_key(2, 0);
        render(buf, sl * 2u, 0, 0, 0);
        after = stretch_heard(BLOCK);
        CHECK(after > 0.97f && after < 1.03f, "STRETCH at %.1fx let go: the break at its own speed (%.2fx)",
              (double)ASK[i], (double)after);
    }
}

/* Slices played on the keys, the break running, with STRETCH held and without: never a hole between them. A key waits
 * for its snap point, and what was sounding sounds until then. */
static void test_keys_no_gap(void)
{
    static const int KEYS[6] = {3, 8, 1, 12, 5, 9};
    int held;
    for (held = 0; held < 2; held++) {
        uint32_t i, k, sl, quiet = 0u, longest = 0u;
        fresh(1);
        brk_snap(2.0f);                  /* (a longer wait, as an 8th's slices have) */
        sl = brk_step_len_samples();
        for (i = 0; i < brk.len; i++)    /* a tone: any quiet is the engine's, not the break's */
            pcm[i] = (int16_t)(12000.0f * sinf(6.2831853f * (float)i * (1000.0f / 22050.0f)));
        brk_half_mode(2);
        brk_play(1);
        render(buf, sl * 4u, 0, 0, 0);
        if (held) {
            brk_stretch(16.0f);
            brk_pad(PAD_HALF, 1);
        }
        for (k = 0; k < 12u; k++) {
            if (!(k & 1u))
                render(buf, sl / 2u, 0, 0, 0);   /* (off the grid) */
            brk_key(KEYS[k / 2u], !(k & 1u));
            render(buf, sl, 0, 0, 0);
            for (i = 0; i < sl; i++) {
                quiet = fabsf(buf[i]) < 0.01f ? quiet + 1u : 0u;
                if (quiet > longest)
                    longest = quiet;
            }
        }
        CHECK(longest < (uint32_t)(0.005f * BRK_SR), "keys played%s: no hole between the slices (%.1f ms quiet)",
              held ? " with STRETCH held" : "", (double)longest * 1000.0 / BRK_SR);
        brk_pad(PAD_HALF, 0);
    }
}

/* STRETCH with a time: from the break's own speed to the ratio in that many 16ths, each doubling as long as the one
 * before; there it stays and follows the ratio turned; let go it is off, and pressed again it starts again. Nothing
 * goes quiet on the way, the loop chopped or a key held. */
static void test_stretch_time(void)
{
    brk_status_t st;
    uint32_t sl, i, k, quiet = 0u, longest = 0u;
    float half, there, heard, turned, off, again;
    fresh(1);
    sl = brk_step_len_samples();
    for (i = 0; i < brk.len; i++)
        pcm[i] = (int16_t)(12000.0f * sinf(6.2831853f * (float)i * (1000.0f / 22050.0f)));
    brk_half_mode(2);
    brk_stretch(16.0f);
    brk_stretch_time(8.0f);
    brk_play(1);
    render(buf, sl * 2u, 0, 0, 0);
    long_key(2u);
    brk_key(2, 1);
    render(buf, sl * 2u, 0, 0, 0);
    brk_pad(PAD_HALF, 1);
    render(buf, sl * 4u, 0, 0, 0);
    brk_status(&st);
    half = st.stretch;                   /* half the time: half the doublings */
    render(buf, sl * 4u + BLOCK * 2u, 0, 0, 0);
    brk_status(&st);
    there = st.stretch;
    render(buf, 2048u, 0, 0, 0);
    heard = stretch_heard(8192u);
    brk_stretch(8.0f);
    render(buf, BLOCK, 0, 0, 0);
    brk_status(&st);
    turned = st.stretch;
    brk_pad(PAD_HALF, 0);
    render(buf, BLOCK, 0, 0, 0);
    brk_status(&st);
    off = st.stretch;
    brk_pad(PAD_HALF, 1);
    render(buf, BLOCK, 0, 0, 0);
    brk_status(&st);
    again = st.stretch;
    CHECK(half > 3.7f && half < 4.3f && there == 16.0f, "STRETCH in 8 steps to 16x: %.2fx halfway, then %.2fx", (double)half,
          (double)there);
    CHECK(heard > 15.5f && heard < 16.5f && turned == 8.0f, "there: heard as %.2fx, and turned to 8x it is %.2fx", (double)heard,
          (double)turned);
    CHECK(off == 1.0f && again > 1.0f && again < 1.2f, "let go %.2fx, pressed again it starts at %.2fx", (double)off,
          (double)again);
    brk_pad(PAD_HALF, 0);
    brk_key(2, 0);
    brk_stretch(32.0f);
    for (k = 0; k < 2u; k++) {           /* the loop itself, at 1/16 and at a bar */
        brk_stretch_time(k ? 16.0f : 1.0f);
        render(buf, sl * 3u, 0, 0, 0);
        brk_pad(PAD_HALF, 1);
        for (i = 0; i < 20u; i++) {
            uint32_t j;
            render(buf, sl, 0, 0, 0);
            for (j = 0; j < sl; j++) {
                quiet = fabsf(buf[j]) < 0.01f ? quiet + 1u : 0u;
                if (quiet > longest)
                    longest = quiet;
            }
        }
        brk_pad(PAD_HALF, 0);
    }
    CHECK(longest < (uint32_t)(0.005f * BRK_SR), "on the way to 32x nothing goes quiet (%.1f ms)",
          (double)longest * 1000.0 / BRK_SR);
    brk_stretch_time(0.0f);
}

/* STRETCH let go with a release: it falls to the break's own speed, bounces twice, lower each time, and is off at the end,
 * the break and a key's loop where they would have been. Heard as shown, never quiet; pressed again on the way it goes on
 * from there; HALF pressed on the way ends it; without a release it is off at once (test_stretch_time). */
static void test_stretch_release(void)
{
    static const brk_gen_t AS_IS = {0.0f, 1.0f, 0.0f, 0.0f, 0u};
    uint32_t key;
    for (key = 0; key < 2u; key++) {
        brk_status_t st;
        uint32_t sl, i, j, quiet = 0u, longest = 0u, tops = 0u, n0, n1, end = 0u;
        float x[256], top[4] = {0.0f, 0.0f, 0.0f, 0.0f}, first, heard, shown, at, want, again, half;
        uint32_t n = 0u;
        fresh(1);
        sl = brk_step_len_samples();
        for (i = 0; i < brk.len; i++)
            pcm[i] = (int16_t)(12000.0f * sinf(6.2831853f * (float)i * (1000.0f / 22050.0f)));
        brk_gen(&AS_IS);
        brk_half_mode(2);
        brk_stretch(16.0f);
        brk_stretch_release(16.0f);
        brk_play(1);
        render(buf, sl * 2u, 0, 0, 0);
        if (key) {
            long_key(2u);
            brk_key(2, 1);
        }
        render(buf, sl * 2u, 0, 0, 0);
        brk_pad(PAD_HALF, 1);
        render(buf, sl * 5u, 0, 0, 0);
        brk_pad(PAD_HALF, 0);
        render(buf, BLOCK, 0, 0, 0);
        brk_status(&st);
        first = st.stretch;
        for (i = 0; i < 17u * sl / BLOCK; i++) {
            render(buf, BLOCK, 0, 0, 0);
            brk_status(&st);
            if (n < 256u && !(i & 7u))
                x[n++] = st.stretch;
            if (st.stretch > 1.0f)
                end = i + 1u;
            for (j = 0; j < BLOCK; j++) {
                quiet = fabsf(buf[j]) < 0.01f ? quiet + 1u : 0u;
                longest = quiet > longest ? quiet : longest;
            }
        }
        for (i = 1; i + 1u < n; i++)
            if (x[i] > x[i - 1u] && x[i] >= x[i + 1u] && tops < 4u)
                top[tops++] = x[i];
        CHECK(first > 15.0f && first <= 16.0f, "%s let go at 16x: still %.2fx", key ? "a key's STRETCH" : "STRETCH", (double)first);
        CHECK(tops == 2u && top[0] > 1.9f && top[0] < 2.05f && top[1] > 1.1f && top[1] < 1.2f,
              "it bounces twice: %.2fx, then %.2fx (%u)", (double)top[0], (double)top[1], tops);
        CHECK(fabsf((float)(end + 1u) * (float)BLOCK / (float)sl - 16.0f) < 0.1f && st.stretch == 1.0f,
              "and is back after %.2f of its 16 steps", (double)((float)(end + 1u) * (float)BLOCK / (float)sl));
        CHECK(longest < (uint32_t)(0.005f * BRK_SR), "nothing goes quiet on the way back (%.1f ms)",
              (double)longest * 1000.0 / BRK_SR);
        if (!key) {                      /* on the transport's place again, as without the pad */
            render(buf, sl * 2u, 0, 0, 0);
            brk_status(&st);
            want = ((float)st.step + st.phase) / 16.0f * (float)brk.len;
            at = fmodf(st.pos - want + 1.5f * (float)brk.len, (float)brk.len) - 0.5f * (float)brk.len;
            CHECK(fabsf(at) < (float)brk.len / 64.0f, "back: the break where it would have been (%.0f samples off)", (double)at);
        }
        brk_pad(PAD_HALF, 1);
        render(buf, sl * 2u, 0, 0, 0);
        brk_pad(PAD_HALF, 0);
        render(buf, sl * 3u, 0, 0, 0);
        brk_status(&st);
        shown = st.stretch;              /* (three of its 16: high in the fall) */
        brk_stretch_time(8.0f);
        brk_pad(PAD_HALF, 1);
        render(buf, BLOCK, 0, 0, 0);
        brk_status(&st);
        again = st.stretch;
        CHECK(again > shown * 0.95f && again < shown * 1.1f, "pressed again on its way back at %.2fx: on from %.2fx",
              (double)shown, (double)again);
        brk_stretch_time(0.0f);
        render(buf, sl * 2u, 0, 0, 0);
        brk_stretch_release(64.0f);
        brk_pad(PAD_HALF, 0);
        render(buf, sl * 2u, 0, 0, 0);
        brk_status(&st);
        shown = st.stretch;
        if (key) {
            heard = stretch_heard(4096u);
            CHECK(heard > shown * 0.85f && heard < shown * 1.05f, "on its way back it is heard (%.2fx) as shown (%.2fx)",
                  (double)heard, (double)shown);
        }
        brk_half_mode(0);
        brk_pad(PAD_HALF, 1);
        render(buf, BLOCK, 0, 0, 0);
        brk_status(&st);
        half = st.stretch;
        brk_pad(PAD_HALF, 0);
        render(buf, sl, 0, 0, 0);
        brk_status(&st);
        CHECK(half == 1.0f && st.stretch == 1.0f, "HALF pressed on the way ends it (%.2fx, let go %.2fx)", (double)half,
              (double)st.stretch);
        if (key) {
            brk_status(&st);
            n0 = st.key_n;
            render(buf, sl * 32u, 0, 0, 0);
            brk_status(&st);
            n1 = st.key_n;
            CHECK(st.key == 2 && n1 > n0, "and the key loops on (%u more)", n1 - n0);
            brk_key(2, 0);
        }
        brk_stretch(1.0f);
        brk_stretch_release(0.0f);
    }
}

/* STRETCH is the break in slow motion: held, it goes by its ratio times as slowly, from where it was, every slice in
 * its turn and round the loop's end as ever; the transport's steps never change; let go, the break is where it would
 * have been without it, at once on the next slice. */
static void test_stretch_slow(void)
{
    static const float RATIO[4] = {2.0f, 3.0f, 8.0f, 32.0f};
    static const brk_gen_t AS_IS = {0.0f, 1.0f, 0.0f, 0.0f, 0u};   /* (no fills: they jump on purpose) */
    uint32_t i;
    for (i = 0; i < 4u; i++) {
        brk_status_t st;
        uint32_t sl, k, n = RATIO[i] < 4.0f ? 80u : 60u, jumps = 0u, steps0, steps1;
        float last, went = 0.0f, want, at, at0, len;
        fresh(1);
        brk_gen(&AS_IS);
        sl = brk_step_len_samples();
        len = (float)brk.len;
        brk_half_mode(2);
        brk_stretch(RATIO[i]);
        brk_play(1);
        render(buf, sl * 13u + sl / 2u, 0, 0, 0);
        brk_status(&st);
        steps0 = st.steps;
        last = st.pos;
        brk_pad(PAD_HALF, 1);
        for (k = 0; k < n * 4u; k++) {
            float d;
            render(buf, sl / 4u, 0, 0, 0);
            brk_status(&st);
            d = st.pos - last;
            if (d < -0.5f * len)
                d += len;                /* (round the loop's end) */
            want = (float)(sl / 4u) * 0.5f / RATIO[i];
            if (k > 1u && (d < want * 0.5f || d > want * 1.6f))
                jumps++;
            went += d;
            last = st.pos;
        }
        steps1 = st.steps;
        want = (float)(n * 4u * (sl / 4u)) * 0.5f / RATIO[i];
        CHECK(!jumps && went > want * 0.93f && went < want * 1.12f + 200.0f,
              "STRETCH %.0fx: the break went %.2f of its loop in %.1f loops' time, %u jumps", (double)RATIO[i],
              (double)(went / len), (double)n / 16.0, jumps);
        CHECK(steps1 - steps0 >= n - 1u && steps1 - steps0 <= n + 1u, "the transport's own steps: %u in %u", steps1 - steps0, n);
        brk_pad(PAD_HALF, 0);
        render(buf, sl * 2u, 0, 0, 0);
        brk_status(&st);
        at = st.pos;
        fresh(1);
        brk_gen(&AS_IS);
        brk_play(1);
        render(buf, sl * 13u + sl / 2u, 0, 0, 0);
        for (k = 0; k < n * 4u; k++)
            render(buf, sl / 4u, 0, 0, 0);
        render(buf, sl * 2u, 0, 0, 0);
        brk_status(&st);
        at0 = st.pos;
        CHECK(fabsf(at - at0) < len / 64.0f, "STRETCH %.0fx let go: the break where it would have been (%.0f samples off)",
              (double)RATIO[i], (double)(at - at0));
    }
    for (i = 1; i < 5u; i++) {           /* (a short press: no loop left running late) */
        brk_status_t st;
        uint32_t sl;
        float at;
        fresh(1);
        brk_gen(&AS_IS);
        sl = brk_step_len_samples();
        brk_half_mode(2);
        brk_stretch(32.0f);
        brk_play(1);
        render(buf, sl * 4u + sl / 4u, 0, 0, 0);
        brk_pad(PAD_HALF, 1);
        render(buf, sl * i / 4u, 0, 0, 0);
        brk_pad(PAD_HALF, 0);
        render(buf, sl * 12u - sl * i / 4u, 0, 0, 0);
        brk_status(&st);
        at = st.pos;
        fresh(1);
        brk_gen(&AS_IS);
        brk_play(1);
        render(buf, sl * 4u + sl / 4u, 0, 0, 0);
        render(buf, sl * i / 4u, 0, 0, 0);
        render(buf, sl * 12u - sl * i / 4u, 0, 0, 0);
        brk_status(&st);
        CHECK(fabsf(at - st.pos) < (float)brk.len / 64.0f, "STRETCH for %u/4 of a step: the break %.0f samples off after", i,
              (double)(at - st.pos));
    }
    brk_stretch(1.0f);
}

/* HALF SPEED's three modes have only the pad in common: none hears another's settings */
static void half_settings(float *o, int mode, int other)   /* a held pad's sound, the other modes' settings at `other` */
{
    brk_padset_t ps;
    uint32_t sl;
    fresh(1);
    sl = brk_step_len_samples();
    brk_padset_defaults(&ps);
    if (other) {
        if (mode != 1)
            ps.dbl_rate = 2u, ps.dbl_mode = DBL_SPEED, ps.dbl_pitch = 7.0f;
        if (mode != 0)
            ps.half_speed = 0.3f, brk_half_pitch_ctx(test_engine, -5);
        if (mode != 2)
            brk_stretch(32.0f), brk_stretch_time(16.0f);
    }
    if (mode == 2)
        brk_stretch(6.0f);
    brk_padset(&ps);
    brk_half_mode(mode);
    brk_play(1);
    render(o, sl * 2u, 0, 0, 0);
    brk_pad(PAD_HALF, 1);
    render(o, sl * 8u, 0, 0, 0);
    brk_pad(PAD_HALF, 0);
}
static void test_half_modes_apart(void)
{
    static const char *const NAME[3] = {"HALF", "DOUBLE", "STRETCH"};
    static float a[8192u * 8u], b[8192u * 8u];
    uint32_t i, diff;
    int m;
    for (m = 0; m < 3; m++) {
        uint32_t len;
        half_settings(a, m, 0);
        len = brk_step_len_samples() * 8u;
        half_settings(b, m, 1);
        for (i = diff = 0; i < len; i++)
            diff += a[i] != b[i];
        CHECK(!diff, "%s doesn't hear the other modes' settings (%u samples differ)", NAME[m], diff);
    }
    brk_stretch(1.0f);
    brk_stretch_time(0.0f);
}

/* A white key's loop and STRETCH: held before the pad or pressed under it, the key loops its own slice, the whole of it
 * each time and the ratio as slowly; the pad let go, the loop is back on the grid it was on; the key let go, the
 * sequence's own slice */
static void test_stretch_keys(void)
{
    int under;
    for (under = 0; under < 2; under++) {
        brk_status_t st;
        uint32_t sl, n0, k, out = 0u;
        float far = 0.0f, first, w, ph;
        int32_t on;
        fresh(1);
        sl = brk_step_len_samples();
        first = (float)brk.slice[9];
        w = (float)brk.len / 16.0f;
        brk_half_mode(2);
        brk_stretch(4.0f);
        brk_play(1);
        render(buf, sl * 2u + sl / 2u, 0, 0, 0);
        if (under)
            brk_pad(PAD_HALF, 1);
        brk_key(9, 1);
        render(buf, sl * 2u, 0, 0, 0);
        if (!under)
            brk_pad(PAD_HALF, 1);
        render(buf, sl / 2u, 0, 0, 0);
        brk_status(&st);
        on = st.key;
        n0 = st.key_n;
        for (k = 0; k < 128u; k++) {     /* 32 steps, a quarter at a time */
            render(buf, sl / 4u, 0, 0, 0);
            brk_status(&st);
            if (st.slice != 9 || st.pos < first - 1.0f || st.pos > first + w * 1.1f)
                out++;
            if (st.pos - first > far)
                far = st.pos - first;
        }
        CHECK(on == 9 && !out && st.key_n - n0 >= 7u && st.key_n - n0 <= 9u,
              "STRETCH 4x %s a key: its slice loops on, %u times in 32 steps, %u looks outside it", under ? "before" : "after",
              st.key_n - n0, out);
        CHECK(far > w * 0.85f, "the whole slice each time (%.0f of %.0f samples)", (double)far, (double)w);
        brk_pad(PAD_HALF, 0);
        render(buf, sl * 2u, 0, 0, 0);
        brk_status(&st);
        ph = st.key_phase - st.phase;    /* (a step a repeat on this break) */
        CHECK(st.key == 9 && fabsf(ph) < 0.08f, "the pad let go: the key's loop on the grid again (%.2f of a step off)", (double)ph);
        brk_key(9, 0);
        render(buf, sl * 2u, 0, 0, 0);
        brk_status(&st);
        CHECK(st.slice == st.step, "the key let go: the sequence's own slice again (%d, step %d)", (int)st.slice, (int)st.step);
    }
    brk_stretch(1.0f);
}

static void test_double_scratch(void)
{
    brk_padset_t ps;
    brk_status_t st;
    uint32_t s;
    int32_t ch, ch0, a, z;
    float peak, p0;
    /* DOUBLE (HALF SPEED's MODE), CHOP 2X: two of the loop's slices a step, on the grid, back in phase let go */
    fresh(1);
    brk_half_mode(1);
    s = brk_step_len_samples();
    brk_padset_defaults(&ps);
    brk_padset(&ps);
    brk_play(1);
    render(buf, s * 2u + 10u, 0, 0, 0);
    ch0 = slice_changes(s * 4u, 0, 0);
    render(buf, s / 2u, 0, 0, 0);        /* mid-step: DOUBLE waits for the next */
    brk_pad(PAD_HALF, 1);
    render(buf, s / 2u + 64u, 0, 0, 0);
    ch = slice_changes(s * 4u, &a, &z);
    CHECK(ch >= 2 * ch0 - 1 && ch <= 2 * ch0 + 1, "DOUBLE 2X: twice the slices a step (%d against %d)", ch, ch0);
    brk_status(&st);
    CHECK(st.dbl == 2u, "DOUBLE: the status says 2X (%u)", st.dbl);
    {
        int32_t step_now = st.step;
        CHECK(st.slice == (step_now * 2) % 16 || st.slice == (step_now * 2 + 1) % 16,
              "DOUBLE: the slice is the loop's at twice the step (step %d, slice %d)", step_now, st.slice);
    }
    brk_pad(PAD_HALF, 0);
    render(buf, s + 64u, 0, 0, 0);
    brk_status(&st);
    CHECK(st.slice == st.step % 16, "DOUBLE let go: the loop in phase again (step %d, slice %d)", st.step, st.slice);
    CHECK(st.dbl == 0u, "and the status clear");
    /* DOUBLE, 4X */
    ps.dbl_rate = 2u;
    brk_padset(&ps);
    render(buf, s / 2u, 0, 0, 0);
    brk_pad(PAD_HALF, 1);
    render(buf, s / 2u + 64u, 0, 0, 0);
    ch = slice_changes(s * 4u, 0, 0);
    CHECK(ch >= 4 * ch0 - 2, "DOUBLE 4X: four slices a step (%d against %d)", ch, ch0);
    brk_pad(PAD_HALF, 0);
    /* DOUBLE, SPEED: the voice runs twice as fast */
    ps.dbl_rate = 0u;
    ps.dbl_mode = DBL_SPEED;
    brk_padset(&ps);
    render(buf, s * 2u, 0, 0, 0);
    brk_status(&st);
    p0 = st.pos;
    render(buf, 1024u, 0, 0, 0);
    brk_status(&st);
    {
        float d1 = st.pos - p0;
        brk_pad(PAD_HALF, 1);
        render(buf, s + 64u, 0, 0, 0);   /* (on the grid: the next step) */
        brk_status(&st);
        p0 = st.pos;
        render(buf, 1024u, 0, 0, 0);
        brk_status(&st);
        CHECK(d1 > 0.0f && st.pos - p0 > 1.8f * d1 && st.pos - p0 < 2.2f * d1,
              "DOUBLE SPEED: twice the speed (%.0f against %.0f samples)", st.pos - p0, d1);
        brk_pad(PAD_HALF, 0);
    }
    /* HALF SPEED's own mode is HALF again */
    brk_half_mode(0);
    fresh(1);
    brk_play(1);
    render(buf, s * 2u, 0, 0, 0);
    brk_status(&st);
    p0 = st.pos;
    render(buf, 1024u, 0, 0, 0);
    brk_status(&st);
    {
        float d1 = st.pos - p0;
        brk_pad(PAD_HALF, 1);
        render(buf, 256u, 0, 0, 0);
        brk_status(&st);
        p0 = st.pos;
        render(buf, 1024u, 0, 0, 0);
        brk_status(&st);
        CHECK(st.pos - p0 > 0.4f * d1 && st.pos - p0 < 0.6f * d1 && st.dbl == 0u,
              "HALF SPEED's HALF: half the speed (%.0f against %.0f)", st.pos - p0, d1);
        brk_pad(PAD_HALF, 0);
    }
    /* SCRATCH: the hand stops the record, ALGORITHM moves it either way, a black key cuts it, let go it plays on */
    fresh(1);
    brk_padset_defaults(&ps);
    ps.stop_mode = STOP_SCRATCH;
    brk_padset(&ps);
    brk_play(1);
    render(buf, s * 2u, 0, 0, 0);
    brk_pad(PAD_TAPESTOP, 1);
    render(buf, 4410u, 0, 0, 0);         /* 100 ms: the hand has it */
    peak = render(buf, 1024u, 0, 0, 0);
    brk_status(&st);
    CHECK(st.scr == 1u && peak < 0.02f, "SCRATCH: the hand stops the record (silent: %.3f)", peak);
    brk_jog(6);
    render(buf, 300u, 0, 0, 0);
    brk_status(&st);
    peak = render(buf, 600u, 0, 0, 0);
    CHECK(st.scr_speed > 0.2f && peak > 0.02f, "SCRATCH: ALGORITHM forward plays it forward (x%.2f, %.3f)",
          st.scr_speed, peak);
    render(buf, 4410u, 0, 0, 0);
    p0 = st.scr_pos;
    brk_jog(-12);
    render(buf, 300u, 0, 0, 0);
    brk_status(&st);
    CHECK(st.scr_speed < -0.2f, "SCRATCH: and back, backwards (x%.2f)", st.scr_speed);
    render(buf, 4410u, 0, 0, 0);
    brk_status(&st);
    CHECK(st.scr_pos < p0, "the record behind where it was (%.0f < %.0f)", st.scr_pos, p0);
    brk_pad(PAD_GATE, 1);                /* the fader: another black key */
    brk_jog(8);
    render(buf, 600u, 0, 0, 0);
    peak = render(buf, 600u, 0, 0, 0);
    brk_status(&st);
    CHECK(peak < 0.02f && st.scr_cut && !((st.pads >> PAD_GATE) & 1u),
          "SCRATCH: another black key cuts it, and is no GATE (%.3f)", peak);
    brk_pad(PAD_GATE, 0);
    render(buf, 4410u, 0, 0, 0);
    brk_pad(PAD_TAPESTOP, 0);
    render(buf, s * 3u, 0, 0, 0);
    brk_status(&st);
    peak = render(buf, s, 0, 0, 0);
    CHECK(st.scr == 0u && peak > 0.05f, "SCRATCH let go: back at speed (%u, %.3f)", st.scr, peak);
    render(buf, s + 64u, 0, 0, 0);
    brk_status(&st);
    CHECK(st.slice == st.step % 16, "and on the beat (step %d, slice %d)", st.step, st.slice);
    /* for the ears: a bar, DOUBLE, a bar, a scratch, a bar */
    {
        uint32_t at = 0, k;
        fresh(1);
        brk_padset_defaults(&ps);
        brk_padset(&ps);
        brk_play(1);
        render(buf, 16u * s, 0, 0, 0); at += 16u * s;
        brk_half_mode(1);
        brk_pad(PAD_HALF, 1); render(buf + at, 8u * s, 0, 0, 0); at += 8u * s; brk_pad(PAD_HALF, 0);
        brk_half_mode(0);
        render(buf + at, 8u * s, 0, 0, 0); at += 8u * s;
        ps.stop_mode = STOP_SCRATCH;
        brk_padset(&ps);
        brk_pad(PAD_TAPESTOP, 1);
        for (k = 0; k < 16u; k++) {      /* a baby scratch: forward and back, an eighth each */
            brk_jog(k & 1u ? -4 : 4);
            render(buf + at, s, 0, 0, 0);
            at += s;
        }
        brk_pad(PAD_TAPESTOP, 0);
        render(buf + at, 8u * s, 0, 0, 0); at += 8u * s;
        wav("double_scratch.wav", buf, 0, at);
    }
}

/* GLITCH (1.10): the parts on the grid, each its treatment from the pattern; quantised; back in phase let go */
static void test_glitch(void)
{
    uint32_t s, w, part, k, n_kind[BRK_GK] = {0}, stut = 9999u, rev = 9999u, bend = 9999u;
    brk_status_t st;
    float peak;
    /* the pattern: AMOUNT 0 all clean, 100 none clean, a variation another pattern, the same word the same one */
    w = 1u | 0u << 8 | 0u << 16 | 3u << 24;
    for (part = 0, k = 0; part < brk_glitch_parts(w); part++)
        k += brk_glitch_kind(w, part) != GK_CLEAN;
    CHECK(k == 0u && brk_glitch_parts(w) == 8u, "GLITCH: AMOUNT 0 leaves every part alone (8 parts of 1/8)");
    w = 1u | BRK_GLT_MODE_CHROMATIC | 100u << 16 | 3u << 24;
    for (part = 0; part < brk_glitch_parts(w); part++)
        n_kind[brk_glitch_kind(w, part)]++;
    CHECK(brk_glitch_parts(w) == 8u && n_kind[GK_CLEAN] == 0u,
          "GLITCH: MODE bit leaves one bar, AMOUNT 100 treats every part (8 parts of 1/8)");
    for (k = 0, part = 0; part < 16u; part++)
        k += brk_glitch_kind(w, part) != brk_glitch_kind(w + (1u << 24), part);
    CHECK(k >= 6u, "GLITCH: the next variation is another pattern (%u of 16 parts differ)", k);
    /* find parts of three kinds in a pattern of 1/4s, and hear them */
    for (k = 1u; k < 200u && (stut > 99u || rev > 99u || bend > 99u); k++) {
        w = 2u | 0u << 8 | 100u << 16 | k << 24;
        for (part = 0; part < 4u; part++) {
            uint32_t g = brk_glitch_kind(w, part);
            if (g == GK_STUTTER && stut > 99u) stut = k * 100u + part;
            if (g == GK_REVERSE && rev > 99u) rev = k * 100u + part;
            if (g == GK_BEND_DOWN && bend > 99u) bend = k * 100u + part;
        }
    }
    CHECK(stut < 99999u && rev < 99999u && bend < 99999u, "GLITCH: the patterns have stutters, reverses and bends");
    fresh(1);
    s = brk_step_len_samples();
    w = 2u | 0u << 8 | 100u << 16 | (stut / 100u) << 24;
    brk_glitch(w);
    brk_play(1);
    render(buf, s * 4u + s / 2u, 0, 0, 0);   /* mid-part: GLITCH waits for the next part */
    brk_pad(PAD_GLITCH, 1);
    render(buf, 256u, 0, 0, 0);
    brk_status(&st);
    CHECK(st.glt == 0u, "GLITCH: quantised, nothing until the next part");
    render(buf, s * 4u, 0, 0, 0);
    brk_status(&st);
    CHECK(st.glt == 1u, "GLITCH: running from the part's start");
    while (!(st.glt_part == stut % 100u && st.glt_phase < 0.2f)) {   /* to the stutter's part */
        render(buf, 128u, 0, 0, 0);
        brk_status(&st);
    }
    {   /* a 1/32 stutter: the playhead keeps going back to the same spot */
        float lo = 1e9f, hi = -1e9f;
        uint32_t j;
        for (j = 0; j < 24u; j++) {
            render(buf, 256u, 0, 0, 0);
            brk_status(&st);
            if (st.pos < lo) lo = st.pos;
            if (st.pos > hi) hi = st.pos;
        }
        CHECK(st.glt_kind == GK_STUTTER && hi - lo < 0.75f * (float)brk.len / 16.0f,
              "GLITCH's STUTTER: it stays on the part's first 1/32 (moved %.0f of %u)", hi - lo, brk.len);
    }
    peak = render(buf, s * 2u, 0, 0, 0);
    CHECK(peak > 0.05f, "and sounds (%.3f)", peak);
    brk_pad(PAD_GLITCH, 0);
    render(buf, s + 64u, 0, 0, 0);
    brk_status(&st);
    CHECK(st.glt == 0u && st.slice == st.step % 16, "GLITCH let go: the loop in phase (step %d, slice %d)",
          st.step, st.slice);
    /* a reverse part plays backwards */
    w = 2u | 0u << 8 | 100u << 16 | (rev / 100u) << 24;
    brk_glitch(w);
    brk_pad(PAD_GLITCH, 1);
    do {
        render(buf, 128u, 0, 0, 0);
        brk_status(&st);
    } while (!(st.glt && st.glt_part == rev % 100u && st.glt_phase > 0.1f));
    {
        float p0 = st.pos;
        render(buf, 512u, 0, 0, 0);
        brk_status(&st);
        CHECK(st.glt_kind == GK_REVERSE && st.pos < p0, "GLITCH's REVERSE: backwards (%.0f -> %.0f)", p0, st.pos);
    }
    brk_pad(PAD_GLITCH, 0);
    /* for the ears: two bars plain, four glitched (1/8, 100 %), two plain */
    {
        uint32_t at = 0;
        fresh(1);
        brk_glitch(1u | 0u << 8 | 100u << 16 | 7u << 24);
        brk_play(1);
        render(buf, 32u * s, 0, 0, 0); at += 32u * s;
        brk_pad(PAD_GLITCH, 1); render(buf + at, 64u * s, 0, 0, 0); at += 64u * s; brk_pad(PAD_GLITCH, 0);
        render(buf + at, 32u * s, 0, 0, 0); at += 32u * s;
        wav("glitch.wav", buf, 0, at);
        brk_glitch(1u | 0u << 8 | 60u << 16 | 1u << 24);
    }
}

static void test_fx_contexts(void)
{
    size_t bytes = brk_fx_context_size();
    void *raw_a = malloc(bytes + 8u), *raw_b = malloc(bytes + 8u), *raw_c = malloc(bytes + 8u);
    brk_fx_context_t *a, *b, *c;
    float in[BLOCK], al[BLOCK], ar[BLOCK], bl[BLOCK], br[BLOCK], cl[BLOCK], cr[BLOCK], alias[BLOCK], alias_r[BLOCK];
    brk_fx_t p;
    uintptr_t pa, pb, pc;
    uint32_t i;
    float diff = 0.0f, same = 0.0f, alias_diff = 0.0f;
    CHECK(raw_a && raw_b && raw_c, "allocate independent FX contexts");
    if (!raw_a || !raw_b || !raw_c) {
        free(raw_a); free(raw_b); free(raw_c);
        return;
    }
    pa = ((uintptr_t)raw_a + 7u) & ~(uintptr_t)7u;
    pb = ((uintptr_t)raw_b + 7u) & ~(uintptr_t)7u;
    pc = ((uintptr_t)raw_c + 7u) & ~(uintptr_t)7u;
    a = brk_fx_context_init((void *)pa, bytes);
    b = brk_fx_context_init((void *)pb, bytes);
    c = brk_fx_context_init((void *)pc, bytes);
    CHECK(a && b && c, "initialize three caller-owned FX contexts");
    if (!a || !b || !c) {
        free(raw_a); free(raw_b); free(raw_c);
        return;
    }
    brk_fx_defaults(&p);
    brk_fx_slot_defaults(&p.slot[0], FXT_DRIVE);
    p.slot[0].on = 1u;
    p.slot[0].p[0] = 1.0f;
    p.slot[0].mix = 1.0f;
    brk_fx_set_ctx(a, &p);
    for (i = 0; i < BLOCK; i++)
        in[i] = (i & 1u) ? 0.5f : -0.5f;
    brk_fx_process_ctx(a, in, 0, 0, 0, 0, al, ar, BLOCK, 0u);
    brk_fx_process_ctx(b, in, 0, 0, 0, 0, bl, br, BLOCK, 0u);
    brk_fx_process_ctx(c, in, 0, 0, 0, 0, cl, cr, BLOCK, 0u);
    for (i = 0; i < BLOCK; i++) {
        float d = fabsf(al[i] - bl[i]);
        if (d > diff) diff = d;
        d = fabsf(bl[i] - cl[i]) + fabsf(br[i] - cr[i]);
        if (d > same) same = d;
    }
    CHECK(diff > 0.05f, "separate context settings produce independent FX output (difference %.6f)", (double)diff);
    CHECK(same < 1e-7f, "untouched contexts render identically after another context runs (difference %.9f)", (double)same);

    /* Reinitialize b with the same settings and prove its input can be reused as the left output. */
    b = brk_fx_context_init((void *)pb, bytes);
    brk_fx_set_ctx(b, &p);
    for (i = 0; i < BLOCK; i++)
        alias[i] = in[i];
    brk_fx_process_ctx(b, alias, 0, 0, 0, 0, alias, alias_r, BLOCK, 0u);
    for (i = 0; i < BLOCK; i++) {
        float d = fabsf(alias[i] - al[i]) + fabsf(alias_r[i] - ar[i]);
        if (d > alias_diff) alias_diff = d;
    }
    CHECK(alias_diff < 1e-7f, "left output may alias input without changing either channel (difference %.9f)", (double)alias_diff);
    free(raw_a); free(raw_b); free(raw_c);
}

static void fx_run(const brk_fx_t *p, uint32_t n)
{
    uint32_t i;
    brk_fx_init();
    brk_fx_set(p);
    for (i = 0; i < n; i += BLOCK)
        brk_fx_process(buf + i, 0, 0, 0, 0, bl + i, br + i, n - i < BLOCK ? n - i : BLOCK, 0u);
}

static void test_fx(void)
{
    brk_fx_t p;
    uint32_t n = brk_step_len_samples() * 32u, i, ok = 1, t, silent = 0, same = 1;
    float peak, diff = 0.0f;
    static float ref[BRK_SR * 2u];
    fresh(1);
    brk_play(1);
    render(buf, n, 0, 0, 0);
    for (t = 1; t <= BRK_NFXT; t++) {    /* each effect alone in slot 1, then the default chain all on */
        brk_fx_defaults(&p);
        if (t < BRK_NFXT) {
            brk_fx_slot_defaults(&p.slot[0], (int)t);
            p.slot[0].on = 1u;
        } else
            for (i = 0; i < BRK_FX_SAVED; i++)
                p.slot[i].on = 1u;
        fx_run(&p, n);
        for (i = 0, peak = 0.0f; i < n; i++) {
            if (!(fabsf(bl[i]) <= 1.0f) || !(fabsf(br[i]) <= 1.0f))
                ok = 0;
            if (fabsf(bl[i]) > peak)
                peak = fabsf(bl[i]);
        }
        if (peak < 0.01f)
            silent |= 1u << t;
        if (t == BRK_NFXT)
            wav("fx_chain.wav", bl, br, n);
    }
    CHECK(ok, "FX output stays finite and inside -1..1, every effect");
    CHECK(!silent, "no effect silences the break (mask %x)", silent);
    /* the order matters: DRIVE then a low-pass is not a low-pass then DRIVE */
    brk_fx_defaults(&p);
    brk_fx_slot_defaults(&p.slot[0], FXT_DRIVE);
    brk_fx_slot_defaults(&p.slot[1], FXT_FILTER);
    p.slot[0].p[0] = 1.0f;
    p.slot[0].on = p.slot[1].on = 1u;
    fx_run(&p, BRK_SR);
    for (i = 0; i < BRK_SR; i++)
        ref[i] = bl[i];
    p.slot[0] = p.slot[1];
    brk_fx_slot_defaults(&p.slot[1], FXT_DRIVE);
    p.slot[1].p[0] = 1.0f;
    p.slot[1].on = 1u;
    fx_run(&p, BRK_SR);
    for (i = 0; i < BRK_SR; i++)
        diff += fabsf(bl[i] - ref[i]);
    CHECK(diff / (float)BRK_SR > 0.003f, "the chain's order matters (mean difference %.4f)", diff / (float)BRK_SR);
    /* FX 0: the whole chain against the dry break, all dry */
    brk_fx_defaults(&p);
    fx_run(&p, BRK_SR);
    for (i = 0; i < BRK_SR; i++)
        ref[i] = bl[i];
    for (i = 0; i < BRK_FX_SAVED; i++)
        p.slot[i].on = 1u;
    p.wet = 0.0f;
    fx_run(&p, BRK_SR);
    for (i = 0; i < BRK_SR; i++)
        if (fabsf(bl[i] - ref[i]) > 1e-4f)
            same = 0;
    CHECK(same, "FX 0: the chain on but all dry");
}

/* an IMA ADPCM encoder for the test only (tools/prep_breaks.py has the real one) */
static const int16_t STEP[89] = {7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50,
    55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494,
    544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327,
    3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818,
    18500, 20350, 22385, 24623, 27086, 29794, 32767};
static const int8_t ADJ[8] = {-1, -1, -1, -1, 2, 4, 6, 8};
static void enc(const int16_t *in, uint8_t *out, uint32_t n)
{
    int32_t pred = 0, idx = 0;
    uint32_t i;
    memset(out, 0, (n + 1u) / 2u);
    for (i = 0; i < n; i++) {
        int32_t d = in[i] - pred, step = STEP[idx], code = 0, diff = step >> 3;
        if (d < 0) { code = 8; d = -d; }
        if (d >= step) { code |= 4; d -= step; diff += step; }
        if (d >= step >> 1) { code |= 2; d -= step >> 1; diff += step >> 1; }
        if (d >= step >> 2) { code |= 1; diff += step >> 2; }
        pred += (code & 8) ? -diff : diff;
        pred = pred > 32767 ? 32767 : pred < -32768 ? -32768 : pred;
        idx += ADJ[code & 7];
        idx = idx < 0 ? 0 : idx > 88 ? 88 : idx;
        out[i >> 1] |= (uint8_t)(code << ((i & 1u) * 4u));
    }
}

static void test_adpcm(void)
{
    static int16_t dec[40000];
    static uint8_t a[20000];
    adpcm_state_t st = {0, 0, 0};
    uint32_t n = brk_synth_len(RATE, BPM, 1), i;
    double sig = 0.0, err = 0.0, snr;
    fresh(1);
    if (n > 40000u)
        n = 40000u;
    enc(pcm, a, n);
    adpcm_decode(&st, a, dec, n);
    for (i = 0; i < n; i++) {
        sig += (double)pcm[i] * pcm[i];
        err += (double)(pcm[i] - dec[i]) * (pcm[i] - dec[i]);
    }
    snr = 10.0 * log10(sig / (err + 1.0));
    CHECK(snr > 20.0, "ADPCM round trip of the break: %.1f dB SNR", snr);
    CHECK(n / 2u < 22000u, "a bar at 22.05 kHz is %u bytes of ADPCM", n / 2u);
}

/* the pads' settings, tuned while held (brk_padset) */
static void test_pad_settings(void)
{
    brk_padset_t ps;
    brk_status_t st;
    uint32_t s = brk_step_len_samples(), i;
    float pk[4], peak;
    int32_t seen, sl[16];
    /* roll rate: 1/4 repeats far less often than 1/32 in the same time */
    uint32_t n4, n32;
    fresh(1);
    brk_padset_defaults(&ps);
    ps.roll_div[0] = 0u;                 /* R8 pad set to 1/4 */
    brk_padset(&ps);
    brk_play(1);
    render(buf, s * 2u + 10u, 0, 0, 0);
    brk_pad(PAD_ROLL8, 1);
    render(buf, s * 16u, 0, 0, 0);
    brk_status(&st);
    n4 = st.roll_n;
    brk_pad(PAD_ROLL8, 0);
    ps.roll_div[0] = 3u;                 /* now 1/32 */
    brk_padset(&ps);
    render(buf, s * 2u, 0, 0, 0);
    brk_pad(PAD_ROLL8, 1);
    render(buf, s * 16u, 0, 0, 0);
    brk_status(&st);
    n32 = st.roll_n;
    brk_pad(PAD_ROLL8, 0);
    CHECK(n4 >= 3u && n4 <= 4u && n32 >= 30u, "roll rate follows K1: 1/4 gave %u repeats, 1/32 gave %u", n4, n32);
    /* roll decay: each repeat quieter */
    fresh(1);
    brk_padset_defaults(&ps);
    ps.roll_div[1] = 1u;                 /* R16 pad at 1/8: one repeat every two steps */
    ps.roll[1].decay = 0.5f;
    brk_padset(&ps);
    brk_play(1);
    render(buf, s * 2u + 10u, 0, 0, 0);
    brk_pad(PAD_ROLL16, 1);
    render(buf, s, 0, 0, 0);             /* to the roll's first hit */
    for (i = 0; i < 4u; i++)
        pk[i] = render(buf, s * 2u, 0, 0, 0);
    brk_pad(PAD_ROLL16, 0);
    CHECK(pk[1] > pk[0] * 0.9f && pk[2] < pk[1] * 0.8f && pk[3] < pk[2] * 0.8f,
          "roll decay: the first repeat at the level, then quieter: %.3f %.3f %.3f %.3f", pk[0], pk[1], pk[2], pk[3]);
    /* roll level: ghost notes, a quarter as loud; and a swell (decay < 0) from there up */
    {
        float full = pk[1], g[4];
        fresh(1);
        brk_padset_defaults(&ps);
        ps.roll_div[1] = 1u;
        ps.roll[1].level = 25u;
        brk_padset(&ps);
        brk_play(1);
        render(buf, s * 2u + 10u, 0, 0, 0);
        brk_pad(PAD_ROLL16, 1);
        render(buf, s, 0, 0, 0);
        for (i = 0; i < 2u; i++)
            g[i] = render(buf, s * 2u, 0, 0, 0);
        brk_pad(PAD_ROLL16, 0);
        CHECK(g[1] > full * 0.18f && g[1] < full * 0.32f, "roll level 25%%: the repeats a quarter as loud (%.3f of %.3f)",
              g[1], full);
        fresh(1);
        ps.roll[1].decay = -0.5f;
        brk_padset(&ps);
        brk_play(1);
        render(buf, s * 2u + 10u, 0, 0, 0);
        brk_pad(PAD_ROLL16, 1);
        render(buf, s, 0, 0, 0);
        for (i = 0; i < 4u; i++)
            g[i] = render(buf, s * 2u, 0, 0, 0);
        brk_pad(PAD_ROLL16, 0);
        CHECK(g[1] < full * 0.32f && g[2] > g[1] * 1.3f && g[3] > g[2] * 1.1f,
              "roll swell: from the level up: %.3f %.3f %.3f", g[1], g[2], g[3]);
        brk_padset_defaults(&ps);
        brk_padset(&ps);
    }
    /* tape stop time: a quarter beat stops within two steps */
    fresh(1);
    brk_padset_defaults(&ps);
    ps.stop_beats = 0.25f;
    brk_padset(&ps);
    brk_play(1);
    render(buf, s * 2u, 0, 0, 0);
    brk_pad(PAD_TAPESTOP, 1);
    render(buf, s + 64u, 0, 0, 0);
    peak = render(buf, BLOCK, 0, 0, 0);
    brk_pad(PAD_TAPESTOP, 0);
    CHECK(peak < 0.01f, "tape stop at 1/4 beat: silent after a step (peak %.3f)", peak);
    /* gate length: 10% open is mostly silence */
    {
        uint32_t loud = 0u, n = s * 8u;
        fresh(1);
        brk_padset_defaults(&ps);
        ps.gate_len = 0.1f;
        brk_padset(&ps);
        brk_play(1);
        render(buf, s, 0, 0, 0);
        brk_pad(PAD_GATE, 1);
        render(buf, n, 0, 0, 0);
        for (i = 0; i < n; i++)
            if (fabsf(buf[i]) > 0.02f)
                loud++;
        brk_pad(PAD_GATE, 0);
        CHECK(loud < n / 4u, "gate 10%%: %u of %u samples sound", loud, n);
    }
    /* random amount 0: the loop as it is */
    {
        int ok = 1;
        fresh(1);
        brk_padset_defaults(&ps);
        ps.rnd_amount = 0.0f;
        brk_padset(&ps);
        brk_play(1);
        brk_pad(PAD_RANDOM, 1);
        render(buf, s * 8u, &seen, sl, 16);
        for (i = 0; i < (uint32_t)seen && i < 8u; i++)
            if (sl[i] != (int32_t)i)
                ok = 0;
        brk_pad(PAD_RANDOM, 0);
        CHECK(ok, "random at 0%% plays the loop");
    }
}

/* RANDOM's MODEs (1.10): DRIFT stays within its RANGE of the loop's slice (round the break); TWIST twists; what it
 * rolled is in the status */
static void test_random_modes(void)
{
    uint32_t n = 0, far = 0, twists = 0, wrong = 0, k;
    brk_padset_t ps;
    fresh(2);
    brk_padset_defaults(&ps);
    ps.rnd_amount = 1.0f;
    brk_padset(&ps);
    brk_random(RND_DRIFT | 2u << 8);
    brk_play(1);
    brk_pad(PAD_RANDOM, 1);
    for (k = 0; k < 64u; k++) {
        brk_status_t st;
        int32_t d, ns = (int32_t)brk.nslices;
        render(buf, brk_step_len_samples(), 0, 0, 0);
        brk_status(&st);
        if (st.rnd_at != st.steps)
            continue;
        n++;
        d = ((st.rnd_slice - st.rnd_grid) % ns + ns) % ns;
        if (d > ns / 2)
            d -= ns;
        if (d == 0 || d > 2 || d < -2)
            far++;
        if (st.slice != st.rnd_slice)
            wrong++;
    }
    CHECK(n > 50u && !far, "DRIFT +-2: %u rolls, %u out of range", n, far);
    CHECK(!wrong, "the status's rolled slice is the one sounding (%u not)", wrong);
    brk_random(RND_TWIST | 2u << 8 | 100u << 16);
    for (k = 0; k < 64u; k++) {
        brk_status_t st;
        render(buf, brk_step_len_samples(), 0, 0, 0);
        brk_status(&st);
        if (st.rnd_at == st.steps && st.rnd_twist != RT_NONE)
            twists++;
    }
    CHECK(twists > 40u, "TWIST 100%%: %u of 64 rolls twisted", twists);
    brk_pad(PAD_RANDOM, 0);
}

/* the dub's echoes at feedback fb: their peak in the first two bars of silence, and in the last two of sixteen */
static void dub_tail(brk_fx_t *p, float fb, float *early, float *late)
{
    static int16_t line[32768];
    brk_dub_params_t dp;
    uint32_t s = brk_step_len_samples(), n = s * 4u, i;
    p->dub_fb = fb;
    p->dub_tone = 1.0f;
    fresh(1);
    brk_fx_init();
    brk_fx_set(p);
    brk_fx_delay_buffer(line, 32768u);
    brk_fx_dub_preset(0u, &dp);
    dp.feedback = fb;
    dp.tone = 1.0f;
    dp.safe = 0u;                        /* compare the controlled 0.95 and 0.98 settings directly */
    brk_fx_set_dub(BRK_DUB_PAD, &dp);
    brk_fx_tempo(BPM);
    brk_play(1);
    render(buf, n, 0, 0, 0);
    for (i = 0; i < n; i += BLOCK)
        brk_fx_process(buf + i, 0, 0, 0, 0, bl + i, br + i, n - i < BLOCK ? n - i : BLOCK, 1u << PAD_DUB);
    brk_play(0);
    for (i = 0; i < BLOCK; i++)
        buf[i] = 0.0f;
    *early = *late = 0.0f;
    for (i = 0; i < s * 128u; i += BLOCK) {
        uint32_t j;
        brk_fx_process(buf, 0, 0, 0, 0, bl, br, BLOCK, 0u);
        for (j = 0; j < BLOCK; j++) {
            float a = fabsf(bl[j]);
            if (i < s * 8u && a > *early) *early = a;
            if (i >= s * 120u && a > *late) *late = a;
        }
    }
}

/* the dub delay: echoes ring on after the pad and the break stop */
static void test_dub(void)
{
    static int16_t line[32768];
    brk_fx_t p;
    uint32_t s = brk_step_len_samples(), n = s * 4u, i;
    float tail = 0.0f;
    fresh(1);
    brk_fx_init();
    brk_fx_defaults(&p);
    brk_fx_set(&p);
    brk_fx_delay_buffer(line, 32768u);
    brk_fx_tempo(BPM);
    brk_play(1);
    render(buf, n, 0, 0, 0);
    for (i = 0; i < n; i += BLOCK)
        brk_fx_process(buf + i, 0, 0, 0, 0, bl + i, br + i, n - i < BLOCK ? n - i : BLOCK, 1u << PAD_DUB);
    brk_play(0);
    brk_pad(PAD_DUB, 0);
    for (i = 0; i < BLOCK; i++)
        buf[i] = 0.0f;
    for (i = 0; i < s * 8u; i += BLOCK) {    /* silence in, two bars of it */
        uint32_t j;
        brk_fx_process(buf, 0, 0, 0, 0, bl, br, BLOCK, 0u);
        for (j = 0; j < BLOCK; j++)
            if (fabsf(bl[j]) > tail)
                tail = fabsf(bl[j]);
    }
    CHECK(tail > 0.01f, "dub echoes ring on after the pad (peak %.3f)", tail);
    {   /* maximum safe FEEDBACK: the longer tail remains bounded */
        float e70, l70, e98, l98;
        dub_tail(&p, 0.70f, &e70, &l70);
        dub_tail(&p, 0.98f, &e98, &l98);
        CHECK(l98 / (e98 + 1e-6f) > 1.2f * l70 / (e70 + 1e-6f) && e98 < 2.0f && l98 < 2.0f,
              "DUB at 98 %%: longer than at 70 %% (%.3f of %.3f left, against %.3f of %.3f), bounded",
              l98, e98, l70, e70);
    }
    brk_fx_delay_buffer(0, 0u);
}

/* the chain's DUB and the DUB pad: independent instances in one pool (the FM-1's CH_DUB_LEN); a second DELAY in the
 * chain passes the sound on; the throws (ECHO, a black key's DELAY) go into the pad's line without a chain DUB */
#define DUB_POOL 30720u
static float peak_of(const float *b, uint32_t from, uint32_t to);
static float dub_run(const float *echo, uint32_t pads, uint32_t blocks, float *peak)
{
    uint32_t i, j;
    float pk = 0.0f;
    for (i = 0; i < blocks; i++) {
        brk_fx_process(buf + i * BLOCK, 0, echo ? echo + i * BLOCK : 0, 0, 0, bl + i * BLOCK, br + i * BLOCK, BLOCK, pads);
        for (j = 0; j < BLOCK; j++)
            if (fabsf(bl[i * BLOCK + j]) > pk) pk = fabsf(bl[i * BLOCK + j]);
    }
    if (peak) *peak = pk;
    return pk;
}
static void dub_burst(uint32_t len)      /* a 220 Hz note, then silence */
{
    uint32_t i;
    for (i = 0; i < 3000u * BLOCK; i++)
        buf[i] = i < len ? 0.5f * sinf(6.2831853f * 220.0f * (float)i / (float)BRK_SR) : 0.0f;
}
static void test_dub_instances(void)
{
    static int16_t line[DUB_POOL];
    static float ebuf[BRK_SR], keep[BRK_SR];
    brk_fx_t p;
    brk_fxslot_t v;
    brk_fxx_t vx;
    brk_dub_params_t a, pad;
    uint32_t i, blocks = BRK_SR / 2u / BLOCK, n = blocks * BLOCK, same = 1;
    float peak = 0.0f, with, without;
    brk_fx_init();
    brk_fx_tempo(170.0f);
    brk_fx_dub_preset(0u, &a);
    a.division = 0u; a.feedback = 0.42f; a.mix = 1.0f; a.width = 0.8f;
    brk_fx_dub_preset(0u, &pad);
    pad.division = 0u; pad.feedback = 0.68f; pad.mix = 1.0f;
    brk_fx_set_dub(BRK_DUB_CHAIN, &a);
    brk_fx_set_dub(BRK_DUB_PAD, &pad);
    for (i = 0; i < n; i++)
        buf[i] = i % 5000u == 0u ? 0.65f : 0.0f;
    /* a second DELAY: the sound the same as without it */
    brk_fx_defaults(&p);
    brk_fx_slot_defaults(&p.slot[0], FXT_DELAY); p.slot[0].on = 1u;
    brk_fx_slot_defaults(&p.slot[2], FXT_DELAY); p.slot[2].on = 1u;
    brk_fx_set(&p);
    brk_fx_delay_buffer(line, DUB_POOL);
    dub_run(0, 1u << PAD_DUB, blocks, 0);
    CHECK(brk_fx_dub_available(BRK_DUB_CHAIN) && brk_fx_dub_available(BRK_DUB_PAD) &&
          brk_fx_dub_level(BRK_DUB_CHAIN) > 0.001f && brk_fx_dub_level(BRK_DUB_PAD) > 0.01f,
          "the chain's DUB and the pad's both repeat (%.3f / %.3f)", brk_fx_dub_level(BRK_DUB_CHAIN),
          brk_fx_dub_level(BRK_DUB_PAD));
    for (i = 0; i < n; i++) keep[i] = bl[i];
    p.slot[2].type = FXT_EMPTY;
    brk_fx_set(&p);
    brk_fx_delay_buffer(line, DUB_POOL);
    dub_run(0, 1u << PAD_DUB, blocks, 0);
    for (i = 0; i < n; i++)
        if (fabsf(keep[i] - bl[i]) > 1e-6f) same = 0;
    CHECK(same, "one DUB in the chain: a second DELAY passes the sound on untouched");
    /* the chain's DUB quiet: the pad's tail goes on */
    a.feedback = 0.0f; a.mix = 0.0f;
    brk_fx_set_dub(BRK_DUB_CHAIN, &a);
    for (i = 0; i < 3000u * BLOCK; i++) buf[i] = 0.0f;
    dub_run(0, 1u << PAD_DUB, 24u, &peak);
    CHECK(peak > 0.01f && peak <= 1.0f && brk_fx_dub_level(BRK_DUB_PAD) > 0.005f,
          "the pad keeps its own tail after the chain's DUB changes (peak %.3f)", peak);
    dub_burst(4096u);
    dub_run(0, 1u << PAD_DUB, 40u, 0);
    dub_burst(0u);
    pad.freeze = 1u;
    brk_fx_set_dub(BRK_DUB_PAD, &pad);
    dub_run(0, 0u, 12u, 0);
    with = dub_run(0, 0u, 130u, 0);      /* (a loop's peak: the line's 0.34 s) */
    dub_run(0, 0u, 600u, 0);
    without = dub_run(0, 0u, 130u, 0);
    CHECK(with > 0.002f && without > 0.5f * with, "FREEZE holds a pad instance's feedback state (%.4f, 1.7 s on %.4f)",
          with, without);
    with = without;
    a.division = 3u;                     /* the chain's DUB longer (1/4, then 3/8) while the pad's tail is frozen */
    brk_fx_set_dub(BRK_DUB_CHAIN, &a);
    dub_run(0, 0u, 4u, 0);
    a.division = 4u;
    brk_fx_set_dub(BRK_DUB_CHAIN, &a);
    without = dub_run(0, 0u, 130u, 0);
    CHECK(without > 0.9f * with && brk_fx_dub_capped_ms(BRK_DUB_CHAIN) > 0.0f &&
          brk_fx_dub_capped_ms(BRK_DUB_CHAIN) < 529.0f,   /* (3/8 at 170 BPM: six 16ths, 529 ms) */
          "a longer chain DUB is capped, and the pad's frozen tail stays (%.4f of %.4f, chain %.0f ms)",
          without, with, brk_fx_dub_capped_ms(BRK_DUB_CHAIN));
    pad.freeze = 0u;
    brk_fx_set_dub(BRK_DUB_PAD, &pad);
    dub_run(0, 0u, 3000u, 0);
    peak = dub_run(0, 0u, 130u, 0);
    CHECK(brk_fx_dub_available(BRK_DUB_PAD) && peak < 0.1f * without,
          "FREEZE released: the tail dies away (%.5f, frozen %.4f)", peak, without);
    /* no DUB in the chain: ECHO's throws go into the pad's line (the pad itself off) */
    brk_fx_defaults(&p);
    brk_fx_set(&p);
    for (i = 0; i < n; i++)
        ebuf[i] = i < 400u ? 0.5f * sinf(6.2831853f * 440.0f * (float)i / (float)BRK_SR) : 0.0f;
    brk_fx_delay_buffer(line, DUB_POOL);
    with = dub_run(ebuf, 0u, blocks, 0);
    brk_fx_delay_buffer(line, DUB_POOL);
    without = dub_run(0, 0u, blocks, 0);
    CHECK(with > 0.02f && without < 1e-6f, "no chain DUB: ECHO is thrown into the pad's line (%.3f, without %.5f)",
          with, without);
    /* a black key's DELAY: its send into the pad's line */
    for (i = 0; i < n; i++)
        buf[i] = i < 400u ? 0.5f * sinf(6.2831853f * 440.0f * (float)i / (float)BRK_SR) : 0.0f;
    brk_fx_slot_defaults(&v, FXT_DELAY);
    v.mix = 1.0f;
    brk_fxx_defaults(&vx, FXT_DELAY);
    brk_fx_set_fxx(BRK_FX_SLOTS, &vx);
    brk_fx_set_pad(0u, &v, 1u);
    brk_fx_delay_buffer(line, DUB_POOL);
    dub_run(0, 0u, blocks, 0);
    with = peak_of(bl, 2000u, n);
    brk_fx_set_pad(0u, &v, 0u);
    dub_run(0, 0u, 8u, 0);
    brk_fx_delay_buffer(line, DUB_POOL);
    dub_run(0, 0u, blocks, 0);
    without = peak_of(bl, 2000u, n);
    CHECK(with > 0.02f && without < 1e-6f, "a black key's DELAY echoes in the pad's line (%.3f, without %.5f)", with,
          without);
    /* the split: 3/16 for both at 170 BPM fits the FM-1's pool; 1/2 at 40 BPM doesn't, and says what it plays */
    brk_fx_slot_defaults(&p.slot[0], FXT_DELAY); p.slot[0].on = 1u;
    brk_fx_set(&p);
    brk_fx_dub_preset(0u, &a);
    brk_fx_dub_preset(0u, &pad);
    brk_fx_set_dub(BRK_DUB_CHAIN, &a);
    brk_fx_set_dub(BRK_DUB_PAD, &pad);
    dub_run(0, 0u, 2u, 0);
    CHECK(a.division == 2u && brk_fx_dub_capped_ms(BRK_DUB_CHAIN) == 0.0f && brk_fx_dub_capped_ms(BRK_DUB_PAD) == 0.0f,
          "CLASSIC DUB (3/16) at 170 BPM in the chain and on the pad: neither capped (%.0f / %.0f ms)",
          brk_fx_dub_capped_ms(BRK_DUB_CHAIN), brk_fx_dub_capped_ms(BRK_DUB_PAD));
    {   /* below 1/16 the custom ms range is a true time, while 1/16 remains tempo-synced */
        float one, eighty, tenth, sixteenth;
        brk_fx_delay_buffer(line, 7500u); /* about 83 ms per line: 80 ms fits, 1/16 at 170 BPM is capped */
        a.division = BRK_DLY_DIVS;
        brk_fx_set_dub(BRK_DUB_CHAIN, &a);
        dub_run(0, 0u, 2u, 0);
        one = brk_fx_dub_capped_ms(BRK_DUB_CHAIN);
        a.division = BRK_DLY_DIVS + BRK_DUB_MS_COUNT - 2u;
        brk_fx_set_dub(BRK_DUB_CHAIN, &a);
        dub_run(0, 0u, 2u, 0);
        eighty = brk_fx_dub_capped_ms(BRK_DUB_CHAIN);
        a.division = BRK_DLY_DIVS + BRK_DUB_MS_COUNT - 1u;
        brk_fx_set_dub(BRK_DUB_CHAIN, &a);
        dub_run(0, 0u, 2u, 0);
        tenth = brk_fx_dub_capped_ms(BRK_DUB_CHAIN);
        a.division = 0u;
        brk_fx_set_dub(BRK_DUB_CHAIN, &a);
        dub_run(0, 0u, 2u, 0);
        sixteenth = brk_fx_dub_capped_ms(BRK_DUB_CHAIN);
        CHECK(one == 0.0f && eighty == 0.0f && tenth == 0.0f && BRK_DUB_MS[BRK_DUB_MS_COUNT - 1u] == 1u &&
              sixteenth > 80.0f && sixteenth < 88.0f,
              "DUB's 0.1, 1 and 80 ms choices fit below the 1/16 note (%0.0f / %0.0f / %0.0f / %.1f ms capped)",
              tenth, one, eighty, sixteenth);
        brk_fx_delay_buffer(line, DUB_POOL);
    }
    brk_fx_tempo(40.0f);
    pad.division = 5u;                   /* 1/2 at 40 BPM: 3 s */
    brk_fx_set_dub(BRK_DUB_PAD, &pad);
    dub_run(0, 0u, 2u, 0);
    CHECK(brk_fx_dub_capped_ms(BRK_DUB_PAD) > 100.0f && brk_fx_dub_capped_ms(BRK_DUB_PAD) < 697.0f,
          "a time past the pool is capped to the line's share (%.0f ms of 3000)", brk_fx_dub_capped_ms(BRK_DUB_PAD));
    brk_fx_tempo(170.0f);
    /* the pad alone on a long time (6/16), frozen; then a DUB comes into the chain: the pad's line stays where it was */
    brk_fx_defaults(&p);
    brk_fx_set(&p);
    brk_fx_delay_buffer(line, DUB_POOL);
    brk_fx_dub_preset(0u, &pad);
    pad.division = 4u; pad.feedback = 0.7f; pad.mix = 1.0f;
    brk_fx_set_dub(BRK_DUB_PAD, &pad);
    dub_burst(8192u);
    dub_run(0, 1u << PAD_DUB, blocks, 0);
    pad.freeze = 1u;
    brk_fx_set_dub(BRK_DUB_PAD, &pad);
    dub_burst(0u);
    dub_run(0, 0u, 12u, 0);
    with = dub_run(0, 0u, 130u, 0);      /* (a loop's peak: the line's 0.34 s) */
    brk_fx_slot_defaults(&p.slot[1], FXT_DELAY); p.slot[1].on = 1u;
    brk_fx_set(&p);
    brk_fx_dub_preset(5u, &a);
    brk_fx_set_dub(BRK_DUB_CHAIN, &a);
    without = dub_run(0, 0u, 130u, 0);
    CHECK(with > 0.01f && without > 0.9f * with,
          "a chain DUB put in keeps the pad's long frozen tail (%.3f, before %.3f)", without, with);
    pad.freeze = 0u; pad.feedback = 0.0f;
    brk_fx_set_dub(BRK_DUB_PAD, &pad);
    dub_run(0, 0u, 200u, 0);
    /* the chain DUB's MIX is a send (1.11's DELAY): the sound untouched, the echoes and the throws back at full */
    brk_fx_dub_preset(0u, &a);
    a.division = 0u; a.mix = 0.0f; a.duck = 0.0f;
    brk_fx_set_dub(BRK_DUB_CHAIN, &a);
    brk_fx_delay_buffer(line, DUB_POOL);
    for (i = 0; i < n; i++)
        buf[i] = i < 400u ? 0.5f * sinf(6.2831853f * 440.0f * (float)i / (float)BRK_SR) : 0.0f;
    dub_run(0, 0u, blocks, 0);
    with = peak_of(bl, 2000u, n);
    {
        float dry = 0.0f;
        for (i = 0; i < 400u; i++)
            if (fabsf(bl[i] - buf[i]) > dry) dry = fabsf(bl[i] - buf[i]);
        CHECK(with < 1e-6f && dry < 1e-3f, "SEND 0: the sound through untouched, no echoes (%.5f, dry off by %.5f)",
              with, dry);
    }
    brk_fx_delay_buffer(line, DUB_POOL);
    with = dub_run(ebuf, 0u, blocks, 0);
    CHECK(peak_of(bl, 2000u, n) > 0.02f, "SEND 0: an ECHO throw still comes back at full (%.3f)", peak_of(bl, 2000u, n));
    a.mix = 1.0f;
    brk_fx_set_dub(BRK_DUB_CHAIN, &a);
    brk_fx_delay_buffer(line, DUB_POOL);
    dub_run(0, 0u, blocks, 0);
    {
        float dry = 0.0f;
        for (i = 0; i < 400u; i++)
            if (fabsf(bl[i] - buf[i]) > dry) dry = fabsf(bl[i] - buf[i]);
        CHECK(peak_of(bl, 2000u, n) > 0.02f && dry < 1e-3f,
              "SEND full: the dry sound still at full (off by %.5f), the echoes on it (%.3f)", dry, peak_of(bl, 2000u, n));
    }
    {   /* CLASSIC DUB (88 %, DRIVE 25 %) and BROKEN MACHINE (DRIVE 82 %): one loud hit (50 ms at 110 Hz, 0.9) dies away,
         * but its repeats keep their level on the way (DRIVE colours the loop, it neither feeds nor crushes it) */
        static const uint32_t ID[2] = {0u, 11u};
        static const float FLOOR[2] = {0.3f, 0.25f};   /* (the third echo, two passes of 88 % / 82 % feedback: at most
                                                        * ~10 / ~12 dB under the first, the loop's colour included) */
        uint32_t q;
        for (q = 0; q < 2u; q++) {
            float first = 0.0f, third = 0.0f, late = 0.0f, rt;
            uint32_t b, j, at = 40u * BLOCK, T;
            brk_fx_defaults(&p);
            brk_fx_slot_defaults(&p.slot[0], FXT_DELAY); p.slot[0].on = 1u;
            brk_fx_set(&p);
            brk_fx_dub_preset(ID[q], &a);
            a.mix = 1.0f; a.duck = 0.0f; a.mod_depth = 0.0f;
            brk_fx_set_dub(BRK_DUB_CHAIN, &a);
            brk_fx_delay_buffer(line, DUB_POOL);
            rt = 3.0f * 60.0f / (170.0f * 4.0f);   /* (both 3/16: three 16ths at 170 BPM) */
            T = (uint32_t)(rt * (float)BRK_SR);
            for (b = 0; b < (12u * BRK_SR) / BLOCK; b++) {
                for (j = 0; j < BLOCK; j++)
                    buf[j] = b * BLOCK + j >= at && b * BLOCK + j < at + 2205u
                             ? 0.9f * sinf(6.2831853f * 110.0f * (float)(b * BLOCK + j - at) / (float)BRK_SR) : 0.0f;
                brk_fx_process(buf, 0, 0, 0, 0, bl, br, BLOCK, 0u);
                for (j = 0; j < BLOCK; j++) {
                    uint32_t t = b * BLOCK + j;
                    float m = fabsf(bl[j]) > fabsf(br[j]) ? fabsf(bl[j]) : fabsf(br[j]);
                    if (t > at + T / 2u && t < at + T + T / 2u && m > first) first = m;
                    if (t > at + 3u * T - T / 2u && t < at + 3u * T + T / 2u && m > third) third = m;
                    if (t >= 11u * BRK_SR && m > late) late = m;
                }
            }
            CHECK(a.division == 2u && first > 0.05f && third > FLOOR[q] * first && late < 0.01f * first,
                  "%s: one hit's echoes (%.3f, the third %.3f) die away (11 s on %.6f)", BRK_DUB_PRESET_NAME[ID[q]],
                  first, third, late);
        }
    }
    {   /* 1.11's ping-pong: its right side unscaled, FEEDBACK once a left / right pair (echoes 1, 1, f, f, f^2 ...). A
         * migrated 1.11 DELAY plays the DUB at the root of f, so its third echo is still f of its first (f 0.475: a
         * 1.11 slot's p[1] 0.5 at its 95 %) and the tail as long, not f^2 */
        float e1 = 0.0f, e3 = 0.0f;
        uint32_t b, j, at = 40u * BLOCK, T = (uint32_t)(3.0f * 60.0f / (170.0f * 4.0f) * (float)BRK_SR);
        brk_fx_defaults(&p);
        brk_fx_slot_defaults(&p.slot[0], FXT_DELAY); p.slot[0].on = 1u;
        brk_fx_set(&p);
        brk_fx_dub_preset(0u, &a);
        a.division = 2u; a.feedback = sqrtf(0.475f); a.tone = 1.0f; a.mix = 1.0f; a.drive = 0.0f; a.width = 1.0f;
        a.input = a.output = 0.5f; a.mod_rate = a.mod_depth = 0.0f; a.feedback_pan = 0.5f; a.filter_mode = 0u; a.duck = 0.0f;
        brk_fx_set_dub(BRK_DUB_CHAIN, &a);
        brk_fx_delay_buffer(line, DUB_POOL);
        for (b = 0; b < (2u * BRK_SR) / BLOCK; b++) {
            for (j = 0; j < BLOCK; j++)
                buf[j] = b * BLOCK + j >= at && b * BLOCK + j < at + 2205u
                         ? 0.02f * sinf(6.2831853f * 110.0f * (float)(b * BLOCK + j - at) / (float)BRK_SR) : 0.0f;
            brk_fx_process(buf, 0, 0, 0, 0, bl, br, BLOCK, 0u);
            for (j = 0; j < BLOCK; j++) {
                uint32_t t = b * BLOCK + j;
                float m = fabsf(bl[j]) > fabsf(br[j]) ? fabsf(bl[j]) : fabsf(br[j]);
                if (t > at + T / 2u && t < at + T + T / 2u && m > e1) e1 = m;
                if (t > at + 3u * T - T / 2u && t < at + 3u * T + T / 2u && m > e3) e3 = m;
            }
        }
        CHECK(e1 > 0.002f && fabsf(e3 / e1 - 0.475f) < 0.05f,
              "a migrated 1.11 DELAY (0.475) keeps 1.11's pair decay: its third echo %.3f of its first", e3 / e1);
        e1 = e3 = 0.0f;                  /* a 1.11 slot at FEEDBACK 100 % (95 % a pair): the DUB's 249 / 255, SAFE off */
        a.feedback = 249.0f / 255.0f; a.safe = 0u;
        brk_fx_set_dub(BRK_DUB_CHAIN, &a);
        brk_fx_delay_buffer(line, DUB_POOL);
        for (b = 0; b < (2u * BRK_SR) / BLOCK; b++) {
            for (j = 0; j < BLOCK; j++)
                buf[j] = b * BLOCK + j >= at && b * BLOCK + j < at + 2205u
                         ? 0.02f * sinf(6.2831853f * 110.0f * (float)(b * BLOCK + j - at) / (float)BRK_SR) : 0.0f;
            brk_fx_process(buf, 0, 0, 0, 0, bl, br, BLOCK, 0u);
            for (j = 0; j < BLOCK; j++) {
                uint32_t t = b * BLOCK + j;
                float m = fabsf(bl[j]) > fabsf(br[j]) ? fabsf(bl[j]) : fabsf(br[j]);
                if (t > at + T / 2u && t < at + T + T / 2u && m > e1) e1 = m;
                if (t > at + 3u * T - T / 2u && t < at + 3u * T + T / 2u && m > e3) e3 = m;
            }
        }
        CHECK(e1 > 0.002f && e3 / e1 > 0.9f && e3 / e1 < 0.96f,   /* (95 %, less the loop's ~3 % soft() and tone: 1.11's
                                                                   * too; SAFE's 95 % an echo: ~87 %) */
              "a migrated 1.11 DELAY at 100 %% keeps 1.11's 95 %% a pair: its third echo %.3f of its first", e3 / e1);
    }
    brk_fx_delay_buffer(0, 0u);
}

/* the built-in styles: each one loads, has 16 slices and plays them in order straight */
static void test_styles(void)
{
    uint32_t k, bad = 0u;
    for (k = 0; k < brk_synth_count(); k++) {
        int32_t seen, sl[20], i, ok = 1;
        brk_init();
        brk_synth_style(pcm, RATE, k, &brk);
        brk_set_break(&brk);
        brk_tempo((float)brk.bpm_x100 / 100.0f);
        brk_play(1);
        render(buf, brk_step_len_samples() * 16u, &seen, sl, 20);
        for (i = 0; i < 16 && i < seen; i++)
            if (sl[i] != i)
                ok = 0;
        if (!ok || seen < 16 || brk.nslices != 16u || brk.len > 81920u)
            bad++;
    }
    CHECK(!bad && brk_synth_count() >= 5u, "%u styles, %u bad", brk_synth_count(), bad);
}

/* the soundboard: every sound sounds, stays inside -1..1 and ends; the siren holds until let go */

/* the pull-up: the break spins back, then starts again from step 0 */

/* the soundboard through the dub delay: echoes after the sound has stopped */

/* the white keys' own loops (brk_keyset): length, ping-pong, one shot, pitch, and the loop back after */
/* the split (PRD S-030 to S-032): a 2-bar break of 16 slices, the first 8 bar 1 (break A), the rest bar 2 (break B) */
static void split_fresh(void)
{
    fresh(1);
    brk.bars = 2u;                       /* (the synth's bar of 16 slices played as 2 bars: a slice an 8th) */
    brk.split = 8u;
    brk_set_break(&brk);
}
static void steps_over(uint32_t n, int32_t *lo, int32_t *hi)   /* the steps seen in n frames: their range */
{
    uint32_t i = 0;
    *lo = 99;
    *hi = -1;
    while (i < n) {
        brk_status_t st;
        brk_render(buf, BLOCK);
        brk_status(&st);
        if (st.step >= 0 && st.step < *lo)
            *lo = st.step;
        if (st.step > *hi)
            *hi = st.step;
        i += BLOCK;
    }
}
static float rms_of(const float *x, uint32_t n)
{
    double a = 0.0;
    uint32_t i;
    for (i = 0; i < n; i++)
        a += (double)x[i] * (double)x[i];
    return (float)sqrt(a / (double)n);
}

/* the split's sample work (app/dsp/brk_split.c, PRD S-035..S-040) */
static int16_t sp_pcm[40000], sp_ref[40000];
static int16_t sp_herm(const int16_t *x, uint32_t n, float pos)   /* the reference: Hermite read out of place */
{
    uint32_t i = (uint32_t)pos;
    float t = pos - (float)i, xm = (float)x[i ? i - 1u : 0u], x0 = (float)x[i < n ? i : n - 1u];
    float x1 = (float)x[i + 1u < n ? i + 1u : n - 1u], x2 = (float)x[i + 2u < n ? i + 2u : n - 1u];
    float c1 = 0.5f * (x1 - xm), c2 = xm - 2.5f * x0 + 2.0f * x1 - 0.5f * x2, c3 = 0.5f * (x2 - xm) + 1.5f * (x0 - x1);
    int32_t y = (int32_t)(((c3 * t + c2) * t + c1) * t + x0);
    return (int16_t)(y > 32767 ? 32767 : y < -32768 ? -32768 : y);
}
static void test_split_layouts(void)
{
    uint32_t i, k, bad;
    /* B LEADS / MIDDLE: break A repitched in place, shorter and longer, = the same read out of place */
    for (k = 0; k < 2u; k++) {
        uint32_t n = 3000u, m = k ? 4100u : 2300u;
        for (i = 0; i < n; i++)
            sp_ref[i] = sp_pcm[i] = (int16_t)(12000.0f * sinf((float)i * 0.05f) + (float)(i % 7u) * 300.0f);
        brk_sp_resample(sp_pcm, n, m);
        for (bad = 0, i = 0; i < m; i++)
            if (sp_pcm[i] != sp_herm(sp_ref, n, (float)i * ((float)n / (float)m)))
                bad++;
        CHECK(!bad, "repitched in place, %s (%u to %u samples): every sample as read from a copy (%u differ)",
              k ? "longer" : "shorter", n, m, bad);
    }
    /* KEEP PITCH: each slice read at its own speed from its own start; a slice shorter than its place ends in
     * silence, a longer one is cut with a fade */
    {
        uint32_t src[5] = {0u, 1000u, 1600u, 3000u, 4000u}, dst[5] = {0u, 800u, 1700u, 2400u, 3200u};
        static int16_t raw[4000];
        for (i = 0; i < 4000u; i++)
            raw[i] = (int16_t)(8000.0f * sinf((float)i * 0.1f));
        for (i = 0; i < 3200u; i++)
            sp_pcm[i] = 1234;
        brk_sp_chop(sp_pcm, raw, src, dst, 4u, 1.0f);
        for (bad = 0, i = 0; i < 700u; i++)  /* slice 0 (1000 into 800): its own samples, then cut */
            bad += sp_pcm[i] != raw[i];
        for (i = 0; i < 500u; i++)           /* slice 1 (600 into 900) */
            bad += sp_pcm[800u + i] != raw[1000u + i];
        CHECK(!bad, "KEEP PITCH: each slice's own samples from its start, at its own speed (%u differ)", bad);
        for (bad = 0, i = 800u + 600u; i < 1700u; i++)
            bad += sp_pcm[i] != 0;
        CHECK(!bad && abs(sp_pcm[799]) < 200, "a slice shorter than its place: silence after it; a longer one faded out "
              "where its place ends (%d)", sp_pcm[799]);
        brk_sp_chop(sp_pcm, raw, src, dst, 4u, 2.0f);   /* (B PITCH +12: twice as fast, half as long) */
        for (bad = 0, i = 0; i < 400u; i++)
            bad += abs(sp_pcm[i] - raw[2u * i]) > 1;
        CHECK(!bad, "B PITCH +12: the slice read twice as fast (%u differ)", bad);
    }
    /* BEAT 1/4: bar 1 A B A B, bar 2 B A B A, each part on a marker; the markers go with their audio */
    {
        brk_break_t d;
        uint32_t L = 8000u, split, ok = 1u;
        memset(&d, 0, sizeof d);
        for (i = 0; i < L; i++) {
            sp_pcm[i] = 1000;                /* A */
            sp_pcm[L + i] = -1000;           /* B */
        }
        for (k = 0; k < 16u; k++)            /* 8 a bar, on the 8ths */
            d.slice[k] = k * L / 8u;
        d.nslices = 16u;
        d.slice[16] = 2u * L;
        d.split = 8u;
        d.len = 2u * L;
        split = brk_sp_beats(sp_pcm, &d, L, 4u);
        for (k = 0; k < 8u; k++) {           /* the middle of each quarter: A where it should be, B elsewhere */
            int want = (k % 4u) & 1u ? (k < 4u ? -1000 : 1000) : (k < 4u ? 1000 : -1000);
            ok &= sp_pcm[k * L / 4u + L / 8u] == want;
        }
        CHECK(ok, "BEAT 1/4: bar 1 A B A B, bar 2 B A B A");
        CHECK(d.nslices == 16u && split == 8u, "the markers stay 8 a bar (%u, bar 1: %u)", d.nslices, split);
        for (ok = 1u, k = 0; k < 8u; k++) {
            uint32_t at = k * L / 4u, j;
            int has = 0;
            for (j = 0; j < d.nslices; j++)
                has |= d.slice[j] == at;
            ok &= (uint32_t)has;
        }
        CHECK(ok, "every quarter starts on a marker");
        CHECK(abs(sp_pcm[L / 4u - 1u]) < 40 && sp_pcm[L / 4u - BRK_SP_FADE - 1u] == 1000,
              "the seams fade out (%d before the part's end, %d at it)", sp_pcm[L / 4u - BRK_SP_FADE - 1u],
              sp_pcm[L / 4u - 1u]);
    }
    /* ROLES SNARES: A's snares swap with B's, the k-th with the k-th; one left over takes one swapped */
    {
        brk_break_t d;
        uint8_t ro[BRK_MAX_SLICES];
        uint32_t L = 8000u;
        memset(&d, 0, sizeof d);
        memset(ro, 0, sizeof ro);
        for (k = 0; k < 16u; k++) {
            d.slice[k] = k * L / 8u;
            for (i = 0; i < L / 8u; i++)
                sp_pcm[k * L / 8u + i] = (int16_t)(100 * (int)k + 7);   /* each slice its own value */
        }
        d.nslices = 16u;
        d.slice[16] = 2u * L;
        ro[1] = ro[3] = ro[5] = 1u << ROLE_SNARE;   /* A: three snares */
        ro[10] = 1u << ROLE_SNARE;                   /* B: one */
        ro[0] = ro[8] = 1u << ROLE_KICK;
        brk_sp_roles(sp_pcm, &d, 8u, 1u << ROLE_SNARE, ro);
        CHECK(sp_pcm[1u * L / 8u + 10u] == 1007 && sp_pcm[10u * L / 8u + 10u] == 107,
              "ROLES SNARES: A's first snare and B's swap (%d, %d)", sp_pcm[1u * L / 8u + 10u], sp_pcm[10u * L / 8u + 10u]);
        CHECK(sp_pcm[3u * L / 8u + 10u] == 1007 && sp_pcm[5u * L / 8u + 10u] == 1007,
              "A's snares left over play B's too (%d, %d)", sp_pcm[3u * L / 8u + 10u], sp_pcm[5u * L / 8u + 10u]);
        CHECK(sp_pcm[10u] == 7 && sp_pcm[8u * L / 8u + 10u] == 807 && sp_pcm[2u * L / 8u + 10u] == 207,
              "the kicks and the rest stay where they were");
    }
    /* B's level: AUTO matches A's mean level; a dB setting scales it */
    {
        uint32_t L = 4000u;
        for (i = 0; i < L; i++) {
            sp_pcm[i] = (int16_t)(i & 1u ? 1000 : -1000);
            sp_pcm[L + i] = (int16_t)(i & 1u ? 250 : -250);
        }
        brk_sp_level(sp_pcm, L, BRK_SP_AUTO);
        CHECK(abs(sp_pcm[L + 1u] - 1000) <= 2, "B LEVEL AUTO: B matched to A (%d, A 1000)", sp_pcm[L + 1u]);
        brk_sp_level(sp_pcm, L, -6);
        CHECK(abs(sp_pcm[L + 1u] - 501) <= 4, "B LEVEL -6 dB: half (%d)", sp_pcm[L + 1u]);
    }
}

static void test_split(void)
{
    uint32_t sl = brk_step_len_samples(), i;
    int32_t lo, hi, seen, sls[64], ok;
    brk_status_t st;
    float both, one;
    /* one half alone: from the next bar line the loop rounds bar 1 only, its slices those of the first half */
    split_fresh();
    brk_play(1);
    brk_half(0);
    render(buf, sl * 16u, 0, 0, 0);      /* (to the first bar line) */
    steps_over(sl * 48u, &lo, &hi);
    CHECK(lo == 0 && hi == 15, "HALF 1: three bars on steps %d..%d (0..15)", lo, hi);
    render(buf, sl * 32u, &seen, sls, 64);
    for (ok = 1, i = 1; i < (uint32_t)seen; i++)
        if (sls[i] < 0 || sls[i] >= 8)
            ok = 0;
    CHECK(ok && seen > 20, "and only the first half's slices sound");
    /* the second half asked for mid-bar: it waits for the bar line */
    render(buf, sl * 4u + sl / 2u, 0, 0, 0);
    brk_status(&st);
    brk_half(1);
    {
        int32_t at = st.step;
        steps_over(sl * (uint32_t)(15 - at), &lo, &hi);
        CHECK(hi <= 15, "HALF 2 asked mid-bar (step %d): bar 1 plays out (up to %d)", at, hi);
    }
    render(buf, sl, 0, 0, 0);            /* (over the bar line) */
    steps_over(sl * 33u, &lo, &hi);
    CHECK(lo == 16 && hi == 31, "then bar 2 alone: steps %d..%d (16..31)", lo, hi);
    brk_status(&st);
    CHECK(st.half == 1, "the status says half 2 (%d)", st.half);
    /* the generator's slices fold into the half */
    {
        brk_gen_t g = {0.9f, 0.0f, 0.0f, 0.0f, 0u};
        brk_gen(&g);
        render(buf, sl * 64u, &seen, sls, 64);
        for (ok = 1, i = 1; i < (uint32_t)seen; i++)
            if (sls[i] >= 0 && sls[i] < 8)
                ok = 0;
        CHECK(ok && seen > 20, "COMPLEXITY's jumps stay in half 2");
        g.complexity = 0.0f;
        brk_gen(&g);
    }
    /* both again */
    brk_half(-1);
    steps_over(sl * 80u, &lo, &hi);
    CHECK(lo == 0 && hi == 31, "both halves again: steps %d..%d", lo, hi);
    /* the PHRASE (split MODE PHRASE): A A A B, bar by bar from PLAY, with no half latched */
    split_fresh();
    brk_phrase(0x8u, 4u);
    brk_play(1);
    {
        int32_t bars[12], last = -1;
        uint32_t k = 0u, guard = 0u;
        while (k < 12u && guard++ < 4000u) {     /* the half each bar line lands in */
            brk_render(buf, BLOCK);
            brk_status(&st);
            if (st.step != last && st.step >= 0 && !(st.step % 16)) {
                bars[k++] = st.step / 16;
                if (k == 8u)
                    brk_half(1);         /* a latched half wins, from the next bar line */
            }
            last = st.step;
        }
        CHECK(k == 12u && bars[0] == 0 && bars[1] == 0 && bars[2] == 0 && bars[3] == 1 && bars[4] == 0 &&
              bars[5] == 0 && bars[6] == 0 && bars[7] == 1, "PHRASE AAAB: bars %d %d %d %d %d %d %d %d (0 0 0 1 0 0 0 1)",
              bars[0], bars[1], bars[2], bars[3], bars[4], bars[5], bars[6], bars[7]);
        CHECK(bars[9] == 1 && bars[10] == 1 && bars[11] == 1, "a half latched wins over the phrase (%d %d %d)",
              bars[9], bars[10], bars[11]);
        brk_half(-1);
        brk_phrase(0u, 0u);
        steps_over(sl * 64u, &lo, &hi);
        CHECK(lo == 0 && hi == 31, "PHRASE off: both halves again (steps %d..%d)", lo, hi);
    }
    brk_play(0);
    /* no split: the half asked for does nothing */
    fresh(1);
    brk.bars = 2u;
    brk_set_break(&brk);
    brk_play(1);
    brk_half(0);
    steps_over(sl * 80u, &lo, &hi);
    CHECK(lo == 0 && hi == 31, "no split: HALF ignored (steps %d..%d)", lo, hi);

    /* layers, stopped: a key in each half sounds together */
    split_fresh();
    brk_key(2, 1);
    render(buf, sl * 2u, 0, 0, 0);
    one = rms_of(buf, sl * 2u);
    brk_key(11, 1);
    render(buf, sl * 2u, 0, 0, 0);
    both = rms_of(buf, sl * 2u);
    brk_status(&st);
    CHECK(st.key == 2 && st.layer == 11, "a key in each half: key %d loops, %d layers", st.key, st.layer);
    CHECK(both > one * 1.15f, "and both sound (rms %.4f, one alone %.4f)", both, one);
    CHECK(st.layer_lo == (float)brk.slice[11] && st.layer_pos >= 0.0f, "the layer loops its own window (from %.0f)",
          st.layer_lo);
    brk_key(5, 1);                       /* the first half again: it takes over that half, the layer stays */
    render(buf, sl, 0, 0, 0);
    brk_status(&st);
    CHECK(st.key == 5 && st.layer == 11, "a second key in half 1 takes it over (key %d, layer %d)", st.key, st.layer);
    brk_key(13, 1);
    render(buf, sl, 0, 0, 0);
    brk_status(&st);
    CHECK(st.key == 5 && st.layer == 13, "and one in half 2 the layer (key %d, layer %d)", st.key, st.layer);
    brk_key(13, 0);
    render(buf, sl, 0, 0, 0);
    brk_status(&st);
    CHECK(st.layer == 11, "the layer let go: 11, still held, takes it again (%d)", st.layer);
    brk_key(11, 0);
    brk_key(5, 0);
    brk_key(2, 0);
    render(buf, sl * 4u, 0, 0, 0);
    brk_status(&st);
    CHECK(st.key == -1 && st.layer == -1 && render(buf, BLOCK, 0, 0, 0) == 0.0f, "all let go: quiet");
    /* playing: the layer lands on the snap too, over the key looping */
    split_fresh();
    brk_play(1);
    render(buf, sl / 2u, 0, 0, 0);
    brk_key(1, 1);
    render(buf, sl * 2u, 0, 0, 0);
    brk_key(12, 1);
    brk_status(&st);
    CHECK(st.layer == -1, "playing: the layer waits for its snap");
    render(buf, sl * 3u, 0, 0, 0);
    brk_status(&st);
    CHECK(st.key == 1 && st.layer == 12, "then layers (key %d, layer %d)", st.key, st.layer);
    brk_key(1, 0);
    render(buf, sl * 3u, 0, 0, 0);
    brk_status(&st);
    CHECK(st.key == -1 && st.layer == 12, "the key let go, the layer loops on over the loop (%d)", st.layer);
    brk_key(12, 0);
    /* no split: the last key wins, as ever */
    fresh(1);
    brk_key(2, 1);
    brk_key(11, 1);
    render(buf, sl, 0, 0, 0);
    brk_status(&st);
    CHECK(st.key == 11 && st.layer == -1, "no split: the last key wins (key %d, layer %d)", st.key, st.layer);
    brk_key(2, 0);
    brk_key(11, 0);
}

static void test_key_loops(void)
{
    brk_keyset_t k;
    brk_status_t st;
    uint32_t sl = brk_step_len_samples(), i;
    float peak, p0;
    int rev_seen[2] = {0, 0};
    /* 4 slices (= 4 16ths of a 1-bar break), stopped: it restarts every 4 steps on the tempo */
    fresh(1);
    brk_keyset_defaults(&k);
    k.len = 5u;
    brk_keyset(2u, &k);
    brk_key(2, 1);
    render(buf, sl * 9u / 2u, 0, 0, 0);
    brk_status(&st);
    CHECK(st.key == 2 && st.key_n == 1u, "a held key loops (key %d, %u repeats after 4.5 steps)", st.key, st.key_n);
    CHECK(st.key_phase > 0.05f && st.key_phase < 0.25f, "and is an eighth into its second repeat (%.2f)", st.key_phase);
    CHECK(st.slice == 2 && st.pos >= (float)brk.slice[2] && st.pos < (float)brk.slice[6], "inside its 4-slice window");
    brk_key(2, 0);
    render(buf, sl * 5u, 0, 0, 0);
    brk_status(&st);
    CHECK(st.key == -1 && render(buf, BLOCK, 0, 0, 0) == 0.0f, "let go (stopped): it ends with its window");
    /* the jungle chops on a 2-bar break of 16 slices (an 8th each, as the bank's): 1.5 slices restart every 3 16ths
     * (3/16), 3 every 6 (3/8) */
    {
        static const uint8_t LEN[2] = {8u, 9u};
        static const uint32_t N[2] = {2u, 1u};
        static const float PH[2] = {1.0f / 3.0f, 1.0f / 6.0f};
        for (i = 0; i < 2u; i++) {
            fresh(1);
            brk.bars = 2u;               /* (the synth's bar of 16 slices played as 2 bars: a slice an 8th) */
            brk_set_break(&brk);
            brk_keyset_defaults(&k);
            k.len = LEN[i];
            brk_keyset(3u, &k);
            brk_key(3, 1);
            render(buf, sl * 7u, 0, 0, 0);
            brk_status(&st);
            CHECK(st.key == 3 && st.key_n == N[i] && fabsf(st.key_phase - PH[i]) < 0.06f,
                  "length %s: %u repeats in 7 16ths, %.2f into the next", i ? "3/8" : "3/16", st.key_n, st.key_phase);
            brk_key(3, 0);
        }
    }
    /* ping-pong: every other repeat backwards */
    fresh(1);
    brk_keyset_defaults(&k);
    k.mode = KEY_PINGPONG;
    brk_keyset(5u, &k);
    brk_key(5, 1);
    for (i = 0; i < 6u; i++) {
        render(buf, sl / 2u, 0, 0, 0);
        brk_status(&st);
        rev_seen[st.key_rev ? 1 : 0] |= 1 << (st.key_n & 1u);
        render(buf, sl / 2u, 0, 0, 0);
    }
    CHECK(rev_seen[0] == 1 && rev_seen[1] == 2, "ping-pong: even repeats forwards, odd ones backwards (%d %d)",
          rev_seen[0], rev_seen[1]);
    brk_key(5, 0);
    /* one shot: once through, then quiet while still held */
    fresh(1);
    brk_keyset_defaults(&k);
    k.mode = KEY_ONESHOT;
    brk_keyset(4u, &k);
    brk_key(4, 1);
    peak = render(buf, sl, 0, 0, 0);
    render(buf, sl / 4u, 0, 0, 0);
    CHECK(peak > 0.05f && render(buf, sl * 2u, 0, 0, 0) < 0.001f, "one shot: plays (%.2f), then quiet while held", peak);
    k.mode = KEY_LOOP;                   /* turned back to a loop while held: it loops again */
    brk_keyset(4u, &k);
    render(buf, sl, 0, 0, 0);
    CHECK(render(buf, sl, 0, 0, 0) > 0.05f, "a one shot turned back to a loop while held loops again");
    brk_key(4, 0);
    /* pitch: +12 runs through the break twice as fast */
    fresh(1);
    brk_key(0, 1);
    render(buf, BLOCK, 0, 0, 0);
    brk_status(&st);
    p0 = st.pos;
    render(buf, BLOCK * 4u, 0, 0, 0);
    brk_status(&st);
    p0 = st.pos - p0;
    brk_key(0, 0);
    fresh(1);
    brk_keyset_defaults(&k);
    k.pitch = 12;
    brk_keyset(0u, &k);
    brk_key(0, 1);
    render(buf, BLOCK, 0, 0, 0);
    brk_status(&st);
    peak = st.pos;
    render(buf, BLOCK * 4u, 0, 0, 0);
    brk_status(&st);
    CHECK(fabsf((st.pos - peak) / p0 - 2.0f) < 0.05f, "a key's +12 plays at twice the speed (%.2f)", (st.pos - peak) / p0);
    brk_key(0, 0);
    /* playing: a whole-bar loop from slice 8 owns the voice; let go, the loop takes over at the next slice */
    {
        int32_t seen, sls[40], ok = 1;
        fresh(1);
        brk_keyset_defaults(&k);
        k.len = 7u;                      /* 16 slices: the whole bar */
        brk_keyset(8u, &k);
        brk_play(1);
        render(buf, sl / 2u, 0, 0, 0);
        brk_key(8, 1);
        render(buf, sl * 20u, &seen, sls, 40);
        brk_status(&st);
        for (i = 1; i < (uint32_t)seen; i++)
            if (sls[i] != 8)
                ok = 0;
        CHECK(ok && st.key == 8 && st.key_n == 1u, "playing, a 1-bar key loop holds for 20 steps (repeats %u)", st.key_n);
        brk_key(8, 0);
        render(buf, sl * 2u, &seen, sls, 40);
        brk_status(&st);
        CHECK(st.key == -1 && st.slice != 8, "let go, the loop plays on (slice %d)", st.slice);
    }
}

/* MIDI clock: 24 straight ticks a beat out (swing or not); in, the loop eases onto an outside clock's 16ths */
static void test_clock(void)
{
    uint16_t off[64];
    uint32_t sl = brk_step_len_samples(), t, n, total, k, last = 0, bad = 0;
    int pass;
    for (pass = 0; pass < 2; pass++) {
        fresh(1);
        brk_swing(pass ? 0.66f : 0.5f);
        brk_play(1);
        total = 0;
        for (t = 0; t < sl * 16u; t += 64u) {   /* one bar */
            brk_render(buf, 64);
            n = brk_clock_ticks(off, 64);
            for (k = 0; k < n; k++) {
                uint32_t at = t + off[k];
                if (at >= sl * 16u)
                    break;               /* (the next bar's first) */
                if (total && (at - last > sl / 6u + 2u || at - last < sl / 6u - 2u))
                    bad++;
                last = at;
                total++;
            }
        }
        CHECK(total == 96u && !bad, "clock out: %u ticks a bar (96), %u uneven%s", total, bad, pass ? ", with swing" : "");
    }
    /* In: 24-PPQN phase lock. A clock starting 0.4 of a 16th late must pull the loop
     * onto the grid within two beats, without waiting for a bar or snapping its sample cursor. */
    {
        uint32_t ext0 = sl * 2u / 5u, beat = sl * 4u, nb = 0u, at;
        int32_t last_step = -9, d = 99999;
        brk_status_t st;
        fresh(1);
        brk_play(1);
        for (t = 0; t < beat * 3u; t += 16u) {
            at = ext0 + (uint32_t)((float)nb * (float)sl / 6.0f);
            while (t >= at) {             /* every incoming MIDI clock edge, 24 per quarter note */
                brk_sync(nb, (float)(t - at));
                nb++;
                at = ext0 + (uint32_t)((float)nb * (float)sl / 6.0f);
            }
            brk_render(buf, 16);
            brk_status(&st);
            if (st.step != last_step) {
                last_step = st.step;
                if (t > beat * 2u) {      /* first local step boundary after two external beats */
                    int32_t rel = (int32_t)((t + 16u - ext0) % sl);
                    if (rel > (int32_t)sl / 2)
                        rel -= (int32_t)sl;
                    d = rel;
                    break;
                }
            }
        }
        CHECK(d > -48 && d < 48, "clock in: 24-PPQN PLL locks within two beats (%d samples off, was %u)", d, ext0);
    }
    /* far off: it jumps to where the clock is */
    {
        brk_status_t st;
        fresh(1);
        brk_play(1);
        render(buf, sl * 3u + sl / 2u, 0, 0, 0);
        brk_sync(240u, 0.0f);
        render(buf, sl / 2u, 0, 0, 0);
        brk_status(&st);
        CHECK(st.step == 40 % 16, "clock in, far off: the loop jumps to the clock's 16th (step %d, want %d)", st.step, 40 % 16);
        render(buf, sl * 3u / 4u, 0, 0, 0);
        brk_status(&st);
        CHECK(st.step == 41 % 16, "clock in, far off: the next 16th at its time (step %d, want %d)", st.step, 41 % 16);
    }
    /* swing is kept under an outside clock: its ticks are straight, the pairs of 16ths are not */
    {
        uint32_t beat = sl * 4u, nb = 0u, at = 0u, was = 0u, begun = 0u, n = 0u;
        float even = 0.0f;
        brk_status_t st;
        fresh(1);
        brk_swing(0.66f);
        brk_play(1);
        for (t = 0; t < beat * 12u; t += 16u) {
            while (t >= at) {
                brk_sync(nb, (float)(t - at));
                nb++;
                at = (uint32_t)((float)nb * (float)sl / 6.0f);
            }
            brk_render(buf, 16);
            brk_status(&st);
            if (st.steps != was) {
                if (was && !(st.steps & 1u) && t > beat * 4u) {   /* (an even 16th over: how long it was) */
                    even += (float)(t - begun);
                    n++;
                }
                was = st.steps;
                begun = t;
            }
        }
        even = n ? even / ((float)n * (float)sl) : 0.0f;
        CHECK(even > 1.31f && even < 1.33f, "clock in: SWING 66 kept (the even 16th %.3f of a straight one, want 1.32)", (double)even);
        brk_swing(0.5f);
    }
}

/* pitch, KEEP LENGTH: a 1 kHz tone pitched +12 plays at 2 kHz, but the voice runs at its own speed */
static void test_keep_length(void)
{
    static brk_break_t tone;
    uint32_t i, n = 22050u, zc[2], mode;
    float adv[2];
    for (i = 0; i < n; i++)
        pcm[i] = (int16_t)(12000.0f * sinf(6.2831853f * (float)i * (1000.0f / 22050.0f)));
    for (mode = 0; mode < 2u; mode++) {
        brk_status_t st;
        float p0;
        uint32_t k;
        brk_init();
        tone.pcm = pcm;
        tone.len = n;
        tone.rate = 22050u;
        tone.bpm_x100 = 12000u;
        tone.bars = 1u;
        tone.nslices = 1u;
        tone.slice[0] = 0u;
        tone.slice[1] = n;
        brk_set_break(&tone);
        brk_tempo(120.0f);
        brk_pitch(12.0f);
        brk_pitch_mode((int)mode, 30.0f);
        brk_key(0, 1);
        render(buf, 4096u, 0, 0, 0);
        brk_status(&st);
        p0 = st.pos;
        render(buf, 8192u, 0, 0, 0);
        brk_status(&st);
        adv[mode] = (st.pos - p0) / (8192.0f * 0.5f);   /* 1: the voice at its own speed (22.05 kHz into 44.1) */
        for (k = 1, zc[mode] = 0; k < 8192u; k++)
            if ((buf[k - 1] < 0.0f) != (buf[k] < 0.0f))
                zc[mode]++;
        brk_key(0, 0);
    }
    brk_pitch(0.0f);
    brk_pitch_mode(0, 30.0f);
    CHECK(adv[0] > 1.9f && adv[0] < 2.1f && zc[0] > 700u && zc[0] < 790u,
          "pitch SPEED: +12 runs twice as fast (%.2f) at 2 kHz (%u crossings)", adv[0], zc[0]);
    CHECK(adv[1] > 0.95f && adv[1] < 1.05f && zc[1] > 690u && zc[1] < 800u,
          "pitch KEEP LENGTH: +12 runs at its own speed (%.2f) but sounds at 2 kHz (%u crossings)", adv[1], zc[1]);
}

/* pitch RESAMPLE: a tempo change moves the anchor (the loop stays on the grid) but the break keeps its own pitch */
static void test_resample(void)
{
    static brk_break_t tone;
    static const float TEMPO[3] = {120.0f, 180.0f, 180.0f};
    static const int MODE[3] = {1, 0, 2};            /* keep length, speed, resample */
    uint32_t i, c, n = 22050u, zc[3];
    float adv[3];
    for (i = 0; i < n; i++)
        pcm[i] = (int16_t)(12000.0f * sinf(6.2831853f * (float)i * (1000.0f / 22050.0f)));
    for (c = 0; c < 3u; c++) {
        brk_status_t st;
        float p0;
        uint32_t k;
        brk_init();
        tone.pcm = pcm;
        tone.len = n;
        tone.rate = 22050u;
        tone.bpm_x100 = 12000u;                      /* the break was played at 120 BPM */
        tone.bars = 1u;
        tone.nslices = 1u;
        tone.slice[0] = 0u;
        tone.slice[1] = n;
        brk_set_break(&tone);
        brk_tempo(TEMPO[c]);
        brk_pitch(0.0f);
        brk_pitch_mode(MODE[c], 30.0f);
        brk_key(0, 1);
        render(buf, 4096u, 0, 0, 0);
        brk_status(&st);
        p0 = st.pos;
        render(buf, 8192u, 0, 0, 0);
        brk_status(&st);
        adv[c] = (st.pos - p0) / (8192.0f * 0.5f);   /* 1: the break's own speed */
        for (k = 1, zc[c] = 0; k < 8192u; k++)
            if ((buf[k - 1] < 0.0f) != (buf[k] < 0.0f))
                zc[c]++;
        brk_key(0, 0);
    }
    brk_pitch_mode(0, 30.0f);
    CHECK(adv[0] > 0.95f && adv[0] < 1.05f && zc[0] > 340u && zc[0] < 400u,
          "pitch KEEP LENGTH at 120 BPM: the anchor at the tempo (%.2f), 1 kHz (%u crossings)", adv[0], zc[0]);
    CHECK(adv[1] > 1.45f && adv[1] < 1.55f && zc[1] > 520u && zc[1] < 600u,
          "pitch SPEED at 180 BPM: the anchor faster (%.2f) and the pitch higher (%u crossings)", adv[1], zc[1]);
    CHECK(adv[2] > 1.45f && adv[2] < 1.55f && zc[2] > 340u && zc[2] < 400u,
          "pitch RESAMPLE at 180 BPM: the anchor follows the tempo (%.2f) but the pitch stays 1 kHz (%u crossings)", adv[2], zc[2]);
}

/* Zeptocore-style Stretch: source position advances slowly while grain read speed (and pitch) stays fixed. */
static void test_stretch(void)
{
    static brk_break_t tone;
    uint32_t i, n = 22050u, crossings = 0u;
    float advance;
    brk_status_t st;
    brk_padset_t pads;
    for (i = 0; i < n; i++)
        pcm[i] = (int16_t)(12000.0f * sinf(6.2831853f * (float)i * (1000.0f / 22050.0f)));
    brk_init();
    tone.pcm = pcm;
    tone.len = n;
    tone.rate = 22050u;
    tone.bpm_x100 = 12000u;
    tone.bars = 1u;
    tone.nslices = 1u;
    tone.slice[0] = 0u;
    tone.slice[1] = n;
    brk_set_break(&tone);
    brk_tempo(120.0f);
    brk_pitch(12.0f);                    /* Stretch must preserve source pitch, not inherit pitch-shift */
    brk_pitch_mode(0, 30.0f);        /* Stretch must override SPEED's repitch too */
    brk_padset_defaults(&pads);
    pads.dbl_rate = 6u;                 /* the pad's 8x setting */
    brk_padset(&pads);
    brk_half_mode(2);                   /* STRETCH is mode 2 of the Half-Speed pad */
    brk_pad(PAD_HALF, 1);
    brk_key(0, 1);
    render(buf, 4096u, 0, 0, 0);         /* let the per-voice ratio ramp settle */
    brk_status(&st);
    {
        float start = st.pos;
        render(buf, 8192u, 0, 0, 0);
        brk_status(&st);
        advance = (st.pos - start) / (8192.0f * 0.5f);
    }
    for (i = 1; i < 8192u; i++)
        if ((buf[i - 1] < 0.0f) != (buf[i] < 0.0f))
            crossings++;
    CHECK(advance > 0.11f && advance < 0.14f,
          "8x Stretch advances the source at one eighth speed (%.3f)", advance);
    CHECK(crossings > 250u && crossings < 500u,
          "8x Stretch preserves the 1 kHz source pitch despite +12 pitch setting (%u crossings)", crossings);
    brk_pad(PAD_HALF, 0);               /* release: back to the break's own speed, by itself */
    render(buf, 4096u, 0, 0, 0);
    brk_status(&st);
    {
        float start = st.pos;
        render(buf, 2048u, 0, 0, 0);
        brk_status(&st);
        advance = (st.pos - start) / (2048.0f * 0.5f);
    }
    CHECK(advance > 1.9f && advance < 2.1f,   /* (SPEED, +12: twice as fast) */
          "releasing HALF SPEED ends the Stretch (%.3f)", advance);
    brk_key(0, 0);
}

/* the gate: at 25 % each slice of the loop sounds for a quarter of its length, then it is quiet until the next */
static void test_gate(void)
{
    uint32_t sl, i;
    float early[2], late[2];
    int g;
    for (g = 0; g < 2; g++) {
        fresh(1);                        /* 1 bar, 16 slices: a slice a step */
        sl = brk_step_len_samples();     /* (at fresh's tempo) */
        brk_gate(g ? 0.25f : 1.0f);
        brk_play(1);
        render(buf, sl * 4u, 0, 0, 0);   /* into step 4 */
        early[g] = late[g] = 0.0f;
        for (i = 0; i < 4u; i++) {       /* in each of the next steps: its first fifth, and its second half */
            render(buf, sl, 0, 0, 0);
            {
                uint32_t k;
                for (k = 0; k < sl / 5u; k++)
                    if (fabsf(buf[k]) > early[g])
                        early[g] = fabsf(buf[k]);
                for (k = sl / 2u; k < sl; k++)
                    if (fabsf(buf[k]) > late[g])
                        late[g] = fabsf(buf[k]);
            }
        }
    }
    brk_gate(1.0f);
    CHECK(early[1] > early[0] * 0.8f && late[1] < 0.002f && late[0] > 0.01f,
          "gate 25%%: each slice's start sounds (%.3f), its second half is quiet (%.4f; ungated %.3f)",
          early[1], late[1], late[0]);
}

/* the gate at 0: the loop is silent to the last sample, and what is played over it sounds: a tapped key whole, to its
 * window's end and no further, not cut by the loop's next slice; a held one round; a role hit; a roll from its first
 * hit; SCRATCH's record. Turned up again the loop is back */
static float gate0_peak(uint32_t from, uint32_t to)
{
    float m = 0.0f;
    for (; from < to; from++)
        if (fabsf(buf[from]) > m)
            m = fabsf(buf[from]);
    return m;
}
static void test_gate_silent(void)
{
    uint32_t sl, i;
    float quiet, faded, back, low, held = 1.0f, hit, after;
    brk_keyset_t ks;
    brk_padset_t ps;
    fresh(1);                            /* 1 bar, 16 slices: a slice a step */
    sl = brk_step_len_samples();
    brk_gate(0.0f);
    brk_play(1);
    render(buf, sl * 16u, 0, 0, 0);
    quiet = gate0_peak(0u, sl * 16u);
    brk_gate(1.0f);
    render(buf, sl * 4u, 0, 0, 0);
    back = gate0_peak(sl * 2u, sl * 4u);
    brk_gate(0.0f);                      /* turned down while it plays: gone from the next slice on */
    render(buf, sl * 8u, 0, 0, 0);
    faded = gate0_peak(sl * 2u, sl * 8u);
    CHECK(quiet == 0.0f && faded == 0.0f && back > 0.05f,
          "gate 0: the loop is silent (%.6f, turned down %.6f), and back when it is up (%.3f)", quiet, faded, back);

    brk_keyset_defaults(&ks);            /* a key of four slices, tapped: whole over the silent loop's steps, then quiet */
    ks.len = 5u;
    brk_keyset(4, &ks);
    brk_key(4, 1);
    brk_key(4, 0);
    render(buf, sl * 8u, 0, 0, 0);
    low = 1.0f;                          /* its quietest step */
    for (i = 1u; i < 4u; i++)
        if (gate0_peak(i * sl, i * sl + sl) < low)
            low = gate0_peak(i * sl, i * sl + sl);
    after = gate0_peak(sl * 6u, sl * 8u);
    CHECK(low > 0.02f && after == 0.0f, "gate 0: a tapped key sounds to its window's end (%.3f), then quiet (%.6f)", low, after);
    brk_keyset_defaults(&ks);
    brk_keyset(4, &ks);

    brk_key(4, 1);                       /* held: it loops; let go: quiet */
    render(buf, sl * 2u, 0, 0, 0);
    render(buf, sl * 8u, 0, 0, 0);
    for (i = 0; i < 8u; i++)
        if (gate0_peak(i * sl, i * sl + sl) < held)
            held = gate0_peak(i * sl, i * sl + sl);
    brk_key(4, 0);
    render(buf, sl * 6u, 0, 0, 0);
    after = gate0_peak(sl * 2u, sl * 6u);
    CHECK(held > 0.05f && after == 0.0f, "gate 0: a held key loops (%.3f), let go it is quiet (%.6f)", held, after);

    {   /* a role hit (MIDI's drum notes): its slice */
        uint8_t roles[BRK_MAX_SLICES] = {0};
        roles[0] = 1u << ROLE_KICK;
        brk_roles(roles, 16u);
        brk_role_hit(0u);
        render(buf, sl * 6u, 0, 0, 0);
        hit = gate0_peak(0u, sl / 2u);
        after = gate0_peak(sl * 2u, sl * 6u);
        CHECK(hit > 0.05f && after == 0.0f, "gate 0: a role hit sounds (%.3f), then quiet (%.6f)", hit, after);
    }

    brk_padset_defaults(&ps);
    brk_padset(&ps);
    brk_pad(PAD_ROLL8, 1);           /* a roll: from its first hit, quiet after it */
    render(buf, sl + sl / 2u, 0, 0, 0);
    hit = gate0_peak(0u, sl + sl / 2u);
    render(buf, sl * 4u, 0, 0, 0);
    brk_pad(PAD_ROLL8, 0);
    render(buf, sl * 6u, 0, 0, 0);
    after = gate0_peak(sl * 3u, sl * 6u);
    CHECK(hit > 0.05f && after == 0.0f, "gate 0: a roll sounds from its first hit (%.3f), then quiet (%.6f)", hit, after);

    ps.stop_mode = STOP_SCRATCH;         /* SCRATCH: the record under the hand */
    brk_padset(&ps);
    brk_pad(PAD_TAPESTOP, 1);
    hit = 0.0f;
    for (i = 0; i < 24u; i++) {
        brk_jog(i / 6u & 1u ? -2 : 2);
        render(buf, sl / 4u, 0, 0, 0);
        if (gate0_peak(0u, sl / 4u) > hit)
            hit = gate0_peak(0u, sl / 4u);
    }
    brk_pad(PAD_TAPESTOP, 0);
    render(buf, sl * 24u, 0, 0, 0);
    after = gate0_peak(sl * 20u, sl * 24u);
    CHECK(hit > 0.02f && after == 0.0f, "gate 0: SCRATCH plays the record (%.3f), then quiet (%.6f)", hit, after);
    brk_padset_defaults(&ps);
    brk_padset(&ps);
    brk_play(0);
    brk_gate(1.0f);
}

/* a break change (ALGORITHM): muted, the break runs on silent; the next one swapped in waits for the next step,
 * then sounds; stopped, it is in at once */
static void test_swap(void)
{
    static int16_t pcm2[200000];
    static brk_break_t b2;
    uint32_t sl;
    float pk;
    fresh(1);
    brk_synth_break(pcm2, RATE, BPM, 1u, &b2);
    sl = brk_step_len_samples();
    brk_play(1);
    render(buf, sl * 3u + sl / 4u, 0, 0, 0);     /* a quarter into step 3 */
    brk_mute(1);
    render(buf, 512u, 0, 0, 0);                   /* (the fade: two renders) */
    pk = render(buf, sl / 4u, 0, 0, 0);
    CHECK(pk < 1e-4f, "muted: silent (%.5f)", pk);
    brk_swap_break(&b2);
    render(buf, sl / 8u, 0, 0, 0);
    CHECK(brk_get_break() == &brk, "the new break waits for the next step");
    pk = render(buf, sl, 0, 0, 0);                /* past step 4's start */
    CHECK(brk_get_break() == &b2 && pk > 0.01f, "in on the next step, and sounding (%.3f)", pk);
    brk_play(0);
    render(buf, 1024u, 0, 0, 0);
    brk_swap_break(&brk);
    render(buf, 256u, 0, 0, 0);
    CHECK(brk_get_break() == &brk, "stopped: in at once");
}

/* the snap: where a key pressed while playing begins. A 1-bar break of 16 slices: a slice is a 16th */
static void test_snap(void)
{
    uint32_t sl, t;
    int32_t at;
    brk_status_t st;
    /* 2 slices: pressed in step 0, it waits for step 2 (not 1) */
    fresh(1);
    sl = brk_step_len_samples();
    brk_snap(2.0f);
    brk_play(1);
    render(buf, sl / 2u, 0, 0, 0);
    brk_key(9, 1);
    brk_key(9, 0);
    render(buf, sl, 0, 0, 0);            /* well into step 1 */
    brk_status(&st);
    CHECK(st.step == 1 && st.slice == 1, "snap 2 slices: not yet at step 1 (slice %d)", st.slice);
    render(buf, sl, 0, 0, 0);            /* into step 2 */
    brk_status(&st);
    CHECK(st.step == 2 && st.slice == 9, "snap 2 slices: the key begins at step 2 (slice %d)", st.slice);
    /* OFF: at once, mid-step; and a quarter slice: a quarter step on */
    {
        float q[2] = {0.0f, 0.25f};
        int k;
        for (k = 0; k < 2; k++) {
            fresh(1);
            sl = brk_step_len_samples();
            brk_snap(q[k]);
            brk_play(1);
            render(buf, sl + sl / 10u, 0, 0, 0);   /* a tenth into step 1 */
            brk_key(12, 1);
            for (t = 0, at = -1; t < sl; t += 16u) {
                brk_render(buf, 16);
                brk_status(&st);
                if (st.slice == 12) {
                    at = (int32_t)t;
                    break;
                }
            }
            brk_key(12, 0);
            if (k == 0)
                CHECK(at >= 0 && at < 64, "snap OFF: the key at once (%d samples)", at);
            else
                CHECK(at > (int32_t)(sl * 3u / 20u) - 64 && at < (int32_t)(sl * 3u / 20u) + 64,
                      "snap 1/4 slice: the key a quarter step in (%d samples, want %u)", at, sl * 3u / 20u);
        }
    }
    brk_snap(1.0f);
}

/* brk_key_at: a sequence's keys at their own ticks, not the snap's: one on a step begins on it (not a snap later),
 * two in one step each sound on their sample, and a flush drops a down still waiting */
static int32_t timed_find(int32_t slice, uint32_t until, uint32_t *done)
{
    brk_status_t st;
    while (*done < until) {               /* (its block's start: it began in the 16 samples after) */
        brk_render(buf, 16);
        brk_status(&st);
        *done += 16u;
        if (st.slice == slice)
            return (int32_t)*done - 16;
    }
    return -1;
}
static void test_timed_keys(void)
{
    const uint32_t T = BRK_KEY_TPS;
    uint32_t sl, done = 0u;
    int32_t at;
    fresh(1);
    sl = brk_step_len_samples();
    brk_snap(2.0f);                      /* (a hand's key would wait two slices) */
    brk_play(1);
    brk_render(buf, 16);
    done = 16u;
    CHECK(brk_key_at_ctx(test_engine, 9, 1, 16u, 2u * T), "timed: queued");
    CHECK(brk_key_at_ctx(test_engine, 9, 0, 16u, 2u * T + 10u), "timed: up queued");
    CHECK(brk_key_at_ctx(test_engine, 5, 1, 16u, 4u * T + T / 4u), "timed: 2nd queued");
    CHECK(brk_key_at_ctx(test_engine, 5, 0, 16u, 4u * T + T / 4u + 5u), "timed: 2nd up");
    CHECK(brk_key_at_ctx(test_engine, 6, 1, 16u, 4u * T + 3u * T / 4u), "timed: 3rd queued");
    CHECK(brk_key_at_ctx(test_engine, 6, 0, 16u, 4u * T + 3u * T / 4u + 5u), "timed: 3rd up");
    at = timed_find(9, 8u * sl, &done);
    CHECK(at >= (int32_t)(2u * sl) - 16 && at <= (int32_t)(2u * sl), "timed: on step 2, not a snap later (%d, want %u)", at, 2u * sl);
    at = timed_find(5, 8u * sl, &done);
    CHECK(at >= (int32_t)(4u * sl + sl / 4u) - 16 && at <= (int32_t)(4u * sl + sl / 4u) + 2, "timed: a quarter into step 4 (%d, want %u)", at, 4u * sl + sl / 4u);
    at = timed_find(6, 8u * sl, &done);
    CHECK(at >= (int32_t)(4u * sl + 3u * sl / 4u) - 16 && at <= (int32_t)(4u * sl + 3u * sl / 4u) + 2, "timed: both hits in one step sound (%d, want %u)", at, 4u * sl + 3u * sl / 4u);
    /* a flush: the down waiting for step 7 never comes */
    CHECK(brk_key_at_ctx(test_engine, 12, 1, 16u, 7u * T), "timed: 4th queued");
    CHECK(brk_key_at_ctx(test_engine, -1, 0, 0u, 0u), "timed: flush queued");
    at = timed_find(12, 8u * sl, &done);
    CHECK(at < 0, "timed: flushed, it doesn't sound (%d)", at);
    brk_snap(1.0f);
}

/* the reverb: an impulse rings on, decays, comes out different left and right; a bigger size rings longer; a second
 * REVERB slot passes the sound on */
static float rv_energy(float size, uint32_t from, uint32_t to, int two, float *corr)
{
    brk_fx_t p;
    uint32_t i, n = BRK_SR * 4u;
    float e = 0.0f, lr = 0.0f, ll = 0.0f, rr = 0.0f;
    for (i = 0; i < n; i++)
        buf[i] = i == 100u ? 1.0f : 0.0f;
    brk_fx_defaults(&p);
    brk_fx_slot_defaults(&p.slot[0], FXT_REVERB);
    p.slot[0].on = 1u;
    p.slot[0].mix = 1.0f;
    p.slot[0].p[0] = size;
    p.slot[0].p[2] = 0.0f;
    if (two) {
        p.slot[2] = p.slot[0];
    }
    fx_run(&p, n);
    for (i = from; i < to; i++) {
        e += bl[i] * bl[i] + br[i] * br[i];
        lr += bl[i] * br[i];
        ll += bl[i] * bl[i];
        rr += br[i] * br[i];
    }
    if (corr)
        *corr = lr / sqrtf(ll * rr + 1e-12f);
    return e;
}

static void test_reverb(void)
{
    float early, late, big_late, corr, one, two;
    early = rv_energy(0.6f, BRK_SR / 10u, BRK_SR / 2u, 0, &corr);
    late = rv_energy(0.6f, BRK_SR * 2u, BRK_SR * 3u, 0, 0);
    big_late = rv_energy(1.0f, BRK_SR * 2u, BRK_SR * 3u, 0, 0);
    CHECK(early > 1e-3f && late < early * 0.05f, "reverb: an impulse rings (%.4f) and dies away (%.6f 2 s on)", early, late);
    CHECK(corr < 0.5f && corr > -0.5f, "reverb: left and right differ (correlation %.2f)", corr);
    CHECK(big_late > late * 4.0f, "reverb: a bigger size rings longer (%.6f against %.6f 2 s on)", big_late, late);
    one = rv_energy(0.6f, 0u, BRK_SR, 0, 0);
    two = rv_energy(0.6f, 0u, BRK_SR, 1, 0);
    CHECK(fabsf(two - one) < one * 0.01f, "reverb: a second REVERB slot passes the sound on (%.4f, %.4f)", one, two);
    {   /* a listen: the break through the plate */
        brk_fx_t p;
        uint32_t n = BRK_SR * 4u;
        fresh(1);
        brk_play(1);
        render(buf, n, 0, 0, 0);
        brk_fx_defaults(&p);
        brk_fx_slot_defaults(&p.slot[0], FXT_REVERB);
        p.slot[0].on = 1u;
        p.slot[0].mix = 0.5f;
        fx_run(&p, n);
        wav("reverb.wav", bl, br, n);
    }
}

/* STOP: the break fades out at once (a key held loops on) */
static void test_stop(void)
{
    fresh(1);
    brk_play(1);
    render(buf, brk_step_len_samples() * 4u + 100u, 0, 0, 0);
    brk_play(0);
    render(buf, 441u, 0, 0, 0);          /* 10 ms */
    CHECK(render(buf, BLOCK * 4u, 0, 0, 0) == 0.0f, "stop: the break is quiet 10 ms on");
    fresh(1);
    brk_play(1);
    render(buf, brk_step_len_samples() * 2u, 0, 0, 0);
    brk_play(0);
    render(buf, BLOCK, 0, 0, 0);
    brk_key(5, 1);                       /* stopped, a key still plays and loops */
    render(buf, brk_step_len_samples() * 3u, 0, 0, 0);
    CHECK(render(buf, brk_step_len_samples(), 0, 0, 0) > 0.05f, "stop: a key pressed after still loops");
    brk_key(5, 0);
}

/* TAPE STOP's CHOKE: mute the break bus while the transport/read heads keep moving; release fades it back in. */
static void test_stop_choke(void)
{
    brk_padset_t ps;
    brk_status_t before, after;
    float peak;
    uint32_t n;
    fresh(1);
    n = brk_step_len_samples() * 2u;
    brk_padset_defaults(&ps);
    ps.stop_mode = STOP_CHOKE;
    brk_padset(&ps);
    brk_play(1);
    render(buf, n, 0, 0, 0);
    brk_status(&before);
    brk_pad(PAD_TAPESTOP, 1);
    render(buf, n, 0, 0, 0);
    brk_status(&after);
    peak = render(buf, BLOCK * 4u, 0, 0, 0);
    CHECK(peak < 0.02f, "CHOKE: break bus fades to silence (%.3f)", peak);
    CHECK(after.playing && after.step > before.step, "CHOKE: transport keeps advancing (%d -> %d)", before.step, after.step);
    CHECK(after.pos > before.pos, "CHOKE: read head keeps moving (%.0f -> %.0f)", before.pos, after.pos);
    brk_pad(PAD_TAPESTOP, 0);
    render(buf, 4410u, 0, 0, 0);
    CHECK(render(buf, BLOCK * 4u, 0, 0, 0) > 0.02f, "CHOKE: release fades the break back in");
}

/* A held white key's loop is heard alone: it has taken the break's own voice. Compare its output with the same key
 * under TAPE STOP's CHOKE, which mutes the break and not the key: the same sound, so nothing of the break is under it.
 * (No muting does this: that left a hole before every key, test_keys_no_gap.) */
static void test_key_isolates_break(void)
{
    brk_padset_t ps;
    float key_only[BLOCK * 4u], peak = 0.0f, worst = 0.0f;
    uint32_t i, n;

    fresh(1);
    n = brk_step_len_samples() * 2u;
    brk_play(1);
    render(buf, n, 0, 0, 0);
    brk_key(3, 1);
    render(buf, brk_step_len_samples() * 5u, 0, 0, 0);
    peak = render(key_only, BLOCK * 4u, 0, 0, 0);
    CHECK(peak > 0.05f, "held white key remains audible while isolating the break (%.3f)", peak);

    fresh(1);
    brk_padset_defaults(&ps);
    ps.stop_mode = STOP_CHOKE;
    brk_padset(&ps);
    brk_play(1);
    render(buf, n, 0, 0, 0);
    brk_key(3, 1);
    brk_pad(PAD_TAPESTOP, 1);
    render(buf, brk_step_len_samples() * 5u, 0, 0, 0);
    render(buf, BLOCK * 4u, 0, 0, 0);
    for (i = 0; i < BLOCK * 4u; i++) {
        float d = fabsf(key_only[i] - buf[i]);
        if (d > worst)
            worst = d;
    }
    CHECK(worst < 1e-4f,
          "white-key isolation matches explicit CHOKE (max difference %.6f)", (double)worst);
    brk_key(3, 0);
    brk_pad(PAD_TAPESTOP, 0);
}

/* the DELAY slot: a click comes back on the left at the time, then on the right, ping-pong; and the slices' own
 * effects: a level of 0 silences that slice alone, a LO-PASS darkens it, an ECHO throws it alone into the delay */
static void test_delay_slices(void)
{
    static int16_t delay_mem[DUB_POOL];
    brk_fx_t p;
    brk_dub_params_t dp;
    uint32_t i, n = BRK_SR * 2u, T = (uint32_t)(3.0f * 22050.0f * 60.0f / (170.0f * 4.0f)) * 2u, pkl = 0, pkr = 0;
    float ml = 0.0f, mr = 0.0f;
    brk_fx_init();
    brk_fx_delay_buffer(delay_mem, DUB_POOL);
    brk_fx_tempo(170.0f);
    for (i = 0; i < n; i++)
        buf[i] = i == 1000u ? 1.0f : 0.0f;
    brk_fx_defaults(&p);
    brk_fx_slot_defaults(&p.slot[0], FXT_DELAY);   /* 3/16 */
    p.slot[0].on = 1u;
    p.slot[0].mix = 1.0f;
    brk_fx_dub_preset(0u, &dp);
    dp.division = 2u;
    dp.mix = 1.0f;
    brk_fx_set_dub(0u, &dp);
    brk_fx_set(&p);
    for (i = 0; i < n; i += BLOCK)
        brk_fx_process(buf + i, 0, 0, 0, 0, bl + i, br + i, BLOCK, 0u);
    for (i = 1100u; i < 1000u + T + T / 2u; i++) {   /* the first echo: left only */
        if (fabsf(bl[i]) > ml) { ml = fabsf(bl[i]); pkl = i; }
        if (fabsf(br[i]) > mr) mr = fabsf(br[i]);
    }
    CHECK(ml > 0.02f && mr < ml * 0.1f && pkl > 1000u + T - 24u && pkl < 1000u + T + 24u,
          "delay: the first echo on the left at 3/16 (%u samples on, want %u; right %.3f)", pkl - 1000u, T, mr);
    ml = mr = 0.0f;
    for (i = 1000u + T + T / 2u; i < 1000u + 2u * T + T / 2u; i++) {   /* the second: right */
        if (fabsf(br[i]) > mr) { mr = fabsf(br[i]); pkr = i; }
        if (fabsf(bl[i]) > ml) ml = fabsf(bl[i]);
    }
    CHECK(mr > 0.02f && ml < mr * 0.1f && pkr > 1000u + 2u * T - 64u && pkr < 1000u + 2u * T + 64u,
          "delay: the second on the right, ping-pong (%u on)", pkr - 1000u);
    brk_fx_delay_buffer(0, 0u);
    /* the slices' own effects, through the engine */
    {
        brk_slicefx_t f;
        uint32_t sl, k, zc[2];
        float lv[2], e_on, e_off;
        static float ebuf[BRK_SR * 2u];
        for (k = 0; k < 2u; k++) {       /* level: slice 4 at 0 */
            fresh(1);
            sl = brk_step_len_samples();
            brk_slicefx_defaults(&f);
            f.level = k ? 0u : 100u;
            brk_slicefx(4u, &f);
            brk_play(1);
            render(buf, sl * 4u + sl / 10u, 0, 0, 0);
            lv[k] = render(buf, sl * 8u / 10u, 0, 0, 0);    /* inside step 4 */
        }
        CHECK(lv[0] > 0.05f && lv[1] < 0.001f, "slice level 0: that slice silent (%.3f, was %.3f)", lv[1], lv[0]);
        for (k = 0; k < 2u; k++) {       /* LO-PASS on slice 2 (a snare's hiss): fewer zero crossings */
            uint32_t j;
            fresh(1);
            sl = brk_step_len_samples();
            brk_slicefx_defaults(&f);
            f.type = k ? SLX_LOPASS : SLX_OFF;
            f.amount = 85u;
            brk_slicefx(2u, &f);
            brk_play(1);
            render(buf, sl * 2u + 64u, 0, 0, 0);
            render(buf, sl / 2u, 0, 0, 0);
            for (j = 1, zc[k] = 0; j < sl / 2u; j++)
                if ((buf[j - 1] < 0.0f) != (buf[j] < 0.0f))
                    zc[k]++;
        }
        CHECK(zc[1] < zc[0] / 2u, "slice LO-PASS: darker (%u crossings, was %u)", zc[1], zc[0]);
        /* ECHO on slice 0 only: its throw is there while slice 0 plays, and nothing while slice 1 does */
        fresh(1);
        sl = brk_step_len_samples();
        brk_slicefx_defaults(&f);
        f.type = SLX_ECHO;
        f.amount = 100u;
        brk_slicefx(0u, &f);
        brk_sends(ebuf, 0);
        brk_play(1);
        render(buf, sl / 2u, 0, 0, 0);
        for (i = 0, e_on = 0.0f; i < sl / 2u; i++)
            e_on += fabsf(ebuf[i]);
        render(buf, sl / 2u + 64u, 0, 0, 0);
        render(buf, sl / 2u, 0, 0, 0);
        for (i = 0, e_off = 0.0f; i < sl / 2u; i++)
            e_off += fabsf(ebuf[i]);
        brk_sends(0, 0);
        CHECK(e_on > 1.0f && e_off < 0.01f, "slice ECHO: slice 0 thrown (%.2f), slice 1 not (%.4f)", e_on, e_off);
    }
}

/* EQ: flat at 0.5; LOW +12 dB lifts 60 Hz four times, HIGH -12 dB drops 12 kHz to a quarter. */
static float tone_peak_a(float hz, float amp, int type, float p0, float p1, float p2, float mix, uint32_t from)
{
    brk_fx_t p;
    uint32_t i, n = BRK_SR;
    float pk = 0.0f;
    for (i = 0; i < n; i++)
        buf[i] = amp * sinf(6.2831853f * hz * (float)i / (float)BRK_SR);
    brk_fx_defaults(&p);
    brk_fx_slot_defaults(&p.slot[0], type);
    p.slot[0].on = 1u;
    p.slot[0].p[0] = p0;
    p.slot[0].p[1] = p1;
    p.slot[0].p[2] = p2;
    p.slot[0].mix = mix;
    fx_run(&p, n);
    for (i = from; i < n; i++)
        if (fabsf(bl[i]) > pk)
            pk = fabsf(bl[i]);
    return pk;
}

static float tone_peak(float hz, int type, float p0, float p1, float p2, float mix, uint32_t from)
{
    return tone_peak_a(hz, 0.25f, type, p0, p1, p2, mix, from);
}

static void test_eq(void)
{
    float flat = tone_peak(1000.0f, FXT_EQ, 0.5f, 0.5f, 0.5f, 0.5f, 4000u);
    float low = tone_peak(60.0f, FXT_EQ, 1.0f, 0.5f, 0.5f, 0.5f, 8000u);
    float high = tone_peak(12000.0f, FXT_EQ, 0.5f, 0.5f, 0.0f, 0.5f, 4000u);
    float mid = tone_peak(1000.0f, FXT_EQ, 0.5f, 1.0f, 0.5f, 0.5f, 4000u);
    CHECK(fabsf(flat - 0.25f) < 0.01f, "EQ flat: a 1 kHz tone through unchanged (%.3f of 0.25)", flat);
    CHECK(low > 0.85f && low < 1.15f, "EQ LOW +12 dB: 60 Hz four times (%.3f from 0.25)", low);
    CHECK(high > 0.05f && high < 0.08f, "EQ HIGH -12 dB: 12 kHz to a quarter (%.3f from 0.25)", high);
    CHECK(mid > 0.85f && mid < 1.15f, "EQ MID +12 dB at 1 kHz: four times (%.3f)", mid);

}

/* the DJ filter is the break's: a low-passed break goes dark while the kick joining through the chain and the
 * drums around it stay bright */
static void test_dj_break(void)
{
    static float tone[BLOCK], z[BLOCK];
    brk_fx_t p;
    uint32_t i, b;
    float pk[3];
    int which;
    for (i = 0; i < BLOCK; i++) {
        tone[i] = 0.25f * sinf(6.2831853f * 4000.0f * (float)i / (float)BRK_SR);
        z[i] = 0.0f;
    }
    for (which = 0; which < 3; which++) {   /* the tone as the break, as thru (drums through the chain), as post
                                             * (drums around it) */
        brk_fx_init();
        brk_fx_defaults(&p);
        p.dj = -1.0f;
        brk_fx_set(&p);
        pk[which] = 0.0f;
        for (b = 0; b < 60u; b++) {
            brk_fx_process(which == 0 ? tone : z, which == 1 ? tone : 0, 0, 0, which == 2 ? tone : 0, bl, br, BLOCK, 0u);
            if (b > 40u)
                for (i = 0; i < BLOCK; i++)
                    if (fabsf(bl[i]) > pk[which])
                        pk[which] = fabsf(bl[i]);
        }
    }
    CHECK(pk[0] < 0.01f && pk[1] > 0.2f && pk[2] > 0.2f,
          "DJ filter low-passed: the break %.3f, drums through the chain %.3f, drums around it %.3f", pk[0], pk[1],
          pk[2]);
}

/* MULTIBAND: the bands sum back to the input untouched; a band pressed holds its level, the others don't move; CLIP:
 * clean below its edge, held at its ceiling above */
static void test_mb_clip(void)
{
    float gr[3], lv[3];
    float f60 = tone_peak(60.0f, FXT_MBCOMP, 0.0f, 0.0f, 0.0f, 1.0f, 8000u);
    float f1k = tone_peak(1000.0f, FXT_MBCOMP, 0.0f, 0.0f, 0.0f, 1.0f, 4000u);
    float f8k = tone_peak(8000.0f, FXT_MBCOMP, 0.0f, 0.0f, 0.0f, 1.0f, 4000u);
    float lo_q, lo_l, k1;
    CHECK(fabsf(f60 - 0.25f) < 0.01f && fabsf(f1k - 0.25f) < 0.01f && fabsf(f8k - 0.25f) < 0.01f,
          "MULTIBAND at 0: the bands sum back (60 Hz %.3f, 1 kHz %.3f, 8 kHz %.3f of 0.25)", f60, f1k, f8k);
    lo_q = tone_peak_a(60.0f, 0.05f, FXT_MBCOMP, 1.0f, 0.0f, 0.0f, 1.0f, 30000u);
    lo_l = tone_peak_a(60.0f, 0.25f, FXT_MBCOMP, 1.0f, 0.0f, 0.0f, 1.0f, 30000u);
    brk_fx_mb_meter(0u, gr, lv);
    CHECK(lo_l / lo_q < 1.5f && lo_l / lo_q > 1.0f, "MULTIBAND LOW: 14 dB more in, %.1f dB more out", 
          20.0f * log10f(lo_l / lo_q));
    CHECK(gr[0] < 0.4f && gr[1] > 0.95f && gr[2] > 0.95f, "MULTIBAND LOW: its reduction shown (%.2f %.2f %.2f)",
          gr[0], gr[1], gr[2]);
    k1 = tone_peak(1000.0f, FXT_MBCOMP, 1.0f, 0.0f, 0.0f, 1.0f, 4000u);
    CHECK(fabsf(k1 - 0.25f) < 0.025f, "MULTIBAND LOW pressed: 1 kHz untouched (%.3f)", k1);
    k1 = tone_peak(1000.0f, FXT_CLIP, 0.0f, 0.5f, 0.0f, 1.0f, 4000u);
    CHECK(fabsf(k1 - 0.25f) < 0.01f, "CLIP at 0 dB in: clean (%.3f)", k1);
    k1 = tone_peak(1000.0f, FXT_CLIP, 1.0f, 0.0f, 0.5f, 1.0f, 4000u);
    CHECK(k1 > 0.48f && k1 < 0.51f, "CLIP +24 dB into -6 dB: held at the ceiling (%.3f)", k1);
    k1 = tone_peak(1000.0f, FXT_CLIP, 1.0f, 1.0f, 0.5f, 1.0f, 4000u);
    CHECK(k1 > 0.48f && k1 < 0.51f, "CLIP hard: held at the ceiling too (%.3f)", k1);
}

/* slot 0 emptied for a block: its state (the levels followed) from nothing for the next run */
static void mb_fresh(void)
{
    static float z[BLOCK], zl[BLOCK], zr[BLOCK];
    brk_fx_t e;
    brk_fx_defaults(&e);
    brk_fx_slot_defaults(&e.slot[0], FXT_EMPTY);
    brk_fx_init();
    brk_fx_set(&e);
    brk_fx_process(z, 0, 0, 0, 0, zl, zr, BLOCK, 0u);
}

/* MB COMP's detail (PRD A-49a): a tone through slot 0's MB COMP with the band amounts a[] and the detail m; the peak
 * from `from` on (from < to), its meter afterwards */
static float mb_peak(float hz, float amp, const float *a, const brk_mbc_t *m, uint32_t from, uint32_t to,
                     float *gr, float *lvl)
{
    brk_fx_t p;
    uint32_t i, n = BRK_SR;
    float pk = 0.0f;
    for (i = 0; i < n; i++)
        buf[i] = amp * sinf(6.2831853f * hz * (float)i / (float)BRK_SR);
    brk_fx_defaults(&p);
    brk_fx_slot_defaults(&p.slot[0], FXT_MBCOMP);
    p.slot[0].on = 1u;
    p.slot[0].p[0] = a[0];
    p.slot[0].p[1] = a[1];
    p.slot[0].p[2] = a[2];
    p.slot[0].mix = 1.0f;
    mb_fresh();
    brk_fx_set(&p);
    brk_fx_set_mbc(0u, m);
    for (i = 0; i < n; i += BLOCK)
        brk_fx_process(buf + i, 0, 0, 0, 0, bl + i, br + i, n - i < BLOCK ? n - i : BLOCK, 0u);
    for (i = from; i < to && i < n; i++)
        if (fabsf(bl[i]) > pk)
            pk = fabsf(bl[i]);
    if (gr && lvl)
        brk_fx_mb_meter(0u, gr, lvl);
    return pk;
}

static void test_mb_detail(void)
{
    static const float none[3] = {0.0f, 0.0f, 0.0f}, low[3] = {1.0f, 0.0f, 0.0f}, all[3] = {1.0f, 1.0f, 1.0f};
    brk_mbc_t m, d;
    float gr[3], lvl[3], a, b, q, l;
    brk_mbc_defaults(&d);
    /* the defaults are what MB COMP was: the old test's numbers through the new path */
    q = mb_peak(60.0f, 0.05f, low, &d, 30000u, BRK_SR, 0, 0);
    l = mb_peak(60.0f, 0.25f, low, &d, 30000u, BRK_SR, gr, lvl);
    CHECK(l / q < 1.5f && l / q > 1.0f && gr[0] < 0.4f && lvl[0] > 0.2f && lvl[2] < 0.01f,
          "MB detail defaults: 14 dB more in, %.1f dB out; low reduced to %.2f, its level %.2f, the high's %.3f",
          20.0f * log10f(l / q), gr[0], lvl[0], lvl[2]);
    m = d;                               /* the ratio at 1:1: nothing pressed whatever the amount */
    m.ratio[MB_LOW] = 0.0f;
    l = mb_peak(60.0f, 0.25f, low, &m, 30000u, BRK_SR, gr, lvl);
    CHECK(fabsf(l - 0.25f) < 0.015f && gr[0] > 0.999f, "MB 1:1: the low untouched at full amount (%.3f, gain %.3f)",
          l, gr[0]);
    mb_peak(60.0f, 0.25f, low, &d, 30000u, BRK_SR, gr, lvl);
    q = gr[0];                           /* LIMIT: pressed harder than 8:1 */
    m = d;
    m.ratio[MB_LOW] = 1.0f;
    mb_peak(60.0f, 0.25f, low, &m, 30000u, BRK_SR, gr, lvl);
    CHECK(gr[0] < q * 0.8f, "MB LIMIT: the low pressed harder than at 8:1 (gain %.3f, %.3f)", gr[0], q);
    m = d;                               /* a band's gain: +12 dB on the low, nothing pressed */
    m.gain[MB_LOW] = 1.0f;
    a = mb_peak(60.0f, 0.05f, none, &m, 8000u, BRK_SR, 0, 0);
    CHECK(a > 0.18f && a < 0.22f, "MB LOW GAIN +12 dB: 60 Hz four times (%.3f from 0.05)", a);
    m = d;                               /* the output: -12 dB */
    m.out = 0.0f;
    a = mb_peak(1000.0f, 0.2f, none, &m, 4000u, BRK_SR, 0, 0);
    CHECK(a > 0.045f && a < 0.055f, "MB OUTPUT -12 dB: a quarter (%.3f from 0.2)", a);
    m = d;                               /* the solo: the low alone takes 60 Hz, leaves 8 kHz out */
    m.solo = 1u + MB_LOW;
    a = mb_peak(60.0f, 0.25f, none, &m, 8000u, BRK_SR, 0, 0);
    b = mb_peak(8000.0f, 0.25f, none, &m, 4000u, BRK_SR, 0, 0);
    CHECK(a > 0.2f && b < 0.01f, "MB SOLO LOW: 60 Hz through (%.3f), 8 kHz gone (%.4f)", a, b);
    m.solo = 1u + MB_HIGH;
    a = mb_peak(60.0f, 0.25f, none, &m, 8000u, BRK_SR, 0, 0);
    b = mb_peak(8000.0f, 0.25f, none, &m, 4000u, BRK_SR, 0, 0);
    CHECK(a < 0.01f && b > 0.2f, "MB SOLO HIGH: 60 Hz gone (%.4f), 8 kHz through (%.3f)", a, b);
    m = d;                               /* the low split moved up to 800 Hz: the low band takes 500 Hz */
    m.solo = 1u + MB_LOW;
    a = mb_peak(500.0f, 0.25f, none, &m, 4000u, BRK_SR, 0, 0);
    m.xlo = 1.0f;
    b = mb_peak(500.0f, 0.25f, none, &m, 4000u, BRK_SR, 0, 0);
    CHECK(a < 0.08f && b > 0.15f, "MB LOW X 200 Hz -> 800 Hz: 500 Hz in the low band %.3f -> %.3f", a, b);
    m = d;                               /* the attack: slow lets the onset through, fast holds it */
    m.att[MB_LOW] = 1.0f;
    a = mb_peak(60.0f, 0.25f, low, &m, 0u, 1500u, 0, 0);
    m.att[MB_LOW] = 0.0f;
    b = mb_peak(60.0f, 0.25f, low, &m, 0u, 1500u, 0, 0);
    CHECK(a > b * 1.5f, "MB ATTACK 100 ms lets the first 34 ms through (%.3f), 0.1 ms holds it (%.3f)", a, b);
    m = d;                               /* the release: after the tone stops, a fast one lets go sooner */
    {
        brk_fx_t p;
        uint32_t i, r;
        float g_fast = 0.0f, g_slow = 0.0f;
        for (r = 0; r < 2u; r++) {
            m.rel[MB_LOW] = r ? 1.0f : 0.0f;
            for (i = 0; i < BRK_SR; i++)
                buf[i] = i < BRK_SR / 2u ? 0.25f * sinf(6.2831853f * 60.0f * (float)i / (float)BRK_SR) : 0.0f;
            brk_fx_defaults(&p);
            brk_fx_slot_defaults(&p.slot[0], FXT_MBCOMP);
            p.slot[0].on = 1u;
            p.slot[0].p[0] = 1.0f;
            mb_fresh();
            brk_fx_set(&p);
            brk_fx_set_mbc(0u, &m);
            for (i = 0; i < BRK_SR / 2u + 4410u; i += BLOCK)   /* the tone, then 100 ms of nothing */
                brk_fx_process(buf + i, 0, 0, 0, 0, bl + i, br + i, BLOCK, 0u);
            brk_fx_mb_meter(0u, gr, lvl);
            if (r)
                g_slow = gr[0];
            else
                g_fast = gr[0];
        }
        CHECK(g_fast > 0.9f && g_slow < 0.6f, "MB RELEASE: 100 ms after, 10 ms has let go (%.2f), 1 s not (%.2f)",
              g_fast, g_slow);
    }
    m = d;                               /* the knee: 4 dB under the threshold, hard does nothing, soft starts */
    a = 0.0316f * 0.63f / 0.85f;         /* (-30 dB, -4 dB, the mid band's share of 1 kHz) */
    mb_peak(1000.0f, a, all, &m, 4000u, BRK_SR, gr, lvl);
    q = gr[1];
    m.knee = 1.0f;
    mb_peak(1000.0f, a, all, &m, 4000u, BRK_SR, gr, lvl);
    CHECK(q > 0.999f && gr[1] < 0.995f, "MB KNEE: under the threshold, hard %.3f, soft 12 dB %.3f", q, gr[1]);
    CHECK(brk_mb_reduce(-1.0f, 0.5f, 0.0f) == 0.0f && fabsf(brk_mb_reduce(2.0f, 0.5f, 0.0f) - 1.0f) < 1e-6f &&
          fabsf(brk_mb_reduce(3.0f, 0.5f, 4.0f) - 1.5f) < 1e-6f && brk_mb_reduce(0.0f, 0.5f, 4.0f) > 0.0f,
          "MB curve: none under, slope above, the knee between");
}


/* the extras (PRD A-49b): slot 0 holds `type` at p[], mix, with the extras x (0: the effect's defaults); buf (n samples)
 * through it into bl, br */
static void fx1(int type, float p0, float p1, float p2, float mix, const brk_fxx_t *x, uint32_t n)
{
    brk_fx_t p;
    brk_fxx_t d;
    uint32_t i;
    brk_fx_defaults(&p);
    brk_fx_slot_defaults(&p.slot[0], type);
    p.slot[0].on = 1u;
    p.slot[0].p[0] = p0;
    p.slot[0].p[1] = p1;
    p.slot[0].p[2] = p2;
    p.slot[0].mix = mix;
    mb_fresh();
    brk_fx_set(&p);
    if (type == FXT_DELAY) {             /* legacy test knobs mapped to the shared DUB engine */
        brk_dub_params_t dp;
        brk_fx_dub_preset(0u, &dp);
        dp.division = (uint8_t)(p0 * (float)(BRK_DLY_DIVS - 1u) + 0.5f);
        dp.feedback = p1;
        dp.tone = p2;
        dp.mix = mix;
        if (x) dp.width = x->x[0];
        brk_fx_set_dub(0u, &dp);
    }
    brk_fxx_defaults(&d, type);
    brk_fx_set_fxx(0u, x ? x : &d);
    brk_fx_watch(0u);                    /* (slot 0's meters followed) */
    for (i = 0; i < n; i += BLOCK)
        brk_fx_process(buf + i, 0, 0, 0, 0, bl + i, br + i, n - i < BLOCK ? n - i : BLOCK, 0u);
}
static void tone_in(float hz, float amp, uint32_t n)
{
    uint32_t i;
    for (i = 0; i < n; i++)
        buf[i] = amp * sinf(6.2831853f * hz * (float)i / (float)BRK_SR);
}
/* SHAPER: untouched at 0 / 0; a front up and down, a tail up and down, each alone; a ghost note 100 ms after a snare and
 * 16 dB under it gets a front of its own and isn't cut as the snare's tail; a steady low note isn't taken for hits; the
 * soft clip holds a front under full scale */
#define SHP_N 22016u
static float shp_db(uint32_t from, uint32_t to)     /* what came out over what went in, dB */
{
    float a = 1e-9f, b = 1e-9f;
    uint32_t i;
    for (i = from; i < to; i++) {
        a += buf[i] * buf[i];
        b += bl[i] * bl[i];
    }
    return 10.0f * log10f(b / a);
}
static void shp_hits(float amp)          /* a snare at 0.1 s, a ghost at 0.2 s: noise dying away over ~25 ms */
{
    uint32_t i, rng = 1u;
    for (i = 0; i < SHP_N; i++) {
        float t = (float)i / (float)BRK_SR, e = 0.0f;
        if (t >= 0.1f)
            e = amp * expf(-(t - 0.1f) / 0.025f);
        if (t >= 0.2f)
            e += 0.158f * amp * expf(-(t - 0.2f) / 0.025f);
        buf[i] = e * 2.0f * (brk_randf(&rng) - 0.5f);
    }
}
static void test_shaper(void)
{
    const uint32_t sn = 4410u, gh = 8820u;
    float worst = 0.0f, a, b, c, d;
    brk_fxx_t x;
    uint32_t i;
    brk_fxx_defaults(&x, FXT_SHAPER);
    x.x[2] = 0.0f;                       /* (no soft clip but where it is what is heard) */
    shp_hits(0.3f);
    fx1(FXT_SHAPER, 0.5f, 0.5f, 0.5f, 1.0f, &x, SHP_N);
    for (i = 0; i < SHP_N; i++)
        worst = fmaxf(worst, fabsf(bl[i] - buf[i]));
    CHECK(worst < 1e-3f, "SHAPER at 0 / 0: the sound as it came (%.5f off at most)", worst);
    fx1(FXT_SHAPER, 1.0f, 0.5f, 0.5f, 1.0f, &x, SHP_N);
    a = shp_db(sn + 44u, sn + 350u);
    b = shp_db(gh + 44u, gh + 350u);
    c = shp_db(sn + 2200u, sn + 3500u);
    CHECK(a > 6.0f && b > 5.0f && fabsf(c) < 1.0f, "SHAPER ATTACK +100: the snare's front %+.1f dB, the ghost's %+.1f, the tail %+.1f",
          a, b, c);
    fx1(FXT_SHAPER, 0.0f, 0.5f, 0.5f, 1.0f, &x, SHP_N);
    a = shp_db(sn + 44u, sn + 350u);
    CHECK(a < -5.0f, "SHAPER ATTACK -100: the front %+.1f dB", a);
    fx1(FXT_SHAPER, 0.5f, 0.0f, 0.5f, 1.0f, &x, SHP_N);
    a = shp_db(sn, sn + 350u);
    b = shp_db(gh + 44u, gh + 350u);
    c = shp_db(sn + 2200u, sn + 3500u);
    CHECK(a > -1.0f && b > -2.5f && c < -8.0f, "SHAPER SUSTAIN -100: the tail %+.1f dB, the snare's front %+.1f, the ghost's %+.1f", c, a, b);
    fx1(FXT_SHAPER, 0.5f, 1.0f, 0.5f, 1.0f, &x, SHP_N);
    c = shp_db(sn + 2200u, sn + 3500u);
    CHECK(c > 6.0f, "SHAPER SUSTAIN +100: the tail %+.1f dB", c);
    fx1(FXT_SHAPER, 1.0f, 0.5f, 0.0f, 1.0f, &x, SHP_N);
    a = shp_db(sn + 200u, sn + 900u);
    fx1(FXT_SHAPER, 1.0f, 0.5f, 1.0f, 1.0f, &x, SHP_N);
    d = shp_db(sn + 200u, sn + 900u);
    CHECK(d > a + 4.0f, "SHAPER LENGTH: 5 to 20 ms in, %+.1f dB at 2 ms, %+.1f at 60 ms", a, d);
    tone_in(80.0f, 0.3f, SHP_N);
    fx1(FXT_SHAPER, 1.0f, 0.0f, 0.5f, 1.0f, &x, SHP_N);
    a = shp_db(SHP_N / 2u, SHP_N);
    CHECK(fabsf(a) < 0.5f, "SHAPER: a steady 80 Hz note left alone (%+.2f dB)", a);
    x.x[2] = 1.0f;
    shp_hits(0.9f);
    fx1(FXT_SHAPER, 1.0f, 0.5f, 0.5f, 1.0f, &x, SHP_N);
    for (worst = 0.0f, i = 0; i < SHP_N; i++)
        worst = fmaxf(worst, fabsf(bl[i]));
    CHECK(worst > 0.8f && worst <= 1.0f, "SHAPER CLIP SOFT: a loud front held under full scale (%.3f)", worst);
}
static float peak_of(const float *b, uint32_t from, uint32_t to)
{
    float pk = 0.0f;
    uint32_t i;
    for (i = from; i < to; i++)
        if (fabsf(b[i]) > pk)
            pk = fabsf(b[i]);
    return pk;
}

static void test_fx_extras(void)
{
    uint32_t n = BRK_SR / 2u, t, j, v, i, ok = 1, bad_t = 0, bad_j = 0;
    brk_fxx_t x;
    brk_fx_meter_t m;
    float a, b;
    /* every effect, every extra at both ends, and every modulator shape at full depth: bounded, no NaN */
    for (i = 0; i < n; i++)              /* a loud, busy input: two tones and a click each beat */
        buf[i] = 0.5f * sinf(6.2831853f * 70.0f * (float)i / (float)BRK_SR) +
                 0.4f * sinf(6.2831853f * 3100.0f * (float)i / (float)BRK_SR) + (i % 11025u < 40u ? 0.6f : 0.0f);
    {
        static int16_t line[32768];      /* (the DELAY needs its line) */
        brk_fx_delay_buffer(line, 32768u);
    }
    for (t = 1; t < BRK_NFXT && ok; t++)
        for (j = 0; j < 4u + BRK_MOD_SHAPES && ok; j++)
            for (v = 0; v < 2u && ok; v++) {
                brk_fxx_defaults(&x, (int)t);
                if (j < 4u)
                    x.x[j] = (float)v;
                else {
                    x.x[FXX_SHAPE] = (float)(j - 4u) / (float)(BRK_MOD_SHAPES - 1u);
                    x.x[FXX_DEPTH] = (float)v;
                    x.x[FXX_RATE] = 1.0f;
                    x.x[FXX_TARGET] = (float)(j % 4u) / 3.0f;
                }
                fx1((int)t, 0.8f, 0.8f, 0.8f, 1.0f, &x, n);
                for (i = 0; i < n; i++)
                    if (!(fabsf(bl[i]) <= 1.0f) || !(fabsf(br[i]) <= 1.0f)) {
                        ok = 0;
                        bad_t = t;
                        bad_j = j;
                        break;
                    }
            }
    brk_fx_delay_buffer(0, 0u);
    CHECK(ok, "FX extras: every effect, every extra at both ends, every modulator: bounded (first bad: %s, %u)",
          ok ? "-" : BRK_FXT_NAME[bad_t], bad_j);
    /* FILTER 24 dB: a low-pass at 1 kHz takes more off 8 kHz than at 12 dB; SPREAD: the right brighter */
    tone_in(8000.0f, 0.25f, n);
    fx1(FXT_FILTER, 0.55f, 0.0f, 0.0f, 1.0f, 0, n);
    a = peak_of(bl, 8000u, n);
    brk_fxx_defaults(&x, FXT_FILTER);
    x.x[1] = 1.0f;
    fx1(FXT_FILTER, 0.55f, 0.0f, 0.0f, 1.0f, &x, n);
    b = peak_of(bl, 8000u, n);
    CHECK(b < a * 0.3f, "FILTER 24 dB: 8 kHz through a 1 kHz low-pass %.4f (12 dB %.4f)", b, a);
    brk_fxx_defaults(&x, FXT_FILTER);
    x.x[2] = 1.0f;
    tone_in(3000.0f, 0.25f, n);
    fx1(FXT_FILTER, 0.55f, 0.0f, 0.0f, 1.0f, &x, n);
    CHECK(peak_of(br, 8000u, n) > 2.0f * peak_of(bl, 8000u, n), "FILTER SPREAD: the right brighter (%.3f, left %.3f)",
          peak_of(br, 8000u, n), peak_of(bl, 8000u, n));
    /* EQ: the low shelf moved up to 400 Hz takes 300 Hz with it; LEVEL -12 dB a quarter */
    tone_in(300.0f, 0.05f, n);
    fx1(FXT_EQ, 1.0f, 0.5f, 0.5f, 0.5f, 0, n);
    a = peak_of(bl, 8000u, n);
    brk_fxx_defaults(&x, FXT_EQ);
    x.x[0] = 1.0f;
    fx1(FXT_EQ, 1.0f, 0.5f, 0.5f, 0.5f, &x, n);
    b = peak_of(bl, 8000u, n);
    CHECK(b > 1.6f * a, "EQ LOW FREQ 400 Hz: 300 Hz lifted %.3f (at 120 Hz %.3f)", b, a);
    brk_fxx_defaults(&x, FXT_EQ);
    x.x[3] = 0.0f;
    tone_in(1000.0f, 0.2f, n);
    fx1(FXT_EQ, 0.5f, 0.5f, 0.5f, 0.5f, &x, n);
    a = peak_of(bl, 4000u, n);
    CHECK(a > 0.045f && a < 0.055f, "EQ LEVEL -12 dB: a quarter (%.3f from 0.2)", a);
    /* CLIP OUTPUT -12 dB: the ceiling a quarter down */
    brk_fxx_defaults(&x, FXT_CLIP);
    x.x[1] = 0.0f;
    fx1(FXT_CLIP, 1.0f, 1.0f, 0.0f, 1.0f, &x, n);
    a = peak_of(bl, 4000u, n);
    CHECK(a > 0.24f && a < 0.26f, "CLIP OUTPUT -12 dB: held at a quarter (%.3f)", a);
    /* REVERB and DELAY WIDTH 0: the same both sides */
    for (i = 0; i < n; i++)
        buf[i] = i < 2000u ? 0.5f * sinf(6.2831853f * 440.0f * (float)i / (float)BRK_SR) : 0.0f;
    brk_fxx_defaults(&x, FXT_REVERB);
    x.x[0] = 0.0f;
    fx1(FXT_REVERB, 0.6f, 0.4f, 0.0f, 1.0f, &x, n);
    for (a = 0.0f, i = 3000u; i < n; i++)
        a += fabsf(bl[i] - br[i]);
    b = peak_of(bl, 3000u, n);
    CHECK(a < 1e-3f && b > 0.001f, "REVERB WIDTH 0: the tail rings (%.3f) the same left and right (%.5f apart)", b, a);
    brk_fxx_defaults(&x, FXT_DELAY);
    x.x[0] = 0.0f;
    {
        static int16_t line[32768];
        brk_dub_params_t dp;
        brk_fx_init();
        brk_fx_delay_buffer(line, 32768u);
        brk_fx_dub_preset(0u, &dp);
        dp.width = 0.0f;
        brk_fx_set_dub(0u, &dp);
        fx1(FXT_DELAY, 2.0f / 7.0f, 0.6f, 0.5f, 1.0f, &x, n);
        brk_fx_delay_buffer(0, 0u);
    }
    for (a = 0.0f, i = 3000u; i < n; i++)
        a += fabsf(bl[i] - br[i]);
    b = peak_of(bl, 3000u, n);
    CHECK(a < 1e-3f && b > 0.01f, "DELAY WIDTH 0: echoes (%.3f) the same left and right (%.5f apart)", b, a);
    /* PUNCH: 20:1 holds a loud tone nearer a quiet one than 1.5:1 */
    {
        float q[2], l[2];
        for (j = 0; j < 2u; j++) {
            brk_fxx_defaults(&x, FXT_PUNCH);
            x.x[0] = (float)j;
            tone_in(200.0f, 0.03f, n);
            fx1(FXT_PUNCH, 1.0f, 0.1f, 0.3f, 1.0f, &x, n);
            q[j] = peak_of(bl, 8000u, n);
            tone_in(200.0f, 0.3f, n);
            fx1(FXT_PUNCH, 1.0f, 0.1f, 0.3f, 1.0f, &x, n);
            l[j] = peak_of(bl, 8000u, n);
        }
        CHECK(l[1] / q[1] < 0.6f * l[0] / q[0], "PUNCH RATIO: 20 dB more in comes out %.1f dB louder at 20:1, %.1f at 1.5:1",
              20.0f * log10f(l[1] / q[1]), 20.0f * log10f(l[0] / q[0]));
    }
    /* MOD: a low-pass's cutoff swept by a sine at 1/16 makes a 2 kHz tone come and go; ENV follows the input */
    tone_in(2000.0f, 0.25f, BRK_SR);
    brk_fxx_defaults(&x, FXT_FILTER);
    x.x[FXX_DEPTH] = 1.0f;
    x.x[FXX_RATE] = 6.0f / 8.0f;
    fx1(FXT_FILTER, 0.5f, 0.0f, 0.0f, 1.0f, &x, BRK_SR);
    for (a = 1.0f, b = 0.0f, i = 0; i + 441u < BRK_SR; i += 441u) {   /* 10 ms windows: the quietest, the loudest */
        float w = i > 8000u ? peak_of(bl, i, i + 441u) : 0.5f;
        if (w < a) a = w;
        if (w > b) b = w;
    }
    CHECK(b > 0.15f && a < 0.03f, "MOD on FILTER's cutoff: 2 kHz comes and goes (%.3f .. %.3f)", a, b);
    brk_fxx_defaults(&x, FXT_DRIVE);
    x.x[FXX_SHAPE] = 1.0f;
    x.x[FXX_DEPTH] = 1.0f;
    tone_in(200.0f, 0.5f, n);
    fx1(FXT_DRIVE, 0.2f, 0.5f, 0.5f, 1.0f, &x, n);
    brk_fx_meter(0u, &m);
    a = m.mod;
    b = m.in;
    for (i = 0; i < n; i++)
        buf[i] = 0.0f;
    fx1(FXT_DRIVE, 0.2f, 0.5f, 0.5f, 1.0f, &x, n);
    brk_fx_meter(0u, &m);
    CHECK(a > 0.8f && b > 0.4f && m.mod < 0.05f && m.p[0] < 0.21f,
          "MOD ENV: loud %.2f (level in %.2f), silent %.2f; the drive back at %.2f", a, b, m.mod, m.p[0]);
}

/* the overload guard (PRD E-7): two late blocks close together bypass what costs the most (here an EQ boost before a light
 * low-pass), faded; 2 s clear, it comes back; too much again: twice as long; something taken off: back at once */
static uint32_t ov_run(uint32_t blocks, int late, float *peak, float *step)   /* late: a late block after each */
{
    static float last;
    uint32_t b, i;
    *peak = *step = 0.0f;
    for (b = 0; b < blocks; b++) {
        brk_fx_process(buf, 0, 0, 0, 0, bl, br, BLOCK, 0u);
        for (i = 0; i < BLOCK; i++) {
            float d = brk_absf(bl[i] - last);
            *step = d > *step ? d : *step;
            *peak = brk_absf(bl[i]) > *peak ? brk_absf(bl[i]) : *peak;
            last = bl[i];
        }
        if (late)
            brk_fx_overload();
    }
    return brk_fx_shed();
}
static void test_overload(void)
{
    brk_fx_t p;
    float before, during, back, x, s0, s1, s2;
    uint32_t one, two, clear, again, still, later, off;
    tone_in(172.265625f, 0.25f, BLOCK);  /* (whole cycles a block: the wave runs on) */
    brk_fx_defaults(&p);
    brk_fx_slot_defaults(&p.slot[0], FXT_REVERB);
    p.slot[0].on = 1u;
    p.slot[0].mix = 1.0f;
    brk_fx_slot_defaults(&p.slot[1], FXT_FILTER);
    p.slot[1].on = 1u;
    p.slot[1].p[0] = 1.0f;
    mb_fresh();
    brk_fx_set(&p);
    ov_run(400u, 0, &before, &s0);
    ov_run(20u, 0, &before, &s0);
    one = ov_run(1u, 1, &x, &s1);
    one += ov_run(40u, 0, &x, &s1);      /* one late block: nothing */
    ov_run(2u, 1, &x, &s1);
    two = ov_run(3u, 0, &x, &s1);        /* two: the reverb off (not the filter after it) */
    ov_run(20u, 0, &during, &s2);
    CHECK(one == 0u && two == 1u && s1 < 1.5f * s0 && s2 < s0 && during < 0.8f * before,
          "OVERLOAD: one late block %u shed, two %u; the heavy one goes (peak %.3f -> %.3f), its step %.4f of %.4f before",
          one, two, before, during, s1, s0);
    clear = ov_run(400u, 0, &back, &s1); /* 2 s clear: back, and heard again */
    ov_run(20u, 0, &back, &s1);
    ov_run(2u, 1, &x, &s1);
    again = ov_run(400u, 0, &x, &s1);    /* too much again: still off after 2.3 s, back by 4.6 */
    later = ov_run(400u, 0, &x, &s1);
    ov_run(2u, 1, &x, &s1);
    still = ov_run(800u, 0, &x, &s1);    /* and again: 8 s */
    p.slot[1].on = 0u;
    brk_fx_set(&p);
    off = ov_run(4u, 0, &x, &s1);        /* the filter taken off: back at once */
    CHECK(clear == 0u && back > during && again == 1u && later == 0u && still == 1u && off == 0u,
          "OVERLOAD: back after 2 s (%u shed, peak %.3f), then after 4 (%u, %u), 8 (%u), or when one is taken off (%u)", clear, back,
          again, later, still, off);
    ov_run(80u, 1, &x, &s1);             /* always too much: everything off in half a second, and no further */
    brk_fx_defaults(&p);
    brk_fx_set(&p);
    ov_run(12u, 0, &x, &s1);
    CHECK(brk_fx_shed() == 0u, "OVERLOAD: an empty chain has nothing off (%u)", brk_fx_shed());
}

/* ------------------------------------------------------------------ MATHCORE (docs/PRD_MATHCORE.md) --- */
/* a test break whose hits are known: K a low thump, S a mid body with noise, H quiet high hiss, P a high-mid knock */
static void role_test_break(const char *pat)
{
    uint32_t n = 16u, sl = 1376u, i, s, seed = 7u;
    float lp = 0.0f;
    brk_init();
    for (i = 0; i < n * sl; i++)
        pcm[i] = 0;
    for (s = 0; s < n; s++)
        for (i = 0; i < sl; i++) {
            float t = (float)i / (float)RATE, x = 0.0f, nz = brk_randf_test(&seed);
            switch (pat[s]) {
            case 'K': x = 0.9f * sinf(6.2831853f * 55.0f * t) * expf(-t * 18.0f); break;
            case 'S': lp += (nz - lp) * 0.3f;
                      x = (0.35f * sinf(6.2831853f * 330.0f * t) + 0.6f * lp) * expf(-t * 25.0f); break;
            case 'H': x = 0.25f * (nz - lp) * expf(-t * 35.0f); lp = nz; break;
            case 'P': x = 0.3f * sinf(6.2831853f * 900.0f * t) * expf(-t * 40.0f); break;
            default: break;
            }
            pcm[s * sl + i] = (int16_t)(x * 30000.0f);
        }
    brk.pcm = pcm;
    brk.len = n * sl;
    brk.rate = RATE;
    brk.bars = 1u;
    brk.nslices = n;
    brk.split = 0u;
    for (i = 0; i <= n; i++)
        brk.slice[i] = i * sl;
    brk.bpm_x100 = (uint32_t)(60.0f * (float)RATE / (4.0f * (float)sl) * 100.0f + 0.5f);
    snprintf(brk.name, sizeof brk.name, "MC TEST");
    brk_set_break(&brk);
    brk_tempo((float)brk.bpm_x100 * 0.01f);
    brk_pitch(0.0f);
    brk_swing(0.5f);
    brk_seed(1u);
}

/* the Slice Map, heard: the kicks, the snares, the hats where they are; each role found */
static void test_slice_map(void)
{
    static const char P[] = "KHSHKHSHKHSHKHSP";
    uint8_t r[BRK_MAX_SLICES];
    uint32_t i, kick_ok = 1, snare_ok = 1, hat_ok = 1;
    role_test_break(P);
    roles_hear(&brk, r);
    for (i = 0; i < 16u; i++) {
        int k = r[i] >> ROLE_KICK & 1u, s = r[i] >> ROLE_SNARE & 1u, h = r[i] >> ROLE_HAT & 1u;
        if (k != (P[i] == 'K'))
            kick_ok = 0;
        if (P[i] == 'S' ? !s : s && P[i] != 'P')
            snare_ok = 0;
        if (P[i] == 'H' && !h)
            hat_ok = 0;
        if (P[i] != 'H' && h)
            hat_ok = 0;
    }
    CHECK(kick_ok, "Slice Map: the kicks are the K slices");
    CHECK(snare_ok, "Slice Map: the snares are the S slices");
    CHECK(hat_ok, "Slice Map: the hats are the H slices");
    for (i = 0; i < 16u; i++)
        printf("%s%s%s%s%s", i ? " " : "  map: ", r[i] & 1u ? "K" : "", r[i] & 2u ? "S" : "", r[i] & 4u ? "H" : "",
               r[i] & 8u ? "P" : r[i] ? "" : "-");
    printf("\n");
    {
        uint8_t r2[BRK_MAX_SLICES];
        roles_hear(&brk, r2);
        CHECK(!memcmp(r, r2, sizeof r), "Slice Map: the same break gives the same map");
    }
    {                                    /* silence: no roles at all */
        for (i = 0; i < brk.len; i++)
            pcm[i] = 0;
        roles_hear(&brk, r);
        for (i = 0; i < 16u && !r[i]; i++)
            ;
        CHECK(i == 16u, "Slice Map: a silent break has no roles");
    }
}

/* role lookup; multiple roles on a slice; an empty role says so; the pattern's drum lanes put their slices in the
 * loop's place; everything on the break's one voice */
static float role_run(uint32_t n, float *peak_out, float *peak_lanes)
{
    static float o[BLOCK];
    uint32_t i = 0, j;
    float po = 0.0f, pl;
    while (i < n) {
        uint32_t m = n - i < BLOCK ? n - i : BLOCK;
        brk_render(o, m);
        for (j = 0; j < m; j++)
            if (fabsf(o[j]) > po)
                po = fabsf(o[j]);
        i += m;
    }
    pl = po;
    if (peak_out)
        *peak_out = po;
    if (peak_lanes)
        *peak_lanes = pl;
    return pl;
}
static void test_roles(void)
{
    uint8_t r[BRK_MAX_SLICES] = {0}, list[BRK_MAX_SLICES];
    brk_status_t st;
    float pl;
    r[0] = 1u << ROLE_KICK;
    r[4] = 1u << ROLE_SNARE | 1u << ROLE_PERC;
    r[8] = 1u << ROLE_KICK;
    CHECK(role_slices(r, 16u, ROLE_KICK, list) == 2u && list[0] == 0u && list[1] == 8u,
          "roles: KICK is slices 1 and 9");
    CHECK(role_slices(r, 16u, ROLE_PERC, list) == 1u && list[0] == 4u &&
          role_slices(r, 16u, ROLE_SNARE, list) == 1u && list[0] == 4u, "roles: one slice in two roles");
    CHECK(role_slices(r, 16u, ROLE_HAT, list) == 0u, "roles: HAT has none");
    role_test_break("KHSHKHSHKHSHKHSP");
    brk_roles(r, BRK_MAX_SLICES);
    brk_drum_lanes(0x0040u, 0u, 0u);     /* the pattern's kick on step 7: its KICK slice (1) in the loop's place */
    brk_play(1);
    {
        uint32_t sl = brk_step_len_samples();
        role_run(6u * sl + sl / 2u, 0, &pl);
        brk_status(&st);
        CHECK(st.step == 6 && st.slice == 0, "drum lanes: step 7 plays the KICK slice, not its own (%d, slice %d)",
              st.step, st.slice + 1);
        role_run(sl, 0, &pl);
        brk_status(&st);
        CHECK(st.slice == 7, "drum lanes: the loop its own again after it (slice %d)", st.slice + 1);
    }
    brk_drum_lanes(0u, 0u, 0x0001u);     /* the hat lane: no HAT slice: the loop's own slice, and said */
    brk_play(0);
    role_run(BLOCK * 4u, 0, 0);
    brk_play(1);
    role_run(brk.len, 0, &pl);
    brk_status(&st);
    CHECK(pl > 0.1f && (st.role_missing >> ROLE_HAT & 1u), "drum lanes: an empty role leaves the loop (%.3f), missing (%x)",
          pl, st.role_missing);
    brk_play(0);
    brk_drum_lanes(0u, 0u, 0u);
    role_run(BLOCK * 4u, 0, 0);
    brk_role_hit(ROLE_SNARE);            /* MIDI's drum note: now, stopped too */
    role_run(BLOCK * 8u, 0, &pl);
    brk_status(&st);
    CHECK(pl > 0.1f && st.slice == 4, "role hit: the SNARE slice at once (%.3f, slice %d)", pl, st.slice + 1);
    {
        float soft = 0.0f;
        role_run(BLOCK * 200u, 0, 0);
        brk_role_hit_vel_ctx(test_engine, ROLE_SNARE, 8u);
        role_run(BLOCK * 8u, 0, &soft);
        CHECK(fabsf(soft - pl * 0.25f) < pl * 0.02f, "a role hit at velocity 8 is a quarter (%.3f of %.3f)", soft, pl);
    }
}

/* the overlay effects (ARP): nothing on passes the sound through as it is; each one changes it and stays bounded;
 * CUT silences, DIVE darkens over its sweep, RISE thins; let go, it fades back to the dry sound */
/* the ARP page's black-key effects (PRD B-55): pad voices after the chain, on the whole mix */

static float pad_zero[BLOCK];
static void pad_run(uint32_t from, uint32_t n, int as_post)   /* buf[from..] through, into bl / br [from..] */
{
    uint32_t i, m;
    for (i = from; i < from + n; i += m) {
        m = from + n - i < BLOCK ? from + n - i : BLOCK;
        if (as_post)                     /* (the drums around the chain: joined after it) */
            brk_fx_process(pad_zero, 0, 0, 0, buf + i, bl + i, br + i, m, 0u);
        else
            brk_fx_process(buf + i, 0, 0, 0, 0, bl + i, br + i, m, 0u);
    }
}
/* the amplitude of x's component at hz over [a, b) (a single-bin DFT) */
static float tone_level(const float *x, uint32_t a, uint32_t b, float hz)
{
    float c = 0.0f, d = 0.0f, w = 6.2831853f * hz / (float)BRK_SR;
    uint32_t i;
    for (i = a; i < b; i++) {
        c += x[i] * cosf(w * (float)i);
        d += x[i] * sinf(w * (float)i);
    }
    return 2.0f * sqrtf(c * c + d * d) / (float)(b - a);
}
static void pad_put(uint32_t v, int type, float p0, float mix, uint32_t on)
{
    brk_fxslot_t s;
    brk_fxx_t d;
    brk_fx_slot_defaults(&s, type);
    s.p[0] = p0;
    s.mix = mix;
    brk_fxx_defaults(&d, type);
    brk_fx_set_fxx(BRK_FX_SLOTS + v, &d);
    brk_fx_set_pad(v, &s, on);
}
static void test_pad_fx(void)
{
    brk_fx_t p;
    uint32_t i, v, t, ok;
    float dry, held, after, post, mb, tail, late;
    brk_fx_defaults(&p);                 /* the chain: all bypassed */
    mb_fresh();
    brk_fx_set(&p);
    brk_fx_pad_buffer(fx_mem);
    tone_in(8000.0f, 0.25f, BRK_SR);
    pad_run(0u, BRK_SR / 4u, 0);
    dry = peak_of(bl, BRK_SR / 8u, BRK_SR / 4u);
    pad_put(0u, FXT_FILTER, 0.2f, 1.0f, 1u);   /* a low-pass at ~100 Hz, held */
    pad_run(0u, BRK_SR / 4u, 0);
    held = peak_of(bl, BRK_SR / 8u, BRK_SR / 4u);
    CHECK(dry > 0.2f && held < 0.01f && (brk_fx_pad_busy() & 1u),
          "PAD FX: a low-pass pad held takes the 8 kHz away (%.3f -> %.4f)", dry, held);
    pad_put(0u, FXT_FILTER, 0.2f, 1.0f, 0u);   /* let go: back to the dry sound in a few ms */
    pad_run(0u, BRK_SR / 4u, 0);
    after = peak_of(bl, BRK_SR / 20u, BRK_SR / 4u);
    CHECK(after > dry * 0.97f && !(brk_fx_pad_busy() & 1u),
          "PAD FX: let go, the dry sound back (%.3f) and the voice free", after);
    tone_in(8000.0f, 0.25f, BRK_SR);
    pad_put(1u, FXT_FILTER, 0.2f, 1.0f, 1u);   /* on the whole mix: the drums around the chain too */
    pad_run(0u, BRK_SR / 4u, 1);
    post = peak_of(bl, BRK_SR / 8u, BRK_SR / 4u);
    pad_put(1u, FXT_FILTER, 0.2f, 1.0f, 0u);
    pad_put(2u, FXT_MBCOMP, 1.0f, 1.0f, 1u);   /* MB COMP is the chain's: on a pad it passes */
    pad_run(0u, BRK_SR / 4u, 0);
    mb = peak_of(bl, BRK_SR / 8u, BRK_SR / 4u);
    pad_put(2u, FXT_MBCOMP, 1.0f, 1.0f, 0u);
    CHECK(post < 0.01f && fabsf(mb - dry) < 0.01f, "PAD FX: on the drums after the chain too (%.4f); MB COMP passes (%.3f)",
          post, mb);
    for (i = 0; i < BRK_SR; i++)         /* a burst of tone, then silence: a REVERB pad's tail rings on after it */
        buf[i] = i < BRK_SR / 10u ? 0.4f * sinf(6.2831853f * 440.0f * (float)i / (float)BRK_SR) : 0.0f;
    pad_put(3u, FXT_REVERB, 0.3f, 0.6f, 1u);
    pad_run(0u, BRK_SR / 8u, 0);
    pad_put(3u, FXT_REVERB, 0.3f, 0.6f, 0u);
    pad_run(BRK_SR / 8u, BRK_SR / 2u - BRK_SR / 8u, 0);
    tail = peak_of(bl, BRK_SR / 4u, BRK_SR / 2u);
    t = brk_fx_pad_busy() >> 3 & 1u;
    for (i = 0; i < 40u; i++)            /* 10 s more */
        pad_run(BRK_SR / 2u, BRK_SR / 4u, 0);
    late = peak_of(bl, BRK_SR / 2u, BRK_SR * 3u / 4u);
    CHECK(tail > 0.002f && t && late < 0.001f && !(brk_fx_pad_busy() >> 3 & 1u),
          "PAD FX: a REVERB pad let go rings on (%.4f, busy %u), then quiet and free (%.5f)", tail, t, late);
    for (ok = 1u, t = FXT_FILTER; t < BRK_NFXT; t++) {   /* every effect, four voices at once, bounded */
        tone_in(220.0f, 0.5f, BRK_SR);
        for (v = 0; v < BRK_PAD_V; v++)
            pad_put(v, (int)((t + v - 1u) % (BRK_NFXT - 1u) + 1u), 0.8f, 1.0f, 1u);
        pad_run(0u, BRK_SR / 4u, 0);
        held = peak_of(bl, 0u, BRK_SR / 4u);
        if (!(held < 1.01f) || held != held)
            ok = 0u;
    }
    for (v = 0; v < BRK_PAD_V; v++)
        pad_put(v, FXT_EMPTY, 0.0f, 0.0f, 0u);
    CHECK(ok, "PAD FX: every effect on four pads at once stays in range");
    {   /* a pad's TARGET (LY-035): the break an 8 kHz tone, the layer (joined after the chain) a 6 kHz one; a low-pass
         * pad on the LAYER takes the layer's away and leaves the break's, on the BREAK the other way round */
        static float lay[((BRK_SR / 4u + BLOCK - 1u) / BLOCK) * BLOCK];
        float both, lay_only, brk_only, lp_layer_b, lp_layer_l, lp_break_b, lp_break_l;
        uint32_t j;
        for (j = 0; j < BRK_SR / 4u; j++)
            lay[j] = 0.25f * sinf(6.2831853f * 6000.0f * (float)j / (float)BRK_SR);
        tone_in(8000.0f, 0.25f, BRK_SR);
        #define TGT_RUN(type, to, on) do { brk_fxslot_t s_; brk_fxx_t d_; brk_fx_slot_defaults(&s_, type); \
            s_.p[0] = 0.2f; s_.mix = 1.0f; s_.rsv[0] = (uint8_t)(to); brk_fxx_defaults(&d_, type); \
            brk_fx_set_fxx(BRK_FX_SLOTS, &d_); brk_fx_set_pad(0u, &s_, on); \
            for (j = 0; j < BRK_SR / 4u; j += BLOCK) { brk_fx_layer(lay + j); \
                brk_fx_process(buf + j, 0, 0, 0, lay + j, bl + j, br + j, BLOCK, 0u); } } while (0)
        TGT_RUN(FXT_FILTER, 0u, 0u);
        both = peak_of(bl, BRK_SR / 8u, BRK_SR / 4u);
        TGT_RUN(FXT_FILTER, 1u, 1u);     /* LAYER */
        lp_layer_b = tone_level(bl, BRK_SR / 8u, BRK_SR / 4u, 8000.0f);
        lp_layer_l = tone_level(bl, BRK_SR / 8u, BRK_SR / 4u, 6000.0f);
        TGT_RUN(FXT_FILTER, 1u, 0u);
        TGT_RUN(FXT_FILTER, 2u, 1u);     /* BREAK */
        lp_break_b = tone_level(bl, BRK_SR / 8u, BRK_SR / 4u, 8000.0f);
        lp_break_l = tone_level(bl, BRK_SR / 8u, BRK_SR / 4u, 6000.0f);
        TGT_RUN(FXT_FILTER, 2u, 0u);
        TGT_RUN(FXT_FILTER, 0u, 0u);
        brk_only = tone_level(bl, BRK_SR / 8u, BRK_SR / 4u, 8000.0f);
        lay_only = tone_level(bl, BRK_SR / 8u, BRK_SR / 4u, 6000.0f);
        #undef TGT_RUN
        brk_fx_layer(0);
        CHECK(both > 0.2f && lp_layer_b > brk_only * 0.9f && lp_layer_l < lay_only * 0.1f,
              "PAD TARGET LAYER: a low-pass takes the layer (%.3f of %.3f) and leaves the break (%.3f of %.3f)",
              lp_layer_l, lay_only, lp_layer_b, brk_only);
        CHECK(lp_break_l > lay_only * 0.9f && lp_break_b < brk_only * 0.1f,
              "PAD TARGET BREAK: a low-pass takes the break (%.3f of %.3f) and leaves the layer (%.3f of %.3f)",
              lp_break_b, brk_only, lp_break_l, lay_only);
    }
    brk_fx_pad_buffer(fx_mem);
}

/* the overlay (PRD_PACKS PO-001): a 4-bar loop of ADPCM played from its bytes, on the transport's bars: at each bar
 * line its sample is that bar's first; silent while stopped and while it's off; HALF slows it; a new one mid-play
 * starts on the bar */
static uint8_t ov_enc(int16_t x, int16_t *pred, uint8_t *idx)   /* IMA ADPCM, as the page's adpcmEncode */
{
    static const int16_t ST[89] = {7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50,
        55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449,
        494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749,
        3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899,
        15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767};
    static const int8_t AD[8] = {-1, -1, -1, -1, 2, 4, 6, 8};
    int32_t d = x - *pred, step = ST[*idx], diff = step >> 3, p;
    uint8_t code = 0;
    if (d < 0) { code = 8; d = -d; }
    if (d >= step) { code |= 4; d -= step; diff += step; }
    if (d >= step >> 1) { code |= 2; d -= step >> 1; diff += step >> 1; }
    if (d >= step >> 2) { code |= 1; diff += step >> 2; }
    p = *pred + ((code & 8) ? -diff : diff);
    *pred = (int16_t)(p > 32767 ? 32767 : p < -32768 ? -32768 : p);
    p = *idx + AD[code & 7];
    *idx = (uint8_t)(p < 0 ? 0 : p > 88 ? 88 : p);
    return code;
}
static void ov_render(float *out, float *ovo, uint32_t n)   /* blocks of BLOCK, the overlay's samples beside them */
{
    uint32_t i;
    for (i = 0; i < n; i += BLOCK) {
        brk_overlay_out(ovo + i);
        brk_render(out + i, n - i < BLOCK ? n - i : BLOCK);
    }
}

/* the layer (docs/PRD_LAYER.md): two loops, each on its own bar; a tap waits for the bar, an unquantised one comes in
 * at once in phase; one loop voice: the newer loop takes it; a shot plays from its start, at +12 in half the time; a
 * choke cuts the other; a CUT shot silences the break and lets it back; a GATE shot stops on release */
static uint32_t ly_tone(uint8_t *d, uint32_t len, float cyc, float lvl)   /* a sweep of ADPCM */
{
    int16_t pred = 0;
    uint8_t idx = 0;
    uint32_t i;
    memset(d, 0, (len + 1u) / 2u);
    for (i = 0; i < len; i++) {
        int16_t x = (int16_t)(lvl * sinf(6.2831853f * cyc * (float)i / (float)len) + 0.3f * lvl * (float)i / (float)len);
        d[i >> 1] |= (uint8_t)(ov_enc(x, &pred, &idx) << (4u * (i & 1u)));
    }
    return len;
}
static float ly_peak(float *out, float *ovo, uint32_t n, uint32_t from)
{
    uint32_t i;
    float pk = 0.0f;
    ov_render(out, ovo, n);
    for (i = from; i < n; i++)
        pk = fmaxf(pk, fabsf(ovo[i]));
    return pk;
}
static void test_layer(void)
{
    static uint8_t la[60000], lb[60000], sa[20000], sb[20000];
    static int16_t dec[120000];
    static float out[200000], ovo[200000];
    uint32_t bar = (uint32_t)(BRK_SR * 240.0f / BPM + 0.5f), la_len = 4u * (uint32_t)(RATE * 240.0f / BPM);
    uint32_t sl = (uint32_t)(RATE * 0.25f), i, t;
    adpcm_state_t st = {0, 0, 0};
    brk_ly_status_t ls;
    float pk, e;
    if (la_len > 2u * sizeof la)
        la_len = 2u * (uint32_t)sizeof la;
    ly_tone(la, la_len, 3.0f, 12000.0f);
    ly_tone(lb, la_len / 2u, 5.0f, 9000.0f);
    ly_tone(sa, sl, 40.0f, 14000.0f);
    ly_tone(sb, sl, 70.0f, 14000.0f);
    adpcm_decode(&st, la, dec, la_len);
    fresh(2u);
    brk_overlay_on(1);
    brk_ly_voices(2u, 4u);
    brk_ly_loop(0u, la, la_len, 4u);
    brk_ly_loop_cfg(0u, BRK_LY_LCFG(100u, 0, 0u, 16u, LYQ_BAR, 0u));
    brk_ly_loop(1u, lb, la_len / 2u, 2u);
    brk_ly_loop_cfg(1u, BRK_LY_LCFG_G(100u, 0, 0u, 16u, LYQ_NOW, 0u, 1u));   /* (its own group, B: as the app sets each loop) */
    brk_reset();
    brk_play(1);
    pk = ly_peak(out, ovo, 2048u, 0u);
    CHECK(pk < 1e-6f, "no loop on: the layer silent (%g)", (double)pk);
    ov_render(out, ovo, bar / 2u - 2048u);   /* mid bar 1: a tap on loop 0 (to the bar) */
    brk_ly_want(0u, 1, LYQ_BAR);
    pk = ly_peak(out, ovo, 4096u, 0u);
    brk_ly_status(&ls);
    CHECK(pk < 1e-6f && (ls.pend & 1u) && !(ls.on & 1u), "a tap waits for the bar (peak %g, pend %u)", (double)pk,
          (unsigned)ls.pend);
    {                                    /* to bar 2's first sample: loop 0 comes in on its bar 2 */
        uint32_t done = bar / 2u + 2048u;
        while (done + BLOCK <= bar + 300u) {
            ov_render(out, ovo, BLOCK);
            done += BLOCK;
        }
        brk_ly_status(&ls);
        CHECK(ls.on & 1u, "on at the bar line (on %u)", (unsigned)ls.on);
        ov_render(out, ovo, 2048u);
        e = fabsf(ovo[2047] - (float)dec[la_len / 4u + (uint32_t)((float)(done + 2047u - bar) * RATE / BRK_SR)] / 32768.0f);
        CHECK(e < 0.05f, "it plays its bar 2 (off by %g)", (double)e);
    }
    brk_ly_want(1u, 1, LYQ_NOW);         /* loop 1 at once (a hold): both sound, in phase */
    pk = ly_peak(out, ovo, 4096u, 512u);
    brk_ly_status(&ls);
    CHECK((ls.on & 3u) == 3u && pk > 0.3f, "two loops at once (on %u, peak %g)", (unsigned)ls.on, (double)pk);
    brk_ly_voices(1u, 4u);               /* one loop voice: one of them gives way */
    ov_render(out, ovo, 4096u);
    brk_ly_status(&ls);
    CHECK((ls.on & 3u) == 1u || (ls.on & 3u) == 2u, "one voice: one loop (on %u)", (unsigned)ls.on);
    brk_ly_want(0u, 1, LYQ_NOW);         /* a loop turned on takes the voice from the older */
    ov_render(out, ovo, 4096u);
    brk_ly_status(&ls);
    CHECK((ls.on & 3u) == 1u, "the newer loop takes the voice (on %u)", (unsigned)ls.on);
    brk_ly_want(0u, 0, LYQ_NOW);
    brk_ly_want(1u, 0, LYQ_NOW);
    pk = ly_peak(out, ovo, 2048u, 1024u);
    CHECK(pk < 1e-4f, "off at once: silent in 5 ms (%g)", (double)pk);
    /* clip-launcher groups: a loop in group A replaces the previous one at the next bar */
    fresh(2u);
    brk_overlay_on(1);
    brk_ly_voices(2u, 4u);
    brk_ly_loop(0u, la, la_len, 4u);
    brk_ly_loop_cfg(0u, BRK_LY_LCFG_G(100u, 0, 0u, 16u, LYQ_NOW, 0u, 0u));
    brk_ly_loop(1u, lb, la_len / 2u, 2u);
    brk_ly_loop_cfg(1u, BRK_LY_LCFG_G(100u, 0, 0u, 16u, LYQ_BAR, 0u, 0u));
    brk_reset();
    brk_play(1);
    brk_ly_want(0u, 1, LYQ_NOW);
    ov_render(out, ovo, BLOCK);
    brk_ly_want(1u, 1, LYQ_BAR);
    ov_render(out, ovo, bar + BLOCK);
    brk_ly_status(&ls);
    CHECK((ls.on & 3u) == 2u, "same group replaces earlier loop at bar (%u)", (unsigned)(ls.on & 3u));
    brk_ly_want(1u, 0, LYQ_NOW);
    ov_render(out, ovo, BLOCK);
    brk_ly_want(0u, 1, LYQ_NOW);
    ov_render(out, ovo, bar + BLOCK);
    brk_ly_restart(0u);
    ov_render(out, ovo, bar + BLOCK);
    brk_ly_status(&ls);
    CHECK(ls.on & 1u, "restart leaves loop latched (%u)", (unsigned)ls.on);
    brk_ly_want(0u, 0, LYQ_NOW);
    ov_render(out, ovo, BLOCK);
    /* the shots */
    brk_ly_shot(0u, sa, sl, (uint32_t)RATE, 0u);
    brk_ly_shot(1u, sb, sl, (uint32_t)RATE, 0u);
    brk_ly_shot_cfg(0u, BRK_LY_SCFG(100u, 0, 0u, SHM_ONE, 1u, SHQ_NOW, 0u));
    brk_ly_shot_cfg(1u, BRK_LY_SCFG(100u, 12, 0u, SHM_ONE, 1u, SHQ_NOW, 0u));
    brk_ly_hit(0u, 1);
    brk_ly_hit(0u, 0);
    ov_render(out, ovo, BLOCK);
    brk_ly_status(&ls);
    CHECK(ls.shots & 1u, "a shot sounds (%04x)", (unsigned)ls.shots);
    for (t = 0, i = 0; i < 40u && (ls.shots & 1u); i++) {
        ov_render(out, ovo, BLOCK);
        brk_ly_status(&ls);
        t += BLOCK;
    }
    e = (float)t / ((float)sl * BRK_SR / RATE);
    CHECK(e > 0.85f && e < 1.15f, "a one shot plays its length (%g of it)", (double)e);
    brk_ly_hit(1u, 1);                   /* +12: half as long */
    for (t = 0, i = 0; i < 40u; i++) {
        ov_render(out, ovo, BLOCK);
        brk_ly_status(&ls);
        if (!(ls.shots & 2u))
            break;
        t += BLOCK;
    }
    e = (float)t / ((float)sl * BRK_SR / RATE);
    CHECK(e > 0.35f && e < 0.65f, "at +12 it lasts half as long (%g)", (double)e);
    brk_ly_hit(0u, 1);                   /* choke group 1: shot 1 cuts shot 0 */
    ov_render(out, ovo, BLOCK);
    brk_ly_hit(1u, 1);
    ov_render(out, ovo, 2u * BLOCK);
    brk_ly_status(&ls);
    CHECK((ls.shots & 3u) == 2u, "a choke cuts the other within 5 ms (%04x)", (unsigned)ls.shots);
    for (i = 0; i < 20u; i++)
        ov_render(out, ovo, BLOCK);
    {   /* a shot at its own tick (brk_ly_hit_at_ctx): a quarter of a 16th before a step, on it, after it; and taken back */
        brk_status_t bs;
        float st16 = (float)BRK_SR * 15.0f / BPM;
        int k;
        for (k = -1; k <= 1; k++) {
            uint32_t want, got = 0u;
            ov_render(out, ovo, 30000u);
            brk_status(&bs);
            want = (uint32_t)((float)bs.to_next + st16 * (1.0f + 0.25f * (float)k));
            brk_ly_status(&ls);
            t = ls.starts;
            brk_ly_hit_at_ctx(test_engine, 0u, (uint32_t)((int32_t)((bs.steps + 1u) * BRK_KEY_TPS) + k * 30));
            for (i = 0; i < 20000u && !got; i += 8u) {
                ov_render(out, ovo, 8u);
                brk_ly_status(&ls);
                if (ls.starts != t)
                    got = i + 8u;
            }
            CHECK(got && fabsf((float)got - (float)want) < 20.0f, "a shot %+d/4 of a 16th off its step: %u samples on, due at %u", k, got, want);
        }
        ov_render(out, ovo, 30000u);
        brk_ly_status(&ls);
        t = ls.starts;
        brk_status(&bs);
        brk_ly_hit_at_ctx(test_engine, 0u, (bs.steps + 1u) * BRK_KEY_TPS);
        ov_render(out, ovo, 64u);
        brk_ly_hit_at_ctx(test_engine, BRK_LY_SHOTS, 0u);
        ov_render(out, ovo, 30000u);
        brk_ly_status(&ls);
        CHECK(ls.starts == t, "a shot taken back before its tick never sounds");
    }
    {   /* a shot's velocity: 16 is the plain hit sample for sample, 8 a quarter of it; waiting for its QUANT too */
        static float full[2048], v16[2048], v8[2048];
        static float zz[2048];
        float worst = 0.0f, off = 0.0f, pk = 0.0f;
        brk_play(0);
        for (i = 0; i < 40u; i++)
            ov_render(out, ovo, BLOCK);
        brk_ly_shot_cfg(0u, BRK_LY_SCFG(100u, 0, 0u, SHM_ONE, 0u, SHQ_NOW, 0u));
        for (t = 0; t < 3u; t++) {
            float *to = t == 0u ? full : t == 1u ? v16 : v8;
            if (t == 0u)
                brk_ly_hit(0u, 1);
            else
                brk_ly_hit_vel_ctx(test_engine, 0u, 1, t == 1u ? 16u : 8u);
            ov_render(zz, to, 2048u);
            for (i = 0; i < 200u; i++)
                ov_render(out, ovo, BLOCK);
        }
        for (i = 0; i < 2048u; i++) {
            worst = fmaxf(worst, fabsf(full[i] - v16[i]));
            off = fmaxf(off, fabsf(full[i] * 0.25f - v8[i]));
            pk = fmaxf(pk, fabsf(full[i]));
        }
        CHECK(pk > 0.01f && worst == 0.0f && off < 1e-4f, "a shot at velocity 16 is the plain hit, at 8 a quarter (%g, %g, %g)", (double)pk, (double)worst, (double)off);
        brk_play(1);
        ov_render(out, ovo, BLOCK);
    }
    /* a CUT shot: the break silent under it, back after */
    brk_ly_shot_cfg(0u, BRK_LY_SCFG(100u, 0, 0u, SHM_ONE, 0u, SHQ_NOW, 1u));
    {
        float before = 0.0f, during = 0.0f, after = 0.0f;
        ov_render(out, ovo, 4096u);
        for (i = 0; i < 4096u; i++)
            before = fmaxf(before, fabsf(out[i]));
        brk_ly_hit(0u, 1);
        ov_render(out, ovo, 4096u);
        for (i = 1024u; i < 4096u; i++)
            during = fmaxf(during, fabsf(out[i]));
        for (i = 0; i < 40u; i++)
            ov_render(out, ovo, BLOCK);
        ov_render(out, ovo, 8192u);
        for (i = 0; i < 8192u; i++)
            after = fmaxf(after, fabsf(out[i]));
        CHECK(before > 0.05f && during < 1e-4f && after > 0.05f, "a CUT shot silences the break, then lets it back "
              "(%g, %g, %g)", (double)before, (double)during, (double)after);
    }
    brk_ly_shot_cfg(1u, BRK_LY_SCFG(100u, -12, 0u, SHM_GATE, 0u, SHQ_NOW, 0u));   /* a GATE shot let go: gone */
    brk_ly_hit(1u, 1);
    ov_render(out, ovo, 2u * BLOCK);
    brk_ly_hit(1u, 0);
    ov_render(out, ovo, 2u * BLOCK);
    brk_ly_status(&ls);
    CHECK(!(ls.shots & 2u), "a GATE shot stops on release (%04x)", (unsigned)ls.shots);
    /* chromatic instrument: a MIDI octave doubles the playback rate; note-off uses its ADSR release */
    brk_ly_shot_cfg(1u, BRK_LY_SCFG(100u, 0, 0u, SHM_ONE, 0u, SHQ_NOW, 0u));
    brk_ly_shot_instrument(1u, 1, 60u, 0u, 0u, 127u, 0u);
    brk_ly_note(1u, 72u, 1);
    for (t = 0, i = 0; i < 40u; i++) {
        ov_render(out, ovo, BLOCK);
        brk_ly_status(&ls);
        if (!(ls.shots & 2u)) break;
        t += BLOCK;
    }
    e = (float)t / ((float)sl * BRK_SR / RATE);
    CHECK(e > 0.35f && e < 0.65f, "chromatic +12 note plays at double rate (%g)", (double)e);
    brk_ly_shot_cfg(1u, BRK_LY_SCFG(100u, 0, 0u, SHM_GATE, 0u, SHQ_NOW, 0u));
    brk_ly_note(1u, 60u, 1);
    ov_render(out, ovo, 2u * BLOCK);
    brk_ly_note(1u, 60u, 0);
    ov_render(out, ovo, 2u * BLOCK);
    brk_ly_status(&ls);
    CHECK(!(ls.shots & 2u), "chromatic note-off completes its release envelope (%04x)", (unsigned)ls.shots);
    brk_ly_note(1u, 60u, 1);
    brk_ly_note(1u, 64u, 1);
    ov_render(out, ovo, 2u * BLOCK);
    brk_ly_note(1u, 60u, 0);
    ov_render(out, ovo, 2u * BLOCK);
    brk_ly_status(&ls);
    CHECK(ls.shots & 2u, "releasing one chromatic note leaves the other held (%04x)", (unsigned)ls.shots);
    brk_ly_note(1u, 64u, 0);
    ov_render(out, ovo, 2u * BLOCK);
    brk_ly_status(&ls);
    CHECK(!(ls.shots & 2u), "last chromatic note releases its voice (%04x)", (unsigned)ls.shots);
    brk_ly_shot_cfg(1u, BRK_LY_SCFG(100u, 0, 0u, SHM_ONE, 0u, SHQ_BEAT, 0u));   /* to the beat */
    for (i = 0; i < 4u * 8u; i++) {
        brk_status_t bs;
        ov_render(out, ovo, 64u);
        brk_status(&bs);
        if ((bs.bar16 & 3) == 1)
            break;
    }
    brk_ly_hit(1u, 1);
    ov_render(out, ovo, BLOCK);
    brk_ly_status(&ls);
    CHECK(!(ls.shots & 2u), "a shot on the beat waits for it (%04x)", (unsigned)ls.shots);
    for (i = 0; i < 4u * 120u && !(ls.shots & 2u); i++) {
        ov_render(out, ovo, 64u);
        brk_ly_status(&ls);
    }
    CHECK(ls.shots & 2u, "then sounds on it");
    brk_play(0);                         /* stopped: the loops off */
    ov_render(out, ovo, BLOCK);
    brk_ly_loop_cfg(0u, BRK_LY_LCFG(100u, 0, 0u, 16u, LYQ_BAR, 1u));   /* AUTO: on when PLAY starts */
    brk_play(1);
    pk = ly_peak(out, ovo, 8192u, 4096u);
    brk_ly_status(&ls);
    CHECK((ls.on & 1u) && pk > 0.1f, "an AUTO loop comes on with PLAY (on %u, peak %g)", (unsigned)ls.on, (double)pk);
    brk_play(0);
    ov_render(out, ovo, BLOCK);
    brk_ly_status(&ls);
    CHECK(!ls.on, "stop: every loop off (%u)", (unsigned)ls.on);
    {                                    /* the pattern's layer events (LY-040/041): a GATE shot on step 3 (a step
                                          * long), loop 1 on at step 5, loop 0 on at 9 (its group's others off: both
                                          * group A here), loop 0 off at 13 */
        brk_step_t s0;
        uint16_t n0;
        uint32_t k, seen = 0u, steps_n = 0u;
        int32_t last = -1;
        brk_ly_loop_cfg(0u, BRK_LY_LCFG(100u, 0, 0u, 16u, LYQ_BAR, 0u));
        brk_ly_loop_cfg(1u, BRK_LY_LCFG(100u, 0, 0u, 16u, LYQ_NOW, 0u));
        brk_ly_voices(2u, 4u);
        brk_ly_shot_cfg(1u, BRK_LY_SCFG(100u, 0, 0u, SHM_GATE, 0u, SHQ_BEAT, 0u));
        brk_step_get(3u, &s0);
        s0.rsv[0] = (uint8_t)(BRK_EV_SHOT0 + 2u);
        brk_step_set(3u, &s0);
        brk_step_get(5u, &s0);
        s0.rsv[0] = (uint8_t)(BRK_EV_ON0 + 2u);
        brk_step_set(5u, &s0);
        brk_step_get(9u, &s0);
        s0.rsv[0] = (uint8_t)(BRK_EV_ON0 + 1u);
        brk_step_set(9u, &s0);
        brk_step_get(13u, &s0);
        s0.rsv[0] = (uint8_t)(BRK_EV_OFF0 + 1u);
        brk_step_set(13u, &s0);
        brk_ly_status(&ls);
        n0 = ls.starts;
        brk_reset();
        brk_play(1);
        while (steps_n < 16u) {
            brk_status_t bs;
            ov_render(out, ovo, 64u);
            brk_status(&bs);
            brk_ly_status(&ls);
            if (bs.step != last) {
                last = bs.step;
                steps_n++;
                continue;                /* (the step just begun: its event is in, checked at the next block) */
            }
            k = (uint32_t)bs.step;
            if (k == 3u && (ls.shots & 2u))
                seen |= 1u;
            if (k == 5u && ls.on == 2u)
                seen |= 2u;
            if (k == 9u && ls.on == 1u)
                seen |= 4u;
            if (k == 13u && !ls.on)
                seen |= 8u;
            if (k == 5u && !(ls.shots & 2u))
                seen |= 16u;             /* the GATE shot let go at the next step */
        }
        CHECK(seen == 31u && (uint16_t)(ls.starts - n0) == 1u, "the pattern's events: its shot on its step (whatever "
              "its quantise) a step long, loops on and off at theirs, a group's one at a time (seen %u, starts %u)",
              (unsigned)seen, (unsigned)(uint16_t)(ls.starts - n0));
        for (k = 3u; k < 14u; k += 2u) {
            brk_step_get(k, &s0);
            s0.rsv[0] = 0u;
            brk_step_set(k, &s0);
        }
        brk_play(0);
        ov_render(out, ovo, BLOCK);
    }
    brk_ly_clear();
    /* Keep the transition API validation last: no audio clock assumptions in this unit test. */
    {
        fresh(1u);
        brk_ly_shot(0u, sa, sl, (uint32_t)RATE, (uint32_t)(BPM * 100.0f));
        brk_ly_shot_cfg(0u, BRK_LY_SCFG(100u, 0, 0u, SHM_ONE, 0u, SHQ_NOW, 0u));
        CHECK(!brk_cut_swap(0u, &brk), "a non-CUT one-shot cannot be used as a transition fill");
        brk_ly_shot_cfg(0u, BRK_LY_SCFG(100u, 0, 0u, SHM_ONE, 0u, SHQ_NOW, 1u));
        CHECK(brk_cut_swap(0u, &brk), "a valid CUT one-shot queues a fill-assisted break change");
        CHECK(brk_cut_busy(), "a queued fill-assisted break change reports busy");
        brk_set_break(&brk);              /* cancel the queued request for following test fixtures */
        CHECK(!brk_cut_busy(), "resetting the break clears the pending fill handoff");
    }
    /* Full render-path handoff: the selected CUT shot must finish before the destination break takes over. */
    {
        static int16_t next_pcm[200000];
        static brk_break_t next_break;
        brk_ly_clear();
        fresh(1u);
        brk_ly_voices(1u, 4u);
        brk_ly_shot(0u, sa, sl, (uint32_t)RATE, (uint32_t)(BPM * 100.0f));
        brk_ly_shot_cfg(0u, BRK_LY_SCFG(100u, 0, 0u, SHM_ONE, 0u, SHQ_NOW, 1u));
        brk_overlay_on(1);
        brk_synth_break(next_pcm, RATE, BPM, 1u, &next_break);
        CHECK(brk_cut_swap(0u, &next_break), "a CUT one-shot queues a renderable break handoff");
        brk_play(1);
        {
            brk_status_t before, after;
            brk_status(&before);
            ov_render(out, ovo, 2u * bar + BLOCK);
            CHECK(brk_get_break() == &next_break, "destination break lands when the fill reaches its final sample");
            brk_status(&after);
            CHECK(after.playing && after.bar >= before.bar, "fill handoff preserves transport and does not rewind the bar counter");
        }
        brk_play(0);
        ov_render(out, ovo, BLOCK);
    }
    brk_ly_clear();
    brk_overlay_out(0);
    brk_ly_voices(1u, 3u);
}

/* STRETCH and the layer: given memory, a loop and a shot go by as slowly as the break, their pitch kept, come back with its
 * release, and the loop is then sample for sample where it would have been; without memory they keep the tempo. */
static uint32_t ov_ups(const float *o, uint32_t n)   /* the tone's periods */
{
    uint32_t i, c = 0u;
    int low = 0;
    for (i = 0; i < n; i++)
        if (o[i] < -0.05f)
            low = 1;
        else if (o[i] > 0.05f && low)
            low = 0, c++;
    return c;
}
static void test_stretch_layer(void)
{
    static uint32_t mem[BRK_STRETCH_LAYER_BYTES / 4u];
    static uint8_t ov[60000], sh[8000];
    static float out[330000], a[330000], none[330000], kept[8192];
    uint32_t len = 4u * (uint32_t)(RATE * 240.0f / BPM), i, m, bar = (uint32_t)(BRK_SR * 240.0f / BPM + 0.5f);
    float loud = 0.0f, diff = 0.0f, base = 0.0f, ph0[3], ph1[3], step = 0.0f;
    uint32_t ups[3];
    int16_t pred = 0;
    uint8_t idx = 0;
    if (len > 2u * sizeof ov)
        len = 2u * (uint32_t)sizeof ov;
    memset(ov, 0, sizeof ov);
    memset(sh, 0, sizeof sh);
    for (i = 0; i < len; i++)            /* 400 Hz at its own tempo, a little louder every bar */
        ov[i >> 1] |= (uint8_t)(ov_enc((int16_t)((8000.0f + 8000.0f * (float)i / (float)len) *
                                                 sinf(6.2831853f * 400.0f * (float)i / RATE)), &pred, &idx) << (4u * (i & 1u)));
    pred = 0, idx = 0;
    for (i = 0; i < 16000u; i++)
        sh[i >> 1] |= (uint8_t)(ov_enc((int16_t)(12000.0f * sinf(6.2831853f * 400.0f * (float)i / 22050.0f)), &pred, &idx) << (4u * (i & 1u)));
    for (m = 0; m < 3u; m++) {           /* 0 no STRETCH, 1 STRETCH without the memory, 2 with it */
        brk_ly_status_t ls;
        float *o = m == 2u ? a : none;
        fresh(2u);
        brk_stretch_layer_buffer(m == 2u ? mem : 0);
        brk_half_mode(2);
        brk_stretch(4.0f);
        brk_stretch_release(m ? 8.0f : 0.0f);
        brk_overlay(ov, len, 4u);
        brk_overlay_on(1);
        brk_overlay_out(o);
        brk_play(1);
        ov_render(out, o, 256u);
        if (m)
            brk_pad(PAD_HALF, 1);
        ov_render(out, o, 4096u);
        brk_ly_status(&ls);
        ph0[m] = (float)ls.ph[0];
        ov_render(out, o, 2u * bar - bar / 4u);
        brk_ly_status(&ls);
        ph1[m] = (float)ls.ph[0];
        ups[m] = ov_ups(o, 2u * bar - bar / 4u);
        for (i = 1; m == 2u && i < 2u * bar - bar / 4u; i++)
            step = fmaxf(step, fabsf(o[i] - o[i - 1u]));
        brk_pad(PAD_HALF, 0);
        ov_render(out, o, bar);          /* (the release is half a bar) */
        ov_render(out, o, 8192u);
        if (!m)
            memcpy(kept, o, 8192u * sizeof *o);
        else
            for (i = 0; i < 8192u; i++) {
                diff = fmaxf(diff, fabsf(o[i] - kept[i]));
                loud = fmaxf(loud, fabsf(kept[i]));
            }
        base = ph1[0] - ph0[0];
        brk_overlay_out(0);
        brk_play(0);
    }
    CHECK(base > 80.0f && fabsf(ph1[1] - ph0[1] - base) < 2.0f, "without memory the overlay keeps the tempo under STRETCH (%.0f of %.0f)",
          (double)(ph1[1] - ph0[1]), (double)base);
    CHECK(fabsf((ph1[2] - ph0[2]) * 4.0f - base) < 9.0f, "STRETCH 4x: the overlay went %.0f where it goes %.0f",
          (double)(ph1[2] - ph0[2]), (double)base);
    CHECK(ups[2] > ups[0] * 85u / 100u && ups[2] < ups[0] * 115u / 100u, "its pitch kept (%u periods, %u without)", ups[2], ups[0]);
    CHECK(step < 0.15f && loud > 0.1f, "and without a click (%.3f a sample at most)", (double)step);
    CHECK(diff < 1e-3f, "the stretch over: the overlay where it would have been, sample for sample (off by %g)", (double)diff);
    for (m = 0; m < 2u; m++) {           /* a shot: 0.73 s, at 4x 2.9 s */
        brk_ly_status_t ls;
        fresh(2u);
        brk_stretch_layer_buffer(mem);
        brk_half_mode(2);
        brk_stretch(4.0f);
        brk_stretch_release(0.0f);
        brk_ly_shot(0u, sh, 16000u, 22050u, 0u);
        brk_ly_shot_cfg(0u, BRK_LY_SCFG(100u, 0, 0u, SHM_ONE, 0u, SHQ_NOW, 0u));
        brk_play(1);
        brk_pad(PAD_HALF, (int)m);
        render(buf, 4096u, 0, 0, 0);
        brk_ly_hit(0u, 1);
        for (i = 0; i < 200000u; i += BLOCK) {
            render(buf, BLOCK, 0, 0, 0);
            brk_ly_status(&ls);
            if (!ls.shots)
                break;
        }
        ups[m] = i;
        brk_pad(PAD_HALF, 0);
        brk_play(0);
    }
    CHECK(ups[0] > 31000u && ups[0] < 33000u && ups[1] > 4u * 31000u && ups[1] < 4u * 33000u,
          "a one-shot lasts %u samples, at STRETCH 4x %u", ups[0], ups[1]);
    brk_stretch_layer_buffer(0);
    brk_stretch_release(0.0f);
    brk_stretch(1.0f);
}
/* CYCLIC: the ratio asked for is heard from 0.25x to 20x, the pitch kept, a cycle comes back D-TIME later (twice is the
 * same sound), WIDTH is heard, nothing goes quiet; let go, the break is where it would have been */
static float cyc_echo(const float *y, uint32_t n, uint32_t lag)
{
    float xy = 0.0f, xx = 1e-9f, yy = 1e-9f;
    uint32_t i;
    for (i = 0; i + lag < n; i++)
        xy += y[i] * y[i + lag], xx += y[i] * y[i], yy += y[i + lag] * y[i + lag];
    return xy / sqrtf(xx * yy);
}
static void test_cyclic(void)
{
    static const float ASK[6] = {0.25f, 0.5f, 1.5f, 4.0f, 10.0f, 20.0f};
    static float hard[16384];
    uint32_t i, k, sl, r = 1u;
    for (k = 0; k < 6u; k++) {
        float held, worst = 0.0f, ups = 0.0f, quiet = 0.0f, longest = 0.0f;
        fresh(1);
        sl = brk_step_len_samples();
        for (i = 0; i < brk.len; i++)    /* a tone of whole periods in the cycle: the splices can't be heard */
            pcm[i] = (int16_t)(12000.0f * sinf(6.2831853f * (float)i * (float)(brk.len / 50u) / (float)brk.len));
        brk_half_mode(3);
        brk_cyclic(ASK[k], 500u, 12u);
        brk_play(1);
        long_key(2u);
        brk_key(2, 1);
        render(buf, sl * 2u, 0, 0, 0);
        brk_pad(PAD_HALF, 1);
        render(buf, 8192u, 0, 0, 0);
        held = stretch_heard(4096u);
        render(buf, 22050u, 0, 0, 0);
        for (i = 1; i < 22050u; i++) {
            worst = fmaxf(worst, fabsf(buf[i] - buf[i - 1u]));
            ups += buf[i - 1u] <= 0.0f && buf[i] > 0.0f;
            quiet = fabsf(buf[i]) < 0.01f ? quiet + 1.0f : 0.0f;
            longest = fmaxf(longest, quiet);
        }
        CHECK(fabsf(held - ASK[k]) < ASK[k] * 0.03f, "CYCLIC asked for %.2fx is heard as %.2fx", (double)ASK[k], (double)held);
        CHECK(fabsf(ups - 220.5f) < 8.0f && worst < 0.12f && longest < 0.005f * BRK_SR,
              "%.2fx: its pitch kept (%.0f periods of 220), no click (%.3f), no hole (%.0f)", (double)ASK[k], (double)ups,
              (double)worst, (double)longest);
        brk_pad(PAD_HALF, 0);
        brk_key(2, 0);
    }
    for (k = 0; k < 3u; k++) {           /* noise: only what the stretch repeats is like itself later on */
        static const uint32_t D[3] = {200u, 500u, 2000u};
        float at, off;
        fresh(1);
        for (i = 0; i < brk.len; i++)
            r = r * 1664525u + 1013904223u, pcm[i] = (int16_t)((int32_t)(r >> 17) - 16384);
        brk_half_mode(3);
        brk_cyclic(8.0f, D[k], 0u);
        long_key(2u);
        brk_key(2, 1);
        render(buf, 2048u, 0, 0, 0);
        brk_pad(PAD_HALF, 1);
        render(buf, 8192u, 0, 0, 0);
        render(hard, 16384u, 0, 0, 0);
        at = cyc_echo(hard, 16384u, D[k] * 8u / 7u);
        off = cyc_echo(hard, 16384u, D[k]);
        /* (a jump goes back to the slow place: D on, 8 / 7 of it in time, for the part both cycles share) */
        CHECK(fmaxf(at, off) > 0.6f && fabsf(cyc_echo(hard, 16384u, D[k] * 3u / 5u)) < 0.3f,
              "D-TIME %u: the sound comes back a cycle later (%.2f)", D[k], (double)fmaxf(at, off));
        if (k == 1u) {
            float d = 0.0f;
            brk_cyclic(8.0f, D[k], 60u);
            render(buf, 16384u, 0, 0, 0);
            for (i = 1; i < 16384u; i++)
                d += fabsf(buf[i] - buf[i - 1u]) - fabsf(hard[i] - hard[i - 1u]);
            CHECK(d < -50.0f, "and a wide splice is softer than a hard one (%.0f)", (double)d);
        }
        brk_pad(PAD_HALF, 0);
        brk_key(2, 0);
    }
    for (k = 0; k < 3u; k++) {           /* the pad pressed and let go: 0 never, 1 CYCLIC, 2 turned to STRETCH and back held */
        static const brk_gen_t AS_IS = {0.0f, 1.0f, 0.0f, 0.0f, 0u};
        static float at0;
        brk_status_t st;
        fresh(1);
        brk_gen(&AS_IS);
        sl = brk_step_len_samples();
        brk_stretch(4.0f);
        brk_stretch_release(32.0f);      /* (STRETCH's times aren't CYCLIC's) */
        brk_cyclic(6.0f, 700u, 60u);
        brk_half_mode(3);
        brk_play(1);
        render(buf, sl * 3u + 100u, 0, 0, 0);
        brk_pad(PAD_HALF, k != 0u);
        render(buf, sl * 4u, 0, 0, 0);
        if (k == 2u)
            brk_half_mode(2);
        render(buf, sl * 4u, 0, 0, 0);
        brk_half_mode(3);
        render(buf, sl * 2u, 0, 0, 0);
        brk_pad(PAD_HALF, 0);
        render(buf, BLOCK * 2u, 0, 0, 0);
        brk_status(&st);
        CHECK(st.stretch == 1.0f, "let go, CYCLIC is off at once (%.2fx)", (double)st.stretch);
        render(buf, sl * 2u, 0, 0, 0);
        brk_status(&st);
        if (!k)
            at0 = st.pos;
        CHECK(fabsf(st.pos - at0) < (float)brk.len / 64.0f, "and the break where it would have been (%.0f samples off)", (double)(st.pos - at0));
    }
    {                                    /* AUTO-D: a tone of 150 samples' period: a whole number of them, at any tempo */
        uint32_t d, e;
        float p;
        fresh(1);
        for (i = 0; i < brk.len; i++)
            pcm[i] = (int16_t)(12000.0f * sinf(6.2831853f * (float)i / 150.0f));
        d = brk_cyclic_auto();
        brk_tempo(BPM * 1.25f);
        e = brk_cyclic_auto();
        p = (float)d / 300.0f;
        CHECK(fabsf(p - floorf(p + 0.5f)) < 0.02f && d >= 20u && d <= 2000u, "AUTO-D finds the break's period (%u, %.2f of them)", d, (double)p);
        CHECK(fabsf((float)e * 1.25f - (float)d) < 3.0f, "and follows the tempo (%u)", e);
        brk_tempo(BPM);
    }
    brk_stretch(1.0f);
    brk_stretch_release(0.0f);
    brk_half_mode(0);
}
/* CYCLIC over the pack's loops and shots: as slow as the break, their pitch kept, no click, on the bars again after */
static void test_cyclic_layer(void)
{
    static uint32_t mem[BRK_STRETCH_LAYER_BYTES / 4u];
    static uint8_t ov[60000];
    static float out[330000], a[330000], kept[8192];
    static const float RATIO[2] = {4.0f, 0.5f};
    uint32_t len = 4u * (uint32_t)(RATE * 240.0f / BPM), i, m, bar = (uint32_t)(BRK_SR * 240.0f / BPM + 0.5f), n = bar, ups[3] = {0u, 0u, 0u};
    int16_t pred = 0;
    uint8_t idx = 0;
    if (len > 2u * sizeof ov)
        len = 2u * (uint32_t)sizeof ov;
    memset(ov, 0, sizeof ov);
    for (i = 0; i < len; i++)
        ov[i >> 1] |= (uint8_t)(ov_enc((int16_t)(12000.0f * sinf(6.2831853f * (float)i * 4.0f * (4.0f * (float)bar) / (400.0f * (float)len))), &pred, &idx) << (4u * (i & 1u)));
    for (m = 0; m < 3u; m++) {
        float step = 0.0f, diff = 0.0f;
        fresh(2u);
        brk_stretch_layer_buffer(mem);
        brk_half_mode(3);
        brk_cyclic(RATIO[m ? m - 1u : 0u], 400u, 30u);
        brk_overlay(ov, len, 4u);
        brk_overlay_on(1);
        brk_overlay_out(a);
        brk_play(1);
        ov_render(out, a, 4096u);
        if (m)
            brk_pad(PAD_HALF, 1);
        ov_render(out, a, 4096u);
        ov_render(out, a, n);
        ups[m] = ov_ups(a, n);
        for (i = 1; i < n; i++)
            step = fmaxf(step, fabsf(a[i] - a[i - 1u]));
        brk_pad(PAD_HALF, 0);
        ov_render(out, a, 2u * bar);
        ov_render(out, a, 8192u);
        if (!m)
            memcpy(kept, a, sizeof kept);
        for (i = 0; i < 8192u; i++)
            diff = fmaxf(diff, fabsf(a[i] - kept[i]));
        CHECK(ups[m] > ups[0] * 97u / 100u && ups[m] < ups[0] * 103u / 100u && step < 0.15f,
              "CYCLIC %.1fx on a loop: its pitch kept (%u periods, %u without), no click (%.3f)", m ? (double)RATIO[m - 1u] : 1.0, ups[m], ups[0], (double)step);
        CHECK(diff < 1e-3f, "and over, it is on its bars (off by %g)", (double)diff);
        brk_overlay_out(0);
        brk_play(0);
    }
    brk_stretch_layer_buffer(0);
    brk_half_mode(0);
}
/* a long loop at a rate that is no quarter or half of BRK_SR (16 kHz): every sample of it at its own place, to the last bar.
 * Its place was one float: from 65,536 samples on a step of 0.3628 was rounded to 0.3594, 16 cents flat, and each bar line
 * pulled it back with a jump of up to 1 % of a bar */
static void test_loop_pitch(void)
{
    static uint8_t la[260000];
    static int16_t dec[520000];
    static float out[8192], ovo[8192];
    static const float rates[3] = {11025.0f, 16000.0f, 22050.0f};
    static const uint32_t cyc[3] = {4000u, 6000u, 8000u};
    uint32_t r, i, n;
    for (r = 0; r < 3u; r++) {
        uint32_t len = 8u * (uint32_t)(rates[r] * 240.0f / BPM), total = (uint32_t)(8.0 * BRK_SR * 240.0 / BPM), done = 0u;
        double worst[8] = {0.0}, step = (double)len / (8.0 * BRK_SR * 240.0 / BPM);
        adpcm_state_t st = {0, 0, 0};
        ly_tone(la, len, (float)cyc[r], 9000.0f);
        adpcm_decode(&st, la, dec, len);
        fresh(2u);
        brk_overlay_on(1);
        brk_ly_voices(2u, 4u);
        brk_ly_loop(0u, la, len, 8u);
        brk_ly_loop_cfg(0u, BRK_LY_LCFG(100u, 0, 0u, 16u, LYQ_NOW, 0u));
        brk_ly_want(0u, 1, LYQ_NOW);
        brk_reset();
        brk_play(1);
        while (done + BLOCK <= total) {
            ov_render(out, ovo, BLOCK);
            for (i = 0; i < BLOCK; i++) {
                double p = (double)(done + i) * step, e;
                uint32_t j = (uint32_t)p;
                if (done + i < 2048u || j + 1u >= len)
                    continue;            /* (its fade in) */
                e = fabs((double)ovo[i] * 32768.0 - ((double)dec[j] + ((double)dec[j + 1u] - (double)dec[j]) * (p - (double)j)));
                n = (uint32_t)(p * 8.0 / (double)len);
                if (n < 8u && e > worst[n])
                    worst[n] = e;
            }
            done += BLOCK;
        }
        for (i = 0; i < 8u; i++)
            CHECK(worst[i] < 1.5 * 9000.0 * 6.2831853 * (double)cyc[r] / (double)total,   /* (a bar line falls between two, the next bar too) */
                  "a loop at %g Hz is at its place in bar %u (off by up to %.0f of 9000)", (double)rates[r],
                  (unsigned)i + 1u, worst[i]);
        brk_ly_loop(0u, 0, 0u, 0u);
        brk_play(0);
    }
}

static void test_overlay(void)
{
    static uint8_t ov[60000];
    static int16_t dec[120000];
    static float out[330000], ovo[330000];
    uint32_t len = 4u * (uint32_t)(RATE * 240.0f / BPM), i, bar = (uint32_t)(BRK_SR * 240.0f / BPM + 0.5f);
    int16_t pred = 0;
    uint8_t idx = 0;
    adpcm_state_t st = {0, 0, 0};
    float peak = 0.0f, e;
    if (len > 2u * sizeof ov)
        len = 2u * (uint32_t)sizeof ov;
    memset(ov, 0, sizeof ov);
    for (i = 0; i < len; i++) {          /* a slow sweep: every place in it a different value */
        int16_t x = (int16_t)(12000.0f * sinf(6.2831853f * 3.0f * (float)i / (float)len) + 6000.0f * (float)i / (float)len);
        ov[i >> 1] |= (uint8_t)(ov_enc(x, &pred, &idx) << (4u * (i & 1u)));
    }
    adpcm_decode(&st, ov, dec, len);
    fresh(2u);
    brk_overlay(ov, len, 4u);
    brk_overlay_on(1);
    brk_overlay_out(ovo);
    ov_render(out, ovo, 2048u);         /* stopped: nothing */
    for (i = 0; i < 2048u; i++)
        peak = fmaxf(peak, fabsf(ovo[i]));
    CHECK(peak < 1e-6f, "the overlay is silent while stopped (%g)", (double)peak);
    brk_reset();
    brk_play(1);
    {                                    /* through bar 1 to bar 2's first sample (blocks of 256) */
        uint32_t done = 0u;
        while (done + BLOCK <= bar) {
            ov_render(out, ovo, BLOCK);
            done += BLOCK;
        }
        ov_render(out, ovo, bar - done + 1u);
        e = fabsf(ovo[bar - done] - (float)dec[len / 4u] / 32768.0f);
        CHECK(e < 0.02f, "bar 2 begins on the overlay's bar 2 (off by %g of %g)", (double)e, (double)dec[len / 4u] / 32768.0);
    }
    peak = 0.0f;
    ov_render(out, ovo, 4096u);
    for (i = 0; i < 4096u; i++)
        peak = fmaxf(peak, fabsf(ovo[i]));
    CHECK(peak > 0.1f && peak < 1.0f, "the overlay sounds while playing (peak %g)", (double)peak);
    brk_overlay_on(0);                   /* a built-in break: it fades out */
    ov_render(out, ovo, 8192u);
    CHECK(fabsf(ovo[8191]) < 1e-3f, "off: it fades to nothing (%g)", (double)ovo[8191]);
    brk_overlay_on(1);
    brk_overlay(0, 0u, 0u);              /* taken away mid-play: silence, no crash */
    ov_render(out, ovo, 1024u);
    CHECK(fabsf(ovo[1023]) < 1e-3f, "no overlay: silence");
    brk_overlay(ov, len, 4u);            /* back, mid-bar: on its bar again from the mark before it */
    ov_render(out, ovo, 4u * bar);
    peak = 0.0f;
    for (i = 0; i < 4u * bar; i++)
        peak = fmaxf(peak, fabsf(ovo[i]));
    CHECK(peak > 0.1f && peak < 1.0f, "a new overlay mid-play sounds (peak %g)", (double)peak);
    brk_overlay_out(0);
    brk_overlay(0, 0u, 0u);
    brk_play(0);
}

/* BAND GATE (PRD A-49j): keyed on its band, it closes a quiet band and lets a loud one through (LEVEL), the other
 * way round (DUCK); gating the BAND alone leaves the rest untouched; STEP opens it on the pattern's 16ths only; and
 * the chain's slots 5 and 6 (A-49i) sound, after the first four */
static float bg_run(float hz, float amp, float key, uint32_t trig, uint32_t scope, int hits, uint32_t slot)
{
    brk_fx_t p;
    brk_fxslot_t e;
    brk_fxx_t x;
    uint32_t i, n = BRK_SR / 2u;
    float pk = 0.0f;
    static const uint16_t off[1] = {0u};
    static const uint8_t idx[1] = {0u}, bits[1] = {2u};
    for (i = 0; i < n; i++)
        buf[i] = amp * sinf(6.2831853f * hz * (float)i / (float)BRK_SR);
    brk_fx_init();
    brk_fx_defaults(&p);
    brk_fx_slot_defaults(&e, FXT_BGATE);
    e.on = 1u;
    e.p[0] = trig == BG_STEP ? 2.0f / 7.0f : trig == BG_SLICE ? 1.0f / 6.0f : 0.6f;   /* -24 dB; 1/16; SNARE */
    e.p[1] = key;
    e.p[2] = 2.0f / 3.0f;                /* -40 dB */
    if (slot < BRK_FX_SAVED)
        p.slot[slot] = e;
    else
        brk_fx_set_ext(slot, &e);
    brk_fxx_defaults(&x, FXT_BGATE);
    x.x[2] = (float)trig / (float)(BG_TRIGS - 1u);
    x.x[3] = (float)scope / (float)(BG_SCOPES - 1u);
    brk_fx_set_fxx(slot, &x);
    brk_fx_set(&p);
    for (i = 0; i < n; i += BLOCK) {
        brk_fx_hits(off, idx, hits ? 1u : 0u, off, bits, hits ? 1u : 0u);
        brk_fx_process(buf + i, 0, 0, 0, 0, bl + i, br + i, BLOCK, 0u);
    }
    brk_fx_hits(0, 0, 0u, 0, 0, 0u);
    for (i = n - n / 10u; i < n; i++)    /* (the last 50 ms: its release, 120 ms, long done) */
        if (fabsf(bl[i]) > pk)
            pk = fabsf(bl[i]);
    return pk;
}
static void test_band_gate(void)
{
    const float k1k = 0.5372f, k180 = 0.2508f;   /* the key at 1 kHz, at 180 Hz */
    float q = bg_run(1000.0f, 0.01f, k1k, BG_LEVEL, BG_ALL, 0, 0u), l = bg_run(1000.0f, 0.25f, k1k, BG_LEVEL, BG_ALL, 0, 0u);
    CHECK(q < 0.0005f && l > 0.2f, "BAND GATE LEVEL: -40 dB in the band closed (%.5f), -12 dB open (%.3f)", q, l);
    q = bg_run(1000.0f, 0.25f, k1k, BG_DUCK, BG_ALL, 0, 0u);
    CHECK(q < 0.005f, "BAND GATE DUCK: loud in the band, closed (%.4f)", q);
    q = bg_run(8000.0f, 0.01f, k180, BG_LEVEL, BG_BAND, 0, 0u);
    l = bg_run(180.0f, 0.01f, k180, BG_LEVEL, BG_BAND, 0, 0u);
    CHECK(q > 0.008f && l < 0.002f, "BAND GATE BAND: 8 kHz passes (%.4f), the quiet band closes (%.4f)", q, l);
    q = bg_run(8000.0f, 0.01f, k180, BG_LEVEL, BG_ABOVE, 0, 0u);
    CHECK(q < 0.002f, "BAND GATE ABOVE: what is over the band closes (%.4f)", q);
    q = bg_run(1000.0f, 0.25f, k1k, BG_STEP, BG_ALL, 0, 0u);
    l = bg_run(1000.0f, 0.25f, k1k, BG_STEP, BG_ALL, 1, 0u);
    CHECK(q < 0.005f && l > 0.2f, "BAND GATE STEP: shut without a 16th (%.4f), open on them (%.3f)", q, l);
    q = bg_run(1000.0f, 0.25f, k1k, BG_SLICE, BG_ALL, 1, 0u);
    CHECK(q > 0.2f, "BAND GATE SLICE: a snare slice opens it (%.3f)", q);
    q = bg_run(1000.0f, 0.01f, k1k, BG_LEVEL, BG_ALL, 0, 5u);
    l = bg_run(1000.0f, 0.01f, k1k, BG_LEVEL, BG_ALL, 0, 4u);
    CHECK(q < 0.0005f && l < 0.0005f, "slots 5 and 6 sound (%.5f, %.5f)", l, q);
    brk_fx_init();
}

/* ROUTE (docs/PRD.md 8.5): a 6 kHz tone as source src (0 BREAK, 1 FILLS, 2 LOOPS, 3 SHOTS), going in at slot at with
 * wet of it through; slot 1 a low-pass far down (56 Hz) and slot 3 DRIVE; dj: the DJ filter (a low-pass) on it; out:
 * the trim. Its RMS out over the last quarter second */
static float route_run(uint32_t src, uint32_t at, float wet, int dj, float out)
{
    static float zero[BLOCK];
    brk_fx_t p;
    uint8_t a[BRK_SRC] = {0u, 0u, 0u, 0u};
    float w[BRK_SRC] = {1.0f, 1.0f, 1.0f, 1.0f}, e = 0.0f;
    uint32_t i, n = BRK_SR / 2u;
    brk_fx_init();
    brk_fx_defaults(&p);
    brk_fx_slot_defaults(&p.slot[0], FXT_FILTER);
    p.slot[0].p[0] = 0.1f;
    p.slot[0].p[1] = 0.0f;
    p.slot[0].p[2] = 0.0f;
    p.slot[0].mix = 1.0f;
    p.slot[0].on = 1u;
    p.dj = dj ? -0.9f : 0.0f;
    brk_fx_set(&p);
    a[src] = (uint8_t)at;
    w[src] = wet;
    brk_fx_route(a, w, 1u | (dj ? 1u << src : 0u), 1.0f, out);
    for (i = 0; i < n; i++)
        buf[i] = 0.3f * sinf(6.2831853f * 6000.0f * (float)i / (float)BRK_SR);
    for (i = 0; i < n; i += BLOCK) {
        brk_fx_sources(src == 1u ? buf + i : 0, src == 2u ? buf + i : 0, src == 3u ? buf + i : 0);
        brk_fx_process(src ? zero : buf + i, 0, 0, 0, 0, bl + i, br + i, BLOCK, 0u);
    }
    for (i = n - n / 2u; i < n; i++)
        e += bl[i] * bl[i];
    brk_fx_sources(0, 0, 0);
    w[src] = 1.0f;
    a[src] = 0u;
    brk_fx_route(a, w, 1u, 1.0f, 1.0f);
    return sqrtf(e / (float)(n / 2u));
}
static void test_route(void)
{
    float in1 = route_run(2u, 0u, 1.0f, 0, 1.0f), in2 = route_run(2u, 1u, 1.0f, 0, 1.0f);
    CHECK(in1 < 0.01f && in2 > 0.15f, "ROUTE: LOOPS in at slot 1 goes through its low-pass (%.4f), in at 2 skips it (%.3f)",
          in1, in2);
    in1 = route_run(3u, 0u, 0.0f, 0, 1.0f);
    CHECK(in1 > 0.15f, "ROUTE: SHOTS at WET 0 go around the chain (%.3f)", in1);
    in2 = route_run(3u, 0u, 0.5f, 0, 1.0f);
    CHECK(in2 > in1 * 0.4f && in2 < in1 * 0.6f, "ROUTE: WET 50 %% sends half around (%.3f of %.3f)", in2, in1);
    in1 = route_run(1u, 1u, 1.0f, 0, 1.0f);
    in2 = route_run(1u, 1u, 1.0f, 1, 1.0f);
    CHECK(in1 > 0.15f && in2 < in1 * 0.2f, "ROUTE: FILLS take the DJ filter when asked (%.3f, then %.4f)", in1, in2);
    in2 = route_run(0u, 1u, 1.0f, 0, 0.5f);
    CHECK(in2 > in1 * 0.4f && in2 < in1 * 0.6f, "ROUTE: the BREAK in at slot 2 skips slot 1, OUT -6 dB halves it (%.3f)",
          in2);
    brk_fx_init();
}

/* BUSES: half a second of a 6 kHz tone on BREAK (src 0) or LOOPS (2), slot 1 its effect, the rest empty; the RMS out over
 * the last quarter second, and *early the first 20 ms' */
static float bus_run(uint32_t src, int type, float p0, const brk_fx_buses_t *b, const uint8_t *send, float *early)
{
    static float zero[BLOCK];
    static int16_t line[61440 / 2];
    brk_fx_t p;
    float e = 0.0f, e0 = 0.0f;
    uint32_t i, n = BRK_SR / 2u;
    brk_fx_init();
    memset(line, 0, sizeof line);
    brk_fx_delay_buffer_ctx(test_fx_context, line, sizeof line / 2u);
    brk_fx_defaults(&p);
    brk_fx_slot_defaults(&p.slot[0], type);
    p.slot[0].p[0] = p0;
    p.slot[0].mix = 1.0f;
    p.slot[0].on = 1u;
    p.dj = 0.0f;
    brk_fx_set(&p);
    brk_fx_buses(b, send);
    for (i = 0; i < n; i++)
        buf[i] = 0.3f * sinf(6.2831853f * 6000.0f * (float)i / (float)BRK_SR);
    for (i = 0; i + BLOCK <= n; i += BLOCK) {
        brk_fx_sources(0, src == 2u ? buf + i : 0, 0);
        brk_fx_process(src ? zero : buf + i, 0, 0, 0, 0, bl + i, br + i, BLOCK, 0u);
    }
    for (i = n - n / 2u; i + BLOCK < n; i++)
        e += bl[i] * bl[i];
    for (i = 0; i < BRK_SR / 50u; i++)
        e0 += bl[i] * bl[i];
    if (early)
        *early = sqrtf(e0 / (float)(BRK_SR / 50u));
    brk_fx_sources(0, 0, 0);
    brk_fx_buses(0, 0);
    brk_fx_delay_buffer_ctx(test_fx_context, 0, 0u);
    return sqrtf(e / (float)(n / 2u));
}
static void test_buses(void)
{
    static const uint8_t at[BRK_SRC] = {0u, 5u, 2u, 2u}, none[BRK_SRC] = {0u}, all[BRK_SRC] = {100u, 100u, 100u, 100u};
    brk_fx_buses_t b, c;
    float a, d, e;
    uint32_t k;
    brk_fx_buses_from_route(&b, at);
    CHECK(b.src[0] == 0u && b.src[2] == 1u && b.src[3] == 1u && b.src[1] == 2u && b.slot[1] == 0x01u && b.slot[2] == 0x12u &&
          b.slot[4] == 0x14u && b.slot[5] == 0x25u && b.into[0] == 1u && b.into[1] == 2u && b.into[2] == BRK_BUSES,
          "BUSES: a route's chain is cut where a source comes in, each part into the next");
    brk_fx_buses_from_route(&b, none);
    b.src[2] = 1u;                       /* LOOPS on B, with nothing on it; the low-pass is on A */
    a = bus_run(0u, FXT_FILTER, 0.1f, &b, none, 0);
    d = bus_run(2u, FXT_FILTER, 0.1f, &b, none, 0);
    CHECK(a < 0.01f && d > 0.15f, "BUSES: A's low-pass is heard on A's source alone (%.4f, %.3f)", a, d);
    b.level[1] = 50u;
    a = bus_run(2u, FXT_FILTER, 0.1f, &b, none, 0);
    CHECK(a > d * 0.45f && a < d * 0.55f, "BUSES: a bus's LEVEL (%.3f of %.3f)", a, d);
    b.wet[0] = 50u;
    a = bus_run(0u, FXT_FILTER, 0.1f, &b, none, 0);
    CHECK(a > d * 0.45f && a < d * 0.55f, "BUSES: a bus's WET, half of what went in (%.3f of %.3f)", a, d);
    brk_fx_buses_from_route(&b, none);
    b.src[2] = BRK_BUSES;                /* LOOPS straight to MASTER, and sent to C too */
    b.send_to[2] = 2u;
    a = bus_run(2u, FXT_FILTER, 0.1f, &b, all, 0);
    CHECK(a > d * 1.9f && a < d * 2.1f, "BUSES: a SEND of all of it to an empty bus doubles it (%.3f of %.3f)", a, d);
    /* only what the effect makes, to another bus */
    brk_fx_buses_from_route(&b, none);
    b.slot_to[0] = 1u + 1u;
    b.level[1] = 0u;
    a = bus_run(0u, FXT_FILTER, 0.1f, &b, none, 0);
    CHECK(fabsf(a - d) < 0.001f, "BUSES: a slot's own sound sent away leaves what went in as it was (%.4f of %.4f)", a, d);
    b.level[1] = 100u;
    b.nodry = 1u;
    a = bus_run(0u, FXT_FILTER, 0.1f, &b, none, 0);
    CHECK(a < 0.01f, "BUSES: with no dry only what the effect makes is left (%.4f)", a);
    brk_fx_buses_from_route(&b, none);
    b.nodry = 1u;
    a = bus_run(0u, FXT_DELAY, 0.5f, &b, none, &e);
    CHECK(e < 1e-6f && a > 0.001f, "BUSES: a DELAY with no dry is silent until its first echo (%.6f, then %.4f)", e, a);
    /* buses that feed each other in a ring, and bytes that mean nothing: bounded, silence at worst */
    brk_fx_buses_from_route(&b, none);
    b.into[0] = 1u;
    b.into[1] = 0u;
    a = bus_run(0u, FXT_FILTER, 0.9f, &b, all, 0);
    memset(&c, 0xFF, sizeof c);
    d = bus_run(0u, FXT_FILTER, 0.9f, &c, all, 0);
    for (k = 0, e = 0.0f; k < BRK_SR / 2u; k++)
        e = fabsf(bl[k]) > e ? fabsf(bl[k]) : e;
    CHECK(a < 0.5f && d < 0.5f && e <= 1.0f, "BUSES: a ring and nonsense stay bounded (%.3f, %.3f)", a, d);
    brk_fx_init();
}

/* a break change without a gap: the Slice Map heard in a stream is roles_hear' (any pieces); the render goes
 * quiet itself just before the bar line when asked (brk_change_lead); its read span; a guarded part reads as silence */
static void test_change(void)
{
    uint8_t whole[BRK_MAX_SLICES], streamed[BRK_MAX_SLICES];
    roles_acc_t a;
    uint32_t at, i, same = 1u, bar, quiet_at = 0u, n;
    brk_status_t st;
    fresh(2u);
    roles_hear(&brk, whole);
    roles_begin(&a, &brk);
    for (at = 0; at < brk.len; at += 77u)   /* (odd pieces: the slices' windows cross them) */
        roles_feed(&a, brk.pcm + at, at, brk.len - at < 77u ? brk.len - at : 77u);
    roles_end(&a, streamed);
    for (i = 0; i < BRK_MAX_SLICES; i++)
        same &= whole[i] == streamed[i];
    CHECK(same, "the Slice Map in a stream of pieces is the whole one's");

    fresh(1u);
    brk_play(1);
    bar = (uint32_t)(4.0f * 60.0f / BPM * (float)BRK_SR);   /* a bar, the output's samples */
    n = 0u;
    brk_change_lead(2000u);
    while (n < bar * 2u) {               /* the first bar line passes: in the next one's 16th, quiet 2000 before it */
        float pk = 0.0f;
        brk_render(buf, BLOCK);
        for (i = 0; i < BLOCK; i++)
            if (fabsf(buf[i]) > pk)
                pk = fabsf(buf[i]);
        brk_status(&st);
        n += BLOCK;
        if (st.silent_at && !quiet_at)
            quiet_at = n;
    }
    CHECK(quiet_at > bar - 2000u && quiet_at < bar + BLOCK * 2u, "the change lead: quiet from %u, the bar line at %u",
          quiet_at, bar);
    brk_mute(0);
    brk_change_lead(0u);

    fresh(1u);
    brk_play(1);
    render(buf, bar - bar / 32u, 0, 0, 0);   /* into the bar's last 16th, played straight */
    brk_status(&st);
    CHECK(st.read_lo > brk.len * 13u / 16u && st.read_lo < st.read_hi && st.read_hi <= brk.len,
          "the read span in the last 16th: %u..%u of %u", st.read_lo, st.read_hi, brk.len);
    brk_guard(1u, &brk, 0u, brk.len);
    render(buf, BLOCK, 0, 0, 0);
    CHECK(render(buf, BLOCK * 4u, 0, 0, 0) == 0.0f, "a guarded break reads as silence");
    brk_guard(1u, 0, 0u, 0u);
    CHECK(render(buf, BLOCK * 8u, 0, 0, 0) > 0.0f, "and sounds again when let go");

    {                                    /* evac: the break's window read from a copy (the canvas), voices kept */
        static int16_t win[16384];
        static float ref[BLOCK * 16u], got[BLOCK * 16u];
        brk_break_t ev, hd;
        uint32_t lo, hi, k, same2 = 1u;
        fresh(1u);
        brk_play(1);
        render(buf, bar - bar / 32u, 0, 0, 0);
        render(ref, BLOCK * 16u, 0, 0, 0);   /* (the reference: on in place) */
        fresh(1u);
        brk_play(1);
        render(buf, bar - bar / 32u, 0, 0, 0);
        brk_status(&st);
        lo = st.read_lo;
        hi = st.read_hi;
        CHECK(hi > lo && hi - lo + 2048u <= 16384u, "the window to copy: %u..%u", lo, hi);
        for (k = lo; k < hi && k - lo < 16384u; k++)
            win[k - lo] = brk.pcm[k];
        for (k = 0; k < 2048u; k++)      /* (its head beside: the loop runs round its end at the bar line) */
            win[hi - lo + k] = brk.pcm[k];
        ev = brk;
        ev.pcm = win - lo;
        hd = brk;
        hd.pcm = win + (hi - lo);
        hd.len = 2048u;
        brk_window(&ev, lo, hi == brk.len ? hi + 2u : hi, &hd);
        brk_rebase(&brk, &ev);
        render(got, BLOCK * 16u, 0, 0, 0);
        CHECK(brk_get_break() == &ev, "rebased: the copy plays");
        for (k = 0; k < BLOCK * 16u; k++)
            same2 &= fabsf(got[k] - ref[k]) < 1e-6f;
        CHECK(same2, "a rebased window (its head beside) sounds as the break in place, sample for sample");
        brk_window(0, 0u, 0u, 0);
    }
}

static void *aligned_storage(size_t bytes, size_t alignment, void **allocation)
{
    uintptr_t address;
    *allocation = malloc(bytes + alignment - 1u);
    if (!*allocation)
        return 0;
    address = (uintptr_t)*allocation;
    address = (address + alignment - 1u) / alignment * alignment;
    return (void *)address;
}

int main(int argc, char **argv)
{
    void *engine_allocation = 0, *fx_allocation = 0;
    void *engine_memory = aligned_storage(brk_engine_context_size(), brk_engine_context_alignment(), &engine_allocation);
    void *fx_memory = aligned_storage(brk_fx_context_size(), brk_fx_context_alignment(), &fx_allocation);
    if (!engine_memory || !fx_memory) {
        fputs("engine regression: context allocation failed\n", stderr);
        free(engine_allocation); free(fx_allocation);
        return 2;
    }
    test_engine = brk_engine_context_init(engine_memory, brk_engine_context_size());
    test_fx_context = brk_fx_context_init(fx_memory, brk_fx_context_size());
    if (!test_engine || !test_fx_context) {
        fputs("engine regression: context initialization failed\n", stderr);
        free(engine_allocation); free(fx_allocation);
        return 2;
    }
    brk_fx_pad_buffer(fx_mem);           /* (once: the slots' states carry on from one test to the next, as on the FM-1) */
    if (argc > 1)
        outdir = argv[1];
    test_straight();
    test_in_order();
    test_tempo_accuracy();
    test_free_play();
    test_key_velocity();
    test_quantised_key();
    test_hold_loops();
    test_key_loops();
    test_split();
    test_split_layouts();
    test_change();
    test_clock();
    test_keep_length();
    test_resample();
    test_stretch();
    test_gate();
    test_gate_silent();
    test_swap();
    test_snap();
    test_timed_keys();
    test_reverb();
    test_stop();
    test_stop_choke();
    test_key_isolates_break();
    test_delay_slices();
    test_eq();
    test_mb_clip();
    test_shaper();
    test_band_gate();
    test_mb_detail();
    test_fx_extras();
    test_fx_contexts();
    test_overload();
    test_dj_break();
    test_slice_map();
    test_roles();
    test_generator();
    test_pads();
    test_random_modes();
    test_stretch_range();
    test_stretch_pad_ratio();
    test_keys_no_gap();
    test_stretch_time();
    test_stretch_release();
    test_stretch_slow();
    test_half_modes_apart();
    test_cyclic();
    test_cyclic_layer();
    test_stretch_keys();
    test_double_scratch();
    test_glitch();
    test_fx();
    test_adpcm();
    test_pad_settings();
    test_dub();
    test_dub_instances();
    test_styles();
    test_pad_fx();
    test_loop_pitch();
    test_overlay();
    test_stretch_layer();
    test_route();
    test_buses();
    test_layer();
    printf("%d of %d checks passed\n", checks - fails, checks);
    free(engine_allocation);
    free(fx_allocation);
    return fails ? 1 : 0;
}
