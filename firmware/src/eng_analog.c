/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments */
/* ANALOG: two band-limited oscillators (saw / square / tri / sine / PWM),
 * noise, drive and a trapezoidal low-pass.
 * (Skiff 1.3, from Felucca 1.5) WAVE SYNC and SUB (appended: WAVE 0..4 play as they always did; firmware before reads
 * them as PWM) are two more oscillator pairs (analog_render_x):
 *   SYNC  OSC 2 a saw hard-synced to OSC 1 (a saw): it restarts with OSC 1's every cycle, band-limited at the restart
 *         (polyBLEP scaled by the step the restart makes). DTN (shown SYNC) sets OSC 2 above OSC 1, 3/16 semitone a
 *         step (127: +23.8 semitones), and the SHP routings sweep it (ENV DEST / LFO DEST SHP, the matrix's SHP: 3/16
 *         semitone a step of shape, as PWM takes them for its width): the sync sweep. MIX between the two as for
 *         every pair (OSC 2 alone at 127)
 *   SUB   OSC 1 a saw, OSC 2 a square an octave below it (detuned by DTN in cents as before): MIX (shown SUB) is the
 *         sub oscillator's level */
static const char *const N_ANALOG_WAVE[] = {"SAW", "SQR", "TRI", "SIN", "PWM", "SYNC", "SUB", "SUPERSAW", "WAVETABLE", "PALETTE", "MIXTUR", "BRASSOPH", "ARC"};
enum { AW_SYNC = 5, AW_SUB, AW_SUPERSAW, AW_WAVETABLE, AW_PALETTE, AW_MIXTUR, AW_BRASS, AW_ARC };
static const param_desc_t ANALOG_SYNC = {"SYNC", 0, 0, 127, 10, F_INT, 0};   /* DTN's range and default */
static const param_desc_t ANALOG_SUB = {"SUB", 0, 0, 127, 64, F_PCT, 0};      /* MIX's */

static const param_desc_t ANALOG_DRIFT = {"DRIFT", 0, 0, 127, 0, F_PCT, 0};
static const param_desc_t ANALOG_WARP = {"WARP", 0, 0, 127, 0, F_PCT, 0};
static const param_desc_t ANALOG_POS = {"POSITION", 0, 0, 127, 64, F_PCT, 0};
static const param_desc_t ANALOG_BANK = {"BANK", 0, 0, 127, 0, F_PCT, 0};
static const param_desc_t ANALOG_UNDERTONES = {"LADDER", 0, 0, 127, 0, F_PCT, 0};
static const param_desc_t ANALOG_SWEEP = {"SWEEP", 0, 0, 127, 10, F_PCT, 0};
static const param_desc_t ANALOG_VIBRATO = {"VIBRATO", 0, 0, 127, 0, F_PCT, 0};
static const param_desc_t ANALOG_CURRENT = {"CURRENT", 0, 0, 127, 10, F_PCT, 0};
static const param_desc_t ANALOG_CARBON = {"CARBON", 0, 0, 127, 0, F_PCT, 0};
static const param_desc_t ANALOG_PAIR = {"LAYERS", 0, 0, 127, 0, F_PCT, 0};
static const param_desc_t *analog_desc(const track_t *t, uint32_t k)
{
    if (k == 1u && t->p[P_E0] == AW_SYNC)
        return &ANALOG_SYNC;
    if (k == 2u && t->p[P_E0] == AW_SUB)
        return &ANALOG_SUB;
    if (t->p[P_E0] == AW_SUPERSAW && k == 3u)
        return &ANALOG_DRIFT;
    if (t->p[P_E0] == AW_WAVETABLE) {
        if (k == 1u)
            return &ANALOG_WARP;
        if (k == 2u)
            return &ANALOG_POS;
        if (k == 3u)
            return &ANALOG_BANK;
    }
    if (t->p[P_E0] == AW_PALETTE && k == 3u)
        return &ANALOG_PAIR;
    if (t->p[P_E0] == AW_MIXTUR && k == 3u)
        return &ANALOG_UNDERTONES;
    if (t->p[P_E0] == AW_BRASS) {
        if (k == 1u)
            return &ANALOG_SWEEP;
        if (k == 3u)
            return &ANALOG_VIBRATO;
    }
    if (t->p[P_E0] == AW_ARC) {
        if (k == 1u)
            return &ANALOG_CURRENT;
        if (k == 3u)
            return &ANALOG_CARBON;
    }
    return 0;
}

