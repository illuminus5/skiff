/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments */
/* Shared DSP building blocks for the Felucca engines (all fixed point).
 * Voice output convention: add sample * amp to out[], where a full-scale
 * oscillator at amp = 1.0 (Q15 32767) contributes VOICE_FS. */
#define VOICE_FS 24000           /* per-voice level: one voice peaks near -6 dBFS before the master */

static inline int32_t mulq15(int32_t a, int32_t b) { return (a * b) >> 15; }
/* a * k / 65536 without 64-bit: a up to 2^31, k Q16 */
static inline int32_t mulq16(int32_t a, uint32_t k)
{
    return (int32_t)(((a >> 16) * (int32_t)k) + (int32_t)(((uint32_t)(a & 0xFFFF) * k) >> 16));
}
static inline int32_t clamp(int32_t v, int32_t lo, int32_t hi) { return v < lo ? lo : v > hi ? hi : v; }

/* sine, linearly interpolated between the 1024 table points (plain lookup: THD -55 dB) */
static inline int32_t sine_i(uint32_t ph)
{
    uint32_t i = ph >> 22;
    int32_t a = SINE[i], b = SINE[i + 1u];
    return a + (((b - a) * (int32_t)((ph >> 7) & 0x7FFFu)) >> 15);
}
static inline int32_t osc_sine(uint32_t ph) { return sine_i(ph); }

static __attribute__((noinline)) int32_t blep_eval(uint32_t ph, uint32_t inc)
{
    uint32_t d = inc >> 15, neg = ph >= inc;
    int32_t x, r;
    if (!d)
        return 0;
    /* At small increments d truncates to 1 and x can reach 65534. Square unsigned. */
    x = (int32_t)((neg ? ~ph : ph) / d);
    r = x + x - (int32_t)(((uint32_t)x * (uint32_t)x) >> 15) - 32768;
    return neg ? -r : r;
}

/* polyBLEP residual (Q15) around a wrap of a phase accumulator */
static inline int32_t blep(uint32_t ph, uint32_t inc)
{
    return (ph < inc || ~ph < inc) ? blep_eval(ph, inc) : 0;
}

static inline int32_t osc_saw(uint32_t ph, uint32_t inc)
{
    return ((int32_t)(ph >> 16) - 32768) - blep(ph, inc);
}

static inline int32_t osc_pulse(uint32_t ph, uint32_t inc, uint32_t pw)
{
    return (osc_saw(ph, inc) - osc_saw(ph + pw, inc)) >> 1;
}

static inline int32_t osc_tri(uint32_t ph)
{
    int32_t s = (int32_t)(ph >> 15);                 /* 0..131071 */
    return s < 65536 ? s - 32768 : 98303 - s;
}

/* tanh(x / 32768) * 32767, linearly interpolated (a plain lookup gives
 * 256-unit steps, audible on quiet signals) */
static inline int32_t softclip(int32_t x)
{
    int32_t a = x < 0 ? -x : x, i = a >> 8, y;
    if (i >= 256)
        y = TANH_Q15[256];                           /* continuous with the table */
    else
        y = TANH_Q15[i] + (((TANH_Q15[i + 1] - TANH_Q15[i]) * (a & 255)) >> 8);
    return x < 0 ? -y : y;
}

/* xorshift32 */
static inline uint32_t noise32(int32_t *st)
{
    uint32_t s = (uint32_t)*st;
    s ^= s << 13;
    s ^= s >> 17;
    s ^= s << 5;
    *st = (int32_t)s;
    return s;
}

/* Trapezoidal SVF (A. Simper), unconditionally stable. Coefficients per
 * block in Q13; signals stay within +-150000 so products fit in 32 bits. */
typedef struct { int32_t a1, a2, a3; } tsvf_t;
static __attribute__((noinline)) void tsvf_coef_k(tsvf_t *c, int32_t cut, int32_t k)   /* cut: 0..127 << 8, k: damping Q12 */
{
    int32_t i, g, den;
    cut = clamp(cut, 0, 127 << 8);
    i = cut >> 8;
    g = SVF_G[i];
    if (i < 127)                                       /* between table points: sweeps without 128 steps */
        g += ((SVF_G[i + 1] - g) * (cut & 255)) >> 8;
    den = 4096 + ((g * (g + k)) >> 12);
    c->a1 = (int32_t)((4096u << 13) / (uint32_t)den);
    c->a2 = (c->a1 * g) >> 12;
    c->a3 = (c->a2 * g) >> 12;
}
static __attribute__((noinline)) void tsvf_coef(tsvf_t *c, int32_t cut, int32_t reso)   /* reso 0..127: damping 2.0 .. ~0.15 */
{
    tsvf_coef_k(c, cut, 8192 - reso * 7600 / 127);
}

static inline int32_t tsvf_lp(const tsvf_t *c, int32_t in, int32_t *ic1, int32_t *ic2)
{
    int32_t v3 = in - *ic2;
    int32_t v1 = (c->a1 * *ic1 + c->a2 * v3) >> 13;
    int32_t v2 = *ic2 + ((c->a2 * *ic1 + c->a3 * v3) >> 13);
    *ic1 = clamp(2 * v1 - *ic1, -150000, 150000);
    *ic2 = clamp(2 * v2 - *ic2, -150000, 150000);
    return v2;
}

