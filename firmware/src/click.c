/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments */
/* The metronome's click (1.1, Ideas Discussion #131): MENU > AUDIO CLICK (OFF / REC / ON), CLICK LEVEL (LOW / MID / HIGH)
 * and COUNT-IN (OFF / 1 BAR / 2 BARS). seq.c decides when a beat clicks (click_beat: the song tempo's quarter notes, 4/4,
 * the bar's first beat accented; the count-in's beats whatever CLICK is); this file makes the sound. A short sine blip
 * that decays away (no sample): 1760 Hz on the bar's first beat, 1320 Hz on the others, 6 dB quieter; ~6 ms
 * decay constant, silent after ~35 ms. It is added after the master (audio.c audio_block), bypassing FX and the
 * limiter. (Skiff) CLICK TO defaults to the DAC (headphones / line out, speaker); DAC+USB adds it to USB audio too.
 * Each output uses its own master gain. Clicks do not enter the sequence.
 * The MENU's three settings are bits of a byte no engine uses (ui.c ui_rec_prefs), copied here every UI frame
 * (ui_input.c); 0 in every older setting = OFF / MID / OFF, today's behaviour. */
enum { CLICK_OFF, CLICK_REC, CLICK_ON };
static volatile uint8_t click_mode;         /* CLICK_*: when the beats click while the transport runs */
static volatile uint8_t click_lvl = 1;      /* 0 LOW 1 MID 2 HIGH */
static volatile uint8_t cin_bars;           /* COUNT-IN: 0 off, 1 or 2 bars */
static volatile uint8_t click_usb;          /* (Skiff) CLICK TO: 0 DAC, 1 DAC+USB */
static volatile uint8_t click_req;          /* seq.c: 1 a beat, 2 the bar's first; the next block starts it */
/* the magic circle (s, c: a sine and its quadrature) at k = 2 sin(pi f / FS), Q15; env Q15, decaying 1/256 a sample */
#define CLICK_K_DOWN 8195                    /* 1760 Hz */
#define CLICK_K_BEAT 6154                    /* 1320 Hz */
#define CLICK_AMP 16384                      /* the circle's amplitude */
static const uint16_t CLICK_GAIN[3] = {1024, 2048, 4096};   /* LOW MID HIGH, Q12: the downbeat's peak -18 / -12 / -6 dB
                                                             * of a full-scale mix (Q15) at MASTER's top */
static struct { int32_t s, c, k, env, g; } clk;

/* add the click to one block of DAC samples (stereo Q15, after the master).
 * (Skiff) If USB LEVEL is FIXED, usb_out gets the same oscillator at full gain. */
static inline __attribute__((always_inline)) void click_mix(int32_t *out, uint32_t n, int32_t *usb_out)
{
    uint32_t i;
    int32_t s, c, k, env, g, full;
    if (click_req) {
        uint32_t down = click_req == 2u;
        clk.s = 0;                                  /* (from 0: no step at the start) */
        clk.c = CLICK_AMP;
        clk.k = down ? CLICK_K_DOWN : CLICK_K_BEAT;
        clk.env = 32767;
        clk.g = CLICK_GAIN[click_lvl % 3u] >> (down ? 0 : 1);   /* Q12: the downbeat x1, a beat x0.5 (-6 dB) */
        click_req = 0;
    }
    if (clk.env <= 0)
        return;
    s = clk.s; c = clk.c; k = clk.k; env = clk.env;
    full = clk.g;
    g = (int32_t)(((uint32_t)full * song.master_q12) >> 12);
    for (i = 0; i < n; i++) {
        int32_t sample, v, l, r;
        s += (k * c) >> 15;
        c -= (k * s) >> 15;
        sample = (s * env) >> 15;
        v = (sample * g) >> 12;
        env -= (env >> 8) + 1;
        if (env < 0)
            env = 0;
        l = out[2u * i] + v;
        r = out[2u * i + 1u] + v;
        out[2u * i] = l > 32767 ? 32767 : l < -32767 ? -32767 : l;
        out[2u * i + 1u] = r > 32767 ? 32767 : r < -32767 ? -32767 : r;
        if (usb_out) {
            v = (sample * full) >> 12;
            usb_out[2u * i] = clamp(usb_out[2u * i] + v, -32767, 32767);
            usb_out[2u * i + 1u] = clamp(usb_out[2u * i + 1u] + v, -32767, 32767);
        }
    }
    clk.s = s; clk.c = c; clk.env = env;
}

/* (Skiff) Keep the normal click loop free of additional per-sample work. */
static __attribute__((noinline)) void click_render(int32_t *out, uint32_t n)
{
    click_mix(out, n, 0);
}
static __attribute__((noinline)) void click_render_fixed(int32_t *out, uint32_t n, int32_t *usb_out)
{
    click_mix(out, n, usb_out);
}