static void analog_note_on(track_t *t, voice_t *v)
{
    uint32_t sin = t->p[P_E0] == 3;
    if (sin)                                          /* ((2.7, #110) SIN: both oscillators from their zero crossing, */
        v->ph[0] = 0;                                 /* not where the voice's last note left OSC 1 (nor OSC 2 a quarter
                                                       * on: at its peak with MIX up), a click; a retrigger keeps its
                                                       * phases: voice_start) */
    v->ph[1] = sin ? 0u : v->ph[0] + 0x40000000u;
    v->s[0] = v->s[1] = 0;                            /* filter */
    if (!v->s[2])
        v->s[2] = 0x1234567 + (int32_t)v->age;        /* noise state */
    if (t->p[P_E0] >= AW_SUPERSAW) {
        v->ph[2] = v->ph[0] + 0x9e3779b9u;
        v->s[5] = 0;
        v->s[4] = (int32_t)(v->ph[0] + 0x715819cbu);
        v->s[6] = t->p[P_E2] * 774;
    }
    v->s[3] = 0;                                      /* SYNC: no restart pending */
}

/* WAVE SYNC / SUB: OSC 1 a saw, OSC 2 the synced saw / the sub square; then noise, drive and the filter as
 * analog_render. Its own function: analog_render's loop stays what it was */
static __attribute__((noinline)) void analog_render_x(track_t *t, voice_t *v, int32_t *out, uint32_t n,
                                                      const vmod_t *m)
{
    const int16_t *p = t->p;
    uint32_t sub = p[P_E0] == AW_SUB, i;
    int32_t det = p[P_E1], mix = p[P_E2], noise = p[P_E3];
    int32_t cut = (p[P_E4] << 8) + m->cutoff + (p[P_E7] * (v->pitch16 - 60 * 16) >> 4);
    tsvf_t flt;
    int32_t drive = 32768 + p[P_E6] * 512;
    int32_t m2 = mix * 258, m1 = 32767 - m2;
    int32_t nz = noise * 200, drv = p[P_E6];
    uint32_t ph0 = v->ph[0], ph1 = v->ph[1], inc1 = m->inc, inc2;
    int32_t ic1 = v->s[0], ic2 = v->s[1], nst = v->s[2];
    int32_t jl = v->s[3];                             /* SYNC: 1 + the step of a restart a sample ago (16 bits), 0 none */
    if (sub) {                                        /* an octave below OSC 1, DTN as OSC 2 always had it */
        inc2 = (det ? cents_inc(m->pitch16, det, 0) : inc1) >> 1;
    } else {                                          /* DTN and the shape above OSC 1, 3/16 semitone a step */
        inc2 = pitch_inc(clamp(m->pitch16 + det * 3 + (((m->shape - (64 << 8)) * 3) >> 8), 0, 2047));
        if (m->fine)
            inc2 += (uint32_t)((int32_t)(inc2 >> 12) * m->fine);
    }
    tsvf_coef(&flt, cut, p[P_E5]);
    for (i = 0; i < n; i++) {
        int32_t a = osc_saw(ph0, inc1), b, s;
        if (sub) {
            b = osc_pulse(ph1, inc2, 0x80000000u);
        } else {
            int32_t bl = blep(ph1, inc2);
            if (jl) {                                 /* just restarted: the step was jl - 1, not a whole cycle */
                bl = (bl * ((jl - 1) >> 1)) >> 15;
                jl = 0;
            }
            b = (int32_t)(ph1 >> 16) - 32768 - bl;
            if (ph0 > 0xFFFFFFFFu - inc1)             /* OSC 1 restarts it before the next sample: round that step */
                b -= (blep(ph0, inc1) * (int32_t)(ph1 >> 17)) >> 15;
        }
        ph0 += inc1;
        ph1 += inc2;
        if (!sub && ph0 < inc1) {                     /* OSC 1 wrapped: OSC 2 restarts at the same point */
            uint32_t f = ph0 / ((inc1 >> 16) | 1u);   /* the part of a sample since, 0..65535 */
            uint32_t at = ph1 - f * (inc2 >> 16);     /* OSC 2 at the wrap */
            jl = (int32_t)(at >> 16) + 1;
            ph1 = f * (inc2 >> 16);
        }
        s = mulq15(a, m1) + mulq15(b, m2);
        if (nz)
            s += mulq15((int32_t)(noise32(&nst) >> 17) - 16384, nz);
        if (drv)
            s = softclip(((s >> 2) * (drive >> 2)) >> 11);
        s = soft_knee(tsvf_lp(&flt, s >> 1, &ic1, &ic2), 16000) << 1;
        out[i] += voice_amp2(s, m, i);
    }
    v->ph[0] = ph0;
    v->ph[1] = ph1;
    v->s[0] = ic1;
    v->s[1] = ic2;
    v->s[2] = nst;
    v->s[3] = jl;
}

