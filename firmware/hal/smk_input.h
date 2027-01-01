/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
 * SMK-37 Pro port: Copyright (C) 2026 M. Geisler (genkigenki/makkuro)
 * Skiff: the FM-1 HAL's detent decoder for the knobs (fm1_input.h fm1__frame), timed for this scan */
/* SMK-37 Pro input HAL: velocity keybed, buttons, encoders, button LEDs, pads, faders, wheels.
 * The FM-1 counterpart is fm1_input.h + fm1_adc.h; this header keeps their API (fm1_in, fm1_input_init,
 * fm1_input_tick, fm1_input_scan, fm1_enc_take, fm1_input_edges, fm1_input_note_edges, fm1_led_key) so
 * the UI code compiles unchanged, and adds the SMK's extras (velocity, pads, faders, wheels).
 * Hardware (stock v016; hardware notes: https://github.com/genkigenki/fm1-to-smk37):
 *
 *  - 4 x 74HC595 (32 bits) shifted by SPI2 group C (PA3 CLK, PA4 DO; IOMAP_CON1 bit17), latched by
 *    PA1, PA0 low (/OE). Word bits 31..16: column select, active-low one-hot (col 0..7 = bits 31..24,
 *    col 8..15 = bits 23..16); bits 15..0: button LEDs (active low) and the analog mux address (bits 3..5).
 *  - 8 return lines with pull-ups, low = closed: PA2, PA5, PA6, PA7, PA9, PH6, PH8, PH9 = rows 0..7.
 *    Rows 0..4: keybed (2 contacts per key), rows 5..6: 18 buttons, row 7: 8 encoders.
 *  - Button LEDs: 19 positions in two groups, commons on the second USB PHY's pads used as GPIO
 *    (pin ids 150/151: SFR 0x16A0C bits 17/18, low = group on).
 *  - SARADC: ch1 = mux A (PA8, pads 0..7), ch8 = mux B (PC9, pads 8..15), ch2 = mux C (PA10: faders,
 *    wheels, pedal, battery), the 3 muxes share the address from the 595 word.
 *
 * Timing: fm1_input_tick() runs from the 10 kHz TIMER5 ISR. Each tick reads the rows of the column
 * latched one tick ago, latches the word shifted during the last tick, starts the next SPI2 DMA (4 bytes,
 * ~3 us) and runs one ADC conversion (read in the next tick). The order is the stock ISR's, so the matrix
 * codes (col << 4 | row) of the spec apply unchanged. A frame = 16 ticks = 1.6 ms: keys, buttons, encoders
 * and LEDs are processed once per frame. Analog: 8 mux addresses x 3 channels = 24 ticks per cycle.
 * (Skiff) 625 frames a second, the FM-1's ~909: a constant in frames (SMK_REST_FRAMES, SMK_ENC_GO) is the FM-1's
 * time in SMK frames.
 *
 * Knobs (Skiff): the FM-1 HAL's decoder (fm1_input.h fm1__frame: every frame's state counts, steps on arriving back
 * at the detent state, the net transitions rounded to whole cycles), not the stock two-frame filter: an SMK detent is
 * a whole quadrature cycle as well. + = B leads A, the reference port's sign.
 *
 * Key velocity: the stock two-contact algorithm (T = 10 + frames between contact 1 and contact 2, in the
 * stock's 0.1 ms frames, from the 24 MHz time base here) and its 5-point curves (trimdata at flash 0xC1000,
 * defaults {5,640,800,920,980}). Our scan samples a key once per 1.6 ms, so fast strikes quantise coarsely. */
#pragma once
#include <stdint.h>
#include "fm1_time.h"
#include "fm1_gpio.h"
#include "fm1_cc.h"
#include "smk_pads.h"           /* (Skiff) the parts without registers: the host tests take them too */

#ifndef FM1_INPUT_IDLE
#define FM1_INPUT_IDLE() ((void)0)
#endif
static inline void smk__barrier(void) { __asm__ volatile("" ::: "memory"); } /* as core.h RING_PUBLISH() */

#define SMK_SPI2_CON (*(volatile uint32_t *)0x11E00u)
#define SMK_SPI2_BAUD (*(volatile uint32_t *)0x11E04u)
#define SMK_SPI2_ADR (*(volatile uint32_t *)0x11E0Cu)
#define SMK_SPI2_CNT (*(volatile uint32_t *)0x11E10u)
#define SMK_IOMAP_CON1 (*(volatile uint32_t *)0x51020u)
#define SMK_USBIO_CON (*(volatile uint32_t *)0x16A0Cu)   /* second USB PHY pads as GPIO (LED commons) */
#define SMK_ADC_CON (*(volatile uint32_t *)0x13100u)
#define SMK_ADC_RES (*(volatile uint32_t *)0x13104u)
#define SMK_WLA_CON0 (*(volatile uint32_t *)0x11900u)

