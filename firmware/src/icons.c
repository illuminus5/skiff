/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments */
/* Icons: 4-bit alpha cells of the Fukiai icon font (MIT), Huffman-coded (cv_alpha_hc), 12 px (parameters, lists) and 16 px
 * (header, dialogs, menu): web/fukiai.ttf -> build/gen/ui_icons.h
 * (tools/gen_aa_icons.py; names from assets/icons.json). Which icon a parameter gets is decided
 * here, by its label. FELUCCA_ICONS=0 turns the parameter icons off (labels get their full width back). */
#include "ui_icons.h"
#ifndef FELUCCA_ICONS
#define FELUCCA_ICONS 1
#endif
#define ICON_CELL 12

/* track k's indicator (1.0.2): not an icon of the font (its numerals alias at 12 to 16 px) but the digit 1..4 in
 * Inter Tight on a cushion, a rounded square in the keycap's language, drawn by cv_icon_on: the cushion in the
 * icon's ink (the selected track's: the accent), the digit in what lies under it; rounded in every STYLE, as the
 * keycaps are. (filled: kept for the callers; every cushion is filled) */
#define ICON_TRK 0xF0u                                /* + k (above ICON_COUNT, below ICON_AUTO) */
static uint32_t trk_icon(uint32_t k, int filled) { (void)filled; return ICON_TRK + k % NTRK; }
_Static_assert(NTRK <= UI_NTRK && ICON_TRK + NTRK <= 0xFEu,   /* ((Skiff phase 6) 0xFE: ICON_AUTO) */
               "a colour (tools/gen_ui_palettes.py) and an icon id for every track");
/* (Skiff) BLOCKS: no cushion, the number alone in the track's colour, as the chosen mockup's HOME lanes and PERFORM
 * (design/mock.py, B): in a 16 px cushion's place V (17 px figures), in a 12 px one's M (12 px); on a light ground (a
 * hot tile, a held cell) INK, a silent track DIM. Its cell: the figure's advance (tabular: 1..4 alike) by size rows,
 * the face's capitals' band (the figures') centred in them, as text is (CAP_IN). (The TAKE box's chip is ui_take.c's) */
static int trk_bare(uint32_t size) { return size <= 16u; }
static const aafont_t *trk_face(uint32_t size) { return size >= 16u ? &AF_V : &AF_M; }
#define TRK_CAP_H(size) ((size) >= 16u ? AF_V_CAP_H : AF_M_CAP_H)
#define TRK_TOP(size) HALF_UP((int32_t)(size) - TRK_CAP_H(size))   /* the capitals' first row in the cell */
static int32_t cv_trk(int32_t x, int32_t y, uint32_t size, uint32_t k, uint16_t fill, uint16_t under)
{
    const aafont_t *f = size > 16u ? &AF_M : &AF_S;
    char s[2] = {(char)('1' + k), 0};
    aag_t g;
    int32_t in = size > 16u ? 2 : 0, w = (int32_t)size - 2 * in;
    int32_t nud = k == 0u ? 1 : 0;   /* the 1's ink centred looks right of centre (its flag): nudged left 1 px (2 looked left) */
    if (trk_bare(size)) {
        if (ux.neon) {                                /* ((Skiff N2) NEON: slanted, half its slant left: centred as before) */
            cv_fx_on(y + TRK_TOP(size) - (size >= 16u ? AF_V_CAP_Y : AF_M_CAP_Y), trk_face(size), 0);
            x -= cv_fx_w(trk_face(size)) / 2;
        }
        cv_text_on(x, y + TRK_TOP(size) - (size >= 16u ? AF_V_CAP_Y : AF_M_CAP_Y), trk_face(size), s,
                   fill == T_DIM ? T_DIM : under == T_BG || under == T_SURF || under == T_RAISE ? T_TRK(k) : T_INK, under);
        cv_fx_off();
        return text_w(trk_face(size), s);
    }
    aag_get(f, glyph(f, (uint8_t)s[0]), &g);
    if (fill != T_DIM)                                /* BLOCKS: every track in its own colour (the number on it) */
        fill = T_TRK(k);
    cv_rrect(x + in, y + in, w, w, -(w / 4), fill, under);
    GFX_HOOK_ALIGN(x + in - nud, y + in, x + in + w - nud, y + in + w, AL_HV, "track cushion digit");   /* (the 1: measured against its nudge) */
    cv_text_on(x + in + (w - g.bw) / 2 - g.bx - nud, y + in + (w - g.bh + 1) / 2 - g.by, f, s, under, fill);   /* its ink
                                                     * centred (up/down: a pixel left over goes down, Barlow's odd digits) */
    GFX_HOOK_ITEM(x + in, y + in, x + in + w, y + in + w);
    return (int32_t)size;
}

