/* SPDX-License-Identifier: MPL-2.0 */
/* Original CHOPPAH bass voice. No third-party DSP source is incorporated. */
#include "choppah/synth/bass.h"

#include <stdint.h>
#include <string.h>

#define BASS_PI 3.14159265358979323846f
#define BASS_TWO_PI 6.28318530717958647692f
#define BASS_INV_SR (1.0f / (float)BASS_SAMPLE_RATE)

struct bass_context {
    uint32_t magic;
    bass_engine_t engine;
    bass_params_t params;
    float phase;
    float phase2;
    float current_hz;
    float target_hz;
    float envelope;
    float release_start;
    float filter_low;
    float filter_band;
    float pitch_drop;
    float velocity;
    float accent_level;
    uint8_t env_stage;
    uint8_t gate;
};

#define BASS_MAGIC 0x42535331u
#define ENV_OFF 0u
#define ENV_ATTACK 1u
#define ENV_DECAY 2u
#define ENV_SUSTAIN 3u
#define ENV_RELEASE 4u

static float clamp01(float x)
{
    if (x < 0.0f) return 0.0f;
    if (x > 1.0f) return 1.0f;
    return x;
}

static float fast_sine(float phase)
{
    float x;
    float y;
    phase -= (float)(int)phase;
    x = 1.0f - phase * 2.0f;
    y = 4.0f * x * (1.0f - (x < 0.0f ? -x : x));
    return 0.225f * (y * (y < 0.0f ? -y : y) - y) + y;
}

static float poly_blep(float phase, float increment)
{
    float t;
    if (increment <= 0.0f) return 0.0f;
    if (phase < increment) {
        t = phase / increment;
        return t + t - t * t - 1.0f;
    }
    if (phase > 1.0f - increment) {
        t = (phase - 1.0f) / increment;
        return t * t + t + t + 1.0f;
    }
    return 0.0f;
}

static float saw(float phase, float increment)
{
    return 2.0f * phase - 1.0f - poly_blep(phase, increment);
}

static float soft_clip(float x)
{
    float x2 = x * x;
    return x * (27.0f + x2) / (27.0f + 9.0f * x2);
}

/* C4..B4 reference frequencies. Octaves are exact binary shifts, so note-on
 * needs no libm, table allocation or expensive power function on the target. */
static float midi_hz(uint8_t note)
{
    static const float octave4[12] = {
        261.625565f, 277.182631f, 293.664768f, 311.126984f,
        329.627557f, 349.228231f, 369.994423f, 391.995436f,
        415.304698f, 440.000000f, 466.163762f, 493.883301f
    };
    int octave = (int)(note / 12u) - 5;
    float hz = octave4[note % 12u];
    while (octave > 0) { hz *= 2.0f; octave--; }
    while (octave < 0) { hz *= 0.5f; octave++; }
    return hz;
}

static float param_or(float value, float fallback)
{
    return clamp01(value == value ? value : fallback);
}

static void params_default(bass_params_t *p, bass_engine_t engine)
{
    p->tone = 0.58f;
    p->decay = 0.48f;
    p->sustain = 0.0f;
    p->release = 0.18f;
    p->resonance = 0.25f;
    p->modulation = 0.35f;
    p->drive = 0.12f;
    p->detune = 0.24f;
    p->glide = 0.0f;
    p->accent = 0.35f;
    p->fold = 0.35f;
    p->sub = 0.25f;
    if (engine == BASS_ENGINE_SUB) {
        p->tone = 0.28f; p->decay = 0.72f; p->sub = 0.65f;
    } else if (engine == BASS_ENGINE_808) {
        p->tone = 0.18f; p->decay = 0.62f; p->sub = 0.0f;
    } else if (engine == BASS_ENGINE_REESE) {
        p->tone = 0.52f; p->detune = 0.42f; p->drive = 0.28f;
    } else if (engine == BASS_ENGINE_ACID) {
        p->tone = 0.42f; p->resonance = 0.72f; p->modulation = 0.68f;
    } else if (engine == BASS_ENGINE_FM) {
        p->tone = 0.5f; p->modulation = 0.48f; p->decay = 0.55f;
    } else if (engine == BASS_ENGINE_FOLD) {
        p->tone = 0.45f; p->fold = 0.62f; p->drive = 0.2f;
    }
}

