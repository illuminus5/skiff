/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments */
/* Felucca UI drawing: the header, the four knob cards, the footer (steps + engine / preset / page)
 * and the frame; the panel between the cards and the footer is ui_graph.c. The layout:
 * flat SURF cards and panels on BG,
 * rounded corners, no rules (MENU > STYLE LINE: no SURF, 1 px rules between the areas instead: draw_rules), colours from the theme tokens only (gfx.c T_*). Type: S (12 px) labels,
 * M (15 px) values and the header, L (28 px) big numerals. A card value too wide for M is set in S;
 * free text (names, messages) is ellipsised at its size. */
static void draw_menu(void);
static int name_on(void);                              /* NAME (ui_name.c) */
static int mom_down(void);                             /* MOMENTARY: LFO held where its turns are (ui_input.c) */
static uint64_t lock_held(void);                       /* parameter locks: the steps held on NOTES (ui_input.c) */
static void name_draw(void);

/* --------------------------------------------------------- drawing --- */
#define COL_W CARD_W                                  /* a card: 57 x 44 at x 3 + 59 c, y 28 */
#define COL_H CARD_H

static int32_t batt_level(void)                         /* thresholds 531 / 561 / 591 on ADC ch3 */
{
#if BOARD_SMK37
    return song.batt_raw >= 602 ? 3 : song.batt_raw >= 560 ? 2 : song.batt_raw >= 530 ? 1 : 0;   /* (the SMK's own) */
#else
    return song.batt_raw >= 591 ? 3 : song.batt_raw >= 561 ? 2 : song.batt_raw >= 531 ? 1 : 0;
#endif
}
/* A USB host powers us; there is no separate charger status line.
 * 4 means external power (a steady bolt inside the battery), otherwise its level. */
static int32_t batt_shown(void)
{
    if (usb.config && !usb.suspended)
        return 4;
    return batt_level();
}

/* REC: filled, the selected track armed; outlined, another track armed */
static void draw_rec_mark(int32_t x, uint16_t bg)
{
    if (song.rec)
        cv_icon_mid(x, H_HEAD / 2, 16, (song.rec >> song.sel) & 1u ? ICON_X_REC : ICON_X_REC_O, T_REC, bg);
}

/* the battery: a 16 px Fukiai icon. The stock thresholds give 0..3 bars of 3; the font has 0..4 bars of 4:
 * each level takes the nearest share, 0 -> battery_0 (empty), 1 (1/3) -> battery_1 (1/4), 2 (2/3) ->
 * battery_3 (3/4), 3 (full) -> battery_4 (battery_2 is not used); USB power: battery_charging.
 * Colours as the drawn battery had them: one bar left the accent, empty MID (its outline), else THEME */
static uint32_t batt_icon(int32_t lvl)
{
    static const uint8_t I[5] = {ICON_X_BAT0, ICON_X_BAT1, ICON_X_BAT3, ICON_X_BAT4, ICON_X_BAT_CHG};
    return I[clamp(lvl, 0, 4)];
}
static void draw_battery(int32_t bx)
{
    int32_t lvl = batt_shown();
    cv_icon_mid(bx, H_HEAD / 2, 24, batt_icon(lvl), lvl == 1 ? T_ACCENT : lvl == 0 ? T_MID : T_THEME, T_BG);   /* 24 px: the glyph is wide and short */
}

/* ---------------------------------------------------- rolling digits --- */
/* A number that changes rolls its changed digits like a slot machine; only the drawing: the value, the gauge,
 * the hot colour and the sound change at once. Up: the old digit leaves upward and the new one comes from below;
 * down: the reverse. ROLL_FRAMES UI frames (ui.frame, ~135 ms) on an integer ease-out (ROLL_EASE: cubic, over
 * half-way in a quarter of the time, no overshoot); the ones digit first, each place one frame later, all ending
 * together on a frame equal to the static render. Clipped to the value strip, which alone is redrawn while it
 * rolls (a card: rows ROLL_Y.., the header: the BPM's columns). Characters other than digits never roll.
 * A change during a roll retargets it: it restarts from the value it was going to. Shown at once (no roll):
 * a change within ROLL_SNAP frames of the last one (a fast turn reads better as plain numbers), another
 * shape (length, sign, a non-digit, a name or an enum, a value set in S), another label or unit, a track /
 * engine / palette change (ui.roll[].sig), ui.force (a page change), a card's first draw; MENU > ANIM OFF (#46). */
#define ROLL_FRAMES 9u
#define ROLL_BPM 4u                                     /* ui.roll[]: the four cards, then the header BPM */
#define ROLL_Y 18                                       /* a card's value strip: rows 18..34, its figures (21..31) in the middle, */
#define ROLL_H 17                                       /* the label (MONO's chip: to row 17) above it, the gauge (38) below */

static int roll_digit(char c) { return c >= '0' && c <= '9'; }
/* +1 / -1: b rolls in from a (same length, digits where a has digits, the rest equal and one of + - .),
 * the sign of b - a; 0: b is shown at once (tests/ui_test.c) */
static int roll_dir(const char *a, const char *b)
{
    uint32_t i;
    int d = 0, neg = 0;
    for (i = 0; a[i] || b[i]; i++) {
        if (i + 1u >= sizeof ui.roll[0].from || roll_digit(a[i]) != roll_digit(b[i]))
            return 0;
        if (!roll_digit(a[i]) && (a[i] != b[i] || (a[i] != '-' && a[i] != '+' && a[i] != '.')))
            return 0;
        neg |= a[i] == '-';
        if (!d && a[i] != b[i])
            d = b[i] > a[i] ? 1 : -1;
    }
    return neg ? -d : d;
}

/* the header (y 0..24): BLOCKS' (ui_blocks.c draw_head_blocks; U2: the only look). Text by its capitals' band
 * (CAP_IN): M from y 2, S from y 4 */
#define HEAD_SY CAP_IN(S, H_HEAD)
#define HEAD_MY CAP_IN(M, H_HEAD)
#define HEAD_BAT_X 214                                 /* the battery's cell */
#define HEAD_GRP_R 208                                 /* the octave / song row ends here */
/* the width cv_free_hint(x, .., s, .., maxw) draws (its word, keycap and the ellipsised rest) */
static int32_t head_hint_w(const char *s, int32_t maxw)
{
    char b[64], p[64];
    kc_words(p, sizeof p, s, 1);                       /* (Skiff) the words (gfx.c kc_words) */
    text_fit(b, sizeof b, p, &AF_S, maxw);
    return text_w(&AF_S, b);
}
/* a message / a layer's label at x, or centred on x 120 (x < 0), at most maxw px with its
 * icon (ui.c MSG_NOFILE: the accent's) and a locked layer's lock */
static void head_msg(int32_t x, int32_t maxw)
{
    const char *m = ui.msg_t ? ui.msg : layer_head();
    int lock = !ui.msg_t && layer_locked();   /* #83: locked open (a double tap): the lock after its name */
    int icon = m[0] == MSG_NOFILE[0];
    int32_t lw = lock ? 15 : 0, iw = icon ? 16 + KH_GAP : 0;   /* the lock: its cell 6 px on, its ink to 15 */
    if (x < 0)
        x = 120 - HALF_UP(iw + head_hint_w(m + icon, maxw - lw - iw) + lw);
    if (icon)
        x += cv_icon_mid(x, H_HEAD / 2, 16, ICON_X_NOFILE, T_ACCENT, T_BG) + KH_GAP;
    x = cv_free_hint(x, HEAD_SY, m + icon, T_TEXT, T_BG, maxw - lw - iw);   /* (may start with a keycap) */
    if (lock)
        cv_icon_mid(x + 6, H_HEAD / 2, 16, ICON_X_LOCK, T_THEME, T_BG);
}
/* the octave, its right end at r (HEAD_GRP_R; (Skiff) BLOCKS: before the title). lim: left bound past the
 * BPM (lx + 8): when the title is long (FM6's OPERATOR n, #70) drop the "OCT" word and keep the signed
 * number; if that still will not fit, draw nothing so it never covers the BPM */
static void head_group(int32_t r, int32_t lim)
{
    char b[8];
    int32_t nw, full, x;
    str_cpy(b, song.octave > 0 ? "+" : "", sizeof b);
    fmt_int(b + str_len(b), song.octave);
    nw = text_w(&AF_M, b);
    full = text_w(&AF_S, "OCT") + 4 + nw;
    if (r - full >= lim) {
        x = r - full;
        GFX_HOOK_ALIGN(0, 0, 0, H_HEAD, AL_V, "header text on its middle");
        x = cv_text(x, HEAD_SY, &AF_S, "OCT", T_MID);
        GFX_HOOK_ALIGN(0, 0, 0, H_HEAD, AL_V, "header text on its middle");
        cv_text(x + 4, HEAD_MY, &AF_M, b, T_THEME);
    } else if (r - nw >= lim) {                        /* (#70) crowded: number only */
        GFX_HOOK_ALIGN(0, 0, 0, H_HEAD, AL_V, "header text on its middle");
        cv_text(r - nw, HEAD_MY, &AF_M, b, T_THEME);
    }
}
/* (Skiff 1.3, from Felucca 1.6.1 #251) MENU > LARGE: a tall card sets its value in one face over everything its knob
 * can show (L where every value fits L, else M, else S: tall_face), so turning it never changes the value's size.
 * BLOCKS' tiles keep a face per value (the user's pick: most of their knobs would lose the big V face). card_span (what the knob shows: fn's text and unit of each value lo..hi)
 * is set just before a draw_column (card_span_of / card_span_by) and taken by it; none: the value's own face. The face
 * is worked out when what the card is of changes (span_face's key), not every frame */
typedef struct card_span {
    void (*fn)(const struct card_span *sp, int32_t v, char *val, const char **unit);   /* value v as the card shows it */
    const void *p;                                      /* fn's: a param_desc_t, a name list, a track */
    int32_t lo, hi;
} card_span_t;
static card_span_t card_span;
static void span_param(const card_span_t *sp, int32_t v, char *val, const char **unit)
{
    uint8_t named = fmt_named;                          /* (param_format sets it: the card's own, kept) */
    param_format((const param_desc_t *)sp->p, v, val, unit);
    fmt_named = named;
}
static void span_names(const card_span_t *sp, int32_t v, char *val, const char **unit)
{
    str_cpy(val, ((const char *const *)sp->p)[v], 12);
    *unit = "";
}
static void span_mod_dst(const card_span_t *sp, int32_t v, char *val, const char **unit)   /* MOD's DEST: the track's */
{
    str_cpy(val, mod_dst_name((const track_t *)sp->p, v), 12);
    *unit = "";
}
static void card_span_by(void (*fn)(const card_span_t *, int32_t, char *, const char **), const void *p, int32_t lo,
                         int32_t hi)
{
    card_span.fn = fn;
    card_span.p = p;
    card_span.lo = lo;
    card_span.hi = hi;
}
static void card_span_of(const param_desc_t *d) { card_span_by(span_param, d, d->min, d->max); }   /* its whole range */
/* the face card c's renderer (face: 0 its big face, 1 M, 2 S) needs for the widest value sp shows */
static uint32_t span_face(uint32_t c, const card_span_t *sp, uint32_t (*face)(const char *val, const char *unit))
{
    static uint32_t key[4];
    static uint8_t got[4];                              /* (0: none yet; else face + 1) */
    uint32_t k = (uint32_t)(uintptr_t)sp->fn * 31u + (uint32_t)(uintptr_t)sp->p * 7u + (uint32_t)sp->lo * 131u +
                 (uint32_t)sp->hi * 8191u + (uint32_t)(uintptr_t)face * 524287u + (uint32_t)(uintptr_t)uf.f * 3u +
                 song.sel * 977u + TSEL->eng_req * 4u + ux.neon;   /* (MOD DEST: the track's engine; the theme's faces) */
    int32_t v;
    uint32_t best = 0;
    char t[16];
    const char *u;
    c &= 3u;
    if (k == key[c] && got[c])
        return (uint32_t)got[c] - 1u;
    key[c] = k;
    for (v = sp->lo; v <= sp->hi && best < 2u; v++) {   /* (at most a few hundred values, once) */
        uint32_t f;
        sp->fn(sp, v, t, &u);
        if ((f = face(t, u)) > best)
            best = f;
    }
    got[c] = (uint8_t)(best + 1u);
    return best;
}
#include "ui_blocks.c"                                 /* Skiff: STYLE BLOCKS' header and card (draw_head_blocks, draw_column_blocks) */