/* icon id's cell number at *size 12, 16 or 24 px (missing at 16 or 24: its 12 px cell, *size 12), -1: none */
static int32_t icon_find(const uint8_t *ids, uint32_t n, uint32_t id)
{
    uint32_t lo = 0, hi = n;
    while (lo < hi) {
        uint32_t m = (lo + hi) >> 1;
        if (ids[m] == id)
            return (int32_t)m;
        if (ids[m] < id)
            lo = m + 1u;
        else
            hi = m;
    }
    return -1;
}
static int32_t icon_cell(uint32_t *size, uint32_t id)
{
    int32_t k;
    if (id >= ICON_COUNT)
        return -1;
    if (*size == 24u && (k = icon_find(AI24_ID, AI24_N, id)) >= 0)
        return k;
    if (*size == 16u && (k = icon_find(AI16_ID, AI16_N, id)) >= 0)
        return k;
    if (AI12_IDX[id] == 0xFFu)
        return -1;
    *size = 12u;
    return AI12_IDX[id];
}
/* unpack cell k's ink box (x0, y0, x1, y1) for size sz */
static void icon_ink_cell(uint32_t sz, uint32_t k, int32_t *b)
{
    uint32_t v, i;
    if (sz == 24u) {
        v = AI24_INK[k];                            /* x0 y0 x1 y1: a byte each */
    } else {                                        /* 12 16: a nibble each, x1-1 y1-1: as the 24's */
        v = sz == 16u ? AI16_INK[k] : AI12_INK[k];
        v = ((v & 15u) | (v & 0xF0u) << 4 | (v & 0xF00u) << 8 | (v & 0xF000u) << 12) + 0x01010000u;
    }
    for (i = 0; i < 4u; i++)
        b[i] = (int32_t)(v >> (8u * i) & 255u);
}
/* the ink box of icon id drawn at (0, 0) in a size px cell: b = x0 y0 x1 y1 (past the ink), from the generator's
 * table (tools/gen_aa_icons.py AI*_INK); a cushion: the cushion; nothing: the cell */
static void icon_ink(uint32_t size, uint32_t id, int32_t *b)
{
    uint32_t sz = size;
    int32_t k = id - ICON_TRK < NTRK ? -1 : icon_cell(&sz, id), in = id - ICON_TRK < NTRK && size > 16u ? 2 : 0;
    if (id - ICON_TRK < NTRK && trk_bare(size)) {   /* (Skiff) BLOCKS: the bare figure (cv_trk): across its ink, */
        char s[2] = {(char)('1' + (id - ICON_TRK)), 0};   /* up and down the capitals' band */
        text_ink(trk_face(size), s, b);
        b[1] = TRK_TOP(size);
        b[3] = b[1] + TRK_CAP_H(size);
        return;
    }
    if (k < 0) {
        b[0] = b[1] = in;
        b[2] = b[3] = (int32_t)size - in;
        return;
    }
    icon_ink_cell(sz, (uint32_t)k, b);
}

/* (Skiff phase 6) 1: the icons drawn now give the lint (ui_render.c) their ink, not their cell, as their box: a cell
 * with no room for an icon's empty margins (ui_layer.c l6_mute's speaker); 0 else */
static uint8_t icon_lint_ink;
/* icon id at size 12, 16 or 24 px (24: the header battery and USB, the FX map; one missing: its 12 px cell),
 * fg on bg; returns its width */