/* For the normal MIDI range, skip both edge corrections when neither
 * pulse edge lies within one sample of the phase wrap. */
static inline int32_t analog_pwm(uint32_t phase, uint32_t step, uint32_t width)
{
#if defined(__APPLE__) && defined(__aarch64__)
    uint32_t other = phase + width;
    int32_t value = (int32_t)(phase >> 16) - (int32_t)(other >> 16);
    if ((phase + step < step * 2u) | (other + step < step * 2u) | (step > 0x7FFFFFFFu))
        value += blep(other, step) - blep(phase, step);
    return value >> 1;
#else
    return osc_pulse(phase, step, width);
#endif
}

/* WAVE 0..4: the loop as it always was */
static inline __attribute__((always_inline)) void analog_osc(track_t *t, voice_t *v, int32_t *out, uint32_t n,
                                                             const vmod_t *m)
{
    const int16_t *p = t->p;
    uint32_t wave = (uint32_t)p[P_E0], i;
    int32_t det = p[P_E1], mix = p[P_E2], noise = p[P_E3];
    int32_t cut = (p[P_E4] << 8) + m->cutoff + (p[P_E7] * (v->pitch16 - 60 * 16) >> 4);
    tsvf_t flt;
    int32_t drive = 32768 + p[P_E6] * 512;                       /* 1x .. 3x */
    uint32_t inc1 = m->inc;
    uint32_t inc2 = det ? cents_inc(m->pitch16, det, 0) : inc1;      /* DTN in cents */
    uint32_t pw = 0x80000000u + (uint32_t)((m->shape - (64 << 8)) << 15);
    int32_t m2 = mix * 258, m1 = 32767 - m2;                    /* osc mix Q15 */
    int32_t nz = noise * 200, drv = p[P_E6];
    uint32_t ph0 = v->ph[0], ph1 = v->ph[1];                  /* state in locals: out[] may alias v->s[] */
    int32_t ic1 = v->s[0], ic2 = v->s[1], nst = v->s[2];
    tsvf_coef(&flt, cut, p[P_E5]);
    for (i = 0; i < n; i++) {
        int32_t a, b, s;
        switch (wave) {
        case 1:
            a = osc_pulse(ph0, inc1, 0x80000000u);
            b = osc_pulse(ph1, inc2, 0x80000000u);
            break;
        case 2:
            a = osc_tri(ph0);
            b = osc_tri(ph1);
            break;
        case 3:
            a = osc_sine(ph0);
            b = osc_sine(ph1);
            break;
        case 4:
            a = analog_pwm(ph0, inc1, pw);
            b = analog_pwm(ph1, inc2, pw);
            break;
        default:
            a = osc_saw(ph0, inc1);
            b = osc_saw(ph1, inc2);
            break;
        }
        ph0 += inc1;
        ph1 += inc2;
        s = mulq15(a, m1) + mulq15(b, m2);
        if (nz)
            s += mulq15((int32_t)(noise32(&nst) >> 17) - 16384, nz);
        if (drv)
            s = softclip(((s >> 2) * (drive >> 2)) >> 11);   /* pre-shifts: drive is up to 3x, no overflow */
        {   /* filter, linear up to half scale, then a soft knee (only resonance peaks saturate); soft_knee()
             * written out: the host compiler makes this loop 1 % slower with the call */
            int32_t y = tsvf_lp(&flt, s >> 1, &ic1, &ic2);
            int32_t a = y < 0 ? -y : y;
            if (a > 16000) {
                a = 16000 + (softclip((a - 16000) * 2) >> 1);
                y = y < 0 ? -a : a;
            }
            s = y << 1;
        }
        out[i] += voice_amp2(s, m, i);
    }
    v->ph[0] = ph0;
    v->ph[1] = ph1;
    v->s[0] = ic1;
    v->s[1] = ic2;
    v->s[2] = nst;
}
#include "soundplus_tables.h"