static void draw_head(void) { draw_head_blocks(); }   /* (U2: BLOCKS, the only look: ui_blocks.c) */
/* full redraw: the strips (header, cards, panel, footer) cover the rest; only the BG between them is filled */
static void draw_frame(void)
{
    uint32_t i, ch = card_h(), gy = graph_y(), gh = graph_h();   /* (MENU > LARGE: tall cards, a strip) */
    lcd_fill(0, H_HEAD, 240, Y_LABEL - H_HEAD, T_BG);
    lcd_fill(0, Y_LABEL + ch, 240, gy - Y_LABEL - ch, T_BG);
    lcd_fill(0, gy + gh, 240, foot_y() - gy - gh, T_BG);
    lcd_fill(0, Y_LABEL, (uint32_t)CARD_X(0), ch, T_BG);
    for (i = 0; i < 4u; i++)                            /* right of each card */
        lcd_fill((uint32_t)(CARD_X(i) + CARD_W), Y_LABEL, i < 3u ? (uint32_t)(CARD_X(i + 1u) - CARD_X(i) - CARD_W) :
                 240u - (uint32_t)(CARD_X(i) + CARD_W), ch, T_BG);
}

/* MOTION on the cards (#63: values that move on their own): the selected track's motion-driven parameters
 * (motion.c motion_mask: PLAY ON and an event for the id), once per draw_columns; card_mot_next is set just
 * before a draw_column of a track parameter (card_mot_of) and taken by it; card_mot: the cards drawn with it. */
static uint32_t card_mot_mask[(P_COUNT + 31u) / 32u];
static uint8_t card_mot_next, card_mot;
static void card_mot_of(const int16_t *vp)
{
    uintptr_t id = ((uintptr_t)vp - (uintptr_t)TSEL->p) / sizeof *vp;   /* (not the track's: huge) */
    card_mot_next = (uint8_t)(id < P_COUNT && ((card_mot_mask[id / 32u] >> (id % 32u)) & 1u));
}

/* MENU > LARGE, a tall card (ui.c LK_TALL; 57 x LG_CARD_H): which knob it is (a "K1" pill in M, the keycap's colours,
 * the accent while it turns, DIM when the knob does nothing here) and the icon at the right of it; the label in M
 * centred (S when M is too wide); the value centred in L, its figures twice the height of M (M, then S, when L is too
 * wide or the sparse L face lacks a glyph: gen_aa_font.py L_CHARS); the unit (S) centred under it; the gauge. The
 * value snaps (no rolling digits). MONO, the knob just turned: the label inverted as on the small cards. */
#ifndef LARGE_HOOK
#define LARGE_HOOK(s, why) ((void)0)                    /* host: a tall card's value and its face (0 L, 1 M: a glyph not
                                                         * in L, 2 M: L too wide, 3 S) */
#endif
#define LG_MY 4                                         /* the K pill: rows 4..21 */
#define LG_MH 18
#define LG_LY 24                                        /* the label's line: M capitals rows 28..38 */
#define LG_VB 49                                        /* the value's band: L capitals rows 49..69 */
#define LG_UY 73                                        /* the unit's line (S capitals rows 76..84) */
#define LG_GY 92                                        /* the gauge, 3 px */
/* a tall card's value s in L where the sparse L face has its glyphs and it fits with 3 px either side, else M, else S
 * (0, 1, 2; its unit is on a line of its own) */
static uint32_t tall_face(const char *s, const char *unit)
{
    (void)unit;
    if (face_has(&AF_L, s) && ink_w(&AF_L, s) + (ux.neon ? cv_fx_w(&AF_L) : 0) <= COL_W - 6)   /* ((Skiff N2) NEON: */
        return 0u;                                                                             /* slanted, the wider) */
    return ink_w(&AF_M, s) + (ux.neon ? cv_fx_w(&AF_M) : 0) <= COL_W - 6 ? 1u : 2u;
}
static void draw_column_tall(uint32_t c, const char *label, const char *val, const char *unit, uint16_t vc, int32_t ratio,
                             uint32_t icon, int hot, int mot, int32_t kid, const card_span_t *sp)
{
    uint16_t lc = hot ? T_ACCENT : mot ? T_THEME : T_MID;
    const aafont_t *lf = &AF_M, *vf = &AF_L;
    int32_t ly = LG_LY, vy, lw = 0, mw;
#if BOARD_SMK37
    char k[3] = {'K', (char)('5' + c), 0};          /* (SMK-37 Pro: KNOB 1..4 are K5..K8, SMK37_UX.md question 10) */
#else
    char k[3] = {'K', (char)('1' + c), 0};
#endif
    uint32_t ic = mot ? ICON_X_MOTION : icon, isz = 16u;
    cv_begin(COL_W, LG_CARD_H, T_BG);
    cv_rrect(0, 0, COL_W, LG_CARD_H, 4, T_SURF, T_BG);
    {   /* the knob: "K1" .. "K4" on a pill */
        uint16_t fill = hot ? T_ACCENT : label[0] || val[0] ? T_KEY : T_DIM;
        mw = ink_w(&AF_M, k) + 10;
        cv_rrect(5, LG_MY, mw, LG_MH, 5, fill, T_SURF);
        GFX_HOOK_ALIGN(5, LG_MY, 5 + mw, LG_MY + LG_MH, AL_HV, "large card knob pill");
        cv_text_in(5, LG_MY + CAP_IN(M, LG_MH), mw, &AF_M, k, T_INK, fill);
    }
    if (!label[0] && !val[0]) {                         /* a knob that does nothing on this page */
        cv_blit((uint32_t)CARD_X(c), Y_LABEL);
        return;
    }
    if (FELUCCA_ICONS && ic != ICON_NONE && label[0] && (ic - ICON_TRK < NTRK || icon_cell(&isz, ic) >= 0)) {
        GFX_HOOK_ALIGN(0, LG_MY, 0, LG_MY + LG_MH, AL_V, "large card icon on its pill's line");
        cv_icon_in(COL_W - 5 - 16, LG_MY, 16, LG_MH, 16, ic, mot ? (hot ? T_ACCENT : T_THEME) : lc, T_SURF);
    }
    if (label[0]) {
        if ((lw = ink_w(lf, label)) > COL_W - 6) {      /* M too wide: S, on the same capitals' middle */
            lf = &AF_S;
            ly = LG_LY + AF_M_CAP_Y + HALF_UP(AF_M_CAP_H - AF_S_CAP_H) - AF_S_CAP_Y;
            lw = ink_w(lf, label);
        }
        if (hot && T_ACCENT == T_MID) {                 /* MONO: the label inverted, the chip 2 px round its ink */
            int32_t cy = ly + (lf == &AF_M ? AF_M_CAP_Y : AF_S_CAP_Y), chh = lf == &AF_M ? AF_M_CAP_H : AF_S_CAP_H;
            int32_t x0 = HALF_UP(COL_W - lw) - 2;
            cv_rrect(x0, cy - 3, lw + 4, chh + 6, 3, T_ACCENT, T_SURF);
            GFX_HOOK_ALIGN(x0, cy - 3, x0 + lw + 4, cy + chh + 3, AL_HV, "large card label chip (MONO hot)");
            cv_text_in(0, ly, COL_W, lf, label, T_INK, T_ACCENT);
        } else {
            GFX_HOOK_ALIGN(0, 0, COL_W, 0, AL_H, "large card label centred");
            cv_text_in(0, ly, COL_W, lf, label, lc, T_SURF);
        }
    }
    if (kid >= 0) {                                     /* "[OCT+]": the keycap, centred */
        GFX_HOOK_ALIGN(0, LG_VB, COL_W, LG_VB + AF_L_CAP_H, AL_HV, "large card keycap centred");
        cv_keycap(HALF_UP(COL_W - kc_w((uint32_t)kid)), LG_VB + HALF_UP(AF_L_CAP_H - KC_H), (uint32_t)kid,
                  vc == T_ACCENT || vc == T_DIM ? vc : T_KEY, T_INK, T_SURF);
    } else if (val[0]) {
        uint32_t f = tall_face(val, unit), fs = sp->fn ? span_face(c, sp, tall_face) : 0u;
        int why;
        if (fs > f)
            f = fs;                                     /* (the value's own where it needs a smaller one) */
        vf = f == 0u ? &AF_L : f == 1u ? &AF_M : &AF_S;
        why = f == 2u ? 3 : f == 1u ? (!face_has(&AF_L, val) ? 1 : 2) : 0;
        LARGE_HOOK(val, why);
        vy = vf == &AF_L ? LG_VB - AF_L_CAP_Y : vf == &AF_M ? LG_VB + HALF_UP(AF_L_CAP_H - AF_M_CAP_H) - AF_M_CAP_Y
                                                          : LG_VB + HALF_UP(AF_L_CAP_H - AF_S_CAP_H) - AF_S_CAP_Y;
        if (ux.neon)                                    /* (Skiff N2) NEON: the value in chrome, slanted (its ink, the slant in
                                                         * it, centred) */
            cv_fx_on(vy, vf, 1);
        if (vf == &AF_S && ink_w(vf, val) > COL_W - 4) {   /* (a value always fits: the lint reports one cut) */
            cv_text_fit(2, vy, vf, val, vc, T_SURF, COL_W - 4);
        } else {
            GFX_HOOK_ALIGN(0, LG_VB, COL_W, LG_VB + AF_L_CAP_H, AL_HV, "large card value centred");
            cv_text_in(0, vy, COL_W, vf, val, vc, T_SURF);
        }
        cv_fx_off();
    }
    if (unit[0]) {
        GFX_HOOK_ALIGN(0, 0, COL_W, 0, AL_H, "large card unit centred");
        cv_text_in(0, LG_UY, COL_W, &AF_S, unit, T_MID, T_SURF);
    }
    if (ux.quark)                                     /* (Skiff Q2) QUARK: the cell's corners, its energy levels */
        qk_corners(0, 0, COL_W, LG_CARD_H, T_DIM, 6);
    if (ratio >= 0 && ux.quark)
        qk_dots(5, LG_GY, COL_W - 10, ratio, 0);
    else if (ratio >= 0 && ux.neon)                   /* (Skiff N3) NEON: a dash bargraph, as the cards' */
        ne_dash(5, LG_GY - 1, COL_W - 10, ratio, 0);
    else if (ratio >= 0 && ux.crypt)                  /* (Skiff) CRYPT: a sword, as the cards' */
        cr_sword(3, LG_GY - 1, COL_W - 6, ratio, hot ? T_ACCENT : vc == T_DIM ? T_DIM : T_THEME, hot ? T_ACCENT : CR_GOLD,
                 T_MID, T_LINE);
    else if (ratio >= 0) {
        int32_t gw = COL_W - 10, fx = ratio * gw / 1000;
        cv_rrect(5, LG_GY, gw, 3, 1, T_BG, T_SURF);
        cv_rrect(5, LG_GY, fx < 3 ? 3 : fx, 3, 1, hot ? T_ACCENT : vc == T_DIM ? T_DIM : T_THEME, T_BG);
    }
    cv_blit((uint32_t)CARD_X(c), Y_LABEL);
}