static int32_t cv_icon_on(int32_t x, int32_t y, uint32_t size, uint32_t id, uint16_t fg, uint16_t bg)
{
    int32_t k, b[4];
    uint32_t bw, bh;
    if (id - ICON_TRK < NTRK)
        return cv_trk(x, y, size, id - ICON_TRK, fg, bg);
    if ((k = icon_cell(&size, id)) < 0)
        return 0;
    icon_ink_cell(size, (uint32_t)k, b);
    bw = (uint32_t)(b[2] - b[0]);
    bh = (uint32_t)(b[3] - b[1]);
    HI_ICON(x, y, size, id, fg);                     /* ((Skiff) the high-res screen: gfx.c's hooks) */
    cv_alpha_hc(cv_flip ? x + (int32_t)size - b[2] : x + b[0], y + b[1], bw, bh,
                size == 24u ? AI24_DATA : size == 16u ? AI16_DATA : AI12_DATA,
                size == 24u ? AI24_OFF[k] : size == 16u ? AI16_OFF[k] : AI12_OFF[k],
                AI_HC, ramp(fg, bg));
    HI_ICON_END();
    GFX_HOOK_ICON(x, y, size, id);
    if (GFX_HOOKS && icon_lint_ink)                  /* ((Skiff phase 6) a cell with no room for its empty margins) */
        GFX_HOOK_TEXT(x + b[0], y + b[1] + cv_oy, x + b[2], y + b[3] + cv_oy, "icon", 4u);
    else
        GFX_HOOK_TEXT(x, y + cv_oy, x + (int32_t)size, y + cv_oy + (int32_t)size, "icon", 4u);
    return (int32_t)size;
}
/* the same, its ink centred across x .. x + w (w 0: the cell at x) and up and down in y .. y + h (h 0: the cell at y);
 * a pixel left over goes left / up */
static int32_t cv_icon_in(int32_t x, int32_t y, int32_t w, int32_t h, uint32_t size, uint32_t id, uint16_t fg, uint16_t bg)
{
    int32_t b[4];
    icon_ink(size, id, b);
    if (w)
        x += HALF_UP(w - (b[2] - b[0])) - b[0];
    if (h)
        y += HALF_UP(h - (b[3] - b[1])) - b[1];
    return cv_icon_on(x, y, size, id, fg, bg);
}
/* the same, its ink centred on the line cy (between rows cy - 1 and cy: the middle of rows 0 .. 2 cy - 1, the odd row
 * left over going up; header icons: each glyph sits differently in its cell) */
static int32_t cv_icon_mid(int32_t x, int32_t cy, uint32_t size, uint32_t id, uint16_t fg, uint16_t bg)
{
    GFX_HOOK_ALIGN(0, 0, 0, 2 * cy, AL_V | AL_PASS, "header icon on its middle");
    return cv_icon_in(x, 0, 0, 2 * cy, size, id, fg, bg);
}
#define ICON_NONE 0xFFu                   /* no icon (empty column) */
#define ICON_AUTO 0xFEu                   /* draw_column: look the label up */
#define ICON_GAP 2                        /* px between the icon and the label */

#if FELUCCA_ICONS
/* label -> icon (parallel arrays avoid 3 B struct padding per entry). Labels shared by several parameters
 * (RATE, WAVE, SET) are told apart by descriptor in param_icon(). Unknown labels get ICON_GENERIC. */