static inline int32_t soundplus_frame(uint32_t frame, uint32_t phase)
{
    const int16_t *samples = SOUNDPLUS_WAVES[frame];
    uint32_t index = phase >> 26;
    int32_t fraction = (phase >> 18) & 255u;
    int32_t a, b;
    if (index < 32u) {
        a = samples[index];
        b = samples[index + 1u];
    } else {
        a = -samples[64u - index];
        b = -samples[63u - index];
    }
    return a + ((b - a) * fraction >> 8);
}

static inline int32_t palette_wave(uint32_t wave, uint32_t phase, uint32_t step)
{
    switch (wave) {
    case 0: return osc_sine(phase);
    case 1: return osc_tri(phase);
    case 2: return osc_saw(phase, step);
    default: return osc_pulse(phase, step, 0x80000000u);
    }
}

static __attribute__((noinline)) void analog_soundplus(track_t *t, voice_t *v, int32_t *out,
                                                       uint32_t n, const vmod_t *m)
{
    const int16_t *p = t->p;
    uint32_t wave = p[P_E0], phase = v->ph[0], side = v->ph[1], third = v->ph[2];
    uint32_t step = m->inc;
    uint32_t aux = cents_inc(m->pitch16, p[P_E1], m->fine);
    uint32_t lower = cents_inc(m->pitch16, -p[P_E1], m->fine);
    int32_t blend = p[P_E2] * 258;
    uint32_t pair = (uint32_t)p[P_E3] >> 3;
    uint32_t bank = pair >= 8u ? 4u : 0u;
    int32_t morph = clamp(v->s[6], 0, 98301);
    int32_t target = clamp(blend + (m->shape - 16384), 0, 32767) * 3;
    int32_t morph_step = (target - morph) / (int32_t)CTL;
    if (wave == AW_WAVETABLE)
        v->s[6] = target;
    /* The richest frame has four partials. Fade to sine before the fourth can alias. */
    int32_t warp = p[P_E1] * 16;
    int32_t detail = 32767 - clamp((int32_t)(step >> 12) - 65536 + warp * 8, 0, 32767);
    int32_t cut = p[P_E4] * 256 + m->cutoff + (p[P_E7] * (v->pitch16 - 960) >> 4);
    int32_t ic1 = v->s[0], ic2 = v->s[1];
    tsvf_t filter;
    tsvf_coef(&filter, cut, p[P_E5]);
    if (wave == AW_SUPERSAW) {
        uint32_t drift_phase = (uint32_t)v->s[5];
        int32_t drift = (osc_sine(drift_phase) * p[P_E3]) >> 16;
        aux += (uint32_t)((int32_t)(aux >> 15) * drift);
        lower -= (uint32_t)((int32_t)(lower >> 15) * drift);
        v->s[5] = (int32_t)(drift_phase + n * 31000u);
    }
    for (uint32_t i = 0; i < n; ++i) {
        int32_t sample, y;
        if (wave == AW_SUPERSAW) {
            int32_t center = osc_saw(phase, step);
            int32_t sides = (osc_saw(side, aux) + osc_saw(third, lower)) >> 1;
            sample = center + mulq15(sides - center, blend);
        } else if (wave == AW_WAVETABLE) {
            uint32_t frame = bank + (uint32_t)(morph >> 15);
            int32_t sine = osc_sine(phase);
            uint32_t bent = phase + (uint32_t)(sine * warp);
            int32_t a = soundplus_frame(frame, bent);
            int32_t b = soundplus_frame(frame + 1u, bent);
            int32_t table = a + mulq15(b - a, morph & 32767);
            morph += morph_step;
            sample = sine + mulq15(table - sine, detail);
        } else {
            int32_t a = palette_wave(pair >> 2, phase, step);
            int32_t b = palette_wave(pair & 3u, side, aux);
            sample = a + mulq15(b - a, blend);
        }
        phase += step;
        side += aux;
        third += lower;
        if (p[P_E6])
            sample = softclip(sample + mulq15(sample, p[P_E6] * 130));
        y = soft_knee(tsvf_lp(&filter, sample >> 1, &ic1, &ic2), 16000);
        out[i] += voice_amp(y * 2, m, i) * 2;
    }
    v->ph[0] = phase;
    v->ph[1] = side;
    v->ph[2] = third;
    v->s[0] = ic1;
    v->s[1] = ic2;
}

/* Original Skiff voiced extensions. Three independent undertones, a lip-like
 * envelope-driven harmonic sweep, and a bounded, pitch-locked arc waveform. */