static void sanitize_params(bass_params_t *p)
{
    p->tone = param_or(p->tone, 0.5f);
    p->decay = param_or(p->decay, 0.5f);
    p->sustain = param_or(p->sustain, 0.0f);
    p->release = param_or(p->release, 0.2f);
    p->resonance = param_or(p->resonance, 0.2f);
    p->modulation = param_or(p->modulation, 0.3f);
    p->drive = param_or(p->drive, 0.0f);
    p->detune = param_or(p->detune, 0.2f);
    p->glide = param_or(p->glide, 0.0f);
    p->accent = param_or(p->accent, 0.3f);
    p->fold = param_or(p->fold, 0.3f);
    p->sub = param_or(p->sub, 0.0f);
}

size_t bass_context_size(void) { return sizeof(bass_context_t); }
size_t bass_context_alignment(void) { return 8u; }

bass_context_t *bass_context_init(void *memory, size_t bytes)
{
    bass_context_t *ctx;
    if (!memory || bytes < sizeof(bass_context_t) || ((uintptr_t)memory & 7u) != 0u)
        return NULL;
    ctx = (bass_context_t *)memory;
    memset(ctx, 0, sizeof(*ctx));
    ctx->magic = BASS_MAGIC;
    ctx->engine = BASS_ENGINE_SUB;
    params_default(&ctx->params, ctx->engine);
    return ctx;
}

void bass_context_reset(bass_context_t *ctx)
{
    if (!ctx || ctx->magic != BASS_MAGIC) return;
    ctx->phase = 0.0f;
    ctx->phase2 = 0.0f;
    ctx->current_hz = 0.0f;
    ctx->target_hz = 0.0f;
    ctx->envelope = 0.0f;
    ctx->release_start = 0.0f;
    ctx->filter_low = 0.0f;
    ctx->filter_band = 0.0f;
    ctx->pitch_drop = 0.0f;
    ctx->velocity = 0.0f;
    ctx->accent_level = 0.0f;
    ctx->env_stage = ENV_OFF;
    ctx->gate = 0u;
}

void bass_set_engine(bass_context_t *ctx, bass_engine_t engine)
{
    if (!ctx || ctx->magic != BASS_MAGIC || engine < BASS_ENGINE_SUB || engine >= BASS_ENGINE_COUNT)
        return;
    ctx->engine = engine;
    params_default(&ctx->params, engine);
    ctx->filter_low = 0.0f;
    ctx->filter_band = 0.0f;
}

bass_engine_t bass_get_engine(const bass_context_t *ctx)
{
    return ctx && ctx->magic == BASS_MAGIC ? ctx->engine : BASS_ENGINE_SUB;
}

void bass_set_params(bass_context_t *ctx, const bass_params_t *params)
{
    if (!ctx || ctx->magic != BASS_MAGIC || !params) return;
    ctx->params = *params;
    sanitize_params(&ctx->params);
}

void bass_get_params(const bass_context_t *ctx, bass_params_t *params)
{
    if (!ctx || ctx->magic != BASS_MAGIC || !params) return;
    *params = ctx->params;
}

void bass_note_on(bass_context_t *ctx, uint8_t midi_note, uint8_t velocity)
{
    float hz;
    if (!ctx || ctx->magic != BASS_MAGIC || midi_note > 127u) return;
    if (velocity == 0u) { bass_note_off(ctx); return; }
    hz = midi_hz(midi_note);
    if (ctx->current_hz <= 0.0f || ctx->params.glide <= 0.001f)
        ctx->current_hz = hz;
    ctx->target_hz = hz;
    ctx->velocity = (float)velocity * (1.0f / 127.0f);
    ctx->accent_level = ctx->velocity * ctx->params.accent;
    ctx->pitch_drop = 1.0f;
    ctx->envelope = 0.0f;
    ctx->release_start = 0.0f;
    ctx->filter_low = 0.0f;
    ctx->filter_band = 0.0f;
    ctx->env_stage = ENV_ATTACK;
    ctx->gate = 1u;
    if (ctx->engine != BASS_ENGINE_808)
        ctx->phase2 = ctx->phase;
}