/* one card = one knob: [icon] LABEL / value unit / gauge on a SURF card, redrawn only when it changed.
 * The value is M, or S when M is too wide (engine names, long ENUMs); the unit S after it. The gauge is
 * a 3 px rounded bar: BG track, THEME fill. The knob just turned (hot): icon, label, value and gauge in
 * the accent. ratio: 0..1000 for the gauge, -1 = no gauge. icon: ICON_* (icons.c), ICON_AUTO = by label;
 * a label too long to share the card with its icon goes without it. A parameter MOTION drives (card_mot_next):
 * the motion icon in place of its own, in the theme colour; a long label moves it left, up to the card's edge;
 * a label with no room for it at all (or FELUCCA_ICONS=0): the label in the theme colour.
 * vr: the value's colour, a VR_* role (ui.c: VR_LIVE the theme's, the accent while its knob is the one just turned) */
static void draw_column(uint32_t c, const char *label, const char *val, const char *unit, uint32_t vr,
                        int32_t ratio, uint32_t icon)
{
    int hot = c == ui.hot_col && ui.hot_t, mot = card_mot_next && label[0];
    uint16_t vc = vr == VR_LIVE ? (hot ? T_ACCENT : T_THEME) : vr == VR_DIM ? T_DIM : vr == VR_ACCENT ? T_ACCENT
                : vr == VR_MID ? T_MID : T_THEME;
    uint32_t kind = large_kind();                       /* MENU > LARGE: tall (draw_column_tall), or the label in M */
    uint32_t kn, m, h0, h1;
    int32_t kid = kc_tag(val, &kn);
    card_span_t sp = card_span;                         /* (Felucca #251: what the knob shows, this card only) */
    card_span.fn = 0;
    fmt_named = 0;                                      /* (params.c: a name, for this card only) */
    card_mot_next = 0;                                  /* (the same: MOTION, this card only) */
    card_mot = (uint8_t)((card_mot & ~(1u << c)) | (uint32_t)mot << c);
    if (str_eq(unit, label))
        unit = "";                                      /* "BPM 124 BPM", "USB OFF USB": the label says it */
    if (icon == ICON_AUTO)
        icon = icon_for_label(label);
    m = ((uint32_t)vc << 16) ^ (uint32_t)(ratio + 1) ^ (icon * 131u) ^
        ((uint32_t)(hot + 2 * mot + 4 * (int)kind) << 11) ^
        (song.sel * 977u + TSEL->eng_req * 31u + ux.gen * 65537u);
    h0 = str_hash(str_hash(str_hash(0x811C9DC5u ^ m, label) ^ 1u, val) ^ 2u, unit);
    h1 = str_hash(str_hash(str_hash(0x9E3779B9u ^ ((uint32_t)vc + (uint32_t)(ratio + 1) * 7919u), unit) ^ 3u, val) ^ 5u,
                  label) ^ (icon * 40503u) ^ (m >> 13);
    ui.roll[c].from[0] = 0;
    if (!ui.force && h0 == ui.col_h[c][0] && h1 == ui.col_h[c][1])
        return;
    ui.col_h[c][0] = h0;
    ui.col_h[c][1] = h1;
#if !FELUCCA_FLASH
    str_cpy(ui.col[c], label, 12);
    str_cat(ui.col[c], "|", sizeof ui.col[c]);
    str_cat(ui.col[c], val, sizeof ui.col[c]);
    str_cat(ui.col[c], "|", sizeof ui.col[c]);
    str_cat(ui.col[c], unit, sizeof ui.col[c]);
#endif
    if (kind == LK_TALL) {
        draw_column_tall(c, label, val, unit, vc, ratio, icon, hot, mot, kid, &sp);
        return;
    }
    draw_column_blocks(c, label, val, unit, vc, ratio, icon, hot, mot, kid, kind);
}

/* an action's column (act_cols): picked, the OCT+ keycap (accent while it would do something); else "--" */
static void draw_act_column(uint32_t c, const char *label, uint32_t vr, uint32_t icon)   /* icon: ICON_AUTO = by label */
{
    int picked = act_col() == c + 1u;
    draw_column(c, label, picked ? "[OCT+]" : "--", "", picked ? (act_ready() ? VR_ACCENT : VR_DIM) : vr, -1, icon);
}

/* (Skiff U3, N5) a card of a page that is there but does nothing on the track's engine: dimmed. On the hits (DRUM,
 * DRUM-X) (#9) LFO's PHASE and FADE (no retrigger: it runs free across the hits; (2.0) LFO DEST's PIT FLT SHP: MOD's
 * grid, mod_dead); DRUM's KICK on a model kit (80 10 66 55 77: every lane its kit's own) */
static int card_dead(const page_t *pg, uint32_t c)
{
    const track_t *t = TSEL;
    uint32_t id = pg->id[c & 3u];
    if (ENGINES[t->eng_req % NENGINES]->oneshot && (id == P_LPHASE || id == P_LFADE || id == P_LTRIG))
        return 1;                                       /* ((#16) TRIG too: the hits' LFO runs free) */
    if (id == P_LRATE && t->p[P_LSYNC])                 /* (#16) LFO 2 SYNC on: RATE does nothing */
        return 1;
    if (id == P_SPRD && trk_vmode(t) != V_POLY && trk_vmode(t) != V_UNISON)   /* ((1.3) SPREAD: POLY / UNISON only) */
        return 1;
    if ((id == P_FMODE || id == P_FNOTE) &&             /* ((2.1) FOLLOW OFF (or itself): MODE, NOTE do nothing; */
        ((uint32_t)t->p[P_FOLLOW] - 1u >= NTRK || (uint32_t)t->p[P_FOLLOW] - 1u == song.sel % NTRK ||
         (id == P_FNOTE && t->p[P_FMODE] == FM_FIT)))   /* FIT takes the whole chord: NOTE nothing) */
        return 1;
    if (id == P_SDIR && !t->p[P_STRUM])                 /* ((2.5) STRUM OFF: its DIR does nothing) */
        return 1;
    return pg->scope == SC_ENGINE && t->eng_req % NENGINES == ENGI_DRUM && id == P_E6 &&
           drum_kit_plays(t->p[P_E0]) != DK_STD;
}

/* action pages: the footer's first row says what OCT+ and OCT- do ("OCT+ LOAD   OCT- BACK") */
static void foot_hint(char *a, char *b)
{
    uint32_t c = act_col();
    str_cpy(a, "OCT+ ", 8);
    str_cpy(a + 5, c ? act_name(c - 1u) : "--", 19);   /* ((2.0) CLEAR 3 UNUSED, COPY 06 TO 22 AT F: a 24-byte a) */
    str_cpy(b, ui.act || ui.ev_del ? "OCT- CANCEL" : "OCT- HOME", 16);   /* ((Skiff U2) where it goes: HOME, not "BACK") */
}

/* the sound's name on the track: a user preset or the engine's preset (b holds 16); (FM6 LAB) an FM6 track on its own
 * patch (edited, INIT's): the patch's name ("INIT VOICE"); ((2.0, #35) DRUM on a user kit: its slot's name, "MY KIT") */
static void sound_name(const track_t *t, char *b)
{
    const engine_t *e = ENGINES[t->eng_req % NENGINES];
    uint32_t u = t->eng_req % NENGINES == ENGI_DRUM ? drum_user(t->p) : 0u;
    b[0] = 0;
    if (user_of(t) < UP_SLOTS)
        up_name(user_of(t), b);
    else if (u && usr_nz[u - 1u])
        smp_user_name(u - 1u, b);
    else if (t->eng_req % NENGINES == ENGI_FM6 && t->p[P_E7] == FM6_OWN) {
        uint32_t n = 10;
        memcpy(b, fm6_patch[trk_index(t) % NTRK] + FP_NAME, 10);
        while (n && b[n - 1u] == ' ')
            n--;
        b[n] = 0;
    } else if (e->npresets)
        str_cpy(b, e->presets[t->preset % e->npresets].name, 16);
}

/* (Skiff) BLOCKS: where the footer's hints end, the page's title (and its icon) right of them on the one line */
static int32_t foot_hint_r(const char *ti)
{
    return 232 - text_w(&AF_S, ti) - (ui.home || page_icon(cur_page()) == ICON_NONE ? 0 : 16) - 12;
}
/* (#22) HOME shows its lanes, which name every track's sound (ui_home.c); MENU > LARGE's tall cards and the scope (HOME
 * tapped on HOME) have none, so there the footer names the sound instead of HOLD [HOME] SHIFT (both force a redraw) */
static int home_lanes(void) { return ui.home && !ui.home_scope && large_kind() != LK_TALL; }
/* (2.0, D 2A) what comes back, how (ret: 1 + RETURN) and OCT+ KEEP, side by side from the left (design/mockups/
 * v2_mutes.png): MOMENTARY's footer, FX's with its macros out, PERFORM's with a throw out (ui_layer.c draw_layer) */