static __attribute__((noinline)) void analog_voiced(track_t *t, voice_t *v, int32_t *out,
                                                    uint32_t n, const vmod_t *m)
{
    static const uint8_t dividers[4][3] = {{2, 3, 5}, {2, 4, 6}, {3, 4, 7}, {2, 5, 8}};
    const int16_t *p = t->p;
    uint32_t mode = (uint32_t)p[P_E0], f = m->inc, phase = v->ph[0];
    if (mode == AW_MIXTUR && p[P_E1])
        f = cents_inc(m->pitch16, p[P_E1], m->fine);
    uint32_t side = v->ph[1], third = v->ph[2], low = (uint32_t)v->s[4];
    const uint8_t *ratios = dividers[(uint32_t)clamp(p[P_E3], 0, 127) >> 5];
    uint32_t df1 = f / ratios[0], df2 = f / ratios[1], df3 = f / ratios[2];
    int32_t w1 = clamp(((int32_t)(df1 >> 10) - 2380) * 23, 0, 32767);
    int32_t w2 = clamp(((int32_t)(df2 >> 10) - 2380) * 23, 0, 32767);
    int32_t w3 = clamp(((int32_t)(df3 >> 10) - 2380) * 23, 0, 32767);
    int32_t amount = p[P_E2] * 258;
    tsvf_t filter;
    int32_t z1 = v->s[0], z2 = v->s[1];
    int32_t cut = p[P_E4] * 256 + m->cutoff + (p[P_E7] * (v->pitch16 - 960) >> 4);
    tsvf_coef(&filter, cut, p[P_E5]);
    if (mode == AW_BRASS) {
        uint32_t lfo = (uint32_t)v->s[5];
        int32_t vibrato = (osc_sine(lfo) * p[P_E3]) >> 17;
        f += (uint32_t)((int32_t)(f >> 15) * vibrato);
        v->s[5] = (int32_t)(lfo + n * 487000u);
    }
    for (uint32_t i = 0; i < n; ++i) {
        int32_t tone;
        if (mode == AW_MIXTUR) {
            int32_t sub = mulq15(osc_saw(side, df1), w1) +
                          mulq15(osc_saw(third, df2), w2) +
                          mulq15(osc_saw(low, df3), w3);
            int32_t top = osc_saw(phase, f);
            tone = top + mulq15((sub >> 2) - top, amount);
        } else if (mode == AW_BRASS) {
            int32_t sine = osc_sine(phase);
            int32_t brightness = clamp((amount >> 1) + (amp_at(m, i) * p[P_E1] >> 8), 0, 24576);
            int32_t harmonic = f < 0x26000000u ? osc_sine(phase * 3u) >> 1 : 0;
            tone = (sine >> 1) + mulq15(harmonic, brightness);
            if (f < 0x38000000u)
                tone += mulq15(osc_sine(phase * 2u) >> 1, brightness >> 1);
        } else {
            uint32_t width = 0x80000000u - (uint32_t)p[P_E3] * 0x600000u;
            int32_t sine = osc_sine(phase), arc = osc_pulse(phase, f, width);
            tone = sine + mulq15(arc - sine, amount);
            if (p[P_E1])
                tone = softclip(tone + mulq15(tone, p[P_E1] * 190));
        }
        int32_t y = soft_knee(tsvf_lp(&filter, tone >> 1, &z1, &z2), 16000);
        out[i] += voice_amp(y * 2, m, i) * 2;
        phase += f;
        side += df1;
        third += df2;
        low += df3;
    }
    v->ph[0] = phase;
    v->ph[1] = side;
    v->ph[2] = third;
    v->s[4] = (int32_t)low;
    v->s[0] = z1;
    v->s[1] = z2;
}

static __attribute__((noinline)) void analog_render(track_t *t, voice_t *v, int32_t *out, uint32_t n, const vmod_t *m)
{
    if (t->p[P_E0] >= AW_SYNC)
        analog_render_x(t, v, out, n, m);
    else
        analog_osc(t, v, out, n, m);
}

static void analog_select(track_t *t, voice_t *v, int32_t *out, uint32_t n, const vmod_t *m)
{
    if (t->p[P_E0] >= AW_MIXTUR)
        analog_voiced(t, v, out, n, m);
    else if (t->p[P_E0] >= AW_SUPERSAW)
        analog_soundplus(t, v, out, n, m);
    else
        analog_render(t, v, out, n, m);
}