static const char *const ICON_LBL[] = {
    /* track: ENV, LFO, destinations */
    "LVL", "ATK", "DEC", "SUS", "REL", "FLT", "SHP", "FX", "RATE", "WAVE", "FADE", "AMP",
    /* arp, scale, pattern */
    "MODE", "OCT", "GATE", "HOLD", "ORD", "ROOT", "LEN", "DIV",
    /* fx sends, voice */
    "CHO", "DLY", "REV", "ALLOC", "PAN", "MUTE",
    /* global */
    "BPM", "CLK", "TUNE", "TIME", "FDBK", "MIX", "SIZE", "DAMP", "TYPE", "MIDI",
    "SYNC", "CPU", "SLOT", "LOAD", "SAVE", "ENG", "CLRSQ", "INIT", "ERASE", "CH", "LEVEL",
    /* engines (eng_*.c edit[] labels) */
    "NOIS", "CUT", "RES", "ALG", "R2", "R3", "R4", "IDX", "MDEC", "FB", "CHIP", "DUTY",
    "VIB", "ARP", "TONE", "SET", "BITS", "LOOP", "WAVE2", "DCW", "ENV", "LINE", "SUB",
    "FOLD", "WAV#", "DCY", "PW", "REG", "BODY", "TOP", "PERC", "CLICK", "SRC", "START",
    "POS", "MODEL", "BOW", "HARM", "BEND", "CHRD", "SYMP", "SNAP", "KIT", "KICK",
    "TALK", "SHIFT", "BUZZ", "Q", "RAND",
    /* fixed columns drawn by ui_draw.c (STEP page, preset browser, SYSTEM) */
    "NOTE", "STEP", "FLAG", "ACC", "LANE", "HIT", "SLD", "USB",
    "TRACK", "PAT", "DEPTH",
    /* (Skiff U4) the words spelled out (L1, L3): the same icons */
    "ATTACK", "DECAY", "SUSTAIN", "RELEASE", "CUTOFF", "PITCH", "SHAPE", "PHASE", "OCTAVE",
    "SWING", "SWING+", "CHANCE", "ORDER", "SCALE", "QUANTIZE", "TRANSP", "LENGTH", "DIST",
    "CHORUS", "DELAY", "REVERB", "VOICE", "GLIDE", "GL MODE", "PRIORITY", "DETUNE", "SLICER",
    "PATTERN", "CHORD", "VOICING", "CLOCK", "FEEDBACK", "COLOR", "ROUTE", "ENGINE", "NOISE",
    "DRIVE", "KEYTRK", "CRUSH", "SWEEP", "VIBRATO", "VOWEL", "VOWEL2", "BREATH",
    "RANDOM", "PITCH2", "PITCH3", "ROTOR", "SOURCE", "DENSITY", "SPREAD", "STRUCT",
    "BRIGHT", "ACCENT", "EXCITE", "DRIFT", "ALGO", "MOD LVL", "RATIO", "MOD ENV", "VEL MOD", "PATCH",
    "RVRS", "MORPH", "VELOCITY", "RATCHET",
};
static const uint8_t ICON_ID[] = {
    ICON_LEVEL, ICON_ATTACK, ICON_DECAY, ICON_SUSTAIN, ICON_RELEASE, ICON_CUTOFF, ICON_SHAPE, ICON_MOD, ICON_RATE, ICON_WAVE, ICON_FADE, ICON_LEVEL,
    ICON_ARP, ICON_OCTAVE, ICON_GATE, ICON_HOLD, ICON_ORDER, ICON_PITCH, ICON_LENGTH, ICON_DIVISION,
    ICON_CHORUS, ICON_DELAY, ICON_REVERB, ICON_VOICE, ICON_PAN, ICON_MUTE,
    ICON_TEMPO, ICON_TEMPO, ICON_TUNE, ICON_TIME, ICON_FEEDBACK, ICON_MIX, ICON_SIZE, ICON_DAMP, ICON_REVERB, ICON_MIDI,
    ICON_TEMPO, ICON_CHIP, ICON_SAVE, ICON_LOAD, ICON_SAVE, ICON_WAVE, ICON_CLEAR, ICON_CLEAR, ICON_CLEAR, ICON_MIDI, ICON_LEVEL,
    ICON_NOISE, ICON_CUTOFF, ICON_RESO, ICON_ALGORITHM, ICON_RATIO, ICON_RATIO, ICON_RATIO, ICON_MOD, ICON_DECAY, ICON_FEEDBACK, ICON_CHIP, ICON_PULSE,
    ICON_VIBRATO, ICON_ARP, ICON_TONE, ICON_SAMPLE, ICON_BITS, ICON_LOOP, ICON_WAVE, ICON_SHAPE, ICON_ENV, ICON_MIX, ICON_SUB,
    ICON_FOLD, ICON_WAVE, ICON_DECAY, ICON_PULSE, ICON_DRAWBAR, ICON_LEVEL, ICON_TONE, ICON_DECAY, ICON_ATTACK, ICON_SAMPLE, ICON_STEPS,
    ICON_PHASE, ICON_PHYS, ICON_SUSTAIN, ICON_RATIO, ICON_SWEEP, ICON_SCALE, ICON_MIX, ICON_NOISE, ICON_SAMPLE, ICON_ATTACK,
    ICON_SWEEP, ICON_TRANSPOSE, ICON_PULSE, ICON_RESO, ICON_PROB,
    ICON_PITCH, ICON_STEPS, ICON_ACCENT, ICON_ACCENT, ICON_DRUM, ICON_GATE, ICON_SLIDE, ICON_MIDI,
    ICON_MIX, ICON_STEPS, ICON_MIX,
    ICON_ATTACK, ICON_DECAY, ICON_SUSTAIN, ICON_RELEASE, ICON_CUTOFF, ICON_PITCH, ICON_SHAPE, ICON_PHASE, ICON_OCTAVE,
    ICON_SWING, ICON_SWING, ICON_PROB, ICON_ORDER, ICON_SCALE, ICON_QUANTIZE, ICON_TRANSPOSE, ICON_LENGTH, ICON_DIST,
    ICON_CHORUS, ICON_DELAY, ICON_REVERB, ICON_VOICE, ICON_GLIDE, ICON_GLIDE, ICON_ORDER, ICON_DETUNE, ICON_SLICE,
    ICON_STEPS, ICON_SCALE, ICON_OCTAVE, ICON_TEMPO, ICON_FEEDBACK, ICON_TONE, ICON_MIX, ICON_WAVE, ICON_NOISE,
    ICON_DRIVE, ICON_KEYTRACK, ICON_BITS, ICON_SWEEP, ICON_VIBRATO, ICON_VOICE, ICON_VOICE, ICON_NOISE,
    ICON_PROB, ICON_TRANSPOSE, ICON_TRANSPOSE, ICON_VIBRATO, ICON_SAMPLE, ICON_GRAIN, ICON_NOISE, ICON_SHAPE,
    ICON_TONE, ICON_ACCENT, ICON_MIX, ICON_SWEEP, ICON_ALGORITHM, ICON_MOD, ICON_RATIO, ICON_DECAY, ICON_ACCENT, ICON_LOAD,
    ICON_X_REVERSE, ICON_SHAPE, ICON_ACCENT, ICON_STEPS,
};
_Static_assert(sizeof ICON_LBL / sizeof ICON_LBL[0] == sizeof ICON_ID / sizeof ICON_ID[0], "ICON_LBL/ICON_ID mismatch");