static void ret_hints(uint32_t ret, int32_t y)
{
    khint_t kh[2] = {{KC_LETGO, RET_SAY[(ret - 1u) % 3u]}, {KC_OCTUP, "KEEP"}};
    cv_key_row(8, 8 + kh_w(KC_LETGO, kh[0].act) + 14 + kh_w(KC_OCTUP, "KEEP"), y - KC_TY, kh, 2, 3u, T_BG);
}
static void draw_foot(void)
{
    char pn[16], ti[20], ha[24], hb[16], ln[24];
    const track_t *t = TSEL;
    uint32_t sig, ac = act_cols();
    const page_t *pg = cur_page();
    const engine_t *e = ENGINES[t->eng_req % NENGINES];
    const char *ename = e->name;
    int32_t x, ly = foot_line_y();                     /* (BLOCKS: the one line) */
    int tiles = !ui.home && !grid_on() &&              /* ((Skiff 2.0) NOTES, FEEL, PATTERN: their hints; (issue #3) not */
                (pg->graph == GR_ROLL || pg->graph == GR_FEEL || pg->graph == GR_STEPS ||   /* under HOME's; (2.5) */
                 pg->graph == GR_DELAY);                                                    /* GLO > DELAY's MODE */
    int hints = ac || ((grid_on() || tiles) && !ui_hints_off);   /* (the line says them, not the
                                                       * sound; (Skiff U4) MENU > HINTS OFF: the sound) */
    uint32_t ret = mom_down() && mom_held(0) ? 1u + ret_mode() : 0u;   /* ((2.0, D 2A) MOMENTARY: how its values */
                                                       /* come back, OCT+ KEEP, for the whole line */
    if (fr.on) {                                       /* ((2.5) a FREE TAKE's picker: its keys, as a layer's footer */
        khint_t kh[3] = {{KC_OCTUP, "KEEP"}, {KC_OCTDN, "BACK"}, {KC_PLAY, song.playing ? "STOP" : "LISTEN"}};
        sig = 0xF7EE5u + (uint32_t)song.playing * 31u;
        if (!ui.force && sig == ui.foot_sig)
            return;
        ui.foot_sig = sig;
        cv_begin(240, foot_h(), T_BG);
        if (ux.neon)
            ne_rule(0, 1);
        if (ux.quark)
            qk_rule(0);
        cv_key_row(8, 232, ly - KC_TY, kh, 3, 7u, T_BG);
        cv_blit(0, foot_y());
        return;
    }
    sound_name(t, pn);
    if (ui.home)
        ti[0] = 0;                                     /* ((Skiff U4, L5) the header names the page: here only where it */
    else                                               /* is in its family, "2/2" (was "ENV DEST 2/2", "HOME") */
        page_pos(ti);                                  /* (a sheet too, #7) */
    {   /* step markers: the playhead only when it is in the shown bank, the cursor only in SEQ */
        uint32_t ph = song.playing && t->seq_idx / 16u == ui.bank ? t->seq_idx : 0xFFu;
        sig = str_hash(str_hash(str_hash(0x9E3779B9u + song.sel * 131u, ename) ^ 1u, pn) ^ 2u, ti) +
              ph * 97u + (song.seq_mode ? ui.cursor : 0xFFu) * 3001u + steps_hash(t) +
              (ui.home ? 0u : page_icon(pg)) * 7121u +
              ui.bank * 7u + (uint32_t)t->p[P_SLEN] * 13u + list_mode() * 9173u + (ui.edge_t != 0) * 5501u +
              ui_hints_off * 3301u;
    }
    if (ac) {                                          /* the hint, and whether OCT+ would act */
        foot_hint(ha, hb);
        sig += str_hash(str_hash(act_ready() ? 7u : 3u, ha), hb) + (uint32_t)ui.act2 * 7717u + (uint32_t)ui.ev_del * 1931u;
        if (pg->graph == GR_SONG)                      /* ((Skiff phase 5) SONG's: the whole of it, EDIT's; (2.0, #30) */
            sig += str_hash(5u, song_act_name()) + (uint32_t)bank_used(song.sel, sg.entry) * 6007u +   /* the entry's */
                   ent_at48(song.sel % NTRK, sg.entry % NENT) * 13u +   /* ((2.5, 2B) its bars) */
                   ent_len48(song.sel % NTRK, sg.entry % NENT) * ent_reps(song.sel % NTRK, sg.entry % NENT) * 7u +
                   (uint32_t)lists.snd[song.sel % NTRK][sg.entry % NENT][0] * 131u +                     /* sound */
                   (uint32_t)lists.snd[song.sel % NTRK][sg.entry % NENT][1] * 7u + up_gen * 0x3BD1u;
    }
    if (grid_on())
        sig += 0x51EDu + (uint32_t)black_held(GK_ACC) * 977u;
    if (tiles)                                         /* (Skiff U1) the REC hint comes and goes with the arming; */
        sig += ((song.rec >> song.sel) & 1u) * 4421u + (uint32_t)(pg->graph == GR_ROLL && sel_note(t)) * 7351u +   /* (2.5) */
               nsel.a1 * 131u;                                             /* the delete hint with a note there */
    if (ui.ml.on) {                                    /* ((1.3) MIDI LEARN's line) */
        ml_line(ln);
        sig += str_hash(0x4C45u, ln);
    }
    sig += ret * 0x2E7B5u;
    if (!ui.force && sig == ui.foot_sig)
        return;
    ui.foot_sig = sig;
    cv_begin(240, foot_h(), T_BG);
    if (ux.neon)                                       /* (Skiff N3) NEON: a neon rule over it */
        ne_rule(0, 1);
    if (ux.quark)                                      /* (Skiff Q2) QUARK: a dotted rule */
        qk_rule(0);
    if (ui.ml.on && !ac) {                             /* ((1.3) MIDI LEARN: what is picked and its CC, OCT+ DONE at the
                                                        * right, for the whole line (midi_learn.c ml_line) */
        int32_t w = kh_w(KC_OCTUP, "DONE");
        cv_free_text(8, ly, &AF_S, ln, T_ACCENT, T_BG, 232 - w - 10 - 8);
        cv_key_hint(232 - w, ly - KC_TY, KC_OCTUP, "DONE", 1, T_BG);
        cv_blit(0, foot_y());
        return;
    }
    if (ret) {                                         /* ((2.0, D 2A) MOMENTARY: LET GO: BACK OVER 1 BAR, OCT+: KEEP) */
        ret_hints(ret, ly);
        cv_blit(0, foot_y());
        return;
    }
    if (ac && pg->graph == GR_SONG) {                 /* (Skiff phase 5) SONG: what OCT+ does, then EDIT CLEAR (not with
                                                       * a pick), side by side (the mockup's), the title right */
        khint_t kh[1] = {{KC_OCTUP, song_act_name()}};   /* ((Skiff U2) CLEAR: KNOB 2's, no EDIT) */
        int32_t r = foot_hint_r(ti), w = kh_w(kh[0].key, kh[0].act);
        char sn[40], so[24];
        uint32_t ek = song.sel % NTRK, ee = sg.entry % NENT, el = ent_len48(ek, ee) * ent_reps(ek, ee), ea;
        cv_key_row(8, 8 + w < r ? 8 + w : r, ly - KC_TY, kh, 1u,
                   (act_ready() ? 1u : 0u) | (bank_used(song.sel, sg.entry) ? 2u : 0u), T_BG);
        str_cpy(so, "SOUND ", sizeof so);              /* ((2.0, #30, the user's pick 2A) no pick: the entry's sound */
        esnd_name(lists.snd[ek][ee], so + 6);           /* named after it) */
        sn[0] = 0;
        if (el) {                                       /* ((2.5, the user's 2B) its bars in the song, before it */
            ea = ent_at48(ek, ee);
            str_cpy(sn, "BARS ", sizeof sn);
            fmt_int(sn + 5, (int32_t)(ea / 192u) + 1);
            str_cat(sn, "-", sizeof sn);
            fmt_int(sn + str_len(sn), (int32_t)((ea + el + 191u) / 192u));
            if (so[6])
                str_cat(sn, "  ", sizeof sn);
        }
        if (so[6])
            str_cat(sn, so, sizeof sn);
        if (!song_pick() && sn[0] && 8 + w + 10 < r)
            cv_free_text(8 + w + 10, ly, &AF_S, sn, T_MID, T_BG, r - (8 + w + 10));
    } else if (ac) {                                  /* the OCT+ / OCT- hint ((Skiff U2) EDIT's NAME / DELETE gone) */
        khint_t kh[2] = {{KC_OCTUP, ha + 5}, {KC_OCTDN, hb + 5}};
        uint32_t j;
        int32_t kw = kh_w(kh[0].key, kh[0].act) + kh_w(kh[1].key, kh[1].act), x1;
        char *sp = 0;
        for (j = 0; ti[j]; j++)
            if (ti[j] == ' ')
                sp = &ti[j];
        if (8 + 6 + kw > foot_hint_r(ti) && sp)
            str_cpy(ti, sp + 1, sizeof ti);
        x1 = foot_hint_r(ti);
        if (pg->graph == GR_BANK && 8 + kw + 8 < x1)   /* ((Skiff phase 5) the pool view: side by side, the mockup's) */
            x1 = 8 + kw + 8;
        cv_key_row(8, x1, ly - KC_TY, kh, 2, act_ready() ? 3u : 2u, T_BG);
    } else if (grid_on() && !ui_hints_off) {          /* row 1: the page, and what the keys do */
        char b[16];
        uint32_t all, off = step_off(&all, 16);         /* ((2.0, #44) a chain's pages counted on: PAGE 5/8) */
        str_cpy(b, "PAGE ", sizeof b);
        fmt_kn(b + 5, (int32_t)(off + ui.bank) + 1, (int32_t)all);
        x = cv_text(8, ly, &AF_S, b, T_THEME) + 10;   /* (Skiff) the page, then the keys, on the line */
        if (black_held(GK_ACC))
            cv_text(x, ly, &AF_S, "ACCENT", T_ACCENT);
        else
            cv_key_hint(x, ly - KC_TY, KC_KEYS, "STEPS", 1, T_BG);
    } else if (tiles && !ui_hints_off) {               /* (Skiff 2.0) NOTES, FEEL: PRESETS the cursor (SHIFT + PRESETS, the
                                                        * selection: SHIFT's map); NOTES' keys (REC off: they pick, on:
                                                        * they write); PATTERN's PRESETS */
        if (pg->graph == GR_STEPS || pg->graph == GR_DELAY) {
            cv_key_hint(8, ly - KC_TY, KC_PRESETS, pg->graph == GR_DELAY ? "MODE" : "DIR", 1, T_BG);
        } else {
            x = cv_key_hint(8, ly - KC_TY, KC_PRESETS, "STEP", 1, T_BG) + 10;   /* (the SMK-37's K4: gfx.c kc_name) */
            if (pg->graph == GR_ROLL && sel_note(t))   /* ((2.5, the user's 4A) a note there: how it goes, for */
                cv_free_hint(x, ly, (song.rec >> song.sel) & 1u ? "[EDIT] DELETE" : "SHIFT + [EDIT] DELETE", T_MID,
                             T_BG, foot_hint_r(ti) - x);   /* KEYS'; armed: EDIT alone, the cursor's step) */
            else if (pg->graph == GR_ROLL)
                cv_key_hint(x, ly - KC_TY, KC_KEYS, (song.rec >> song.sel) & 1u ? "WRITE" : "PICK", 1, T_BG);
        }
    }
    {   /* the track's cushion, engine name, sound, page title at the right with its icon before it (MIXER, SONG,
         * CHANCE, AUTOMATION); icons: their ink on the names' capitals */
        uint32_t pi = ui.home ? ICON_NONE : page_icon(pg);
        int32_t r = 232, tx = r - text_w(&AF_S, ti) - (pi != ICON_NONE ? 16 : 0);
        int hl = home_lanes() && !ui_hints_off;
        if (hl)                                        /* Skiff BLOCKS on HOME: the lanes name the sounds; the hint */
#if BOARD_SMK37
            cv_free_hint(8, ly, "HOLD KNOB BANK: SHIFT", T_MID, T_BG, 160);   /* (SMK37_UX.md extra buttons A) */
#else
            cv_free_hint(8, ly, "HOLD [HOME] SHIFT", T_MID, T_BG, 160);
#endif
        else if (!hints) {
            x = 8;                                     /* (Skiff) the selected track's cushion (not the header's) */
            GFX_HOOK_ALIGN(0, ly + AF_S_CAP_Y, 0, ly + AF_S_CAP_Y + AF_S_CAP_H, AL_V, "footer icons on the names' line");
            x += cv_icon_in(x, ly + AF_S_CAP_Y, 0, AF_S_CAP_H, 16, trk_icon(song.sel, 1), T_ACCENT, T_BG) + 5;
            x = cv_text_fit(x, ly, &AF_S, ename, T_THEME, T_BG, 80);
            if (list_mode())                           /* ((Skiff U2) PRESETS lists the favourites; phase 9: a type) */
                x = cv_text(x + 6, ly, &AF_S, LIST_NAME[list_mode()], T_ACCENT);
            cv_free_text(x + 10, ly, &AF_S, pn, T_TEXT, T_BG, tx - 12 - (x + 10));
        }
        if (pi != ICON_NONE) {
            GFX_HOOK_ALIGN(0, ly + AF_S_CAP_Y, 0, ly + AF_S_CAP_Y + AF_S_CAP_H, AL_V, "footer icons on the names' line");
            cv_icon_in(tx, ly + AF_S_CAP_Y, 0, AF_S_CAP_H, 12, pi, T_MID, T_BG);
        }
        cv_text_r(r, ly, &AF_S, ti, ui.edge_t ? T_ACCENT : T_MID, T_BG);   /* ((U4, F7) an end) */
    }
    cv_blit(0, foot_y());
}
/* the EDIT layer's cards (ui_layer.c): ENG (the engine), No. (its sounds: KNOB 2's list), FAV, an empty card */
static void engine_columns(void)
{
    uint32_t total, cur = eng_list_pos(&total), e = TSEL->eng_req % NENGINES;
    char val[8], u[8];
    fmt_int(val, (int32_t)cur + 1);
    fmt_kn(u, -1, (int32_t)total);
    draw_column(0, "ENG", ENGINES[e]->name, "", VR_LIVE, (int32_t)eng_rank(e) * 1000 / (NENG_SHOWN > 1 ? NENG_SHOWN - 1 : 1),
                engine_icon(ENGINES[e]->name));
    draw_column(1, "No.", val, u, VR_LIVE, total > 1u ? (int32_t)(cur * 1000u / (total - 1u)) : 0, ICON_NONE);
    draw_column(2, "FAV", preset_favorite() ? "ON" : "OFF", "", VR_LIVE, -1, ICON_X_STAR);
    draw_column(3, "", "", "", VR_THEME, -1, ICON_NONE);
}
/* (2.5) a FREE TAKE's picker (ui_take.c), its four knobs as a page's cards: the guess's BPM (the gauge: which of the
 * guesses), the BARS, which note is the 1, the TEMPO (SET: the song's BPM the guess's; an external clock: KEEP only) */