#define FM1_NCOL 16u
#define FM1_NBTN 18u
#define FM1_NKEY 37u              /* the keybed */
#define FM1_NENC 8u
#define SMK_DEB_RELEASE 4u        /* frames open in a row: a button release (~6 ms) */
#define SMK_DEB_PRESS 2u          /* frames closed in a row: a button press (~3 ms) */
#define SMK_KEY_REL 3u            /* frames with contact 1 open: a key release (~5 ms) */
#define SMK_REST_FRAMES 625u      /* ~1 s still off the detent state: that is the detent (fm1_input.h FM1_REST_FRAMES) */
#define SMK_ENC_GO 14u            /* a 2-state jump from the detent goes the way of a click this recent (~22 ms, FM1_ENC_GO) */
enum { FM1_BTN_OCT_DOWN = 4, FM1_BTN_OCT_UP = 5 };
#define FM1_OCT_BOTH (1u << FM1_BTN_OCT_DOWN | 1u << FM1_BTN_OCT_UP)

/* ---------------------------------------------------------------- tables --- */
/* 595 word per column: active-low one-hot select (stock table) */
#define SMK_COLW(c) (~(1u << (((c) ^ 8u) + 16u)))
/* keybed key k: (first contact, second contact) matrix codes, col << 4 | row (stock table) */
static const uint8_t SMK_KEYC[FM1_NKEY][2] = {
    {0x10, 0x52}, {0x20, 0x72}, {0x30, 0x92}, {0x40, 0xb2}, {0x50, 0xd2}, {0x60, 0xf2}, {0x70, 0xe2},
    {0x80, 0xc2}, {0x90, 0xa2}, {0xa0, 0x82}, {0xc0, 0x62}, {0xd0, 0x42}, {0xe0, 0x22}, {0xf0, 0x12},
    {0xb0, 0x32}, {0x11, 0x33}, {0x21, 0x43}, {0x31, 0x53}, {0x41, 0x63}, {0x51, 0x73}, {0x61, 0x83},
    {0x71, 0x93}, {0x81, 0xa3}, {0x91, 0xb3}, {0xa1, 0xc3}, {0xb1, 0xd3}, {0xc1, 0xe3}, {0xd1, 0x23},
    {0xe1, 0x13}, {0xf1, 0x14}, {0x64, 0x24}, {0x74, 0x34}, {0x84, 0x44}, {0x94, 0x54}, {0xa4, 0xd4},
    {0xb4, 0xf4}, {0xc4, 0xe4},
};
/* button id -> matrix code (stock table). Printed names (confirmed on a unit, 2026-10-09):
 * 0 KNOB BANK, 1 FADER BANK, 2 <, 3 >, 4 OCTAVE-, 5 OCTAVE+, 6 ARP, 7 NOTE REPEAT, 8 SCALE, 9 CHORD,
 * 10 GLOBE, 11 BT, 12 PATCH, 13 PARA, 14 FX, 15 SEQ, 16 SEQ PLAY, 17 SEQ REC */
static const uint8_t SMK_BTNC[FM1_NBTN] = {0x26, 0x76, 0x96, 0x56, 0x66, 0x36, 0x75, 0x65, 0x25,
                                            0x45, 0x15, 0x86, 0x95, 0x55, 0x85, 0x35, 0x16, 0x46};
/* encoder i: A and B matrix codes (stock table; K1..K8 order to confirm) */
static const uint8_t SMK_ENCC[FM1_NENC][2] = {{0x97, 0xa7}, {0x37, 0x47}, {0x17, 0x27}, {0xb7, 0xc7},
                                               {0x57, 0x67}, {0x77, 0x87}, {0xd7, 0xe7}, {0xf7, 0x07}};
/* LED i (= button i): group << 4 | bit in the 595 low half (stock table, its order differs at the end).
 * SEQ PLAY has a two-colour LED: 16 = its green, 18 = its red (unused); SEQ REC's own red LED is 0x1b
 * (confirmed on a unit: 0x1e lit PLAY red, 0x1b lit SEQ REC) */
static const uint8_t SMK_LEDC[SMK_NLED] = {0x0c, 0x12, 0x00, 0x10, 0x0d, 0x1d, 0x02, 0x01, 0x09, 0x08,
                                           0x0b, 0x0a, 0x11, 0x19, 0x18, 0x1a, 0x1c, 0x1b, 0x1e};
/* analog: mux address -> pad on mux A (ch1); mux B (ch8) = the same + 8 (stock table) */
static const uint8_t SMK_PADMUX[8] = {1, 2, 3, 0, 4, 7, 5, 6};
/* mux C (ch2): address 0..3 -> fader 1,2,3,0; 4, 5 wheels; 6 pedal; 7 battery */
static const uint8_t SMK_FADMUX[4] = {1, 2, 3, 0};
enum { SMK_ADC_PADA = 1, SMK_ADC_PADB = 8, SMK_ADC_MUXC = 2 };
#define SMK_TRIM_FLASH 0xC1000u   /* USRTRIM: the factory calibration record ("trimdat"), never written here */
/* 5-point velocity curves (trimdata, flash 0xC1000: +0x08 16 pads x 5 u16, +0xA8 37 keys x 5 u16) */
static uint16_t smk_trim_pad[SMK_NPAD][5], smk_trim_key[FM1_NKEY][5];