static const preset_t ANALOG_PRESETS[] = {
    {"SAW LEAD", {0, 12, 64, 0, 90, 30, 10, 64}, {4, 70, 100, 50}, 20, 1, FX(0, 10, 45, 30), TAG(PT_LEAD)},
    {"SOFT PAD", {0, 20, 64, 4, 60, 10, 0, 32}, {80, 90, 110, 95}, 10, 0, FX(0, 60, 20, 70), TAG(PT_PAD)},
    {"SQR BASS", {1, 0, 0, 0, 50, 70, 40, 64}, {0, 60, 40, 30}, 30, 1, FX(5, 0, 10, 10), TAG(PT_BASS)},
    {"PWM STR", {4, 8, 40, 0, 75, 20, 0, 48}, {60, 80, 110, 85}, 8, 0, FX(0, 50, 20, 60), TAG(PT_PAD)},
    {"ACID", {0, 0, 0, 0, 50, 100, 25, 64}, {0, 55, 20, 30}, 48, 1, FX(20, 0, 45, 15), TAG(PT_BASS)},
    {"SINE KEY", {3, 6, 50, 0, 127, 0, 0, 0}, {2, 80, 30, 70}, 0, 0, FX(0, 30, 25, 40), TAG(PT_KEYS)},
    {"RAVE", {4, 30, 64, 0, 85, 20, 30, 64}, {20, 80, 110, 60}, 10, 1, FX(30, 40, 30, 30), TAG(PT_LEAD)},
    {"SUB BASS", {3, 0, 0, 0, 40, 0, 20, 0}, {0, 60, 100, 20}, 0, 1, FX(0, 0, 0, 10), TAG(PT_BASS)},
    {"SYNTH PLUCK", {0, 8, 50, 0, 30, 40, 0, 64}, {0, 88, 0, 60}, 55, 0, FX(0, 20, 50, 30), TAG(PT_PLUCK)},
    {"SYNTH BRASS", {0, 10, 64, 0, 45, 20, 10, 64}, {35, 70, 90, 45}, 40, 0, FX(0, 20, 20, 40), TAG(PT_LEAD)},
    {"WIND SWEEP", {0, 0, 0, 90, 30, 90, 0, 0}, {60, 90, 60, 80}, 50, 0, FX(0, 30, 30, 70), TAG(PT_FX)},
    {"STRINGS", {4, 6, 64, 0, 92, 8, 0, 48}, {48, 90, 118, 72}, 6, 0, FX(0, 95, 15, 55), MORE({P_LD_SHP, 20}, {P_LRATE, 72}, {P_LD_PIT, 8}, {P_LFADE, 80}), TAG(PT_PAD)},   /* ((Skiff phase 9) as SOFT PAD to the ear: a bright string
                                                                         * machine now, its PWM moving, a late vibrato) */
    /* (Skiff) for the themes: CRYPT (dungeon synth), NEON (synthwave), QUARK (particles) */
    {"BONE FLUTE", {2, 3, 30, 22, 84, 15, 0, 64}, {56, 80, 110, 64}, 6, 1, FX(0, 15, 30, 85), MORE({P_LRATE, 84}, {P_LFADE, 90}, {P_LD_PIT, 8}), TAG(PT_LEAD)},
    {"WAR HORN", {0, 5, 64, 4, 42, 12, 20, 64}, {72, 80, 110, 80}, 30, 1, FX(0, 10, 10, 90), MORE({P_LRATE, 80}, {P_LFADE, 96}, {P_LD_PIT, 8}), TAG(PT_LEAD)},
    {"DARK STRINGS", {1, 4, 64, 6, 40, 34, 22, 40}, {100, 90, 120, 105}, 10, 0, FX(0, 30, 0, 110), MORE({P_LRATE, 30}, {P_LD_FLT, 8}, {P_LD_PIT, 8}, {P_LFADE, 110}), TAG(PT_PAD)},   /* ((phase 9) hollow and dark, a slow swell) */
    {"NIGHT BASS", {0, 7, 64, 0, 40, 35, 15, 64}, {0, 64, 50, 30}, 45, 1, FX(0, 5, 10, 8), TAG(PT_BASS)},
    {"NEON LEAD", {0, 14, 64, 0, 92, 25, 12, 64}, {6, 70, 110, 55}, 14, 1, FX(0, 25, 55, 40), MORE({P_LRATE, 86}, {P_LFADE, 92}, {P_LD_PIT, 11}, {P_GLIDE, 28}), TAG(PT_LEAD)},
    {"SUNSET PAD", {4, 9, 55, 0, 74, 15, 0, 48}, {78, 90, 115, 92}, 10, 0, FX(0, 85, 25, 70), MORE({P_LWAVE, 1}, {P_LRATE, 52}, {P_LD_SHP, 48}), TAG(PT_PAD)},
    {"HERO BRASS", {0, 16, 64, 0, 50, 18, 8, 56}, {50, 75, 95, 55}, 44, 0, FX(0, 45, 20, 45), TAG(PT_PAD)},
    {"SYN TOM", {3, 0, 0, 6, 127, 0, 25, 0}, {0, 76, 0, 60}, 0, 0, FX(0, 0, 10, 45), MORE({P_ED_PIT, 63}), TAG(PT_DRUM)},
    {"QUANTA", {3, 0, 0, 0, 127, 0, 0, 0}, {0, 64, 127, 50}, 0, 1, FX(0, 0, 55, 35), MORE({P_LWAVE, 4}, {P_LRATE, 96}, {P_LD_PIT, 50}), TAG(PT_FX)},
    /* (Skiff phase 9) more for every engine: basses, kits */
    {"REESE", {0, 40, 64, 0, 52, 15, 30, 32}, {0, 64, 127, 30}, 10, 1, FX(10, 20, 5, 10), MORE({P_LRATE, 30}, {P_LD_FLT, 8}), TAG(PT_BASS)},
    {"DRIVE BASS", {0, 14, 64, 0, 62, 20, 10, 64}, {0, 64, 64, 25}, 24, 1, FX(40, 0, 5, 5), MORE({P_DTYPE, 1}, {P_DTONE, -32}), TAG(PT_BASS)},
    /* (1.3) WAVE SYNC: the envelope sweeps the synced saw (ENV DEST SHAPE); SUB: a saw on its square an octave down */
    {"HARD SYNC", {5, 36, 96, 0, 88, 24, 12, 64}, {2, 70, 96, 40}, 16, 1, FX(0, 15, 40, 30), MORE({P_ED_SHP, 44}, {P_GLIDE, 20}), TAG(PT_LEAD)},
    {"SUB SAW", {6, 0, 80, 0, 70, 22, 6, 64}, {0, 60, 110, 22}, 20, 1, FX(0, 0, 5, 10), TAG(PT_BASS)},
    {"VELVET PAD", {AW_SUPERSAW, 18, 86, 17, 68, 10, 0, 41}, {77, 90, 111, 91}, 0, 0, FX(0, 55, 15, 58), TAG(PT_PAD)},
    {"MIDNIGHT STR", {AW_SUPERSAW, 22, 83, 28, 84, 8, 0, 48}, {58, 83, 117, 80}, 0, 0, FX(0, 68, 14, 47), TAG(PT_PAD)},
    {"NEO SOUL", {AW_SUPERSAW, 12, 54, 15, 77, 22, 0, 53}, {16, 76, 82, 62}, 0, 0, FX(0, 40, 15, 41), TAG(PT_KEYS)},
    {"WARM ANALOG", {AW_SUPERSAW, 15, 64, 7, 52, 9, 10, 43}, {28, 79, 109, 51}, 0, 0, FX(0, 23, 9, 24), TAG(PT_PAD)},
    {"SLOW MOTION", {AW_SUPERSAW, 34, 91, 68, 65, 12, 0, 52}, {105, 100, 106, 97}, 0, 0, FX(0, 65, 20, 78), TAG(PT_PAD)},
    {"CITY LIGHTS", {AW_SUPERSAW, 20, 72, 37, 99, 26, 6, 60}, {14, 60, 96, 55}, 0, 0, FX(0, 47, 36, 45), TAG(PT_KEYS)},
    {"DREAM LEAD", {AW_SUPERSAW, 25, 96, 19, 94, 23, 13, 66}, {13, 83, 118, 62}, 0, 1, FX(6, 45, 45, 53), TAG(PT_LEAD)},
    {"SOFT HORIZON", {AW_SUPERSAW, 9, 87, 42, 56, 6, 0, 30}, {87, 88, 98, 105}, 0, 0, FX(0, 59, 20, 75), TAG(PT_PAD)},
    {"PRISM KEYS", {AW_WAVETABLE, 13, 92, 70, 117, 12, 0, 39}, {2, 83, 43, 57}, 0, 0, FX(0, 25, 25, 45), TAG(PT_KEYS)},
    {"DIGITAL SILK", {AW_WAVETABLE, 31, 84, 101, 89, 10, 0, 51}, {34, 83, 98, 68}, 0, 0, FX(0, 45, 17, 50), TAG(PT_PAD)},
    {"MOON BASS", {AW_WAVETABLE, 10, 68, 0, 49, 22, 10, 23}, {2, 65, 100, 32}, 0, 1, FX(3, 10, 5, 14), TAG(PT_BASS)},
    {"CRYSTAL PAD", {AW_WAVETABLE, 34, 107, 74, 120, 9, 0, 41}, {67, 90, 111, 90}, 0, 0, FX(0, 55, 32, 72), TAG(PT_PAD)},
    {"MORPH KEYS", {AW_WAVETABLE, 45, 68, 26, 91, 17, 0, 45}, {7, 72, 65, 63}, 0, 0, FX(0, 34, 25, 38), TAG(PT_KEYS)},
    {"AIR LEAD", {AW_WAVETABLE, 60, 63, 97, 108, 12, 6, 55}, {18, 79, 105, 62}, 0, 1, FX(0, 31, 41, 52), TAG(PT_LEAD)},
    {"OCEAN TXTR", {AW_WAVETABLE, 73, 105, 116, 80, 11, 0, 42}, {94, 101, 102, 98}, 0, 0, FX(0, 64, 55, 74), TAG(PT_FX)},
    {"SOFT DIGITAL", {AW_WAVETABLE, 20, 72, 34, 73, 10, 0, 36}, {24, 85, 96, 71}, 0, 0, FX(0, 24, 14, 50), TAG(PT_PAD)},
    {"SUNDAY KEYS", {AW_PALETTE, 7, 62, 24, 96, 16, 0, 54}, {4, 78, 69, 51}, 0, 0, FX(0, 34, 18, 47), TAG(PT_KEYS)},
    {"VELVET CHOIR", {AW_PALETTE, 14, 68, 56, 72, 10, 0, 43}, {62, 86, 113, 86}, 0, 0, FX(0, 68, 20, 70), TAG(PT_PAD)},
    {"LATE STRINGS", {AW_PALETTE, 24, 74, 80, 90, 11, 0, 50}, {60, 92, 116, 88}, 0, 0, FX(0, 50, 25, 57), TAG(PT_PAD)},
    {"GOSPEL LAYR", {AW_PALETTE, 8, 91, 40, 117, 9, 0, 63}, {6, 89, 99, 61}, 0, 0, FX(0, 40, 20, 55), TAG(PT_KEYS)},
    {"SMOOTH BRASS", {AW_PALETTE, 6, 64, 88, 68, 32, 15, 65}, {33, 76, 105, 49}, 0, 0, FX(4, 20, 12, 35), TAG(PT_LEAD)},
    {"DREAM ORCH", {AW_PALETTE, 13, 74, 112, 95, 15, 0, 47}, {83, 95, 110, 99}, 0, 0, FX(0, 63, 23, 78), TAG(PT_PAD)},
    {"CINEMA AIR", {AW_PALETTE, 32, 75, 32, 79, 8, 0, 42}, {98, 95, 96, 103}, 0, 0, FX(0, 57, 44, 80), TAG(PT_PAD)},
    {"MIDNIGHT EP", {AW_PALETTE, 3, 49, 8, 108, 11, 0, 48}, {1, 83, 67, 60}, 0, 0, FX(0, 31, 15, 40), TAG(PT_KEYS)},
};

static const engine_t ENG_ANALOG = {
    .name = "ANALOG",
    .page_title = {"OSC", "FLT"},
    .edit = {
        {"WAVE", N_ANALOG_WAVE, 0, AW_ARC, 0, F_ENUM, 0},   /* ((1.3) SYNC SUB appended) */
        {"DETUNE", 0, 0, 127, 10, F_INT, U_CT},
        {"MIX", 0, 0, 127, 64, F_PCT, 0},
        {"NOISE", 0, 0, 127, 0, F_PCT, 0},
        {"CUTOFF", 0, 0, 127, 90, F_CUTOFF, 0},
        {"RES", 0, 0, 127, 30, F_PCT, 0},
        {"DRIVE", 0, 0, 127, 0, F_PCT, 0},
        {"KEYTRK", 0, 0, 127, 64, F_PCT, 0},
    },
    .presets = ANALOG_PRESETS,
    .npresets = NELEM(ANALOG_PRESETS),
    .note_on = analog_note_on,
    .render = analog_select,
    .desc = analog_desc,
    .knob = {P_E4, P_E5, P_ATK, P_REL},
    .keep = 0x03,                /* the filter */
};