static int32_t icon_lookup(const char *l, const char *const *lbl, const uint8_t *id, uint32_t n)
{
    uint32_t i;
    for (i = 0; i < n; i++)
        if (str_eq(l, lbl[i]))
            return id[i];
    return -1;
}

static uint32_t icon_for_label(const char *l)
{
    int32_t k;
    if (!l || !l[0] || l[0] == '-')
        return ICON_NONE;
    k = icon_lookup(l, ICON_LBL, ICON_ID, sizeof ICON_ID / sizeof ICON_ID[0]);
    return k >= 0 ? (uint32_t)k : ICON_GENERIC;
}

/* WAVE / WAVE2 set to a shape: that shape's icon (value names of the engines and the LFO) */
static const char *const WAVE_LBL[] = {
    "SIN", "TRI", "SAW", "SQR", "PLS", "PWM", "S&H", "NOIS", "DSIN", "SPLS", "RSAW", "RTRI", "RTRP",
};
static const uint8_t WAVE_ID[] = {
    ICON_W_SIN, ICON_W_TRI, ICON_W_SAW, ICON_W_SQR, ICON_W_PLS, ICON_W_PWM, ICON_W_SH, ICON_NOISE,
    ICON_W_DSIN, ICON_W_SPLS, ICON_W_RSAW, ICON_W_RTRI, ICON_W_RTRP,
};

static uint32_t param_icon(const param_desc_t *d, int32_t v)
{
    static const param_desc_t *const PD_OVR[] = {
        &TP[P_LWAVE], &TP[P_ARATE], &TP[P_SLRATE], &TP[P_FOLLOW], &NOISE_CLK,
    };
    static const uint8_t PD_ICO[] = {
        ICON_LFO_WAVE, ICON_DIVISION, ICON_DIVISION, ICON_SCALE, ICON_RATE,
    };
    static const char *const *const PN_OVR[] = {
        N_TRIO_MODE, N_FMODE, N_NOISE_MODE,
#if FELUCCA_SLICE
        N_SLC_DIV, N_SLC_MODE, N_SLC_REV,
#endif
    };
    static const uint8_t PN_ICO[] = {
        ICON_CUTOFF, ICON_TRANSPOSE, ICON_NOISE,
#if FELUCCA_SLICE
        ICON_SLICE, ICON_GATE, ICON_ORDER,
#endif
    };
    uint32_t i;
    if (!d)
        return ICON_NONE;
    if (d->fmt == F_ENUM && d->names && v >= d->min && v <= d->max &&
        (str_eq(d->label, "WAVE") || str_eq(d->label, "WAVE2"))) {
        int32_t k = icon_lookup(d->names[v], WAVE_LBL, WAVE_ID, sizeof WAVE_ID / sizeof WAVE_ID[0]);
        if (k >= 0)
            return (uint32_t)k;
    }
    for (i = 0; i < sizeof PD_ICO / sizeof PD_ICO[0]; i++)
        if (d == PD_OVR[i])
            return PD_ICO[i];
    for (i = 0; i < sizeof PN_ICO / sizeof PN_ICO[0]; i++)
        if (d->names == PN_OVR[i])
            return PN_ICO[i];
    return icon_for_label(d->label);
}