/* ------------------------------------------------------------------ state --- */
static volatile struct {
    uint32_t notes;              /* bit n = note key n (0 = F3 .. 26 = G5): keybed keys 5..31 | the pads */
    uint32_t buttons;            /* debounced: bit i = button i (0..17) */
    uint32_t pressed, released;  /* button edges since the last fm1_input_edges() */
    uint32_t notes_pressed;      /* note-key press edges since the last fm1_input_note_edges() */
    uint32_t virt, vtap, vack;   /* ((2.2) MENU > MIDI > REMOTE's buttons: fm1_input.h) */
    uint8_t key_vel[FM1_NKEY];   /* MIDI velocity 1..127 of each key's last press (a pad: its white key's) */
    int16_t enc_steps[FM1_NENC]; /* + = B leads */
    uint16_t pad_base[SMK_NPAD];
    uint8_t pad_st[SMK_NPAD];    /* 0 idle, 1..SMK_PAD_PEAKN collecting the peak, 0x80 on */
    uint8_t fader[4];            /* 0..127 */
    uint16_t wheel[2], pedal, batt;   /* raw 0..1023 (mux C addresses 4, 5, 6, 7) */
#if FELUCCA_CDC
    uint16_t pad_raw[SMK_NPAD];  /* (debug: console `smk`) */
    uint16_t fad_raw[4];         /* (debug: the last raw fader readings) */
    uint32_t adc_ok, adc_miss;   /* (debug: conversions read / not finished within a tick) */
#endif
    uint32_t frames;
} fm1_in;

/* ISR-private scan state (TIMER5 only; non-volatile) */
static struct {
    uint32_t knotes, pnotes;     /* (the two sources of notes: keybed keys 5..31, pads as white keys) */
    uint8_t raw[FM1_NCOL];       /* last frame, rows packed, 1 = closed */
    uint8_t cnt[FM1_NBTN];       /* button debounce */
    uint8_t ks_stab[FM1_NKEY], ks_rel[FM1_NKEY];
    uint32_t ks_t1[FM1_NKEY];    /* fm1_ticks() when contact 1 closed */
    uint8_t enc_prev[FM1_NENC], enc_last[FM1_NENC];
    uint8_t enc_rest[FM1_NENC];  /* the detent state (0..3) */
    uint16_t enc_still[FM1_NENC]; /* frames since the last state change */
    int8_t enc_sub[FM1_NENC];    /* net transitions since the last rest state */
    int8_t enc_dir[FM1_NENC];    /* the last click's direction, and its frame */
    uint32_t enc_dfr[FM1_NENC];
    uint16_t pad_peak[SMK_NPAD];
    uint8_t pad_low[SMK_NPAD];
    uint16_t fad_acc[4];         /* faders: 0..1023 IIR */
    uint16_t fad_hist[4][2];     /* the two readings before: a median of 3 drops a lone spike */
    uint32_t btn_virt;           /* last virtual-button mask seen by smk__buttons */
    uint8_t row_diff;            /* rows changed since last frame */
    uint8_t key_pend, btn_pend, enc_pend;
} smk_sc;


static uint8_t fm1_led[SMK_NLED];     /* 1 = lit (button LED i = button i) */
static volatile uint8_t smk_led_dirty;
static uint32_t smk_ledw[2];          /* per LED group: 0xFFFF0000 | low half (LED lines active low) */
static uint32_t smk_muxw = 0xFFFFFFC7u;  /* AND masks over the whole 32-bit word: only the low half */
static uint8_t smk_col, smk_grp, smk_slot, smk_adc_slot = 0xFF;   /* slot packed as (addr << 2) | ch */

/* ------------------------------------------------------------------ pins --- */
static void smk__pin_in_pu(uint32_t port, uint32_t m)
{
    FM1_PR(port, FM1_DIE) |= m;
    FM1_PR(port, FM1_DIR) |= m;
    FM1_PR(port, FM1_PD) &= ~m;
    FM1_PR(port, FM1_PU) |= m;
}
static void smk__pin_out(uint32_t port, uint32_t m, int v)
{
    FM1_PR(port, FM1_DIE) |= m;
    FM1_PR(port, FM1_PU) &= ~m;
    FM1_PR(port, FM1_PD) &= ~m;
    if (v)
        FM1_PR(port, FM1_OUT) |= m;
    else
        FM1_PR(port, FM1_OUT) &= ~m;
    FM1_PR(port, FM1_DIR) &= ~m;
}
static void smk__pin_analog(uint32_t port, uint32_t m)
{
    FM1_PR(port, FM1_DIE) &= ~m;
    FM1_PR(port, FM1_DIR) |= m;
    FM1_PR(port, FM1_PD) &= ~m;
    FM1_PR(port, FM1_PU) &= ~m;
}
FM1_INLINE void smk__common(uint32_t grp_on)    /* 0 / 1: that group's common low, the other high; 2: both off */
{
    uint32_t v = SMK_USBIO_CON | 0x1000Fu;      /* (as stock: GPIO mode bits on every write) */
    v |= (1u << 17) | (1u << 18);
    if (grp_on < 2u)
        v &= ~(1u << (17u + grp_on));
    SMK_USBIO_CON = v;
}