void bass_note_off(bass_context_t *ctx)
{
    if (!ctx || ctx->magic != BASS_MAGIC || !ctx->gate) return;
    ctx->gate = 0u;
    ctx->release_start = ctx->envelope;
    ctx->env_stage = ENV_RELEASE;
}

static float envelope_next(bass_context_t *ctx)
{
    const float attack = 0.0015f + ctx->params.tone * 0.035f;
    const float decay = 0.025f + ctx->params.decay * 1.35f;
    const float release = 0.008f + ctx->params.release * 1.1f;
    if (ctx->env_stage == ENV_ATTACK) {
        ctx->envelope += 1.0f / (attack * (float)BASS_SAMPLE_RATE);
        if (ctx->envelope >= 1.0f) {
            ctx->envelope = 1.0f;
            ctx->env_stage = ENV_DECAY;
        }
    } else if (ctx->env_stage == ENV_DECAY) {
        float target = ctx->params.sustain;
        ctx->envelope += (target - ctx->envelope) / (decay * (float)BASS_SAMPLE_RATE);
        if (ctx->envelope <= target + 0.0001f) {
            ctx->envelope = target;
            ctx->env_stage = ctx->gate ? ENV_SUSTAIN : ENV_RELEASE;
            if (!ctx->gate) ctx->release_start = ctx->envelope;
        }
    } else if (ctx->env_stage == ENV_SUSTAIN) {
        ctx->envelope = ctx->params.sustain;
    } else if (ctx->env_stage == ENV_RELEASE) {
        ctx->envelope -= ctx->release_start / (release * (float)BASS_SAMPLE_RATE);
        if (ctx->envelope <= 0.0f) {
            ctx->envelope = 0.0f;
            ctx->env_stage = ENV_OFF;
        }
    }
    return ctx->envelope;
}

static float filter_sv(float input, float cutoff, float resonance, bass_context_t *ctx)
{
    float f = BASS_TWO_PI * cutoff * BASS_INV_SR;
    float damping = 1.92f - resonance * 1.72f;
    float high;
    if (f > 0.42f) f = 0.42f;
    high = input - ctx->filter_low - damping * ctx->filter_band;
    ctx->filter_band += f * high;
    ctx->filter_low += f * ctx->filter_band;
    return ctx->filter_low;
}

static float fast_floor(float x)
{
    int whole = (int)x;
    return (float)(whole - (x < (float)whole));
}

static float fold_sample(float x, float amount)
{
    float drive = 1.0f + amount * 9.0f;
    float y = x * drive;
    /* Triangle-wave fold; bounded arithmetic and no lookup table. */
    y -= 2.0f * fast_floor((y + 1.0f) * 0.5f);
    return (y < 0.0f ? -y : y) * 2.0f - 1.0f;
}