static void fr_columns(void)
{
    char val[12];
    fmt_int(val, fr.bpm[fr.ci]);
    draw_column(0, "GUESS", val, "BPM", VR_LIVE, fr.nc > 1u ? (int32_t)fr.ci * 1000 / (int32_t)(fr.nc - 1u) : -1,
                ICON_RATE);
    fmt_int(val, FR_BARS[fr.bi]);
    draw_column(1, "BARS", val, "", VR_LIVE, (int32_t)fr.bi * 1000 / 3, ICON_LENGTH);
    str_cpy(val, "NOTE ", sizeof val);
    fmt_int(val + 5, fr.start + 1u);
    draw_column(2, "FROM", val, "", fr.nst > 1u ? VR_LIVE : VR_DIM,
                fr.nst > 1u ? (int32_t)fr.start * 1000 / (int32_t)(fr.nst - 1u) : -1, ICON_PHASE);
    draw_column(3, "TEMPO", fr.set ? "SET" : "KEEP", "", song.g[G_CLOCK] ? VR_DIM : VR_LIVE, fr.set ? 1000 : 0, ICON_TEMPO);
}
static __attribute__((noinline)) void draw_col_s(uint32_t c, const char *label, const char *val, uint32_t vr)
{
    draw_column(c, label, val, "", vr, -1, ICON_AUTO);
}
static __attribute__((noinline)) void draw_param_col(uint32_t c, const char *label, const param_desc_t *d, int32_t v,
                                                     const int16_t *vp, uint32_t vr)
{
    char val[12];
    const char *unit;
    uint32_t icon = vr & 16u ? mod_src_icon(MS_OFF) : param_icon(d, v);
    int32_t ratio = (vr & 8u) && d->fmt == F_ENUM && d->max < 2 ? -1 : RATIO(d, enum_rank(d, v));
    param_format(d, v, val, &unit);
    if (vp)
        card_mot_of(vp);
    card_span_of(d);
    draw_column(c, label ? label : d->label, val, unit, vr & 7u, ratio, icon);
}
static __attribute__((noinline)) void ev_columns(void)
{
    const track_t *t = TSEL;
    uint8_t idx[MOTION_MAX];
    uint32_t n = ev_rows(idx), r = ev_row(n), step, id;
    int16_t v;
    char val[12], nm[12];
    if (ui.ev_top) {                                   /* ((Skiff U3, R5) the top row, the page's own: PLAY, CLEAR) */
        draw_col_s(0, "ROW", "ALL", VR_LIVE);
        draw_column(1, "PLAY", motion_enabled(t) ? "ON" : "OFF", "", VR_LIVE, -1, motion_icon());
        draw_col_s(2, "", "", VR_THEME);
        draw_act_column(3, "CLEAR", motion_count(t) ? VR_THEME : VR_DIM, ICON_X_MOTION_DEL);
        return;
    }
    if (r < n) {
        const motion_event_t *e = &motion.event[idx[r]];
        fmt_kn(val, (int32_t)r + 1, (int32_t)n);
        step = e->place & 63u;
        id = MOTION_ID(e);
        v = e->value;
    } else {
        ev_fix();
        str_cpy(val, "ADD", sizeof val);
        step = ui.ev_step;
        id = ui.ev_id;
        v = id < P_COUNT ? motion_base_value(t, id) : 0;
    }
    draw_col_s(0, "ROW", val, VR_LIVE);
    fmt_int(val, (int32_t)step + 1);
    draw_col_s(1, "STEP", val, r < n || step < (uint32_t)t->p[P_SLEN] ? VR_LIVE : VR_DIM);
    if (id >= P_COUNT || !ev_id_ok(t, id)) {
        draw_col_s(2, "PARAM", "--", VR_DIM);
        draw_col_s(3, "VALUE", "--", VR_DIM);
        return;
    }
    ev_name(t, id, nm);
    {   /* ((Skiff U4) the words spelled out: ENV ATTACK's ENV on the label's line, ATTACK the value) */
        char pl[4] = {nm[0], nm[1], nm[2], 0};
        int pre = !memcmp(nm, "ENV ", 4) || !memcmp(nm, "LFO ", 4);
        draw_col_s(2, pre ? pl : "PARAM", pre ? nm + 4 : nm, VR_LIVE);
    }
    if (r < n && ui.ev_del) {                          /* ((Skiff U2) past the lowest value: DELETE, was EDIT) */
        draw_col_s(3, "DELETE", "[OCT+]", VR_ACCENT);
        return;
    }
    draw_param_col(3, r == n ? "VALUE" : motion.event[idx[r]].lock ? "LOCK" : "AUTO", track_desc(t, id), v, 0,
                   r < n ? VR_LIVE : VR_DIM);
}
static __attribute__((noinline)) void song_columns(void)
{
    char val[12];
    uint32_t k = song.sel % NTRK, e = sg.entry % NENT, p = song_pick();
    uint32_t v = p ? p : lists.ent[k][e][0], r = (uint32_t)lists.ent[k][e][1] + 1u;
    val[0] = (char)('A' + e);
    val[1] = 0;
    draw_column(0, "ENTRY", val, "", VR_LIVE, ((int32_t)e * 2 + 1) * 1000 / 32, ICON_AUTO);
    if (v >= SPICK_NEW || v == PAT_REST)               /* ((#28) REST: below 01, its gauge empty; (2.0) NEW, COPY+; (#30)
                                                        * SOUND, NO SOUND: no gauge) */
        str_cpy(val, v == PAT_REST ? "REST" : v == SPICK_NEW ? "NEW" : v == SPICK_COPY ? "COPY" :
                     v == SPICK_COPYP ? "COPY+" : v == SPICK_CLEAR ? "CLEAR" : v == SPICK_SOUND ? "SOUND" :
                     "NO SOUND", sizeof val);
    else if (v)
        pat_num(val, v - 1u);
    else
        str_cpy(val, "--", sizeof val);
    draw_column(1, "PATTERN", val, "", v ? VR_LIVE : VR_DIM, v >= SPICK_SOUND ? -1 : v >= SPICK_NEW ? 1000 :
                v == PAT_REST ? 0 : v ? (int32_t)(v * 1000u / NPAT) : -1, ICON_AUTO);
    fmt_int(val, (int32_t)r);                          /* ((1.2.1, #12) an empty entry's too: a rest's length) */
    if (r > 16u)                                       /* ((2.0, #44) on CHAIN into the next: below 1x, no gauge */
        draw_col_s(2, "REPS", "CHAIN", VR_LIVE);
    else
        draw_column(2, "REPS", val, "x", VR_LIVE, (int32_t)(r * 1000u / 16u), ICON_AUTO);
    draw_column(3, "SONG", lists.song == SONG_ONCE ? "ONCE" : lists.song ? "ON" : "OFF", "", VR_LIVE,
                lists.song ? 1000 : 0, ICON_AUTO);     /* ((2.0, #47) OFF ON ONCE) */
}
static __attribute__((noinline)) void mod_columns(void)
{
    static const uint8_t FDST[MOD_SLOT0] = {MD_PITCH, MD_CUT, MD_SHP, MD_AMP, MD_PITCH, MD_CUT, MD_SHP};
    const track_t *t = TSEL;
    uint32_t r = mod_ui_route, fx = r < MOD_SLOT0, id = fx ? MOD_FIXED[r] : P_M1SRC + 3u * (r - MOD_SLOT0) + 2u;
    int32_t s = fx ? (r < 4u ? MS_LFO : MS_ENV) : t->p[id - 2u], d = fx ? FDST[r] : t->p[id - 1u], a = t->p[id];
    char val[12];
    fmt_int(val, (int32_t)r + 1);
    draw_column(0, "ROUTE", val, "/11", VR_LIVE, (int32_t)r * 1000 / (MOD_ROUTES - 1u), mod_src_icon(MS_OFF));
    card_span_by(span_names, N_MSRC, 0, MS_N - 1);
    draw_column(1, "SOURCE", N_MSRC[clamp(s, 0, MS_N - 1)], "", s && !fx ? VR_LIVE : VR_DIM, -1, mod_src_icon(s));
    card_span_by(span_mod_dst, t, 0, MD_N - 1);
    draw_column(2, "DEST", mod_dst_name(t, d), "", d && !fx ? VR_LIVE : VR_DIM, -1, mod_dst_icon(t, d));
    draw_param_col(3, "AMOUNT", &TP[id], a, 0, (a && !(fx && mod_dead(t, r)) ? VR_LIVE : VR_DIM) | 16u);
}
static __attribute__((noinline)) void lock_columns(uint64_t held)
{
    uint32_t c, st = 0;
    while (!((held >> st) & 1u))
        st++;                                          /* (the first step held: its values) */
    for (c = 0; c < 4u; c++) {
        uint32_t id = lock_id(c);
        int16_t v;
        int on;
        if (id == 0xFFu) {
            draw_col_s(c, "", "", VR_THEME);
            continue;
        }
        on = motion_lock_get(TSEL, st, id, &v);
        if (!on)
            v = motion_base_value(TSEL, id);           /* not locked: the sound's own, DIM */
        draw_param_col(c, 0, track_desc(TSEL, id), v, 0, on ? VR_LIVE : VR_DIM);
    }
}
static __attribute__((noinline)) void notes_columns(void)
{
    const track_t *t = TSEL;
    uint32_t f = sel_first(t), i, k, cnt = 0, lo = 128u;
    char val[12], u[8], sl[8];
    const char *unit = "";
    int32_t len_v, vel = f < NSTEP ? (int32_t)step_vel(&t->step[f]) : 0;
    for (i = sel_lo(); f < NSTEP && i <= sel_hi(); i++)
        for (k = 0; sel_step(t, i) && k < t->step[i].n; k++)
            if (sel_voice(i, k) && !step_tied(&t->step[i], k)) {   /* ((2.0) a note going on: the one before's) */
                cnt++;
                if (i == f && t->step[i].note[k] < lo)
                    lo = t->step[i].note[k];
            }
    u[0] = 0;
    str_cpy(val, "--", sizeof val);
    if (lo < 128u)
        note_name(val, lo);
    if (cnt > 1u) {
        u[0] = '+';
        fmt_int(u + 1, (int32_t)cnt - 1);
    }
    draw_column(0, "PITCH", val, u, f < NSTEP ? VR_LIVE : VR_DIM, -1, ICON_AUTO);
    str_cpy(val, "--", sizeof val);
    sl[0] = 0;
    if (f < NSTEP) {                                   /* ((2.0, #44) a chain's counted on: 69 /128) */
        uint32_t all, off = step_off(&all, 1);
        fmt_int(val, (int32_t)(off + f) + 1);
        fmt_kn(sl, -1, (int32_t)all);
    }
    draw_column(1, "START", val, sl, f < NSTEP ? VR_LIVE : VR_DIM, -1, ICON_AUTO);
    len_v = f < NSTEP ? len_get(t, f) : 0;
    if (len_v >= LEN_STEPS - 1) {                      /* ((2.0) 100 % is 1 STEP: the default, the next 2 STEPS) */
        fmt_int(val, len_v - LEN_STEPS + 2);
        unit = len_v >= LEN_STEPS ? "STEPS" : "STEP";
    } else if (len_v) {
        param_format(track_desc(t, P_SGATE), (int16_t)len_v, val, &unit);
    } else {
        str_cpy(val, t->step[ui.cursor].time == ST_TIE ? "TIE" : "--", sizeof val);
    }
    draw_column(2, "LENGTH", val, unit, f < NSTEP ? VR_LIVE : VR_DIM, -1, ICON_AUTO);
    fmt_int(val, vel);
    draw_column(3, "VELOCITY", f < NSTEP ? val : "--", "", f < NSTEP ? VR_LIVE : VR_DIM,
                f < NSTEP ? vel * 1000 / 127 : -1, ICON_AUTO);
}
static void draw_columns(void)
{
    const page_t *pg;
    const sheet_t *sh;
    uint32_t c, g;
    uint64_t held;
    char val[12];
    (void)motion_mask(song.sel, card_mot_mask);       /* (PLAY OFF: no scan) */
    if (fr.on) {
        fr_columns();
        return;
    }
    if (ui.home) {
        for (c = 0; c < 4u; c++) {
            int16_t *vp;
            const param_desc_t *d = home_param(c, &vp);
            draw_param_col(c, 0, d, *vp, vp, VR_LIVE);
        }
        return;
    }
    pg = cur_page();
    g = pg->graph;
    if (g == GR_FEEL) {                                /* (Skiff 2.0) FEEL: CHANCE RATCHET NUDGE TYPE of the selection's
                                                        * first step (none: the cursor's; DIM there, or a value at rest) */
        static const char *const FL[4] = {"CHANCE", "RATCHET", "NUDGE", "TYPE"};
        static const uint16_t FI[4] = {ICON_PROB, ICON_X_REPEAT, ICON_TIME, ICON_AUTO};
        uint32_t f = sel_first(TSEL);
        const step_t *cs = &TSEL->step[f < NSTEP ? f : ui.cursor];
        for (c = 0; c < 4u; c++) {
            int32_t v = feel_get(cs, c);
            const char *u = feel_text(val, cs, c);
            if (c == 0u && !step_starts(cs)) {        /* (no note there: no chance to speak of) */
                str_cpy(val, "--", sizeof val);
                u = "";
            }
            draw_column(c, FL[c], val, u, f < NSTEP && (c == 0u || v != (c == 1u ? 1 : 0)) ? VR_LIVE : VR_DIM, -1, FI[c]);
        }
        return;
    }
    if (g == GR_EVENTS) {                              /* AUTOMATION (ui_events.c): ROW STEP PARAM VALUE */
        ev_columns();
        return;
    }
    if (g == GR_LMIX)                                  /* ((2.0, #36) LANE MIX: a key struck picks its lane, as the grid's */
        lane_follow(page_lane_p());                    /* keys and DRUM-X's sheet do (ui_dx.c) */
    if (g == GR_LANES || g == GR_LMIX)                 /* ((Skiff U3, R6) LANES: KNOB 1 the lane, by its name; (2.0) LANE MIX's) */
        draw_column(0, "LANE", drum_lane_name(TSEL, page_lane()), "", VR_LIVE, (int32_t)page_lane() * 1000 / 7, ICON_AUTO);
    if (pg->scope == SC_TRK) {                         /* LEVEL PAN REV MUTE of the selected track */
        const track_t *t = TSEL;
        uint32_t lvl = trk_level(song.sel);
        draw_param_col(0, "LEVEL", &TP[P_LEVEL], (int32_t)lvl, &t->p[P_LEVEL], lvl && !t->p[P_MUTE] ? VR_LIVE : VR_DIM);
        draw_param_col(1, "PAN", &TP[P_PAN], t->p[P_PAN], &t->p[P_PAN], VR_LIVE);
        draw_param_col(2, "REVERB", &TP[P_REV], t->p[P_REV], &t->p[P_REV], VR_LIVE);
        draw_col_s(3, "MUTE", t->p[P_MUTE] ? "ON" : "OFF", t->p[P_MUTE] ? VR_ACCENT : VR_LIVE);
        return;
    }
    if (g == GR_BROWSE) {
        uint32_t total, cur = preset_pos(&total);
        char u[8];
        if (cur < total) fmt_int(val, (int32_t)cur + 1);
        else str_cpy(val, "--", 8);
        fmt_kn(u, -1, (int32_t)total);
        draw_column(0, "No.", val, u, VR_LIVE, -1, ICON_NONE);
        draw_column(1, "ENG", ENGINES[TSEL->eng_req]->name, "", VR_LIVE, -1, engine_icon(ENGINES[TSEL->eng_req]->name));
        draw_column(2, "FAV", preset_favorite() ? "ON" : "OFF", "", VR_LIVE, -1, ICON_X_STAR);
        draw_column(3, "LIST", LIST_NAME[list_mode()], "", VR_LIVE, -1, ICON_X_FOLDER);
        return;
    }
    if ((sh = sheet_of(g)) != 0) {                     /* (Skiff phase 7, 8; FM6 LAB) a sheet's window (SHEETS) */
        sh->cards();
        return;
    }
    if (g == GR_SONG) {
        song_columns();
        return;
    }
    if (g == GR_BANK) {                                /* (Skiff phase 5) the pool view: PATTERN, its LEN, how many
                                                        * use it, ((2.0) ACTION; was CLEAR) (bank.c pool_refs) */
        uint32_t id = ui.bslot % NPAT, len = pool_len(id), n = len ? pool_refs(id) : 0u;
        pat_num(val, id);
        draw_column(0, "PATTERN", val, "", VR_LIVE, (int32_t)((id + 1u) * 1000u / NPAT), ICON_AUTO);
        if (len) {
            fmt_int(val, (int32_t)len);
            draw_col_s(1, "LENGTH", val, VR_MID);      /* ((Skiff U4, V3) read, not turned: no gauge, MID) */
            fmt_int(val, (int32_t)n);
            draw_column(2, "USED", val, "x", VR_MID, -1, ICON_AUTO);
        } else {
            draw_col_s(1, "LENGTH", "--", VR_DIM);
            draw_col_s(2, "USED", "--", VR_DIM);
        }
        draw_col_s(3, "ACTION", BA_NAME[ui.bact % BA_N], act_ready() ? VR_THEME : VR_DIM);   /* ((2.0, #46) KNOB 4) */
        return;
    }
    if (g == GR_USER) {                                /* SLOT, then three GO buttons */
        int used = up_used(ui.uslot);
        up_slot_label(val, ui.uslot);
        draw_column(0, "SLOT", val, "", VR_LIVE, (int32_t)ui.uslot * 1000 / (int32_t)(UP_SLOTS - 1u), ICON_AUTO);
        draw_act_column(1, "LOAD", used ? VR_THEME : VR_DIM, ICON_AUTO);
        draw_act_column(2, ui.act == 3u && ui.act2 ? "NAME" : "ERASE", used ? VR_THEME : VR_DIM, ICON_AUTO);   /* ((Skiff U2)
                                                       * one step further: NAME) */
        draw_act_column(3, "SAVE", VR_THEME, ICON_AUTO);
        return;
    }
#if FELUCCA_SLICE
    if (g == GR_SLICES) {                              /* SLICE POS, then SPLIT JOIN (ui_slice.c) */
        uint32_t n = slice_count(), j = slice_sel(), src, div, ok = slice_src(&src, &div) && src;
        char u[8];
        if (j < n) {
            fmt_int(val, (int32_t)j + 1);
            fmt_kn(u, -1, (int32_t)n);
        } else {
            str_cpy(val, n ? "END" : "--", sizeof val);
            u[0] = 0;
        }
        draw_column(0, "SLICE", val, u, VR_LIVE, -1, ICON_SLICE);
        slice_time(val, slice_mark(j));
        draw_column(1, "POS", val, "S", ok ? VR_LIVE : VR_DIM, -1, ICON_AUTO);
        draw_act_column(2, "SPLIT", ok ? VR_THEME : VR_DIM, ICON_AUTO);
        draw_act_column(3, "JOIN", ok ? VR_THEME : VR_DIM, ICON_AUTO);
        return;
    }
#endif
    if (g == GR_MOD) {
        mod_columns();
        return;
    }
    if (step_page(g) && (held = lock_held()) != 0) {   /* a step held: what KNOB 1..4 lock (ui_input.c lock_turn) */
        lock_columns(held);
        return;
    }
    if (pg->scope == SC_STEP && drum_track(TSEL)) {    /* the grid ((2.0) PRESETS the cursor): LANE, the cursor's
                                                        * HIT ACC, the selection's VELOCITY */
        const step_t *st = &TSEL->step[ui.cursor];
        uint32_t b = 1u << ui.lane, on = (step_lanes(st) & b) != 0u, ac = (step_accents(st) & b) != 0u;
        uint32_t f = sel_first(TSEL);
        int32_t vel = f < NSTEP ? (int32_t)step_vel(&TSEL->step[f]) : 0;
        draw_col_s(0, "LANE", drum_lane_name(TSEL, ui.lane), VR_LIVE);
        draw_col_s(1, "HIT", on ? "ON" : "--", on ? VR_LIVE : VR_DIM);
        draw_col_s(2, "ACC", ac ? "ON" : "--", ac ? VR_LIVE : VR_DIM);
        fmt_int(val, vel);
        draw_column(3, "VELOCITY", f < NSTEP ? val : "--", "", f < NSTEP ? VR_LIVE : VR_DIM,
                    f < NSTEP ? vel * 1000 / 127 : -1, ICON_AUTO);
        return;
    }
    if (pg->scope == SC_STEP) {
        notes_columns();
        return;
    }
    for (c = 0; c < 4u; c++) {
        int16_t *vp;
        const param_desc_t *d = page_desc(pg, c, &vp);
        if (g == GR_SLOTS && c == 1u) {                /* ((Skiff U2) PROJECT: NAME, was EDIT; (1.2.1, #6) DELETE, */
            draw_act_column(1, ui.act == 2u && ui.act2 ? "NAME" : "DELETE",   /* one step further NAME) */
                            project_used((uint32_t)song.g[G_SLOT] - 1u) ? VR_THEME : VR_DIM, ICON_AUTO);
            continue;
        }
        if (g == GR_SLOTS && c == 2u) {                /* ((2.5, the user's 3A) KNOB 3: LOAD, NEW ((1.2.1, #6) */
            uint32_t a = proj_k3();                    /* an empty slot's first), CLEAR SONG, CLEAR TRACKS: */
            if (a >= PK3_SONG)                         /* CLEAR over what goes */
                draw_col_s(2, "CLEAR", a == PK3_SONG ? "SONG" : "TRACKS", VR_ACCENT);
            else
                draw_act_column(2, a == PK3_LOAD ? "LOAD" : "NEW", VR_THEME, ICON_AUTO);
            continue;
        }
        if ((g == GR_LANES || g == GR_LMIX) && c == 0u)   /* (LANE: above) */
            continue;
        if (!d || !d->label || d->label[0] == '-') {
            draw_col_s(c, "", "", VR_THEME);
            continue;
        }
        if ((act_cols() >> c) & 1u) {
            draw_act_column(c, d->label, VR_THEME, ICON_AUTO);
            continue;
        }
        draw_param_col(c, (g == GR_LANES || g == GR_LMIX) && c == 1u ? "LEVEL" : 0, d, *vp, vp,
                       (card_dead(pg, c) ? VR_DIM : VR_LIVE) | 8u);
    }
}