FM1_INLINE uint32_t smk__rows(void)             /* 1 = closed */
{
    uint32_t a = FM1_PR(FM1_PA, FM1_IN), h = FM1_PR(FM1_PH, FM1_IN), r;
    r = ((a >> 2) & 1u) | ((a >> 4) & 0x0Eu) | ((a >> 5) & 0x10u) |   /* PA2; PA5..7; PA9 */
        ((h >> 1) & 0x20u) | ((h >> 2) & 0xC0u);                      /* PH6; PH8, PH9 */
    return ~r & 0xFFu;
}

FM1_INLINE void smk__shift(uint32_t col)        /* start the DMA of column col's word (needs a static buffer) */
{
    static uint32_t w;
    w = SMK_COLW(col) & smk_ledw[smk_grp] & smk_muxw;
    SMK_SPI2_CON |= 0x4000u;
    SMK_SPI2_ADR = (uint32_t)(uintptr_t)&w;
    SMK_SPI2_CNT = 4u;
}

FM1_INLINE void smk__latch(void)
{
    FM1_PR(FM1_PA, FM1_OUT) |= 1u << 1;
    FM1_PR(FM1_PA, FM1_OUT) &= ~(1u << 1);
}

/* analog slot s packed as (addr << 2) | ch: addr 0..7, ch 0..2 ({A, B, C}) */
FM1_INLINE uint32_t smk__slot_addr(uint32_t s) { return s >> 2; }

/* -------------------------------------------------------------- velocity --- */
static uint32_t smk_curve(const uint16_t *t, uint32_t x)   /* stock curve: 5 points -> 1..1023 */
{
    uint32_t i = 0, v;
    while (i < 5u && x > t[i])
        i++;
    if (i == 0)
        return 1;
    if (i == 5u)
        return 1023;
    v = (i - 1u) * 256u + ((x - t[i - 1u]) << 8) / (uint32_t)(t[i] - t[i - 1u]);
    return v ? v : 1u;
}
FM1_INLINE uint8_t smk_vel7(uint32_t v10) { return (uint8_t)(v10 >> 3 ? v10 >> 3 : 1u); }

static void smk_trim_defaults(void)
{
    static const uint16_t P[5] = {50, 550, 720, 850, 950}, K[5] = {5, 640, 800, 920, 980};
    uint32_t i, j;
    for (i = 0; i < SMK_NPAD; i++)
        for (j = 0; j < 5u; j++)
            smk_trim_pad[i][j] = P[j];
    for (i = 0; i < FM1_NKEY; i++)
        for (j = 0; j < 5u; j++)
            smk_trim_key[i][j] = K[j];
}

/* the factory calibration record (0x22C bytes, "trimdat\0" at +0x224), e.g. read from flash 0xC1000;
 * ignored unless the marker and strictly rising curves check out. Returns 1 if taken. */
static int smk_trim_load(const uint8_t *rec)
{
    static const char M[8] = "trimdat";
    uint32_t i, j, ok = 1;
    const uint8_t *p;
    for (i = 0; i < 8u; i++)
        ok &= rec[0x224u + i] == (uint8_t)M[i];
    for (i = 0; ok && i < SMK_NPAD + FM1_NKEY; i++) {
        p = rec + 8u + i * 10u;
        for (j = 1; j < 5u; j++)
            ok &= (p[2u * j] | p[2u * j + 1u] << 8) > (p[2u * j - 2u] | p[2u * j - 1u] << 8);
    }
    if (!ok)
        return 0;
    for (i = 0; i < SMK_NPAD + FM1_NKEY; i++)
        for (j = 0; j < 5u; j++) {
            uint16_t v = (uint16_t)(rec[8u + i * 10u + 2u * j] | rec[9u + i * 10u + 2u * j] << 8);
            if (i < SMK_NPAD)
                smk_trim_pad[i][j] = v;
            else
                smk_trim_key[i - SMK_NPAD][j] = v;
        }
    return 1;
}