static float render_voice(bass_context_t *ctx, float env)
{
    float hz = ctx->current_hz;
    float increment;
    float increment2;
    float sample = 0.0f;
    float cutoff;
    float velocity = ctx->velocity;
    if (hz < 8.0f) hz = 8.0f;
    if (hz > 1800.0f) hz = 1800.0f;
    increment = hz * BASS_INV_SR;
    increment2 = increment;
    if (ctx->engine == BASS_ENGINE_REESE) {
        float spread = ctx->params.detune * 0.018f;
        increment2 = hz * (1.0f + spread) * BASS_INV_SR;
    }
    if (ctx->engine == BASS_ENGINE_808) {
        float drop = ctx->pitch_drop;
        float thz = hz * (1.0f + drop * (0.18f + ctx->params.modulation * 1.35f));
        float ti = thz * BASS_INV_SR;
        sample = fast_sine(ctx->phase) * 0.92f;
        sample += fast_sine(ctx->phase * 2.01f) * (0.035f + velocity * 0.06f);
        ctx->pitch_drop *= 0.99935f + ctx->params.decay * 0.00055f;
        ctx->phase += ti;
    } else if (ctx->engine == BASS_ENGINE_SUB) {
        float sine = fast_sine(ctx->phase);
        float tri = 1.0f - 4.0f * (ctx->phase < 0.5f ? ctx->phase : 1.0f - ctx->phase);
        sample = sine * (1.0f - ctx->params.sub) + tri * ctx->params.sub;
        ctx->phase += increment;
    } else if (ctx->engine == BASS_ENGINE_REESE) {
        float a = saw(ctx->phase, increment);
        float b = saw(ctx->phase2, increment2);
        sample = (a + b) * 0.5f;
        cutoff = 90.0f + ctx->params.tone * 8500.0f;
        sample = filter_sv(sample, cutoff, ctx->params.resonance * 0.65f, ctx);
        ctx->phase += increment;
        ctx->phase2 += increment2;
    } else if (ctx->engine == BASS_ENGINE_ACID) {
        float accent = ctx->accent_level;
        float env_cut = env * (0.15f + ctx->params.modulation * 0.85f);
        float saw_sample = saw(ctx->phase, increment);
        cutoff = 80.0f + ctx->params.tone * 9000.0f + env_cut * 7500.0f + accent * 2500.0f;
        sample = filter_sv(saw_sample, cutoff, 0.12f + ctx->params.resonance * 0.86f, ctx);
        ctx->phase += increment;
    } else if (ctx->engine == BASS_ENGINE_FM) {
        float ratio = 1.0f + ctx->params.tone * 3.0f;
        float index = ctx->params.modulation * (0.5f + env * 7.0f);
        float mod = fast_sine(ctx->phase2 * ratio) * index;
        sample = fast_sine(ctx->phase + mod * 0.16f);
        ctx->phase += increment;
        ctx->phase2 += increment * ratio;
    } else { /* BASS_ENGINE_FOLD */
        float tri = 1.0f - 4.0f * (ctx->phase < 0.5f ? ctx->phase : 1.0f - ctx->phase);
        sample = fold_sample(tri, ctx->params.fold + ctx->params.modulation * 0.35f);
        ctx->phase += increment;
    }
    if (ctx->phase >= 1.0f) ctx->phase -= (float)(int)ctx->phase;
    if (ctx->phase2 >= 1.0f) ctx->phase2 -= (float)(int)ctx->phase2;
    if (ctx->engine == BASS_ENGINE_808) {
        /* The 808 has a deliberately short transient pitch fall and a longer body. */
        sample *= 0.92f + env * 0.08f;
    }
    if (ctx->params.drive > 0.001f) {
        float gain = 1.0f + ctx->params.drive * 5.0f;
        sample = soft_clip(sample * gain) / soft_clip(gain);
    }
    return sample * env * velocity * 0.82f;
}

void bass_render(bass_context_t *ctx, float *output, size_t frames)
{
    size_t i;
    if (!output) return;
    if (!ctx || ctx->magic != BASS_MAGIC) {
        for (i = 0u; i < frames; ++i) output[i] = 0.0f;
        return;
    }
    /* Do not run oscillator and filter DSP while the monophonic voice is idle. */
    if (!ctx->gate && ctx->env_stage == ENV_OFF) {
        for (i = 0u; i < frames; ++i) output[i] = 0.0f;
        return;
    }
    for (i = 0u; i < frames; ++i) {
        float glide = ctx->params.glide;
        float env = envelope_next(ctx);
        if (glide > 0.001f) {
            float coefficient = 1.0f / (1.0f + glide * 0.08f * (float)BASS_SAMPLE_RATE);
            ctx->current_hz += (ctx->target_hz - ctx->current_hz) * coefficient;
        } else {
            ctx->current_hz = ctx->target_hz;
        }
        output[i] = render_voice(ctx, env);
    }
}