/* the MOD page: the icon of a source, of a destination (an engine parameter: its own) */
static uint32_t mod_src_icon(int32_t s)
{
    static const uint8_t I[MS_N] = {ICON_MOD, ICON_LFO_WAVE, ICON_ENV, ICON_ACCENT, ICON_KEYTRACK, ICON_PROB,
                                    ICON_MOD, ICON_MIDI, ICON_LEVEL, ICON_ENV};   /* ((Skiff phase 9) ENV2: ENV's) */
    return I[clamp(s, 0, MS_N - 1)];
}
static uint32_t mod_dst_icon(const track_t *t, int32_t d)
{
    static const uint8_t I[MD_E1] = {ICON_MOD, ICON_PITCH, ICON_CUTOFF, ICON_SHAPE, ICON_LEVEL, ICON_PAN, ICON_DIST,
                                     ICON_CHORUS, ICON_DELAY, ICON_REVERB, ICON_RATE, ICON_VIBRATO};
    uint32_t id;
    d = clamp(d, 0, MD_N - 1);
    if (d < MD_E1)
        return I[d];
    id = P_E0 + (uint32_t)(d - MD_E1);
    return param_icon(track_desc(t, id), t->p[id]);
}

/* engine name (ENGINES[]->name) -> icon */
static uint32_t engine_icon(const char *name)
{
    static const char *const ENG_LBL[] = {
        "ANALOG",
#if FELUCCA_FM4
        "DIGITAL",
#endif
        "PHASE", "LOFI", "SAMPLE", "VOICE", "TRIO", "WHEEL", "SLICE", "GRAIN", "PHYS", "DRUM", "DRUM-X", "NOISE", "FM6",
    };
    static const uint8_t ENG_ID[] = {
        ICON_WAVE,
#if FELUCCA_FM4
        ICON_ALGORITHM,
#endif
        ICON_PHASE, ICON_BITS, ICON_SAMPLE, ICON_MOUTH, ICON_TRIO, ICON_DRAWBAR, ICON_SLICE, ICON_GRAIN, ICON_PHYS,
        ICON_DRUM, ICON_DRUM, ICON_NOISE, ICON_MOD,
    };
    int32_t k = icon_lookup(name, ENG_LBL, ENG_ID, sizeof ENG_ID / sizeof ENG_ID[0]);
    return k >= 0 ? (uint32_t)k : ICON_GENERIC;
}

/* MOTION: the knob and its trace; recording into it (REC armed on the selected track, playing): its REC form */
static uint32_t motion_icon(void) { return rec_on(TSEL) ? ICON_X_MOTION_REC : ICON_X_MOTION; }

/* the icon beside a page's title in the footer (the pages that have one of their own; else ICON_NONE) */
static uint32_t page_icon(const page_t *pg)
{
    switch (pg->graph) {
    case GR_TRK: return ICON_X_MIXER;         /* MIXER (GLO): vertical faders */
    case GR_BANK: return ICON_X_PATTERN;      /* (Skiff) SAVE > PATTERNS: the bank */
    case GR_SONG: return ICON_X_SONG;         /* (Skiff phase 5) SONG: the disc */
    case GR_FEEL: return ICON_PROB;           /* (Skiff 2.0) FEEL: the die (CHANCE's) */
    case GR_EVENTS: return motion_icon();     /* AUTOMATION ((Skiff U3) the list) */
    default: return ICON_NONE;
    }
}

#else
static uint32_t icon_for_label(const char *l) { (void)l; return ICON_NONE; }
static uint32_t param_icon(const param_desc_t *d, int32_t v) { (void)d; (void)v; return ICON_NONE; }
static uint32_t engine_icon(const char *name) { (void)name; return ICON_NONE; }
static uint32_t mod_src_icon(int32_t s) { (void)s; return ICON_NONE; }
static uint32_t mod_dst_icon(const track_t *t, int32_t d) { (void)t; (void)d; return ICON_NONE; }
static uint32_t motion_icon(void) { return ICON_NONE; }
static uint32_t page_icon(const page_t *pg) { (void)pg; return ICON_NONE; }
#endif