/* ------------------------------------------------------------------ init --- */
static void fm1_input_init(void)
{
    uint32_t i;
    smk_trim_defaults();
    smk__pin_out(FM1_PA, (1u << 0) | (1u << 1), 0);              /* PA0 /OE low, PA1 latch low */
    smk__pin_out(FM1_PA, (1u << 3) | (1u << 4), 0);              /* SPI2 CLK, DO */
    smk__pin_in_pu(FM1_PA, (1u << 2) | (1u << 5) | (1u << 6) | (1u << 7) | (1u << 9));
    smk__pin_in_pu(FM1_PH, (1u << 6) | (1u << 8) | (1u << 9));
    smk__pin_analog(FM1_PA, (1u << 8) | (1u << 10));             /* ADC ch1, ch2 */
    smk__pin_analog(FM1_PC, 1u << 9);                            /* ADC ch8 (PC9 never an SPI1 clock) */
    smk_ledw[0] = smk_ledw[1] = 0xFFFFFFFFu;
    smk_muxw = 0xFFFFFFC7u;                                      /* mux address 0 (bits 3..5) */
    smk__common(2);
    SMK_IOMAP_CON1 = (SMK_IOMAP_CON1 & ~0x30000u) | 0x20000u;    /* SPI2 group C: PA3 / PA4 */
    SMK_SPI2_CON = 0x4020u;                                      /* master, TX, no IRQ (stock: 0x6020) */
    SMK_SPI2_BAUD = 5u;
    SMK_SPI2_CON |= 1u;
    for (i = 0; i < FM1_NENC; i++)
        smk_sc.enc_prev[i] = smk_sc.enc_last[i] = 0xFF;            /* seeded by the first frame */
    for (i = 0; i < SMK_NPAD; i++)
        fm1_in.pad_base[i] = 100u;                               /* (stock init) */
    smk_sc.row_diff = 0xFFu;
    smk_sc.enc_pend = 1;
    smk_led_dirty = 1;
    smk_col = 0;
    smk__shift(0);                                               /* the first word: latched on the first tick */
}

/* ------------------------------------------------------------------ frame --- */
FM1_INLINE uint32_t smk__closed(uint32_t code) { return (smk_sc.raw[code >> 4] >> (code & 15u)) & 1u; }

static void smk__extq(uint32_t k, uint32_t vel)
{
    uint8_t w = smk_extq_w;
    if ((uint8_t)(w + 1u) % SMK_EXTQ == smk_extq_r)
        return;
    smk_extq[w] = (uint16_t)(k << 8 | vel);
    smk_extq_w = (uint8_t)((w + 1u) % SMK_EXTQ);
}

static void smk__key_event(uint32_t k, uint32_t vel)     /* vel 0 = release */
{
    if (vel)
        fm1_in.key_vel[k] = (uint8_t)vel;
    if (k >= SMK_KEY_F3 && k < SMK_KEY_F3 + 27u) {
        uint32_t bit = 1u << (k - SMK_KEY_F3);
        if (vel) {
            smk_sc.knotes |= bit;
            fm1_in.notes_pressed |= bit;
        } else {
            smk_sc.knotes &= ~bit;
        }
        fm1_in.notes = smk_sc.knotes | smk_sc.pnotes;
    } else {
        smk__extq(k, vel);
    }
}

static void smk__keys(uint32_t now)
{
    uint32_t k, pend = 0;
    for (k = 0; k < FM1_NKEY; k++) {
        uint32_t s = smk__closed(SMK_KEYC[k][0]) | smk__closed(SMK_KEYC[k][1]) << 1, st = smk_sc.ks_stab[k];
        if (s == 2u)                                      /* contact 2 without 1: treat as 1 then 2 */
            s = 3u;
        if (s == st) {
            smk_sc.ks_rel[k] = 0;
            continue;
        }
        if (s == 0u) {                                    /* contact 1 open: a release after a few frames */
            if (++smk_sc.ks_rel[k] < SMK_KEY_REL) {
                pend = 1;
                continue;
            }
            smk_sc.ks_rel[k] = 0;
            smk_sc.ks_stab[k] = 0;
            if (st == 3u)
                smk__key_event(k, 0);
            continue;
        }
        smk_sc.ks_rel[k] = 0;
        if (st == 0u)
            smk_sc.ks_t1[k] = now;                        /* contact 1 made (or both in one frame) */
        if (s == 3u && st != 3u) {                        /* contact 2 made: the note, timed from contact 1 */
            uint32_t T = 10u + (now - smk_sc.ks_t1[k]) / (100u * FM1_TICKS_PER_US);   /* stock 0.1 ms frames */
            uint32_t x = T <= 0x3FEu ? 0x3FFu - T : 1u;
            smk__key_event(k, smk_vel7(smk_curve(smk_trim_key[k], x)));
        }
        if (s == 1u && st == 3u)                          /* 3 -> 1: still down */
            continue;
        smk_sc.ks_stab[k] = (uint8_t)s;
    }
    smk_sc.key_pend = (uint8_t)pend;
}

static void smk__buttons(uint32_t bv)
{
    uint32_t i, pend = 0;
    smk_sc.btn_virt = bv;
    for (i = 0; i < FM1_NBTN; i++) {
        uint32_t closed = smk__closed(SMK_BTNC[i]), bit = 1u << i, on = (fm1_in.buttons & bit) != 0u;
        uint8_t *c = &smk_sc.cnt[i];
        closed |= (bv >> i) & 1u;                  /* ((2.2) REMOTE's: fm1_input.h) */
        if (closed == on) {
            *c = 0;
            continue;
        }
        if (++*c < (on ? SMK_DEB_RELEASE : SMK_DEB_PRESS)) {
            pend = 1;
            continue;
        }
        *c = 0;
        fm1_in.buttons ^= bit;
        if (!on) {
            fm1_in.pressed |= bit;
            fm1_in.vack = (fm1_in.vack & ~bit) | (fm1_in.vtap & bit);
        } else
            fm1_in.released |= bit;
    }
    smk_sc.btn_pend = (uint8_t)pend;
}