/* The power-on splash (main.c fm1_main, web/emu felucca_web.c; 1.1.5): a RAISE square centred on the screen, square
 * corners (in every style; LINE too: RAISE from the palette's SURF), in it in AF_M, the ink SPL_PAD in from the left:
 * at the top the name and the version, the first line's capitals' top SPL_PAD down; at the bottom the maker and
 * "with community", the last line's capitals' bottom (its baseline) SPL_PAD up from the square's bottom. Both
 * margins are measured to the capitals (the descender of "community" hangs into the bottom one, as off a baseline).
 * The square (176 x 176) is more than the canvas (CV_MAX, 240 x 124): it is filled straight on the screen and its
 * two text bands drawn on it as canvases, the top one from the square's top edge, the bottom one to its bottom edge.
 * In the saved palette (settings_init before it) */
#define SPL_SQ 176                                  /* the square (even: centred exactly) */
#define SPL_X0 ((240u - SPL_SQ) / 2u)               /* its top-left on the screen (x and y) */
#define SPL_PAD 16                                  /* the text's inset: left (its ink), top and bottom (the capitals) */
#define SPL_PITCH 20                                /* line to line */
static const char *const SPLASH_LINES[] = {"Skiff", FELUCCA_VERSION, "on Felucca 1.1.5", "H\xFCgelton + community"};
/* a band of two lines, h tall, at y on the screen: the first line's top at ly; the two lines' capitals declared
 * against al0..al1 (mode: AL_V the band centred there, AL_B the last baseline on al1) */