/* amplitude ramp over the block. Blocks are always CTL long, so x / CTL is a
 * shift (rounded towards zero, as a division); the compiler at -Os keeps
 * even constant divisions as a hardware divide, once per sample and voice */
#define CTL_LOG2 5
#if (1 << CTL_LOG2) != CTL
#error "CTL_LOG2 does not match CTL"
#endif
static inline int32_t amp_at(const vmod_t *m, uint32_t i)
{
    int32_t x = (m->amp1 - m->amp0) * (int32_t)i;
    return m->amp0 + ((x + ((x >> 31) & (CTL - 1))) >> CTL_LOG2);
}

/* a voice's sample s (Q15) at the amplitude ramp's sample i, scaled to the voice level (VOICE_FS); voice_amp2: twice
 * that, for engines whose signal peaks near half scale. ((2.5, #110) The level VOICE_FS goes into the amplitude, so
 * the signal is cut to Q15 once, rounded, the doubling inside the cut: the two floors and the << 1 of before left a
 * fading note in steps of 2, its error tied to the note. amp <= 32767 -> amp' <= VOICE_FS; |s| < 2^16 as before:
 * |s * amp'| < 2^31) */
static inline int32_t voice_amp(int32_t s, const vmod_t *m, uint32_t i)
{
    return (s * ((amp_at(m, i) * VOICE_FS) >> 15) + (1 << 14)) >> 15;
}
static inline int32_t voice_amp2(int32_t s, const vmod_t *m, uint32_t i)
{
    return (s * ((amp_at(m, i) * VOICE_FS) >> 15) + (1 << 13)) >> 14;
}

/* incremental amplitude ramp: bit-exact to amp_at(m, i) with one add per sample instead of a multiply */
typedef struct { int32_t q, d; } amp_ramp_t;
static inline amp_ramp_t amp_ramp_init(const vmod_t *m)
{
    int32_t d = m->amp1 - m->amp0;
    amp_ramp_t r = {(m->amp0 * CTL) + (d < 0 ? CTL - 1 : 0), d};
    return r;
}
static inline int32_t amp_ramp_next(amp_ramp_t *r)
{
    int32_t a = r->q >> CTL_LOG2;
    r->q += r->d;
    return a;
}
static inline int32_t voice_amp_r(int32_t s, amp_ramp_t *r)
{
    return (s * ((amp_ramp_next(r) * VOICE_FS) >> 15) + (1 << 14)) >> 15;
}
static inline int32_t voice_amp2_r(int32_t s, amp_ramp_t *r)
{
    return (s * ((amp_ramp_next(r) * VOICE_FS) >> 15) + (1 << 13)) >> 14;
}

/* a level lv (0..127, square law: 127 as it is, 64 a quarter) on the block's amplitude ramp, not per sample: m itself
 * at 127 (and out of range), else its copy in *ml. DRUM's lane LEVELs (#97), (Skiff, #21) a user sample's sounds' */
static const vmod_t *vmod_level(const vmod_t *m, vmod_t *ml, int32_t lv)
{
    int32_t gl = lv * lv * 2 + (lv * lv >> 6);           /* Q15, 64: 8256 */
    if ((uint32_t)lv >= 127u)
        return m;
    *ml = *m;
    ml->amp0 = (m->amp0 >> 4) * gl >> 11;
    ml->amp1 = (m->amp1 >> 4) * gl >> 11;
    return ml;
}

static __attribute__((noinline)) int32_t soft_knee_sat(int32_t y, int32_t a, int32_t k)
{
    int32_t x = (a - k) * 2, i = x >> 8, t;
    if (i >= 256)
        t = TANH_Q15[256];
    else
        t = TANH_Q15[i] + (((TANH_Q15[i + 1] - TANH_Q15[i]) * (x & 255)) >> 8);
    a = k + (t >> 1);
    return y < 0 ? -a : a;
}

/* linear up to k, then a soft knee: only the peaks above k saturate (|y| - k must stay < 2^30) */
static inline int32_t soft_knee(int32_t y, int32_t k)
{
    int32_t a = y < 0 ? -y : y;
    return a <= k ? y : soft_knee_sat(y, a, k);
}

/* phase increment of pitch16 (1/16 semitone) plus ct cents: whole 1/16 semitones from the table,
 * the rest (and fine, in 1/4096) as a factor (1 ct = 2.367 / 4096) */
static __attribute__((noinline)) uint32_t cents_inc(int32_t pitch16, int32_t ct, int32_t fine)
{
    int32_t d16 = ct * 16 / 100, rem = ct * 16 - d16 * 100;          /* rem: 1/1600 semitone */
    uint32_t inc = pitch_inc(clamp(pitch16 + d16, 0, 2047));
    return inc + (uint32_t)((int32_t)(inc >> 12) * (rem * 2367 / 16000 + fine));
}