static void smk__encoders(void)                    /* (Skiff) fm1_input.h fm1__frame's decoder, see the top */
{
    uint32_t e, pend = 0;
    for (e = 0; e < FM1_NENC; e++) {
        uint32_t cur = smk__closed(SMK_ENCC[e][0]) << 1 | smk__closed(SMK_ENCC[e][1]), idx;
        int8_t *sub = &smk_sc.enc_sub[e];
        if (cur != smk_sc.enc_last[e]) {           /* (no 2-sample filter: every frame's state counts) */
            smk_sc.enc_last[e] = (uint8_t)cur;
            smk_sc.enc_still[e] = 0;
        }
        if (smk_sc.enc_prev[e] == 0xFF) {          /* first frame: the knob rests here */
            smk_sc.enc_prev[e] = (uint8_t)cur;
            smk_sc.enc_rest[e] = (uint8_t)cur;
        }
        if (smk_sc.enc_still[e] < 0xFFFFu && ++smk_sc.enc_still[e] == SMK_REST_FRAMES &&
            cur != smk_sc.enc_rest[e]) {           /* parked off the detent state (held at power-on): the detent */
            smk_sc.enc_rest[e] = (uint8_t)cur;
            *sub = 0;
        }
        pend |= cur != smk_sc.enc_rest[e];
        if (cur == smk_sc.enc_prev[e])
            continue;
        idx = (uint32_t)smk_sc.enc_prev[e] << 2 | cur;
        if ((0x4182u >> idx) & 1u)                 /* (A << 1 | B: B leads) */
            (*sub)++;
        else if ((0x2814u >> idx) & 1u)
            (*sub)--;
        else {                                     /* two states in one frame: the way it was going */
            int32_t d = *sub > 0 ? 1 : *sub < 0 ? -1 :
                        (uint32_t)(fm1_in.frames - smk_sc.enc_dfr[e]) <= SMK_ENC_GO ? smk_sc.enc_dir[e] : 0;
            *sub = (int8_t)(*sub + 2 * d);
        }
        smk_sc.enc_prev[e] = (uint8_t)cur;
        if (*sub > 100 || *sub < -100)
            *sub = 0;
        if (cur == smk_sc.enc_rest[e]) {          /* back on the detent: whole cycles, a lost transition or two */
            int32_t n = *sub < 0 ? -*sub : *sub;   /* forgiven (one click = 4 transitions) */
            n = n >= 2 ? (int32_t)((uint32_t)(n + 2) >> 2) : 0;
            fm1_in.enc_steps[e] = (int16_t)(fm1_in.enc_steps[e] + (*sub < 0 ? -n : n));
            if (n) {
                smk_sc.enc_dir[e] = (int8_t)(*sub < 0 ? -1 : 1);
                smk_sc.enc_dfr[e] = fm1_in.frames;
            }
            *sub = 0;
        }
    }
    smk_sc.enc_pend = (uint8_t)pend;
}

static void smk__leds(void)                        /* the next frame shows the other group */
{
    if (smk_led_dirty) {
        uint32_t i, w[2] = {0xFFFFu, 0xFFFFu};
        smk_led_dirty = 0;
        smk__barrier();
        for (i = 0; i < SMK_NLED; i++)
            if (fm1_led[i])
                w[SMK_LEDC[i] >> 4] &= ~(1u << (SMK_LEDC[i] & 15u));
        smk_ledw[0] = 0xFFFF0000u | w[0] | 0x38u;  /* (bits 3..5: the mux address, ANDed in) */
        smk_ledw[1] = 0xFFFF0000u | w[1] | 0x38u;
    }
    smk_grp ^= 1u;
}

static __attribute__((noinline)) void fm1__frame(void)
{
    uint32_t diff = smk_sc.row_diff, bv = fm1_in.virt | (fm1_in.vtap ^ fm1_in.vack);
    smk_sc.row_diff = 0;
    if ((diff & 0x1Fu) || smk_sc.key_pend)
        smk__keys(fm1_ticks());
    if ((diff & 0x60u) || smk_sc.btn_pend || bv != smk_sc.btn_virt)
        smk__buttons(bv);
    if ((diff & 0x80u) || smk_sc.enc_pend)
        smk__encoders();
    smk__leds();
    fm1_in.frames++;
}

/* ---------------------------------------------------------------- analog --- */
#define SMK_PAD_ON 24u            /* above the baseline: a hit starts */
#define SMK_PAD_OFF 12u           /* below base + this: released */
#define SMK_PAD_PEAKN 3u          /* samples (2.4 ms apart) for the peak */