static void splash_band(uint32_t y, uint32_t h, int32_t ly, const char *const *l, uint32_t mode, int32_t al0,
                        int32_t al1, const char *tag)
{
    cv_begin(SPL_SQ, h, T_RAISE);
    GFX_HOOK_ALIGN(0, al0, 0, al1, mode | AL_N(2), tag);
    cv_text_on(SPL_PAD, ly, &AF_M, l[0], T_TEXT, T_RAISE);
    cv_text_on(SPL_PAD, ly + SPL_PITCH, &AF_M, l[1], T_TEXT, T_RAISE);
    cv_blit(SPL_X0, y);
}
static void draw_splash(void)
{
    int32_t h = SPL_PAD - AF_M_CAP_Y + SPL_PITCH + AF_M.h;     /* a band: its two lines, the descenders in */
    int32_t lb = h - SPL_PAD - AF_M_CAP_H - AF_M_CAP_Y;         /* the bottom band's last line: its top */
    lcd_fill(0, 0, 240, 240, T_BG);
    lcd_fill(SPL_X0, SPL_X0, SPL_SQ, SPL_SQ, T_RAISE);
    splash_band(SPL_X0, (uint32_t)h, SPL_PAD - AF_M_CAP_Y, SPLASH_LINES, AL_V, SPL_PAD,
                SPL_PAD + SPL_PITCH + AF_M_CAP_H, "splash name + version SPL_PAD from the top");
    splash_band(SPL_X0 + SPL_SQ - (uint32_t)h, (uint32_t)h, lb - SPL_PITCH, SPLASH_LINES + 2, AL_B, 0, h - SPL_PAD,
                "splash maker's baseline SPL_PAD from the bottom");
    if (ux.crypt) {   /* (Skiff) CRYPT: a skull between two torches, between the bands (design/mock_crypt.py splash) */
        cv_begin(SPL_SQ, 40, T_RAISE);
        cr_torch(36, 8, 0, 2);
        cr_spritez(SPL_SQ / 2 - 13, 6, SPR_SKULL, T_TEXT, T_RAISE, 3);
        cr_torch(SPL_SQ - 46, 8, 1, 2);
        cv_blit(SPL_X0, 98);
    } else if (ux.quark) {   /* (Skiff Q2) QUARK: an atom in a collision's tracks (design/mock_quark.py splash), on the
         * card as the other scenes are, whole ((1.0) no band of BG: it read as a squished box of another colour; 72 rows
         * between the bands, not 40: the turned orbits were cut) */
        uint32_t k;
        cv_begin(SPL_SQ, 72, T_RAISE);
        cv_cy0 = 0;
        qk_burst(SPL_SQ / 2, 36, 6, 7u, 36, T_RAISE);
        cv_rect(0, 0, SPL_PAD, 72, T_RAISE);              /* (the tracks kept off the margins) */
        cv_rect(SPL_SQ - SPL_PAD, 0, SPL_PAD, 72, T_RAISE);
        for (k = 0; k < 3u; k++) {                        /* the orbits a sixth of a turn apart, the far ones dimmer; */
            uint32_t rot = k * 0x2AAAAAAAu, ph = 0x18000000u + k * 0x56000000u;   /* an electron on each */
            int32_t ex = 30 * QK_COS(ph) / 32767, ey = 9 * QK_SIN(ph) / 32767;
            qk_ellipse(SPL_SQ / 2, 36, 30, 9, rot, ux_mix(T_THEME, T_RAISE, 25 * k), 40);
            qk_disc(SPL_SQ / 2 + (ex * QK_COS(rot) - ey * QK_SIN(rot)) / 32767,
                    36 + (ex * QK_SIN(rot) + ey * QK_COS(rot)) / 32767, 1, T_ACCENT);
        }
        qk_disc(SPL_SQ / 2, 33, 2, T_TRK(0));             /* the nucleus: its quarks */
        qk_disc(SPL_SQ / 2 + 3, 38, 2, T_TRK(1));
        qk_disc(SPL_SQ / 2 - 3, 38, 2, T_TRK(2));
        cv_blit(SPL_X0, 84);
    } else if (ux.neon) {   /* (Skiff N3) NEON: the striped sun on the horizon, palms, the grid floor, the car on it
         * (design/mock_neon.py splash) */
        cv_begin(SPL_SQ, 40, T_RAISE);
        ne_sun(SPL_SQ / 2, 24, 20, 0);
        cv_rect(SPL_PAD, 24, SPL_SQ - 2 * SPL_PAD, 16, T_BG);   /* (SPL_PAD in, as the text: the square whole) */
        ne_grid(SPL_PAD, SPL_SQ - SPL_PAD, 24, 40, T_THEME, T_BG);
        cv_rect(SPL_PAD, 24, SPL_SQ - 2 * SPL_PAD, 1, T_THEME);
        ne_palm(SPL_PAD + 4, 6, T_BG);
        ne_palm(SPL_SQ - SPL_PAD - 22, 9, T_BG);
        ne_car(SPL_SQ / 2 + 14, 30, SPR_CAR, 1, T_THEME, 30, T_BG);
        cv_blit(SPL_X0, 98);
    } else {   /* Skiff: the tracks' colours, a block each, between the bands (centred: 18 px in from each side; (phase 6)
         * six: 20 px, 24 apart, design/mock_p6.py splash) */
        uint32_t k;
        for (k = 0; k < NTRK; k++)
            lcd_fill(SPL_X0 + 18u + k * 24u, 108, 20, 20, T_TRK(k));
    }
    lcd_sync();
}