static void smk__padq(uint32_t pad, uint32_t vel)     /* a pad hit (vel) or release (0): see the tables */
{
    uint32_t how = vel ? (smk_pad_steps ? SMK_PAD_TAP : SMK_WHITE_NOTE[pad] + 1u) : smk_pad_note[pad], n, bit;
    if (!how)
        return;
    smk_pad_note[pad] = vel ? (uint8_t)how : 0u;
    if (how == SMK_PAD_TAP) {                        /* a step tap: the UI's (smk_ui.c) */
        uint8_t w = smk_padq_w;
        if ((uint8_t)((w + 1u) % SMK_PADQ) != smk_padq_r) {
            smk_padq[w] = (uint16_t)(pad << 8 | vel);
            smk_padq_w = (uint8_t)((w + 1u) % SMK_PADQ);
        }
        return;
    }
    n = how - 1u;                                    /* the white key it pressed, whatever the mode is now */
    bit = 1u << n;
    if (vel) {
        fm1_in.key_vel[SMK_KEY_F3 + n] = (uint8_t)vel;
        smk_sc.pnotes |= bit;
        fm1_in.notes_pressed |= bit;
    } else {
        smk_sc.pnotes &= ~bit;
    }
    fm1_in.notes = smk_sc.knotes | smk_sc.pnotes;
}

static void smk__pad(uint32_t p, uint32_t raw)
{
    uint32_t base = fm1_in.pad_base[p], st = fm1_in.pad_st[p];
#if FELUCCA_CDC
    fm1_in.pad_raw[p] = (uint16_t)raw;
#endif
    if (st == 0u) {
        if (raw > base + SMK_PAD_ON) {
            fm1_in.pad_st[p] = 1;
            smk_sc.pad_peak[p] = (uint16_t)raw;
        } else if (base > raw) {
            fm1_in.pad_base[p] = (uint16_t)(base - 1u);     /* the baseline follows (stock) */
        } else if (base < smk_trim_pad[p][0]) {
            fm1_in.pad_base[p] = (uint16_t)(base + 2u);
        }
        return;
    }
    if (st < 0x80u) {                                       /* the peak of the first samples */
        if (raw > smk_sc.pad_peak[p])
            smk_sc.pad_peak[p] = (uint16_t)raw;
        if (++st < SMK_PAD_PEAKN) {
            fm1_in.pad_st[p] = (uint8_t)st;
            return;
        }
        fm1_in.pad_st[p] = 0x80;
        smk_sc.pad_low[p] = 0;
        smk__padq(p, smk_vel7(smk_curve(smk_trim_pad[p], smk_sc.pad_peak[p])));
        return;
    }
    if (raw < base + SMK_PAD_OFF) {
        if (++smk_sc.pad_low[p] >= 2u) {
            fm1_in.pad_st[p] = 0;
            smk__padq(p, 0);
        }
    } else {
        smk_sc.pad_low[p] = 0;
    }
}

static void smk__analog(uint32_t slot, uint32_t raw)
{
    uint32_t a = smk__slot_addr(slot), ch = slot & 3u;
    if (ch == 0u) {
        smk__pad(SMK_PADMUX[a], raw);
    } else if (ch == 1u) {
        smk__pad(SMK_PADMUX[a] + 8u, raw);
    } else if (a < 4u) {
        uint32_t f = SMK_FADMUX[a], h0 = smk_sc.fad_hist[f][0], h1 = smk_sc.fad_hist[f][1], m, v, cur;
        int32_t acc = smk_sc.fad_acc[f];
#if FELUCCA_CDC
        fm1_in.fad_raw[f] = (uint16_t)raw;
#endif
        smk_sc.fad_hist[f][1] = (uint16_t)h0;
        smk_sc.fad_hist[f][0] = (uint16_t)raw;
        m = raw > h0 ? (h0 > h1 ? h0 : raw > h1 ? h1 : raw) : (raw > h1 ? raw : h0 > h1 ? h1 : h0);   /* median */
        acc += ((int32_t)m * 16 - acc) / 4;                  /* x16 IIR (signed: it falls as well as rises) */
        smk_sc.fad_acc[f] = (uint16_t)acc;
        v = (uint32_t)acc >> 7;
        if (v > 127u)
            v = 127u;
        cur = fm1_in.fader[f];
        if (v > cur + 1u || v + 1u < cur || (v != cur && (v == 0u || v == 127u)))
            fm1_in.fader[f] = (uint8_t)v;                    /* +-1 dead band, the ends reachable */
    } else if (a < 6u) {
        int32_t cur = fm1_in.wheel[a - 4u];
        fm1_in.wheel[a - 4u] = (uint16_t)(cur + ((int32_t)raw - cur) / 4);
    } else if (a == 6u) {
        fm1_in.pedal = (uint16_t)raw;
    } else {
        fm1_in.batt = (uint16_t)raw;
    }
}

FM1_INLINE void smk__adc_start(uint32_t ch)
{
    SMK_ADC_CON = 0;
    if (SMK_WLA_CON0 & (1u << 14))
        SMK_WLA_CON0 &= ~(1u << 14);
    /* the stock SMK timing (0x407D without IE): start delay 4 x 8 ADC clocks, divider 0b101; done in ~40 us,
     * well inside a tick. (The FM-1's 0xF04E, delay 15 x 8 at /96, takes ~200 us: it never finished in time.) */
    SMK_ADC_CON = 0x400Du | ((ch & 0xFu) << 8);
    SMK_ADC_CON |= 0x10u;
    SMK_ADC_CON |= 0x40u;
}

/* ------------------------------------------------------------------- tick --- */
/* one column per call, from the 10 kHz timer ISR (the stock ISR's order, see top) */
static void fm1_input_tick(void)
{
    static const uint8_t CH[3] = {SMK_ADC_PADA, SMK_ADC_PADB, SMK_ADC_MUXC};
    uint32_t col = smk_col, next, r;
    if (smk_adc_slot != 0xFF) {                              /* the conversion of the last tick */
        if (SMK_ADC_CON & 0x80u) {
#if FELUCCA_CDC
            fm1_in.adc_ok++;
#endif
            smk__analog(smk_adc_slot, SMK_ADC_RES & 0x3FFu);
        }
#if FELUCCA_CDC
        else {
            fm1_in.adc_miss++;
        }
#endif
        SMK_ADC_CON = 0x40u;
        SMK_ADC_CON = 0;
        smk_adc_slot = 0xFF;
    }
    r = smk__rows();
    smk_sc.row_diff |= (uint8_t)(r ^ smk_sc.raw[col]);
    smk_sc.raw[col] = (uint8_t)r;
    if (col == 0u)                                           /* a new frame: its LED group */
        smk__common(smk_grp);
    smk__latch();                                            /* the word shifted last tick */
    next = (col + 1u) & 15u;
    smk_col = (uint8_t)next;
    /* the mux address for the slot after this one goes out with the next word */
    {
        uint32_t s = smk_slot, ns = (s & 3u) == 2u ? ((s + 2u) & 0x1Fu) : s + 1u;
        smk__adc_start(CH[s & 3u]);                          /* this slot: its address was latched now */
        smk_adc_slot = (uint8_t)s;
        smk_slot = (uint8_t)ns;
        smk_muxw = 0xFFFFFFC7u | smk__slot_addr(ns) << 3;
    }
    if (next == 0u)
        fm1__frame();                                        /* (before the shift: column 0 carries the new LED group) */
    smk__shift(next);
}

/* one full frame, polled (recovery screen, power-on); calls FM1_INPUT_IDLE() while it waits */
static void fm1_input_scan(void)
{
    uint32_t i;
    for (i = 0; i < FM1_NCOL; i++) {
        uint32_t t0 = fm1_ticks();
        fm1_input_tick();
        while ((uint32_t)(fm1_ticks() - t0) < 100u * FM1_TICKS_PER_US)
            FM1_INPUT_IDLE();
    }
}

/* ------------------------------------------------------- main-loop API --- */
static inline uint32_t fm1__lock(void)
{
    __asm__ volatile("cli" ::: "memory");
    return 0;
}
static inline void fm1__unlock(uint32_t v)
{
    (void)v;
    __asm__ volatile("csync\n\tsti" ::: "memory");
}

static int32_t fm1_enc_take(uint32_t e)
{
    uint32_t k = fm1__lock();
    int32_t s = fm1_in.enc_steps[e];
    fm1_in.enc_steps[e] = 0;
    fm1__unlock(k);
    return s;
}

static uint32_t fm1_input_edges(uint32_t *released)
{
    uint32_t k = fm1__lock();
    uint32_t p = fm1_in.pressed;
    if (released)
        *released = fm1_in.released;
    fm1_in.pressed = fm1_in.released = 0;
    fm1__unlock(k);
    return p;
}

static uint32_t fm1_input_note_edges(void)
{
    uint32_t k = fm1__lock();
    uint32_t p = fm1_in.notes_pressed;
    fm1_in.notes_pressed = 0;
    fm1__unlock(k);
    return p;
}

/* LED of button id (0..17); note keys have no LED on the SMK (the pads show the step grid) */
static void fm1_led_key(uint32_t id, int on)
{
    uint8_t v = (uint8_t)(on != 0);
    if (id < SMK_NLED && fm1_led[id] != v) {
        fm1_led[id] = v;
        smk__barrier();
        smk_led_dirty = 1;
    }
}

/* fm1_adc.h stand-ins for main.c: the battery comes from mux C; the FM-1's MASTER pot is knob K1 here, as a
 * virtual pot (0..1023, 24 a detent; starts at 724: master_q12 2048, the level the firmware starts with) */
enum { FM1_ADC_BATT = 3, FM1_ADC_MASTER = 4 };
#define SMK_ENC_MASTER 0u          /* K1, where the FM-1 has its MASTER pot (top left) */
static void fm1_adc_init(void) {}
static int32_t fm1_enc_take(uint32_t e);
static int32_t fm1_adc_read(uint32_t ch)
{
    if (ch == FM1_ADC_BATT)
        return fm1_in.batt ? (int32_t)fm1_in.batt : -1;
    if (ch == FM1_ADC_MASTER) {
        smk_master += fm1_enc_take(SMK_ENC_MASTER) * 24;
        smk_master = smk_master < 0 ? 0 : smk_master > 1023 ? 1023 : smk_master;
        return smk_master;
    }
    return -1;
}