/* UPDATE MODE countdown (main.c: OCT- + OCT+ held): over everything, the menu and the dialogs too */
static void draw_uboot(void)
{
    static uint8_t shown;
    char d[4] = {(char)('0' + ui.uboot % 10u), 0, 0, 0};
    if (!ui.force && shown == ui.uboot)
        return;
    shown = ui.uboot;
    lcd_fill(0, H_HEAD, 240, 240 - H_HEAD, T_BG);
    ui.head_sig = ~0u;
    draw_text_box(0, 76, 240, &AF_M, "UPDATE MODE IN", T_TEXT, 1);
    draw_text_box(0, 102, 240, &AF_L, d, T_THEME, 1);
    {   /* the two keycaps held, and what letting go does */
        int32_t w = kc_w(KC_OCTDN) + 3 + kh_ink(KC_OCTUP, "LET GO TO CANCEL"), x = HALF_UP(240 - w);
        cv_begin(240, KC_H + 2, T_BG);
        GFX_HOOK_ALIGN(0, 0, 240, 0, AL_H | AL_N(3), "update-mode keys centred");
        x = cv_keycap(x, 1, KC_OCTDN, T_KEY, T_INK, T_BG) + 3;
        cv_key_hint(x, 1, KC_OCTUP, "LET GO TO CANCEL", 1, T_BG);
        cv_blit(0, 149);
        lcd_sync();
    }
    ui.force = 0;
}

/* the count-in (seq.c, MENU > COUNT-IN; 1.1, Discussion #131): over the page until the sequencer starts. Its bar's four
 * beats counted down, 4 3 2 1, in four cells (the beat now filled THEME, those gone dim), with 2 BARS which bar it is;
 * PLAY stops it. Drawn again on each beat (seq.c's state; the header stays live) */
#define CI_Y 88                                       /* the cells: 4 x 48 px, 8 px apart, 72 tall */
#define CI_H 72
static void draw_countin(void)
{
    static uint32_t shown;
    uint32_t total = cin_total, e = total - cin_left, j, sig = total * 64u + e + 1u;
    char sub[16];
    if (!ui.force && shown == sig)
        return;
    shown = sig;
    lcd_fill(0, H_HEAD, 240, 240 - H_HEAD, T_BG);
    ui.head_sig = ~0u;
    draw_text_box(0, 44, 240, &AF_M, "COUNT-IN", T_TEXT, 1);
    if (total > 4u) {
        str_cpy(sub, "BAR 1 OF 2", sizeof sub);
        sub[4] = (char)('1' + e / 4u % 9u);
        sub[9] = (char)('0' + total / 4u % 10u);
    } else
        str_cpy(sub, "1 BAR", sizeof sub);
    draw_text_box(0, 66, 240, &AF_S, sub, T_MID, 1);
    cv_begin(216, CI_H, T_BG);
    for (j = 0; j < 4u; j++) {
        int32_t x = (int32_t)j * 56;
        char d[2] = {(char)('4' - j), 0};
        int now = j == e % 4u, gone = j < e % 4u;
        uint16_t fill = now ? T_THEME : T_SURF;
        cv_rrect(x, 0, 48, CI_H, 8, fill, T_BG);
        GFX_HOOK_ALIGN(x, 0, x + 48, CI_H, AL_HV, "count-in beat centred in its cell");
        cv_text_in(x, CAP_IN(L, CI_H), 48, &AF_L, d, now ? T_INK : gone ? T_DIM : T_TEXT, fill);
    }
    cv_blit(12, CI_Y);
    draw_text_box(0, CI_Y + CI_H + 14, 240, &AF_S, "recording starts after 1", T_MID, 1);   /* (the mockup's case) */
    {   /* PLAY stops it */
        int32_t x = HALF_UP(240 - kh_ink(KC_PLAY, "STOP"));
        cv_begin(240, KC_H + 2, T_BG);
        GFX_HOOK_ALIGN(0, 0, 240, 0, AL_H | AL_N(2), "count-in key centred");
        cv_key_hint(x, 1, KC_PLAY, "STOP", 1, T_BG);
        cv_blit(0, 206);
        lcd_sync();
    }
    ui.force = 0;
}

/* the OCT- / OCT+ dialog: what it does (ui.confirm, ui.confirm_trk) on two lines, on a surface */
#define DLG_X 16
#define DLG_Y 62
#define DLG_W 208
#define DLG_H 116
static void confirm_text(char *a, char *b)
{
    enum { CK_PLAIN, CK_TRK, CK_PROJ, CK_USER, CK_PAT, CK_ENT, CK_SCENE, CK_INIT, CK_UNUSED, CK_EMPTY };
    static const struct { const char *a, *b; uint8_t kind, pos; } CF[CF_COUNT] = {
        [CF_CLEAR_SEQ]    = {"CLEAR T1 SEQUENCE?", 0, CK_TRK, 7},
        [CF_OVR_PROJ]     = {"OVERWRITE PROJECT A?", 0, CK_PROJ, 18},
        [CF_OVR_USER]     = {"OVERWRITE ", 0, CK_USER, 0},
        [CF_INIT_SOUND]   = {"INITIALIZE SOUND?", "and the DRUM-X kit", CK_INIT, 0},
        [CF_CLEAR_MOTION] = {"CLEAR T1 AUTOMATION?", 0, CK_TRK, 7},
        [CF_ERASE_USER]   = {"ERASE ", 0, CK_USER, 0},
        [CF_ERASE_BANK]   = {"CLEAR PATTERN ", "no entry uses it", CK_PAT, 0},
        [CF_CLEAR_ENTRY]  = {"CLEAR ENTRY A?", 0, CK_ENT, 12},
        [CF_LOAD_PROJ]    = {"LOAD PROJECT A?", 0, CK_PROJ, 13},
        [CF_STORE_SCENE]  = {"OVERWRITE SCENE ", 0, CK_SCENE, 0},
        [CF_RESET_SET]    = {"RESET SETTINGS?", "the MENU's; the music stays", CK_PLAIN, 0},
        [CF_ERASE_PROJ]   = {"DELETE PROJECT A?", 0, CK_PROJ, 15},
        [CF_NEW_PROJ]     = {"NEW PROJECT?", "the music now goes", CK_PLAIN, 0},
        [CF_EMPTY_BANK]   = {"EMPTY PATTERN ", "no entry uses it", CK_EMPTY, 0},
        [CF_CLEAR_UNUSED] = {"CLEAR ", "patterns no entry uses", CK_UNUSED, 0},
        [CF_CLEAR_SONG]   = {"CLEAR THE SONG?", "its lists; the patterns stay", CK_PLAIN, 0},
        [CF_CLEAR_TRKS]   = {"CLEAR ALL TRACKS?", "the patterns stay in PATTERNS", CK_PLAIN, 0},
    };
    uint32_t k = ui.confirm_trk, id = ui.confirm < CF_COUNT && CF[ui.confirm].a ? ui.confirm : (uint32_t)CF_CLEAR_SEQ;
    str_cpy(a, CF[id].a, 24);
    b[0] = 0;
    if (CF[id].b && (CF[id].kind != CK_INIT || TSEL->eng_req % NENGINES == ENGI_DRUMX))
        str_cpy(b, CF[id].b, 40);
    switch (CF[id].kind) {
    case CK_TRK:   a[CF[id].pos] = (char)('1' + k % NTRK); break;
    case CK_ENT:   a[CF[id].pos] = (char)('A' + k % NENT); break;
    case CK_PROJ:
        a[CF[id].pos] = (char)('A' + (k & 3u));
        if (!project_name(k & 3u, b))
            b[0] = 0;
        break;
    case CK_USER:
        up_slot_label(a + str_len(a), k);
        str_cat(a, "?", 24);
        up_name(k, b);
        break;
    case CK_PAT:
    case CK_EMPTY:
        pat_num(a + 14, k);
        str_cpy(a + 16, "?", 8);
        if (CF[id].kind == CK_EMPTY) {
            uint32_t n = pool_refs(k);
            if (n) {
                fmt_int(b, (int32_t)n);
                str_cat(b, n == 1u ? " entry goes quiet" : " entries go quiet", 40);
            }
        }
        break;
    case CK_SCENE:
        fmt_int(a + 16, (int32_t)k + 1);
        str_cat(a, "?", 24);
        break;
    case CK_UNUSED:
        fmt_int(a + 6, (int32_t)k);
        str_cat(a, " UNUSED?", 24);
        break;
    default: break;
    }
}
static void draw_confirm(void) { draw_confirm_blocks(); }   /* (U2: BLOCKS' dialog, ui_blocks.c) */


static void ui_msg_tick(void)
{
    if (ui.msg_t && !--ui.msg_t && ui.msg2[0]) {     /* the second message (ui_notices) */
        str_cpy(ui.msg, ui.msg2, sizeof ui.msg);
        ui.msg2[0] = 0;
        ui.msg_t = MSG_T;
    }
    if (ui.bpm_t)
        ui.bpm_t--;
}
static void ui_draw_page(uint32_t counting);
static void ui_draw(void)
{
    static uint8_t counting;
    ui.frame++;
    if (ui.take_t)                                      /* (Skiff: the TAKE box, ui_take.c) */
        ui.take_t--;
    if (ui.undo_w)                                      /* (Skiff: the undo window, ui.c undo_step) */
        ui.undo_w--;
    if (ui.edge_t)                                      /* ((Skiff U4, F7) SELECT's end cue) */
        ui.edge_t--;
    if (counting != (uint8_t)seq_counting()) {          /* a count-in began or ended: the page drawn again after it */
        counting = (uint8_t)seq_counting();
        ui.force = 1;
    }
    if (!scr_frame())                                   /* MENU > SCREEN OFF: dark (or waking), nothing drawn */
        return;
    ui_draw_page(counting);
    scr_shown();
}
static void ui_draw_page(uint32_t counting)
{
    if (ui.uboot) {
        draw_uboot();
        draw_head();
        return;
    }
    if (ui.menu) {
        draw_menu();
        ui.force = 0;
        return;
    }
    if (counting && !ui.confirm && !name_on()) {        /* the count-in: over the page (and a layer) */
        draw_countin();
        draw_head();
        return;
    }
    if (ui.confirm) {                                   /* the OCT- / OCT+ dialog */
        if (ui.force) {
            draw_confirm();
            ui.force = 0;
        }
        draw_head();                                    /* recording remains visible over confirmations */
        return;
    }
    if (name_on()) {                                    /* NAME: a user preset's or a project's (ui_name.c) */
        name_draw();
        return;
    }
    if (ui.layer || ui.shift) {                         /* a layer's map over the page (ui_layer.c); (Skiff U5, A1) SHIFT's,
                                                         * under the page's cards */
        if (ui.force)
            draw_frame();
        draw_head();
        if (ui.layer)
            draw_layer();
        else {
            draw_columns();
            draw_shift();
        }
        ui_msg_tick();
        if (ui.hot_t)
            ui.hot_t--;
        ui.force = 0;
        return;
    }
    if (!ui.home && !page_visible(ui.page)) {          /* a page the track no longer has (another track, another
                                                         * engine): (Skiff U3, N3) its family's first, or HOME, and why */
        uint32_t f = page_vis_first(PAGES[ui.page].fam);
        page_none(PAGES[ui.page].title);
        if (f < NPAGES) {
            ui.page = (uint8_t)f;
            page_entered();
        } else {
            go_home();
        }
    }
    cursor_fix();
    if (ui.force)
        draw_frame();
    felucca_dbg.stage = 3;
    draw_head();
    felucca_dbg.stage = 4;
    draw_columns();
    felucca_dbg.stage = 5;
    draw_graph();
    ui_msg_tick();
    if (ui.hot_t)
        ui.hot_t--;
    felucca_dbg.stage = 6;
    draw_foot();
    ui.force = 0;
}
