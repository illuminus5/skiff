/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments */
/* Renders of the firmware UI (firmware/src/ui*.c on tests/ui_test.c's stubs), the layout lint, the GREY and MONO
 * checks and the host draw cost.
 *   ui_render OUTDIR [SLOTDIR]   (run by tests/run_tests.sh; tests/ui_render.py makes the PNGs;
 *                                 SLOTDIR: filmstrips of the rolling digits, GREY MONO and GREEN)
 * Layout lint, over every screen below in every palette, every page of every engine and every value of every
 * column: the ink box of every text and icon drawn (gfx.c GFX_HOOK_TEXT) as it lands on the screen. A finding:
 * a box off the screen, cut by its canvas, partly covered by a later strip or fill, overlapping another box, or
 * ellipsised when it is not free text (labels and values must fit; names and messages may be ellipsised), or
 * spilling out of its cell: touching a rounded rectangle of its canvas (gfx.c cv_rrect: a cell, card, row, button,
 * GFX_HOOK_CELL) without lying inside it, though still on the screen (the FX map's REVERSE), or drawn in the
 * colour it is drawn on (gfx.c GFX_HOOK_INK: a text, icon or keycap label that cannot be seen; MONO's tokens share
 * values, DIM and RAISE its one grey).
 * GREY: every pixel of every screen is RGB565 gray (R = B, G = 2 R). MONO (black and white, blended per channel):
 * every pixel is neutral (R = B, G within 2 of 2 R).
 * (Skiff U2: BLOCKS is the only look; FLAT and LINE, and LINE's dividers, are retired.)
 * Rolling digits: every frame of a header BPM roll and a card roll, up and down, in every palette (lint, GREY, MONO).
 * FM6 charts (ui_graph.c graph_fm6, its parts through FM6_CHART_HOOK), every algorithm and every chart drawn: no two
 * operator boxes overlapping or touching, no route, loop, bus or label inside a box or touching one it does not
 * connect, no two nets (one gap's routes that share an operator, the output, the loop, the label) sharing or
 * touching a pixel, everything inside the panel.
 * Output: OUTDIR/ppm/<PALETTE>_<screen>.ppm for GREY MONO GREEN PAPER NIGHT, OUTDIR/report.txt (findings, ellipsised
 * free text, the draw cost), OUTDIR/text_audit.tsv (GREY, per screen: texts, icons and keycaps with their ink-box px,
 * the ellipsised ones, the texts closer than 2 px to their cell's edge, the words).
 * Alignment (gfx.c GFX_HOOK_ALIGN): every place where a text, icon or keycap is meant to sit centred (in a cell, a
 * chip, a button, a row, a column, a knob, a strip) or on a line shared with its neighbours (an icon on its label's
 * line, a word on its keycap's, a unit on its value's baseline) declares its box; the ink drawn there (a text: its
 * glyphs' boxes across, its capitals' band up and down; an icon: its cell's nibbles; a keycap: its pill; also the
 * keycaps' labels in their pills, from the data, and rows of keys or bars against their panel) is measured against
 * it, on every screen above in FLAT and LINE and every palette, the page / value sweep, and align_sweeps (every value
 * each place can show). 0.5 px is the odd pixel left over (it goes left / up); 1 px or more is a finding.
 * OUTDIR/align.txt: per place, how often measured, the worst offsets and where.
 * (Skiff 2.0) With UI_GOLDEN=FILE, every picture written (and each roll film) is hashed and compared with FILE
 * (ug_check); UI_GOLDEN_UPDATE=1 rewrites it.
 * Exit 1 on a finding, a GREY pixel off gray, a MONO one off neutral, an alignment 1 px or more off, or a picture
 * not as the UI golden has it. */
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <time.h>
#include <math.h>

typedef struct { int16_t x0, y0, x1, y1; uint8_t flags; char s[28]; } rbox_t;
static rbox_t pend[256], scr[1200];
static int16_t cells[64][4];                    /* GFX_HOOK_CELL: the cells and cards of the canvas being drawn */
static uint32_t ncells, nspill;
static FILE *aud;                               /* OUTDIR/text_audit.tsv: GREY, the text of each screen */
static char tight[400];                         /* .. the texts of this screen closer than 2 px to their cell's edge */
static uint32_t ntight;
static uint32_t npend, nscr, nfind, nfree;
static uint64_t px_visited, n_text, blit_px;
static FILE *rep;
static const char *cur_name = "";
static char free_seen[64][40];
static uint32_t nfree_seen;
/* the alignment check (gfx.c GFX_HOOK_ALIGN): a place declares the box its next item(s) are meant to be centred in,
 * across and / or up and down; the items' ink as drawn (a text: its glyphs' boxes across, its capitals' band up and
 * down, a text of no letter or figure: across only; an icon: the ink of its cell; a keycap: its pill; a cushion: the
 * cushion) against the box: the offset of the ink's centre from the box's, in half pixels. 0.5 is the odd pixel
 * left over (it goes left / up: a +0.5 is counted apart); 1 px or more is a finding. Per place (its tag): how
 * often it was measured, the worst offsets and where, in OUTDIR/align.txt */
typedef struct { int32_t x0, y0, x1, y1, ix0, iy0, ix1, iy1; uint32_t mode, left, nv; const char *tag; char s[24]; } al_t;
typedef struct { const char *tag; uint32_t n, nfail, half_lo, half_hi; int32_t wh2, wv2; char ex_h[112], ex_v[112]; } alstat_t;
static al_t al_stk[8];
static uint32_t al_n, al_fail, al_lost, al_count, al_off;
static int32_t al_cy0, al_cy1;                  /* GFX_HOOK_PEN: the capitals' band of the text being hooked */
static alstat_t al_st[160];
static uint32_t al_nst;
static FILE *al_rep;
static alstat_t *al_stat(const char *tag)
{
    uint32_t i;
    for (i = 0; i < al_nst && strcmp(al_st[i].tag, tag); i++) ;
    if (i == al_nst && al_nst < 160u) { memset(&al_st[i], 0, sizeof al_st[i]); al_st[i].tag = tag; al_nst++; }
    return &al_st[i < 160u ? i : 159u];
}
/* one measurement: offsets in half pixels (h2, v2; 99: not measured) */
static void al_record(const char *tag, int32_t h2, int32_t v2, const char *s, int32_t bx0, int32_t by0, int32_t bx1,
                      int32_t by1, int32_t ix0, int32_t iy0, int32_t ix1, int32_t iy1)
{
    alstat_t *a = al_stat(tag);
    int32_t ah = h2 == 99 ? 0 : h2 < 0 ? -h2 : h2, av = v2 == 99 ? 0 : v2 < 0 ? -v2 : v2;
    a->n++;
    al_count++;
    if (h2 == 1 || v2 == 1) a->half_hi++;
    if (h2 == -1 || v2 == -1) a->half_lo++;
    if (ah > a->wh2 || (!a->ex_h[0] && h2 != 99)) {
        if (ah > a->wh2) a->wh2 = ah;
        snprintf(a->ex_h, sizeof a->ex_h, "%+.1f '%s' %s ink x %d..%d box %d..%d", h2 / 2.0, s, cur_name, ix0, ix1, bx0, bx1);
    }
    if (av > a->wv2 || (!a->ex_v[0] && v2 != 99)) {
        if (av > a->wv2) a->wv2 = av;
        snprintf(a->ex_v, sizeof a->ex_v, "%+.1f '%s' %s ink y %d..%d box %d..%d", v2 / 2.0, s, cur_name, iy0, iy1, by0, by1);
    }
    if (ah >= 2 || av >= 2) {
        a->nfail++;
        al_fail++;
        if (al_rep && a->nfail <= 3u)
            fprintf(al_rep, "OFF  %-28s %-26s '%s' across %+.1f, up/down %+.1f  (ink %d,%d-%d,%d box %d,%d-%d,%d)\n", tag, cur_name,
                    s, h2 == 99 ? 0.0 : h2 / 2.0, v2 == 99 ? 0.0 : v2 / 2.0, ix0, iy0, ix1, iy1, bx0, by0, bx1, by1);
    }
}
static void hk_align(int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint32_t mode, const char *tag)
{
    al_t *a;
    if (al_off) return;                         /* (the draw cost: timed without the check)  */
    if (al_n >= 8u) { al_lost++; return; }
    a = &al_stk[al_n++];
    memset(a, 0, sizeof *a);
    a->x0 = x0; a->y0 = y0; a->x1 = x1; a->y1 = y1; a->mode = mode; a->tag = tag;
    a->left = mode >> 8 ? mode >> 8 : 1u;
    a->ix0 = a->iy0 = 1 << 20; a->ix1 = a->iy1 = -(1 << 20);
}
/* an item drawn (cell: a cv_rrect, else ink): its extent across (x0..x1), up and down (y0..y1; vy 0: none), to the
 * place declared last (AL_PASS, its item done: to the one before it too) */
static void al_item_k(int32_t x0, int32_t y0, int32_t x1, int32_t y1, int vy, const char *s, int cell)
{
    al_t *a;
    int32_t h2 = 99, v2 = 99;
    uint32_t pass;
    if (!al_n) return;
    a = &al_stk[al_n - 1u];
    if (!(a->mode & 32u) != !cell) return;          /* (AL_CELLS: its cells only; else ink only) */
    if (x0 < a->ix0) a->ix0 = x0;
    if (x1 > a->ix1) a->ix1 = x1;
    if (vy) {
        if (y0 < a->iy0) a->iy0 = y0;
        if (y1 > a->iy1) a->iy1 = y1;
        a->nv++;
    }
    if (!a->s[0] || strlen(a->s) + strlen(s) + 2u < sizeof a->s)
        snprintf(a->s + strlen(a->s), sizeof a->s - strlen(a->s), "%s%s", a->s[0] ? "+" : "", s);
    if (--a->left) return;
    al_n--;
    pass = a->mode & 16u;
    if (a->mode & 1u) h2 = (a->ix0 + a->ix1) - (a->x0 + a->x1);       /* AL_H: the centres */
    if (a->mode & 8u) h2 = 2 * (a->ix1 - a->x1);                      /* AL_R: the right edges */
    if (a->nv && (a->mode & 2u)) v2 = (a->iy0 + a->iy1) - (a->y0 + a->y1);
    if (a->nv && (a->mode & 4u)) v2 = 2 * (a->iy1 - a->y1);           /* AL_B: the baselines (capitals' bottoms) */
    al_record(a->tag, h2, v2, a->s, a->x0, a->y0, a->x1, a->y1, a->ix0, a->iy0, a->ix1, a->iy1);
    if (pass) al_item_k(x0, y0, x1, y1, vy, s, cell);
}
static void al_item(int32_t x0, int32_t y0, int32_t x1, int32_t y1, int vy, const char *s) { al_item_k(x0, y0, x1, y1, vy, s, 0); }
static int al_alnum(const char *s)
{
    for (; *s; s++)
        if ((*s >= 'A' && *s <= 'Z') || (*s >= 'a' && *s <= 'z') || (*s >= '0' && *s <= '9')) return 1;
    return 0;
}
static void al_text(int32_t x0, int32_t y0, int32_t x1, int32_t y1, const char *s, uint32_t flags)
{
    if (!al_n || ((flags & 4u) && !strcmp(s, "icon"))) return;      /* (an icon: GFX_HOOK_ICON) */
    if (flags & 4u) al_item(x0, y0, x1, y1, 1, s);                    /* a keycap: its pill */
    else al_item(x0, al_cy0, x1, al_cy1, al_alnum(s), s);
}
static void al_flush(void)                      /* a canvas blitted or begun: declared places left without their items */
{
    uint32_t i;
    for (i = 0; i < al_n; i++)
        if (al_rep && al_lost + i < 12u) fprintf(al_rep, "LOST %-28s %s (declared, nothing drawn after it)\n", al_stk[i].tag, cur_name);
    al_lost += al_n;
    al_n = 0;
}
static int32_t icon_cell(uint32_t *size, uint32_t id);
static void hk_icon(int32_t x, int32_t y, uint32_t size, uint32_t id);   /* (after the icons: their cells' nibbles) */
#define GFX_HOOK_ALIGN(x0, y0, x1, y1, mode, tag) hk_align(x0, (y0) + cv_oy, x1, (y1) + cv_oy, mode, tag)
#define GFX_HOOK_PEN(y, f) (al_n ? (al_cy0 = (y) + cv_oy + (f)->g[glyph((f), 'H')].by, al_cy1 = al_cy0 + (f)->g[glyph((f), 'H')].bh) : 0)
#define GFX_HOOK_ITEM(x0, y0, x1, y1) al_item(x0, (y0) + cv_oy, x1, (y1) + cv_oy, 1, "cushion")
#define GFX_HOOK_ICON(x, y, size, id) hk_icon(x, (y) + cv_oy, size, id)
static char splash_seen[96];                    /* the splash scene: its texts as drawn, '|' between (draw) */
static uint8_t in_splash;
static void hk_text(int32_t x0, int32_t y0, int32_t x1, int32_t y1, const char *s, uint32_t flags)
{
    al_text(x0, y0, x1, y1, s, flags);
    if (in_splash && strlen(splash_seen) + strlen(s) + 2u < sizeof splash_seen)
        snprintf(splash_seen + strlen(splash_seen), sizeof splash_seen - strlen(splash_seen), "%s%s", splash_seen[0] ? "|" : "", s);
    n_text++;
    if (npend >= 256u) return;
    pend[npend] = (rbox_t){(int16_t)x0, (int16_t)y0, (int16_t)x1, (int16_t)y1, (uint8_t)flags, {0}};
    strncpy(pend[npend].s, s, 27);
    npend++;
}
static void hk_cell(int32_t x0, int32_t y0, int32_t x1, int32_t y1)
{
    al_item_k(x0, y0, x1, y1, 1, "cell", 1);
    if (ncells < 64u) {
        cells[ncells][0] = (int16_t)x0; cells[ncells][1] = (int16_t)y0;
        cells[ncells][2] = (int16_t)x1; cells[ncells][3] = (int16_t)y1;
        ncells++;
    }
}
static void hk_blit(uint32_t x, uint32_t y, uint32_t r0, uint32_t w, uint32_t h);
static void hk_fill(uint32_t x, uint32_t y, uint32_t w, uint32_t h);
/* (Skiff) GFX_HOOK_OVERLAY: an opaque box drawn over what this canvas drew so far (the TAKE box, ui_take.c): the texts
 * under it, even in part, are hidden on purpose (no overlap, no finding) */
static void hk_overlay(int32_t x0, int32_t y0, int32_t x1, int32_t y1)
{
    uint32_t i, k = 0;
    for (i = 0; i < npend; i++)
        if (!(pend[i].x0 < x1 && x0 < pend[i].x1 && pend[i].y0 < y1 && y0 < pend[i].y1))
            pend[k++] = pend[i];
    npend = k;
}
#define GFX_HOOK_OVERLAY(x0, y0, x1, y1) hk_overlay(x0, (y0) + cv_oy, x1, (y1) + cv_oy)
/* the dividers drawn on the screen (LINE, retired in Skiff U2: none drawn now) while no later blit or fill covers them */
static int16_t rules[32][4];
static uint32_t nrules;
static void hk_rule(uint32_t x, uint32_t y, uint32_t w, uint32_t h)
{
    if (nrules < 32u) {
        rules[nrules][0] = (int16_t)x; rules[nrules][1] = (int16_t)y;
        rules[nrules][2] = (int16_t)(x + w); rules[nrules][3] = (int16_t)(y + h);
        nrules++;
    }
}
static void rules_cover(int32_t x0, int32_t y0, int32_t x1, int32_t y1)
{
    uint32_t i, k = 0;
    for (i = 0; i < nrules; i++)
        if (!(rules[i][0] >= x0 && rules[i][2] <= x1 && rules[i][1] >= y0 && rules[i][3] <= y1))
            memcpy(rules[k++], rules[i], sizeof rules[i]);
    nrules = k;
}
#define GFX_HOOK_TEXT(x0, y0, x1, y1, s, flags) hk_text(x0, y0, x1, y1, s, flags)
#define GFX_HOOK_BLIT(x, y, r0) hk_blit(x, y, r0, cv_w, cv_h)
#define GFX_HOOK_BEGIN() (npend = ncells = 0, al_flush())
#define GFX_HOOK_CELL(x0, y0, x1, y1) hk_cell(x0, y0, x1, y1)
#define GFX_HOOK_RULE(x, y, w, h) hk_rule(x, y, w, h)
static uint32_t nink;                           /* GFX_HOOK_INK: inks drawn on their own colour */
static void hk_ink(uint16_t ink, uint16_t bg);
#define GFX_HOOK_INK(ink, bg) hk_ink(ink, bg)
#define GFX_HOOK_PIXELS(n) (px_visited += (n))
#define UI_FILL_HOOK(x, y, w, h) hk_fill(x, y, w, h)
#define GFX_HOOK_BACKDROP(x, y, w, h) hk_fill(x, y, w, h)   /* (Skiff: the dimmed page under a dialog, never read) */
static void fm6_hook(uint32_t kind, uint32_t a, uint32_t b);
#define FM6_CHART_HOOK(kind, a, b) fm6_hook(kind, a, b)
/* MENU > LARGE: the tall cards' values by the face they got (ui_draw.c LARGE_HOOK), the characters L lacked */
static uint64_t lg_n[4];
static char lg_miss[96], lg_wide[16][12], lg_small[16][12];
static uint32_t lg_nwide, lg_nsmall;
static void lg_hook(const char *s, int why);
static int8_t sp_face[4] = {-1, -1, -1, -1};     /* (1.3, Felucca #251) the face tall card c's value got in its last
                                                  * draw (0 L, 1 M, 2 S) */
#define LARGE_HOOK(s, why) (sp_face[c & 3u] = (int8_t)((why) == 0 ? 0 : (why) == 3 ? 2 : 1), lg_hook(s, why))
#define UI_TEST_NO_MAIN 1
#include "ui_test.c"

static uint8_t large_on;                         /* the LARGE pass: every scene with MENU > LARGE ON */
static void lg_hook(const char *s, int why)
{
    uint32_t i;
    lg_n[why & 3]++;
    if (why == 1)
        for (; *s; s++) {
            uint32_t c = fold(&AF_L, (uint8_t)*s);
            if (glyph_at(&AF_L, c) < 0 && !strchr(lg_miss, (int)c) && strlen(lg_miss) + 1u < sizeof lg_miss)
                lg_miss[strlen(lg_miss)] = (char)c;
        }
    if (why == 2 || why == 3) {                     /* a few of each, distinct */
        char (*l)[12] = why == 2 ? lg_wide : lg_small;
        uint32_t *n = why == 2 ? &lg_nwide : &lg_nsmall;
        for (i = 0; i < *n && strcmp(l[i], s); i++) ;
        if (i == *n && *n < 16u) snprintf(l[(*n)++], 12, "%s", s);
    }
}

/* an icon drawn: its ink, read from its cell's nibbles here (not icons.c icon_ink's table: measured, not trusted) */
/* n alpha values of a cell from its bit stream (the canonical Huffman code AI_HC, as gen_aa_font.py huff_unpack:
 * decoded here bit by bit, not by gfx.c's table) */
static void icon_unpack(const uint8_t *d, uint8_t *out, uint32_t n)
{
    uint32_t k = 0, pos = 0;
    while (k < n) {
        uint32_t code = 0, first = 0, idx = 0, len, s, r;
        for (len = 0; len < 15u; len++) {
            code |= (d[pos >> 3] >> (7u - (pos & 7u))) & 1u;
            pos++;
            if (code - first < AI_HC[len]) break;
            idx += AI_HC[len];
            first = (first + AI_HC[len]) << 1;
            code <<= 1;
        }
        s = AI_HC[15u + idx + code - first];
        for (r = 0; r <= s >> 4 && k < n; r++) out[k++] = (uint8_t)(s & 15u);
    }
}
static void hk_icon(int32_t x, int32_t y, uint32_t size, uint32_t id)
{
    int32_t k, x0 = 99, y0 = 99, x1 = -1, y1 = -1;
    uint32_t i;
    const uint8_t *c;
    uint8_t cell[24 * 24];
    if (!al_n || (k = icon_cell(&size, id)) < 0) return;
    c = size == 24u ? AI24_DATA + AI24_OFF[k] : size == 16u ? AI16_DATA + AI16_OFF[k] : AI12_DATA + AI12_OFF[k];
    icon_unpack(c, cell, size * size);
    for (i = 0; i < size * size; i++)
        if (cell[i]) {
            int32_t px = (int32_t)(i % size), py = (int32_t)(i / size);
            if (px < x0) x0 = px;
            if (px + 1 > x1) x1 = px + 1;
            if (py < y0) y0 = py;
            if (py + 1 > y1) y1 = py + 1;
        }
    if (cv_flip) { int32_t t = x0; x0 = (int32_t)size - x1; x1 = (int32_t)size - t; }   /* (mirrored: the metronome) */
    al_item(x + x0, y + y0, x + x1, y + y1, 1, "icon");
}

/* the FM6 chart lint: each part of a chart (FMH_*) drawn alone onto a canvas of SENT, its pixels kept in fmp_mask
 * (bit: the part), then the canvas as drawn restored with the part on it; at FMH_END the parts are checked */
#define FMP_MAX 48u
#define FMP_SENT 0x0861u
static uint64_t fmp_mask[CV_MAX];
static uint16_t fmp_save[CV_MAX];
static uint8_t fmp_kind[FMP_MAX], fmp_a[FMP_MAX], fmp_b[FMP_MAX];
static uint32_t fmp_n, fmp_charts;
static void finding(const char *what, const rbox_t *b, const rbox_t *o);
static void fmp_find(uint32_t alg, const char *what, uint32_t i, int32_t x, int32_t y, uint32_t j)
{
    static const char *const KIND[] = {"box", "route", "carrier", "bus", "loop", "label"};
    rbox_t b = {(int16_t)x, (int16_t)y, (int16_t)x, (int16_t)y, 0, {0}}, o = b;
    snprintf(b.s, sizeof b.s, "ALG %u %s %u>%u", alg + 1u, KIND[fmp_kind[i]], fmp_a[i] + 1u, fmp_b[i] + 1u);
    snprintf(o.s, sizeof o.s, "%s %u>%u", j < FMP_MAX ? KIND[fmp_kind[j]] : "panel", j < FMP_MAX ? fmp_a[j] + 1u : 0u,
             j < FMP_MAX ? fmp_b[j] + 1u : 0u);
    finding(what, &b, &o);
}
static void fmp_check(uint32_t alg)
{
    int32_t bx0[FMP_MAX], by0[FMP_MAX], bx1[FMP_MAX], by1[FMP_MAX], x, y, dx, dy;
    uint32_t net[FMP_MAX], par[12], i, j, w = cv_w, h = cv_h;
    for (i = 0; i < 12u; i++) par[i] = i;               /* the routes' nets: an operator as source (0..5), as destination (6..11) */
    #define FMP_ROOT(v) ({ uint32_t r_ = (v); while (par[r_] != r_) r_ = par[r_]; r_; })
    for (i = 0; i < fmp_n; i++)
        if (fmp_kind[i] == FMH_ROUTE) par[FMP_ROOT(fmp_a[i])] = FMP_ROOT(6u + fmp_b[i]);
    for (i = 0; i < fmp_n; i++) {
        net[i] = fmp_kind[i] == FMH_ROUTE ? FMP_ROOT(6u + fmp_b[i]) : fmp_kind[i] == FMH_CAR || fmp_kind[i] == FMH_BUS ? 20u
                 : 21u + fmp_kind[i];
        bx0[i] = by0[i] = 9999; bx1[i] = by1[i] = -1;
    }
    #undef FMP_ROOT
    for (y = 0; y < (int32_t)h; y++)                     /* each part's extent */
        for (x = 0; x < (int32_t)w; x++)
            for (i = 0; i < fmp_n; i++)
                if (fmp_mask[y * w + x] >> i & 1u) {
                    if (x < bx0[i]) bx0[i] = x;
                    if (y < by0[i]) by0[i] = y;
                    if (x > bx1[i]) bx1[i] = x;
                    if (y > by1[i]) by1[i] = y;
                }
    for (i = 0; i < fmp_n; i++)                          /* boxes: apart, by a pixel at least */
        for (j = 0; j < i; j++)
            if (fmp_kind[i] == FMH_BOX && fmp_kind[j] == FMH_BOX && bx0[i] <= bx1[j] + 1 && bx0[j] <= bx1[i] + 1 &&
                by0[i] <= by1[j] + 1 && by0[j] <= by1[i] + 1)
                fmp_find(alg, "FM6 boxes overlap", i, bx0[i], by0[i], j);
    for (y = 0; y < (int32_t)h; y++)
        for (x = 0; x < (int32_t)w; x++) {
            uint64_t mk = fmp_mask[y * w + x];
            if (!mk) continue;
            for (i = 0; i < fmp_n; i++) {
                if (!(mk >> i & 1u) || fmp_kind[i] == FMH_BOX) continue;
                if (x < 6 || x > 233 || y < 2 || y > (int32_t)h - 3)   /* (the panel: 122 rows; (Skiff) BLOCKS 138) */
                    fmp_find(alg, "FM6 part off the panel", i, x, y, FMP_MAX);
                for (j = 0; j < fmp_n; j++) {
                    if (fmp_kind[j] != FMH_BOX) continue;
                    if (x >= bx0[j] && x <= bx1[j] && y >= by0[j] && y <= by1[j])
                        fmp_find(alg, "FM6 part through a box", i, x, y, j);
                    else if (x >= bx0[j] - 1 && x <= bx1[j] + 1 && y >= by0[j] - 1 && y <= by1[j] + 1 &&
                             !((fmp_kind[i] == FMH_ROUTE && (fmp_a[i] == fmp_a[j] || fmp_b[i] == fmp_a[j])) ||
                               ((fmp_kind[i] == FMH_CAR || fmp_kind[i] == FMH_FB) && fmp_a[i] == fmp_a[j])))
                        fmp_find(alg, "FM6 part touches a box", i, x, y, j);
                }
                for (dy = -1; dy <= 1; dy++)              /* another net on this pixel or next to it */
                    for (dx = -1; dx <= 1; dx++) {
                        int32_t nx = x + dx, ny = y + dy;
                        uint64_t mn;
                        if (nx < 0 || ny < 0 || nx >= (int32_t)w || ny >= (int32_t)h) continue;
                        mn = fmp_mask[ny * w + nx];
                        for (j = 0; j < fmp_n; j++)
                            if (mn >> j & 1u && fmp_kind[j] != FMH_BOX && net[j] != net[i])
                                fmp_find(alg, "FM6 nets cross or touch", i, x, y, j);
                    }
            }
        }
    fmp_charts++;
}
static void fm6_hook(uint32_t kind, uint32_t a, uint32_t b)
{
    uint32_t i, n = cv_w * cv_h;
    if (fmp_n) {                                         /* the part just drawn: its pixels */
        for (i = 0; i < n; i++)
            if (cv_px[i] != FMP_SENT) fmp_mask[i] |= (uint64_t)1u << (fmp_n - 1u);
            else cv_px[i] = fmp_save[i];
    } else {
        memset(fmp_mask, 0, n * sizeof fmp_mask[0]);
    }
    if (kind == FMH_END) {
        fmp_check(a);
        fmp_n = 0;
        return;
    }
    if (fmp_n >= FMP_MAX) { fprintf(stderr, "ui_render: an FM6 chart of more than %u parts\n", FMP_MAX); exit(1); }
    memcpy(fmp_save, cv_px, n * sizeof cv_px[0]);
    for (i = 0; i < n; i++) cv_px[i] = FMP_SENT;
    fmp_kind[fmp_n] = (uint8_t)kind; fmp_a[fmp_n] = (uint8_t)a; fmp_b[fmp_n] = (uint8_t)b;
    fmp_n++;
}

static void finding(const char *what, const rbox_t *b, const rbox_t *o)
{
    static char seen[600][64];
    static uint32_t nseen;
    char key[64];
    uint32_t i;
    nfind++;
    snprintf(key, sizeof key, "%.20s|%.14s|%.24s", cur_name, what, b->s);
    for (i = 0; i < nseen && strcmp(seen[i], key); i++) ;
    if (i < nseen) return;                       /* each finding once per screen */
    if (nseen < 600u) strcpy(seen[nseen++], key);
    else return;
    fprintf(rep, "LINT %-22s %-32s '%s' (%d,%d)-(%d,%d)", cur_name, what, b->s, b->x0, b->y0, b->x1, b->y1);
    if (o) fprintf(rep, " / '%s' (%d,%d)-(%d,%d)", o->s, o->x0, o->y0, o->x1, o->y1);
    fputc('\n', rep);
}
/* a rectangle of the screen is drawn again: boxes inside it are gone, boxes it covers in part are hidden */
static void cover(int32_t x0, int32_t y0, int32_t x1, int32_t y1)
{
    uint32_t i, k = 0;
    for (i = 0; i < nscr; i++) {
        rbox_t *b = &scr[i];
        int in = b->x0 >= x0 && b->x1 <= x1 && b->y0 >= y0 && b->y1 <= y1;
        int touch = b->x0 < x1 && x0 < b->x1 && b->y0 < y1 && y0 < b->y1;
        if (in) continue;
        if (touch && !(b->flags & 48u)) finding("hidden in part by a later draw", b, 0);
        if (touch && (b->flags & 48u)) scr[k++] = *b;   /* split across bands / scrolled: drawn on purpose */
        else scr[k++] = *b;
    }
    nscr = k;
}
static void hk_fill(uint32_t x, uint32_t y, uint32_t w, uint32_t h)
{
    cover((int32_t)x, (int32_t)y, (int32_t)(x + w), (int32_t)(y + h));
    rules_cover((int32_t)x, (int32_t)y, (int32_t)(x + w), (int32_t)(y + h));
}
/* a text across two bands (the menu and the document draw 124 + 85 rows): each band draws its part, the same
 * screen box twice, cut at the band edge; together they are whole (flag 16) */
static int split_pair(rbox_t *b)
{
    uint32_t j;
    if (!(b->flags & 2u)) return 0;
    for (j = 0; j < nscr; j++) {
        rbox_t *o = &scr[j];
        if ((o->flags & 2u) && o->x0 == b->x0 && o->x1 == b->x1 && o->y0 == b->y0 && o->y1 == b->y1 && !strcmp(o->s, b->s)) {
            o->flags = (uint8_t)((o->flags & ~2u) | 16u);
            return 1;
        }
    }
    return 0;
}
/* a text or icon box that touches a cell or card of its canvas (GFX_HOOK_CELL) but spills past its edge; for the
 * audit, a text inside its smallest cell closer than 2 px to an edge */
static void contain(int32_t x, int32_t y)
{
    uint32_t i, c;
    for (i = 0; i < npend; i++) {
        const rbox_t *b = &pend[i];
        int32_t best = 1 << 30, gap = 99;
        for (c = 0; c < ncells && !(b->flags & 4u); c++) {   /* (texts only: an icon's box is its whole cell) */
            const int16_t *r = cells[c];
            int32_t a = (r[2] - r[0]) * (r[3] - r[1]), g;
            if (b->x0 < r[0] || b->x1 > r[2] || b->y0 < r[1] || b->y1 > r[3] || a >= best) continue;
            best = a;
            g = b->x0 - r[0];
            if (r[2] - b->x1 < g) g = r[2] - b->x1;
            if (b->y0 - r[1] < g) g = b->y0 - r[1];
            if (r[3] - b->y1 < g) g = r[3] - b->y1;
            gap = g;
        }
        if (gap < 2 && aud) {
            ntight++;
            if (strlen(tight) + strlen(b->s) + 8u < sizeof tight)
                snprintf(tight + strlen(tight), sizeof tight - strlen(tight), "%s'%s' %dpx", tight[0] ? ", " : "", b->s, (int)gap);
        }
        for (c = 0; c < ncells; c++) {
            const int16_t *r = cells[c];
            int touch = b->x0 < r[2] && r[0] < b->x1 && b->y0 < r[3] && r[1] < b->y1;
            int in = b->x0 >= r[0] && b->x1 <= r[2] && b->y0 >= r[1] && b->y1 <= r[3];
            int around = r[0] >= b->x0 && r[2] <= b->x1 && r[1] >= b->y0 && r[3] <= b->y1;   /* (a mark inside the box) */
            if (touch && !in && !around) {
                rbox_t t = *b, o = {(int16_t)(r[0] + x), (int16_t)(r[1] + y), (int16_t)(r[2] + x), (int16_t)(r[3] + y), 0, "cell"};
                t.x0 += (int16_t)x; t.x1 += (int16_t)x; t.y0 += (int16_t)y; t.y1 += (int16_t)y;
                nspill++;
                finding("spills out of its cell", &t, &o);
                break;
            }
        }
    }
}
static void hk_blit(uint32_t x, uint32_t y, uint32_t r0, uint32_t w, uint32_t h)
{
    uint32_t i, k = 0;
    al_flush();
    contain((int32_t)x, (int32_t)y);
    ncells = 0;
    blit_px += (uint64_t)w * (h > r0 ? h - r0 : 0u);
    for (i = 0; i < npend; i++) {
        rbox_t b = pend[i];
        if (b.y1 <= (int32_t)r0) continue;           /* rows not blitted */
        if (b.y0 < (int32_t)r0) b.flags |= 2u;
        b.x0 += (int16_t)x; b.x1 += (int16_t)x; b.y0 += (int16_t)y; b.y1 += (int16_t)y;
        if (!split_pair(&b)) pend[k++] = b;
    }
    cover((int32_t)x, (int32_t)(y + r0), (int32_t)(x + w), (int32_t)(y + h));
    rules_cover((int32_t)x, (int32_t)(y + r0), (int32_t)(x + w), (int32_t)(y + h));
    for (i = 0; i < k && nscr < 1200u; i++)
        scr[nscr++] = pend[i];
    npend = 0;
}

static void lint(void)
{
    uint32_t i, j;
    for (i = 0; i < nscr; i++) {
        const rbox_t *b = &scr[i];
        if (b->x0 < 0 || b->y0 < 0 || b->x1 > 240 || b->y1 > 240) finding("off the screen", b, 0);
        if ((b->flags & 2u) && !(b->flags & 32u)) finding("cut by its canvas", b, 0);
        if ((b->flags & 1u) && !(b->flags & 8u)) finding("ellipsised (not free text)", b, 0);
        if ((b->flags & 9u) == 9u) {
            for (j = 0; j < nfree_seen && strcmp(free_seen[j], b->s); j++) ;
            if (j == nfree_seen && nfree_seen < 64u) {
                snprintf(free_seen[nfree_seen++], 40, "%s", b->s);
                fprintf(rep, "free   %-22s ellipsised '%s'\n", cur_name, b->s);
            }
            nfree++;
        }
        for (j = i + 1u; j < nscr; j++) {
            const rbox_t *o = &scr[j];
            if (b->x0 < o->x1 && o->x0 < b->x1 && b->y0 < o->y1 && o->y0 < b->y1) finding("overlaps", b, o);
        }
        for (j = 0; j < nrules; j++) {               /* a divider is a cell edge: nothing on it */
            const int16_t *r = rules[j];
            rbox_t o = {r[0], r[1], r[2], r[3], 0, "divider"};
            if (b->x0 < r[2] && r[0] < b->x1 && b->y0 < r[3] && r[1] < b->y1) finding("touches a divider", b, &o);
        }
    }
}

/* the audit of one screen (GREY): its texts (count, ink-box px), icons, keycaps, the ellipsised and tight texts,
 * and the words themselves */
static FILE *audf;
static void audit_scene(const char *name)
{
    uint32_t i, nt = 0, ni = 0, nk = 0, ne = 0, at = 0, ai = 0, ak = 0;
    char words[1200] = "";
    if (!audf) return;
    for (i = 0; i < nscr; i++) {
        const rbox_t *b = &scr[i];
        uint32_t a = (uint32_t)((b->x1 - b->x0) * (b->y1 - b->y0));
        if ((b->flags & 4u) && !strcmp(b->s, "icon")) { ni++; ai += a; continue; }
        if (b->flags & 4u) { nk++; ak += a; continue; }
        nt++; at += a;
        if (b->flags & 1u) ne++;
        if (strlen(words) + strlen(b->s) + 4u < sizeof words)
            snprintf(words + strlen(words), sizeof words - strlen(words), "%s%s", words[0] ? " | " : "", b->s);
    }
    fprintf(audf, "%s\t%u\t%u\t%u\t%u\t%u\t%u\t%u\t%u\t%s\t%s\n", name, nt, at, ni, ai, nk, ak, ne, ntight, words, tight);
}
static void hk_ink(uint16_t ink, uint16_t bg)
{
    if (ink != bg) return;
    if (nink < 20u) fprintf(rep, "%s: ink %04x drawn on its own colour (%s)\n", cur_name, ink, UI_PALETTES[settings.palette % NPALETTES].name);
    nink++;
}
/* (Skiff 2.0) the UI golden: an FNV-1a 64 of every picture written, compared at the end with the file UI_GOLDEN names
 * (run_tests.sh: tests/ui_golden.txt); UI_GOLDEN_UPDATE=1 rewrites it. A drawing change meant to look the same proves
 * it here; one meant to change the look lists the pictures it changed: review them, then update and commit the file */
enum { UG_MAX = 8192 };
static struct ug { char name[64]; uint64_t h; } ug[UG_MAX];
static uint32_t nug;
static void ug_add(const char *pal, const char *name, const uint8_t *b, size_t n)
{
    uint64_t h = 1469598103934665603ull;
    while (n--) h = (h ^ *b++) * 1099511628211ull;
    if (nug < UG_MAX) {
        snprintf(ug[nug].name, sizeof ug[nug].name, "%s_%s", pal, name);
        ug[nug].h = h;
    }
    nug++;                                          /* (past UG_MAX: ug_check fails) */
}
static int ug_cmp(const void *a, const void *b) { return strcmp(((const struct ug *)a)->name, ((const struct ug *)b)->name); }
static int ug_check(void)                           /* 1: a picture changed, went or has its name twice */
{
    const char *path = getenv("UI_GOLDEN");
    char line[160];
    uint32_t i, changed = 0, gone = 0, seen = 0, dup = 0;
    FILE *f;
    if (!path) return 0;
    if (nug > UG_MAX) { fprintf(stderr, "ui_render: %u pictures, UG_MAX %u\n", nug, (unsigned)UG_MAX); return 1; }
    qsort(ug, nug, sizeof ug[0], ug_cmp);
    for (i = 1; i < nug; i++)
        if (!strcmp(ug[i].name, ug[i - 1u].name) && dup++ < 5u) printf("ui_render: UI GOLDEN: %s drawn twice\n", ug[i].name);
    if (getenv("UI_GOLDEN_UPDATE")) {
        if (!(f = fopen(path, "w"))) { fprintf(stderr, "cannot write %s\n", path); return 1; }
        fprintf(f, "# Skiff UI golden (tests/ui_render.c): FNV-1a 64 of every picture ui_render writes, then its name.\n"
                   "# Rewritten by UI_GOLDEN_UPDATE=1 tests/run_tests.sh -- only for an intended change of the look.\n");
        for (i = 0; i < nug; i++) fprintf(f, "%016llx %s\n", (unsigned long long)ug[i].h, ug[i].name);
        fclose(f);
        printf("ui_render: UI golden %s rewritten (%u pictures)\n", path, nug);
        return dup != 0;
    }
    if (!(f = fopen(path, "r"))) { fprintf(stderr, "ui_render: no UI golden %s (UI_GOLDEN_UPDATE=1 writes it)\n", path); return 1; }
    while (fgets(line, sizeof line, f)) {
        struct ug key, *g;
        unsigned long long h;
        if (line[0] == '#' || sscanf(line, "%llx %63s", &h, key.name) != 2) continue;
        if (!(g = bsearch(&key, ug, nug, sizeof ug[0], ug_cmp))) {
            if (gone++ < 20u) printf("ui_render: UI GOLDEN GONE  %s (no such picture now)\n", key.name);
            continue;
        }
        seen++;
        if (g->h != h && changed++ < 20u) printf("ui_render: UI GOLDEN CHANGED  %s\n", key.name);
    }
    fclose(f);
    printf("ui_render: UI golden: %u pictures, %u changed, %u gone, %u new%s\n", nug, changed, gone, nug - seen,
           changed || gone ? " (intended? UI_GOLDEN_UPDATE=1 sh tests/run_tests.sh, review, commit tests/ui_golden.txt)" : "");
    return changed || gone || dup;
}
static void write_ppm(const char *dir, const char *pal, const char *name)
{
    static uint8_t img[240u * 240u * 3u];
    char path[512];
    uint32_t i;
    FILE *f;
    for (i = 0; i < 240u * 240u; i++) {
        uint16_t c = swap16(host_screen[i]);
        img[3u * i] = (uint8_t)((c >> 11) * 255u / 31u);
        img[3u * i + 1u] = (uint8_t)(((c >> 5) & 63u) * 255u / 63u);
        img[3u * i + 2u] = (uint8_t)((c & 31u) * 255u / 31u);
    }
    ug_add(pal, name, img, sizeof img);
    snprintf(path, sizeof path, "%s/ppm/%s_%s.ppm", dir, pal, name);
    f = fopen(path, "wb");
    if (!f) { fprintf(stderr, "cannot write %s\n", path); return; }
    fprintf(f, "P6\n240 240\n255\n");
    fwrite(img, 1, sizeof img, f);
    fclose(f);
}

/* ------------------------------------------------------------------ the screens --- */
static void pal(uint32_t p) { settings.palette = p; palette_set(p); }
static void state(void)                          /* a playing song with steps on every track */
{
    uint32_t i;
    ui_power_on();
    if (large_on) ui_prefs |= PREF_LARGE;
    song.playing = 1;
    song.g[G_BPM] = 124;
    clk_pos = 0; clk_step = 8; cin_total = cin_left = 0;   /* the bar's 3rd beat: the header's metronome at rest */
    for (i = 0; i < NTRK; i++) trk[i].seq_idx = 5;
    my_steps(&trk[1]);
    trk[0].step[2].flags |= SF_ACCENT;
    trk[0].step[6].flags |= SF_SLIDE;
#if FELUCCA_SLICE
    if (usr_nz[0]) {                              /* (slices_usr filled USR1: empty again) */
        memset(host_slots, 0, sizeof host_slots);
        smp_user_scan(0);
        slc_man_save = smx_save = 0;                 /* ((#21) samples too) */
    }
#endif
    for (i = 0; i < SCOPE_N; i++)                 /* a stand-in signal for the scope */
        scope_buf[i] = (int16_t)((int32_t)((i * 37u) % 128u) * 200 - 12800 + (int32_t)((i % 32u) < 16u ? 3000 : -3000));
    scope_w = 0;
}
/* (2.0, #35) USR1 a kit, MY KIT: host_slot_make's sound under seven lanes' notes, none under BELL's */
static void host_kit_make(void)
{
    static const uint8_t N[7] = {36, 38, 39, 42, 46, 45, 37};
    smp_user_hdr_t *h = (smp_user_hdr_t *)host_slots;
    uint32_t z;
    host_slot_make(0);
    memcpy(h->name, "MY KIT", 6);
    for (h->nz = 7, z = 0; z < 7u; z++) {
        h->zone[z] = h->zone[0];
        h->zone[z].off = z * (h->data_len / 8u);
        h->zone[z].n = h->data_len / 4u;
        h->zone[z].le = h->zone[z].n - 1u;
        h->zone[z].root16 = (int16_t)(N[z] * 16);
        h->zone[z].lo = h->zone[z].hi = N[z];
    }
    smp_user_scan(0);
}
static void drum(uint32_t kit)
{
    uint32_t i;
    sel_set(3);
    trk[3].p[P_E0] = (int16_t)kit;
    for (i = 0; i < 16u; i++) {
        step_t *s = &trk[3].step[i];
        memset(s, 0, sizeof *s);
        s->time = ST_NOTE; s->vel = 100;
        if (i % 4u == 0u) s->hit |= 1u;
        if (i == 4u || i == 12u) s->hit |= 2u, s->acc |= 2u;
        if (i == 10u) s->hit |= 4u;
        if (i % 2u == 0u) s->hit |= 8u;
        if (i == 14u) s->hit |= 16u;
        if (i == 7u || i == 15u) s->hit |= 32u;
        if (i == 3u) s->hit |= 64u;
        if (i == 0u) s->hit |= 128u, s->acc |= 128u;
    }
    trk[3].p[P_SLEN] = 32;
}
static void eng(uint32_t e) { set_engine_of(TSEL, e); }
/* (Skiff phase 5) track k's steps saved into its entry e as a pattern of their own (the pattern it was on untouched) */
static void keep_as(uint32_t k, uint32_t e) { trk_pid[k] = 0; bank_put(k, e, 0); }
/* .. the pool mockup's (design/mock_p5.py pool): those patterns kept (LEN 16), each named by as many entries as it
 * says (the lists in order: no track on one), 23 picked (nothing uses it) */
static void pool_lists(void)
{
    static const uint8_t U[][2] = {{1, 3}, {2, 1}, {3, 1}, {5, 2}, {6, 2}, {7, 1}, {9, 1}, {10, 1}, {13, 1}, {14, 2},
                                   {15, 1}, {16, 1}, {17, 0}, {21, 4}, {22, 4}, {23, 0}, {24, 1}, {31, 1}, {33, 0}};
    static uint8_t r[BK_REC];
    uint32_t i, j, e = 0;
    song.playing = 0;
    lists_clear();
    TSEL->p[P_SLEN] = 16;
    for (i = 0; i < sizeof U / sizeof U[0]; i++) {
        if (bk_pack(r, TSEL))
            pool_put(U[i][0] - 1u, r);
        for (j = 0; j < U[i][1]; j++, e++)
            lists.ent[e / NENT][e % NENT][0] = U[i][0];
    }
    ui.bslot = 22;
}
/* .. the SONG mockup's lists (design/mock_p5.py LISTS): the entries' patterns and repeats, the entry each track is on,
 * T2 selected, its C picked; patterns 01 .. 21 in the pool (COPY's new one: 22), (phase 6, design/mock_p6.py LISTS)
 * T5's and T6's 17 .. 21; playing: each track's next staged */
static void song_lists(int playing)
{
    static const uint8_t L[6][6][2] = {{{1, 2}, {2, 1}, {1, 1}, {3, 2}}, {{5, 1}, {5, 1}, {6, 2}, {7, 1}, {6, 1}},
                                       {{9, 4}, {10, 4}}, {{13, 1}, {0, 1}, {14, 1}, {15, 1}, {16, 1}, {14, 1}},
                                       {{17, 2}, {18, 1}}, {{19, 1}, {19, 1}, {20, 1}, {21, 3}}};
    static const uint8_t CUR[6] = {1, 2, 0, 3, 0, 2}, NX[6] = {2, 3, 1, 4, 1, 3};
    static uint8_t r[BK_REC];
    uint32_t k, e;
    song.playing = 0;
    lists_clear();
    for (k = 0; k < 21u; k++)
        if (bk_pack(r, TSEL))
            pool_put(k, r);
    for (k = 0; k < NTRK; k++) {
        for (e = 0; e < 6u; e++)
            if (L[k][e][0]) {
                lists.ent[k][e][0] = L[k][e][0];
                lists.ent[k][e][1] = (uint8_t)(L[k][e][1] - 1u);
            }
        lists.cur[k] = CUR[k];
        trk_pid[k] = lists.ent[k][CUR[k]][0];
        if (playing) {
            launch_q[k].slot = NX[k];
            launch_q[k].adv = 1;
            launch_q[k].armed = 1;
        }
    }
    lists.song = 1;
    sel_set(1);
    sg.entry = 2;
    song.playing = (uint8_t)playing;
}
/* the FM engine of the FM screens: DIGITAL with FELUCCA_FM4, else FM6 (DIGITAL retired: its own screens, the OP ENV /
 * OP LEVEL pages and the algorithm charts, exist only there: fm4_screen) */
#define E_FM (FELUCCA_FM4 ? ENGI_DIGITAL : ENGI_FM6)

enum { S_HOME, S_HOME_IDLE, S_MESSAGE, S_MESSAGE_KEY, S_MESSAGE_NOFILE, S_PRESETS, S_PRESETS_NOFAV, S_USER, S_PROJECT, S_LANES,
       S_STEP, S_PATTERN, S_CHANCE, S_MOTION, S_DRUM, S_DRUM_HAND, S_DRUM_CYM, S_MIXER, S_MIXER_PAN,
       S_ENV, S_MOD_ENV, S_LFO, S_MOD, S_FX, S_SLICER, S_DLY, S_SCL, S_CHORD, S_CHORD_WIDE, S_CHORD_OFF, S_CHORD_KIT, S_ARP, S_VOICE, S_GLOBAL, S_CHORUS,
       S_EDIT_ANALOG, S_EDIT_DIGITAL, S_OP_ENV, S_EDIT_WHEEL, S_EDIT_SAMPLE, S_EDIT_GRAIN, S_EDIT_PHYS,
       S_ALG1, S_ALG2, S_ALG3, S_ALG4, S_ALG5, S_ALG6, S_ALG7, S_ALG8, S_OP_LEVEL,
       S_FM6_ALG1, S_FM6_ALG5, S_FM6_ALG22, S_FM6_ALG32,
       S_CONFIRM_SEQ, S_CONFIRM_PROJ, S_CONFIRM_LOAD, S_CONFIRM_USER, S_CONFIRM_MOTION, S_CONFIRM_ERASE,
       S_MENU, S_MENU_SPEAKER, S_ABOUT, S_ABOUT_REC, S_ABOUT_CREDITS, S_ABOUT_END, S_UBOOT, S_CALIBRATION, S_SPLASH,
       S_BATT0, S_BATT1, S_BATT2, S_BATT3, S_BATT_USB, S_MOTION_REC, S_MOTION_OFF, S_MOTION_CARD,
       S_FX_PEEK, S_FX_HELD, S_FX_WAIT, S_FX_HARM, S_MENU_HOLD, S_MENU_LEDS, S_MENU_END, S_MENU_SYSTEM, S_MENU_SLIDE, S_REVERB,
       S_GLO_PEEK, S_GLO_ACTIVE, S_GLO_EXT, S_SCL_PEEK, S_SCL_ACTIVE, S_EDIT_PEEK, S_EDIT_ACTIVE, S_EDIT_USER, S_LAYER_HINT, S_LAYER_LOCK, S_LAYER_LOCK_FX,
       S_SEQ_TOOLS, S_SEQ_TOOLS_DRUM,
       S_NAME_USER, S_NAME_TYPING, S_NAME_123, S_NAME_EMPTY, S_NAME_FULL, S_NAME_PLAYING, S_PROJECT_NAMED,
       S_USER_FOOT, S_SLICES_BREAK, S_SLICES_USR, S_SLICES_NOFILE, S_SAMPLES,
       S_ROLL_EMPTY, S_ROLL_ACID, S_ROLL_CHORDS, S_ROLL_TIES, S_ROLL_LEN32, S_ROLL_HIGH, S_ROLL_LOW, S_ROLL_WIDE, S_ROLL_PLAYING,
       S_ROLL_LOCKS, S_ROLL_LOCK_HELD, S_DRUM_LOCKS, S_DRUM_LOCK_HELD, S_MOTION_LOCKS, S_AUTO_LIST, S_AUTO_LIST_ADD, S_AUTO_LIST_DRUM, S_AUTO_LIST_DEL, S_REC_LAYER, S_REC_LAYER_SET,
       S_COUNTIN, S_COUNTIN2, S_MENU_AUDIO, S_HEAD_PLAY_REC, S_HEAD_REC_OTHER, S_HEAD_BPM_TURN, S_HEAD_BPM_LOCK,
       S_HEAD_BPM_LOCKED, S_HEAD_GLO_TURN, S_HEAD_DOWNBEAT, S_HEAD_BEAT_2, S_HEAD_PROJECT,
       S_TAKE_BOX, S_TAKE_PARTIAL, S_CONFIRM_INIT, S_UNDO_BOX, S_CHANCE_FLAM,
       S_PLAY_DIR, S_POOL, S_CONFIRM_POOL, S_PERF_LAYER, S_DUCK, S_DUCK_OFF, S_PLAY_GATE, S_PERF_SCENES, S_TILES, S_TILES_BAR2, S_TILES_DRUM,
       S_SONG, S_SONG_PLAYING, S_SONG_COPY, S_SONG_CLEAR, S_CONFIRM_ENTRY, S_CONFIRM_ENTRY_LAST, S_STEP_MARK,
       S_DX_SOUND, S_DX_SOUND2, S_DX_SOUND3, S_CONFIRM_INIT_DX,   /* (Skiff;
                                                                                              * before the mock scenes: setup) */
       S_SIX_HOME, S_SIX_SONG, S_SIX_PERF, S_SIX_MIXER, S_SIX_GLO, S_SIX_FX,                  /* (Skiff phase 6) */
       S_SIX_EDIT, S_SIX_EDIT_SAID,
       S_MOD_GRID, S_VOICE2, S_VOICE2_UNI, S_ARP_ON, S_ARP2, S_EDIT_FLT, S_GLOBAL_SWING, S_VOICE_GLIDE,   /* (Skiff U5) */
       S_SHIFT_ENV, S_SHIFT_STEP, S_SHIFT_HOME, S_LFO_RUN, S_HOME_SCOPE, S_HOME_SCOPE_PLAY,   /* (.. 2.5) */
       S_FM_TONE, S_FM_ENV, S_FM_KEYS, S_FM_ALGO, S_FM_PITCH, S_FM_LFO, S_FM_INIT,   /* (FM6 LAB) */
       S_DRIVE_SOFT, S_DRIVE_HARD, S_DRIVE_FOLD, S_DRIVE_CRUSH, S_DRIVE_FUZZ, S_INS_FUZZ, S_INS_CRUSH, S_INS_FLANG,
       S_MENU_MIDI, S_MENU_MIDI_SCROLL, S_LEARN, S_LEARN_CC, S_LFO2, S_ENV2, S_LANES_TUNE, S_REVERB_HALL, S_CHORUS_FB,
       S_CHORUS_FLANGER, S_CHORUS_PHASER, S_PRESETS_BASS,                                     /* (Skiff phase 9) */
       S_SONG_REST, S_SONG_REST_PICK,                                                         /* (#28) */
       S_NOTES_RANGE, S_NOTES_PICK, S_FEEL_RANGE, S_NOTES_OVERLAP, S_MOMENTARY,               /* (Skiff 2.0, D; #25) */
       S_POOL_EMPTY, S_POOL_UNUSED, S_CONFIRM_EMPTY, S_SONG_ONCE,                            /* (2.0, #46, #47) */
       S_SONG_NEW, S_SONG_COPYP,                                                              /* (2.0, #32, #33) */
       S_SONG_CHAIN, S_SONG_CHAIN3, S_NOTES_CHAIN,                                            /* (2.0, #44) */
       S_LANE_MIX, S_LANE_MIX_DX, S_SONG_SOUND, S_SONG_SOUNDS,                               /* (2.0, #36, #30) */
       S_SONG_CHAINS, S_SONG_CHAIN_COPY,                                                      /* (2.0, #44's box) */
       S_DRUM_KIT_USR, S_LANES_USR,                                                           /* (2.0, #35) */
       S_FOLLOW, S_FOLLOW_SCALE, S_FOLLOW_FIT, S_FOLLOW_OFF, S_FOLLOW_WAIT,                   /* (2.1) */
       S_FREE_TAKE, S_FREE_TAKE_TURNED, S_DLY_MONO, S_DLY_PING, S_FX_DELAY, S_FX_REVERB, S_FX_SENDS, S_PATTERN_64, S_SONG_STRIP, S_PROJECT_NEW,
       S_PROJECT_CLEAR, S_CONFIRM_CLEAR_SONG, S_CONFIRM_CLEAR_TRKS,                             /* (2.5) */
       S_INS_FILTER, S_INS_FILTER_HP,                                                         /* (2.5, 6B) */
       S_CHORD_STRUM, S_CHORD_STRUM_ALT,                                                      /* (2.5, 7B) */
       S_MENU_SYNC, S_MENU_SYNC_R, S_MENU_PPQN, S_MENU_SYNCINV,                               /* MENU > AUDIO > SYNC OUT */
       S_SHIFT_SONG, S_HINT_FREE,                                                             /* (2.5) */
       S_KIT_TOO,                                                                             /* (2.8, #172) */
       S_CHORUS_ENSEMBLE, S_CHORUS_RESO, S_CHORUS_VOWEL, S_CHORUS_TAPE,
       S_CHORUS_TRANSIENT, S_CHORUS_PALME, S_CHORUS_PING, S_CHORUS_CLOUDS, S_CHORUS_ENSEMBLE_MOVED, S_REVERB_SHIMMER,
       S_MOCK_HOME, S_MOCK_PRESETS, S_MOCK_SEQ, S_MOCK_DRUM, S_MOCK_MIXER, S_MOCK_DIALOG, S_MOCK_MENU, S_COUNT };
static const char *const S_NAME[S_COUNT] = {"home", "home_idle", "message", "message_key", "message_nofile", "presets", "presets_nofav", "user",
    "project", "lanes", "step", "pattern", "chance", "motion", "drum",
    "drum_hand", "drum_cym", "mixer", "mixer_pan", "env", "mod_env", "lfo", "mod", "fx", "slicer", "dly", "scl", "chord", "chord_wide", "chord_off", "chord_kit", "arp",
    "voice", "global", "chorus", "edit_analog", FELUCCA_FM4 ? "edit_digital" : "edit_fm6", "op_env", "edit_wheel", "edit_sample",
    "edit_grain", "edit_phys", "alg_1", "alg_2", "alg_3", "alg_4", "alg_5", "alg_6", "alg_7", "alg_8", "op_level", "fm6_alg_01", "fm6_alg_05", "fm6_alg_22", "fm6_alg_32", "confirm_seq", "confirm_project", "confirm_load", "confirm_user",
    "confirm_motion", "confirm_erase", "menu", "menu_speaker", "about", "about_rec", "about_credits", "about_end", "uboot", "calibration", "splash",
    "batt_0", "batt_1", "batt_2", "batt_3", "batt_usb", "motion_rec", "motion_off", "motion_card",
    "perform_peek", "perform_held", "perform_wait", "perform_harm", "menu_hold", "menu_leds", "menu_end", "menu_system", "menu_slide", "reverb_spring",
    "layer_glo_peek", "layer_glo_active", "layer_glo_ext", "layer_scl_peek", "layer_scl_active", "layer_edit_peek",
    "layer_edit_active", "layer_edit_user", "layer_hint", "layer_lock", "layer_lock_fx",
    "layer_seq_tools", "layer_seq_tools_drum",
    "name_user", "name_typing", "name_123", "name_empty", "name_full", "name_playing", "project_named",
    "user_foot", "slices_break", "slices_usr", "slices_nofile", "samples",
    "roll_empty", "roll_acid", "roll_chords", "roll_ties", "roll_len32_p2", "roll_high", "roll_low", "roll_wide", "roll_playing",
    "roll_locks", "roll_lock_held", "drum_locks", "drum_lock_held", "motion_locks", "auto_list", "auto_list_add", "auto_list_drum", "auto_list_delete", "layer_rec", "layer_rec_set",
    "countin", "countin_2bars", "menu_audio", "head_play_rec", "head_rec_other", "head_bpm_turn", "head_bpm_lock",
    "head_bpm_locked", "head_glo_turn", "head_downbeat", "head_beat_2", "head_project",
    "take_box", "take_partial", "confirm_init", "undo_box", "chance_flam", "play_dir", "pool",
    "confirm_pool", "layer_perform", "fx_duck", "fx_duck_off", "play_gate", "layer_perform_scenes",
    "step_tiles", "step_tiles_bar2", "step_tiles_drum",
    "song", "song_playing", "song_copy", "song_clear", "confirm_entry", "confirm_entry_last", "step_mark",
    "dx_sound", "dx_sound_2", "dx_sound_3", "confirm_init_dx",
    "six_home", "six_song", "six_perform", "six_mixer", "six_glo", "six_fx", "six_edit", "six_edit_said",
    "mod_grid", "voice_2", "voice_2_uni", "arp_on", "arp_2", "edit_flt", "global_swing", "voice_glide",
    "shift_env", "shift_step", "shift_home", "lfo_run", "home_scope", "home_scope_play",
    "fm_op_tone", "fm_op_env", "fm_op_keys", "fm_all_algo", "fm_all_pitch", "fm_all_lfo", "fm_init",
    "drive_soft", "drive_hard", "drive_fold", "drive_crush", "drive_fuzz", "insert_fuzz", "insert_crush", "insert_flanger",
    "menu_midi", "menu_midi_scroll", "learn", "learn_cc", "lfo_2", "env_2", "lanes_tune", "reverb_hall", "chorus_feedback",
    "chorus_flanger", "chorus_phaser", "presets_bass", "song_rest", "song_rest_pick",
    "notes_range", "notes_pick", "feel_range", "notes_overlap", "momentary", "pool_empty", "pool_unused", "confirm_empty",
    "song_once", "song_new", "song_copyplus", "song_chain", "song_chain3", "notes_chain", "lane_mix", "lane_mix_dx",
    "song_sound", "song_sounds", "song_chains", "song_chain_copy", "drum_kit_usr", "lanes_usr",
    "follow", "follow_scale", "follow_fit", "follow_off", "follow_wait", "free_take", "free_take_turned", "dly_mono", "dly_ping", "fx_delay", "fx_reverb", "fx_sends", "pattern_64", "song_strip", "project_new",
    "project_clear", "confirm_clear_song", "confirm_clear_trks", "insert_filter", "insert_filter_hp", "chord_strum",
    "chord_strum_alt", "menu_sync", "menu_sync_r", "menu_ppqn", "menu_syncinv", "shift_song", "hint_free_take", "kit_too",
    "chorus_ensemble", "chorus_reso", "chorus_vowel", "chorus_tape",
    "chorus_transient", "chorus_palme", "chorus_ping", "chorus_clouds", "chorus_ensemble_moved", "reverb_shimmer", "mock_home", "mock_presets", "mock_seq", "mock_drum", "mock_mixer", "mock_dialog", "mock_menu"};

/* the scenes of the UI design screens: the state the UI-redesign
 * prototype drew them from (its setup(): two pattern tracks, the drum pattern on track 4, a synthetic scope),
 * plus the hot knob each mock shows; tests/ui_mockcmp.py compares these renders with the mock PNGs */
static void mock_state(int s)
{
    uint32_t i;
    ui_power_on();
    if (large_on) ui_prefs |= PREF_LARGE;
    usb.config = 0;
    song.batt_raw = 600;
    for (i = 0; i < SCOPE_N; i++) {                  /* a saw with a little second harmonic */
        double ph = fmod(i / 64.0, 1.0);
        scope_buf[i] = (int16_t)((ph * 2.0 - 1.0) * 9000.0 + sin(i * 0.4908) * 2500.0);
    }
    scope_w = 0;
    song.playing = 1;
    song.g[G_BPM] = 124;
    clk_pos = 0; clk_step = 8; cin_total = cin_left = 0;   /* (as state()) */
    for (i = 0; i < NTRK; i++) trk[i].seq_idx = 5;
    load_pat16(&trk[0], PATTERNS[0].note, PATTERNS[0].flags);
    load_pat16(&trk[1], PATTERNS[4].note, PATTERNS[4].flags);
    for (i = 0; i < 16u; i++) {
        step_t *st = &trk[3].step[i];
        memset(st, 0, sizeof *st);
        st->time = ST_NOTE; st->vel = 100;
        if (i % 4u == 0u) st->hit |= 1u;
        if (i == 4u || i == 12u) st->hit |= 2u, st->acc |= 2u;
        if (i == 10u) st->hit |= 4u;
        if (i % 2u == 0u) st->hit |= 8u;
        if (i == 14u) st->hit |= 16u;
        if (i == 7u || i == 15u) st->hit |= 32u;
        if (i == 3u) st->hit |= 64u;
        if (i == 0u) st->hit |= 128u, st->acc |= 128u;
    }
    trk[3].p[P_SLEN] = 32;
    switch (s) {
    case S_MOCK_HOME: ui.home = 1; ui.hot_col = 1; ui.hot_t = 30; break;
    case S_MOCK_PRESETS: go_page(GR_BROWSE); break;
    case S_MOCK_SEQ: sel_set(0); song.rec = 1; go_page(GR_ROLL); ui.cursor = 6; ui.hot_col = 0; ui.hot_t = 30; break;
    case S_MOCK_DRUM: sel_set(3); go_page(GR_ROLL); ui.cursor = 4; ui.lane = 1; trk[3].seq_idx = 9; ui.hot_col = 0; ui.hot_t = 30; break;
    case S_MOCK_MIXER:
        go_page(GR_TRK);
        trk[0].p[P_LEVEL] = 100; trk[1].p[P_LEVEL] = 84; trk[2].p[P_LEVEL] = 64; trk[3].p[P_LEVEL] = 110;
        trk[0].p[P_PAN] = -20; trk[1].p[P_PAN] = 24; trk[2].p[P_PAN] = 0; trk[3].p[P_PAN] = -4;
        trk[0].p[P_REV] = 30; trk[1].p[P_REV] = 80; trk[2].p[P_REV] = 10; trk[3].p[P_REV] = 0;
        trk[2].p[P_MUTE] = 1;
        song.rec = 2u;
        trk[0].peak = 11000; trk[1].peak = 3300; trk[3].peak = 20000;     /* (the mock's stand-in meters) */
        ui.hot_col = 1; ui.hot_t = 30;
        break;
    case S_MOCK_DIALOG: ui.confirm = CF_OVR_PROJ; ui.confirm_trk = 0; go_page(GR_USER); break;
    case S_MOCK_MENU: ui.menu = 1; ui.menu_sel = 0; break;
    default: break;
    }
}

/* the STEP page's piano roll (ui_graph.c graph_roll) on track 1, stopped unless said: an empty pattern; ACID in
 * A minor; POLY chords (Am7 F C G, tied); a line with ties, slides and accents in C major; LEN 32 on its second
 * page, playing; high (A6..) and low (C-1..) notes; a page wider than the view (edge marks); ACID playing with a
 * key held (A3, its row lit) */
static void step_put(step_t *st, uint32_t time, uint32_t flags, uint32_t n, const uint8_t *notes)
{
    uint32_t j;
    memset(st, 0, sizeof *st);
    st->time = (uint8_t)time; st->flags = (uint8_t)flags; st->n = (uint8_t)n; st->vel = 100;
    for (j = 0; j < n; j++) st->note[j] = notes[j];
}
static void roll_scene(int s)
{
    static const uint8_t AM7[] = {57, 60, 64, 67}, FM7[] = {53, 57, 60, 64}, CMA[] = {60, 64, 67}, GMA[] = {55, 59, 62, 67};
    static const uint8_t LINE[16] = {48, 0, 55, 60, 0, 59, 0, 0, 62, 64, 0, 67, 0, 65, 64, 0};
    static const uint8_t LINE_T[16] = {0, 1, 0, 0, 1, 0, 2, 2, 0, 0, 1, 0, 1, 0, 0, 2};   /* 0 note, 1 tie, 2 rest */
    track_t *t;
    uint32_t i;
    sel_set(0); t = TSEL;
    song.playing = 0;
    track_defaults_steps(t);
    t->p[P_SLEN] = 16;
    go_page(GR_ROLL);
    ui.cursor = 0;
    switch (s) {
    case S_ROLL_EMPTY: break;
    case S_ROLL_ACID:
    case S_ROLL_PLAYING:
        load_pat16(t, PATTERNS[0].note, PATTERNS[0].flags);
        t->p[P_ROOT] = 9; t->p[P_SCALE] = 2; ui.cursor = 6;
        if (s == S_ROLL_PLAYING) {
            song.playing = 1; t->seq_idx = 9;
            kb_trk[3] = 0; kb_chn[3] = 1; kb_chord[3][0] = 57;            /* A3 held */
        }
        break;
    case S_ROLL_CHORDS:
        t->p[P_VOICE] = V_POLY; t->p[P_ROOT] = 9; t->p[P_SCALE] = 2;
        for (i = 0; i < 16u; i++) {
            const uint8_t *c = i / 4u == 0u ? AM7 : i / 4u == 1u ? FM7 : i / 4u == 2u ? CMA : GMA;
            uint32_t n = i / 4u == 2u ? 3u : 4u;
            if (i % 4u == 0u) step_put(&t->step[i], ST_NOTE, i == 8u ? SF_ACCENT : 0u, n, c);
            else if (i % 4u == 1u) step_put(&t->step[i], ST_TIE, 0, 0, c);
            else if (i % 4u == 2u) step_put(&t->step[i], ST_NOTE, 0, n, c);
            else step_put(&t->step[i], ST_REST, 0, 0, c);
        }
        ui.cursor = 4;
        break;
    case S_ROLL_TIES:
        t->p[P_ROOT] = 0; t->p[P_SCALE] = 1;
        for (i = 0; i < 16u; i++) {
            uint8_t n = LINE[i];
            uint32_t f = (i == 3u || i == 9u ? SF_SLIDE : 0u) | (i == 0u || i == 8u || i == 13u ? SF_ACCENT : 0u);
            if (LINE_T[i] == 0u) step_put(&t->step[i], ST_NOTE, f, 1, &n);
            else step_put(&t->step[i], LINE_T[i] == 1u ? ST_TIE : ST_REST, 0, 0, &n);
        }
        t->step[2].flags |= SF_SLIDE;                  /* (slides into a note, from before a tie) */
        ui.cursor = 9;
        break;
    case S_ROLL_LEN32:
        load_pat16(t, PATTERNS[0].note, PATTERNS[0].flags);
        t->p[P_SLEN] = 32;
        for (i = 16; i < 32u; i++) {
            uint8_t n = (uint8_t)(60 + (i * 5u) % 12u);
            if (i % 3u != 2u) step_put(&t->step[i], ST_NOTE, i % 8u == 0u ? SF_ACCENT : 0u, 1, &n);
        }
        ui.cursor = 20; song.playing = 1; t->seq_idx = 22;
        break;
    case S_ROLL_HIGH:
    case S_ROLL_LOW:
        for (i = 0; i < 16u; i += 2u) {
            uint8_t n = (uint8_t)(s == S_ROLL_HIGH ? 112 + (i * 7u) % 15u : (i * 7u) % 15u);
            step_put(&t->step[i], ST_NOTE, 0, 1, &n);
        }
        ui.cursor = 2;
        break;
    case S_ROLL_WIDE:
        t->p[P_VOICE] = V_POLY;
        for (i = 0; i < 16u; i += 2u) {
            uint8_t n[2] = {(uint8_t)(36 + i), (uint8_t)(72 + i)};
            step_put(&t->step[i], ST_NOTE, 0, 2, n);
        }
        ui.cursor = 4;
        break;
    default: break;
    }
    ui.bank = (uint8_t)(ui.cursor / 16u);
}

static void setup(int s)
{
    memset(kb_chn, 0, sizeof kb_chn);               /* no key held (roll_playing holds one) */
    fm1_in.buttons = 0;                             /* (no button held: momentary holds LFO) */
    memset(&scd, 0, sizeof scd);                    /* ((2.5) the scope's levels and notes: none, whatever came before) */
    if (s >= S_MOCK_HOME) {
        mock_state(s);
        return;
    }
    state();
    switch (s) {
    case S_HOME: song.octave = 2; song.rec = 1; usb.config = 1; break;
    case S_HOME_IDLE: song.playing = 0; song.batt_raw = 570; ui.hot_col = 1; ui.hot_t = 30; break;
    case S_MESSAGE: ui_say("LOADED ", "07 A VERY LONG PATTERN NAME"); break;
    case S_MESSAGE_KEY: ui_message("HOLD [SAVE]: UNDO"); break;            /* a message with a keycap */
    case S_MESSAGE_NOFILE:                          /* a missing sample (ui_input.c sample_notice): USR2 */
        eng(ENGI_SAMPLE); TSEL->p[P_E0] = (int16_t)(SMP_NSETS + 1); memset(snd_said, 0, sizeof snd_said); sample_notice(); break;
    case S_PRESETS: favorite_set(0, 4, 1); favorite_set(0, 5, 1); go_page(GR_BROWSE); break;
    case S_PRESETS_NOFAV: favorites.filter = 1; go_page(GR_BROWSE); break;
    case S_USER: song.playing = 0; up_store(3, "MY LONG BASS NAME"); up_store(4, "PAD"); ui.uslot = 3; go_page(GR_USER); break;
    case S_PROJECT: song.playing = 0; project_save(1); song.g[G_SLOT] = 2; go_page(GR_SLOTS); ui.act = 4; break;
    case S_LANES: drum(0); go_title("LANES"); ui.lane = 1; ui.hot_col = 1; ui.hot_t = 30; break;   /* ((U3, R6) the one page) */
    case S_DRUM_KIT_USR:                            /* ((2.0, #35, design/mockups/v2_kits.png A) DRUM's KIT on USR1, MY KIT; */
    case S_LANES_USR:                               /* LANES on it: BELL without a sample) */
        host_kit_make();
        drum(DK_USR1);
        go_title(s == S_DRUM_KIT_USR ? "EDIT 1" : "LANES");
        ui.lane = 1;
        ui.hot_col = s == S_DRUM_KIT_USR ? 0 : 1; ui.hot_t = 30;
        break;
    case S_DRIVE_SOFT: case S_DRIVE_HARD: case S_DRIVE_FOLD:   /* (Skiff phase 9) each TYPE at 96 ((2.0) INSERT's) */
    case S_DRIVE_CRUSH: case S_DRIVE_FUZZ:
        TSEL->p[P_DIST] = 96; TSEL->p[P_DTYPE] = (int16_t)(s - S_DRIVE_SOFT); TSEL->p[P_DTONE] = -20;
        go_title("DRIVE"); ui.hot_col = 1; ui.hot_t = 30; break;
    case S_INS_FUZZ: case S_INS_CRUSH: case S_INS_FLANG:   /* (1.3) the INSERT: FUZZ driven, CRUSH 4 bits, FLANG swept */
        TSEL->p[P_ITYPE] = (int16_t)(s == S_INS_FUZZ ? IT_FUZZ : s == S_INS_CRUSH ? IT_CRUSH : IT_FLANGER);
        TSEL->p[P_IA] = s == S_INS_CRUSH ? 24 : 90; TSEL->p[P_IB] = s == S_INS_CRUSH ? 40 : 100; TSEL->p[P_IC] = 96;
        TSEL->p[P_IMIX] = 110;
        go_title("INSERT"); ui.hot_col = 1; ui.hot_t = 30; break;
    case S_INS_FILTER: case S_INS_FILTER_HP:         /* ((2.5, the user's 6B) FILTR as its mockup: CUTOFF ~1.2 kHz, RES
                                                     * 40 %, SHAPE 30 BP; HP: a low cutoff, all HP */
        TSEL->p[P_ITYPE] = IT_FILTER;
        TSEL->p[P_IA] = s == S_INS_FILTER ? 75 : 30; TSEL->p[P_IB] = 51; TSEL->p[P_IC] = s == S_INS_FILTER ? 19 : 127;
        TSEL->p[P_IMIX] = 110;
        go_title("INSERT"); ui.hot_col = 1; ui.hot_t = 30; break;
    case S_MENU_MIDI: case S_MENU_MIDI_SCROLL:         /* MIDI: LEARN CLEAR's count; PROGRAM CHANGE OFF, T2 on 10 */
        memset(favorites.factory[ENGI_DIGITAL], 0, sizeof favorites.factory[ENGI_DIGITAL]);
        memset(&favorites.factory[15][6], 0, 6);
        (void)ml_learn(74, 0, P_E0); (void)ml_learn(71, 0, P_E0 + 1u); (void)ml_learn(7, 1, P_LEVEL);
        favorites.factory[15][7] = 8;
        menu_put(MI_PC, 1);
        ui.menu = 1; ui.menu_sel = s == S_MENU_MIDI ? MI_LCLEAR : MI_PC; break;
    case S_LFO2:                                       /* (1.3) LFO 2: SYNC 1/4, UNI (the README's picture) */
        TSEL->p[P_LSYNC] = 5; TSEL->p[P_LPOL] = 1; TSEL->p[P_LWAVE] = 1;
        go_title("LFO 2"); ui.hot_col = 0; ui.hot_t = 30; break;
    case S_LEARN: case S_LEARN_CC:                     /* (1.3) MIDI LEARN: nothing picked; T1's CUTOFF on CC74 */
        memset(favorites.factory[ENGI_DIGITAL], 0, sizeof favorites.factory[ENGI_DIGITAL]);
        ui.ml.on = 1;
        if (s == S_LEARN_CC) {                         /* (the engine's CC74 parameter: ANALOG's CUTOFF) */
            uint32_t id = P_E0 + (MIDI_CC_ENG[eng_idx(trk[0].eng_req)] >> 4) - 1u;
            (void)ml_learn(74, 0, id);
            ui.ml.pick = 1; ui.ml.trk = 0; ui.ml.id = (uint8_t)id;
        }
        break;
    case S_ENV2: TSEL->p[P_EG2_ATK] = 30; TSEL->p[P_EG2_DEC] = 70; TSEL->p[P_EG2_SUS] = 40; TSEL->p[P_EG2_REL] = 60;
        go_title("ENV 2"); break;
    case S_LANES_TUNE: drum(0); go_title("LANES"); ui.lane = 1; TSEL->p[P_LTUNE0 + 1] = 80; TSEL->p[P_LDECAY0 + 1] = -24;
        ui.hot_col = 2; ui.hot_t = 30; break;
    case S_REVERB_HALL: case S_REVERB_SHIMMER:
        go_page(GR_REVERB); song.g[G_RTYPE] = s == S_REVERB_SHIMMER ? 3 : 2; ui.hot_col = 0; ui.hot_t = 30; break;
    case S_CHORUS_FB: go_title("CHORUS"); song.g[G_CFDBK] = 70; ui.hot_col = 3; ui.hot_t = 30; break;
    case S_CHORUS_ENSEMBLE: case S_CHORUS_RESO: case S_CHORUS_VOWEL: case S_CHORUS_TAPE:
    case S_CHORUS_TRANSIENT: case S_CHORUS_PALME: case S_CHORUS_PING: case S_CHORUS_CLOUDS:
    case S_CHORUS_ENSEMBLE_MOVED:
        go_title("CHORUS");
        fx.cho_ph = s == S_CHORUS_ENSEMBLE_MOVED ? 0x40000000u : 0;
        song.g[G_CMODE] = s == S_CHORUS_ENSEMBLE_MOVED ? CM_ENSEMBLE : (int16_t)(CM_ENSEMBLE + s - S_CHORUS_ENSEMBLE);
        song.g[G_CFDBK] = 60;
        if (s == S_CHORUS_TAPE || s == S_CHORUS_PING)
            song.g[G_DMODE] = DM_MONO;
        break;
    case S_CHORUS_FLANGER: case S_CHORUS_PHASER:
        go_title("CHORUS"); song.g[G_CMODE] = (int16_t)(s == S_CHORUS_FLANGER ? 1 : 2); song.g[G_CFDBK] = 60;
        ui.hot_col = 2; ui.hot_t = 30; break;
    case S_PRESETS_BASS: ui_ptag = PT_BASS; go_page(GR_BROWSE); break;
    case S_STEP: song.rec = 1; go_page(GR_ROLL); ui.cursor = 6; break;
    case S_PATTERN: my_steps(TSEL); go_title("PATTERN"); ui.cursor = 3; break;   /* ((Skiff S1) with notes) */
    case S_PATTERN_64:                              /* ((2.5) 4 rows, PEND: PRESETS' card on one line under them */
        my_steps(TSEL); TSEL->p[P_SLEN] = 64; TSEL->p[P_DIR] = 2; go_title("PATTERN");
        break;
    case S_CHANCE: go_page(GR_FEEL); my_steps(TSEL); step_set_chance(&TSEL->step[0], 65); break;   /* ((2.0) FEEL: on a note) */
    case S_MOTION: go_page(GR_EVENTS); ui.ev_top = 1; break;   /* ((U3, R5) AUTOMATION's top row: PLAY, CLEAR) */
    /* 1.1.5, the REC layer (REC held): over HOME, the settings as they come (CLICK OFF, COUNT-IN OFF, LEVEL MID);
     * over STEP armed, CLICK REC, COUNT-IN 2 BARS, LEVEL HIGH (KNOB 2 just turned) */
    case S_REC_LAYER: go_home(); ui.layer = LAYER_REC; break;
    case S_REC_LAYER_SET: song.rec = 1; go_page(GR_ROLL); ui.cursor = 6; rp_put(RP_CLICK, 1u); rp_put(RP_COUNTIN, 2u);
        rp_put(RP_LEVEL, 2u); ui.layer = LAYER_REC; ui.hot_col = 1; ui.hot_t = 30; break;
    /* 1.1 (Discussion #131): the count-in over the page: 1 BAR on its second beat (3 to go); 2 BARS, the first bar's
     * first beat (STEP under it); the MENU's AUDIO tab with CLICK REC selected, COUNT-IN 1 BAR */
    case S_COUNTIN: song.playing = 0; song.rec = 1; cin_total = 4; cin_left = 3; go_home(); break;
    case S_COUNTIN2: song.playing = 0; song.rec = 1; cin_total = 8; cin_left = 8; go_page(GR_ROLL); break;
    case S_MENU_AUDIO: ui.menu = 1; ui.menu_sel = MI_CLICK; rp_put(RP_CLICK, 1u); rp_put(RP_COUNTIN, 1u); break;
    /* MENU > AUDIO > SYNC OUT, SYNC PPQN, SYNC INVERT (sync_out.c): AUDIO scrolled to them; the longest name; 24 PPQN; INVERT OFF */
    case S_MENU_SYNC: ui.menu = 1; ui.menu_sel = MI_SYNC; menu_put(MI_SYNC, 1); break;
    case S_MENU_SYNC_R: ui.menu = 1; ui.menu_sel = MI_SYNC; menu_put(MI_SYNC, 2); break;
    case S_MENU_PPQN: ui.menu = 1; ui.menu_sel = MI_PPQN; menu_put(MI_PPQN, 23); break;
    case S_MENU_SYNCINV: ui.menu = 1; ui.menu_sel = MI_SYNCINV; menu_put(MI_SYNC, 1); menu_put(MI_SYNCINV, 1); break;
    /* 1.2: the header's three slots (ui_draw.c draw_head): playing with the selected track armed; another track armed;
     * the BPM being turned (the accent's); BPM LOCK ON (the lock right of the BPM), and its message after a turn;
     * GLO with the tempo turned and BPM LOCK ON (the label right of the lock); the metronome on the bar's 1st beat
     * (the accent's) and its 2nd (mirrored) */
    case S_HEAD_PLAY_REC: song.rec = 1u << song.sel; go_home(); break;
    case S_HEAD_REC_OTHER: song.rec = 1u << ((song.sel + 2u) % NTRK); go_home(); break;
    case S_HEAD_BPM_TURN: song.g[G_BPM] = 128; ui.roll_bpm = 128; ui.bpm_t = 40; go_home(); break;
    case S_HEAD_BPM_LOCK: ui_prefs |= PREF_BPM_LOCK; go_home(); break;
    case S_HEAD_BPM_LOCKED: ui_prefs |= PREF_BPM_LOCK; go_home(); ui_message("BPM LOCKED"); break;
    case S_HEAD_GLO_TURN: ui_prefs |= PREF_BPM_LOCK; go_home(); ui.layer = LAYER_GLO; ui.bpm_t = 40; break;
    case S_HEAD_DOWNBEAT: clk_step = 1; song.rec = 1u << song.sel; go_home(); break;
    case S_HEAD_BEAT_2: clk_step = 5; song.rec = 1u << song.sel; go_home(); break;
    case S_HEAD_PROJECT: song.playing = 0; project_save(1); TSEL->p[P_LEVEL]--; fm1_ms += 300u; go_title("ENV"); ui.msg_t = 0; break;   /* ((U3,
                                                     * A2) project B, changed since it was saved: the dot) */
    case S_DRUM: drum(0); go_page(GR_ROLL); ui.cursor = 4; ui.lane = 1; trk[3].seq_idx = 9; break;
    case S_DRUM_HAND: drum(1); go_page(GR_ROLL); ui.lane = 5; ui.cursor = 7; break;
    case S_DRUM_CYM: drum(2); go_page(GR_ROLL); ui.lane = 7; break;
    case S_MIXER:
        go_page(GR_TRK);
        trk[0].p[P_LEVEL] = 100; trk[1].p[P_LEVEL] = 84; trk[2].p[P_LEVEL] = 64; trk[3].p[P_LEVEL] = 110;
        trk[0].p[P_PAN] = -20; trk[1].p[P_PAN] = 24; trk[3].p[P_PAN] = -4; trk[1].p[P_REV] = 80;
        trk[2].p[P_MUTE] = 1; trk[3].p[P_MUTE] = 1; song.rec = 2u | 8u; trk[0].peak = 9000;
        break;
    case S_SIX_MIXER:                            /* ((Skiff phase 6) the same, the last track but one selected with */
        go_page(GR_TRK);                         /* T1's mix: design/mock_p6.py mixer, mixer_large) */
        trk[0].p[P_LEVEL] = 100; trk[1].p[P_LEVEL] = 84; trk[2].p[P_LEVEL] = 64; trk[3].p[P_LEVEL] = 110;
        trk[1].p[P_PAN] = 24; trk[3].p[P_PAN] = -4; trk[1].p[P_REV] = 80;
        trk[2].p[P_MUTE] = 1; trk[3].p[P_MUTE] = 1; song.rec = 2u | 8u;
        sel_set(NTRK - 2u); TSEL->p[P_LEVEL] = 100; TSEL->p[P_PAN] = -20; TSEL->peak = 9000;
        break;
    case S_MIXER_PAN:                            /* PAN just turned, the ends of each knob, OFF, armed while stopped */
        go_page(GR_TRK); song.playing = 0; sel_set(1);
        trk[0].p[P_LEVEL] = 127; trk[1].p[P_LEVEL] = 0; trk[2].p[P_LEVEL] = 1; trk[3].p[P_LEVEL] = 104;
        trk[0].p[P_PAN] = -64; trk[1].p[P_PAN] = 63; trk[2].p[P_PAN] = 0; trk[3].p[P_PAN] = 1;
        trk[0].p[P_REV] = 127; trk[2].p[P_REV] = 1; trk[3].p[P_MUTE] = 1;
        song.rec = 1u | 8u; ui.hot_col = 3; ui.hot_t = 30;
        break;
    case S_ENV: go_title("ENV"); ui.hot_col = 2; ui.hot_t = 30; break;
    case S_MOD_ENV: TSEL->p[P_ED_PIT] = -8; mod_ui_route = 4; go_title("MOD"); break;   /* ((2.0, D 1A) ENV DEST's: the
                                                          * ENV's routes on MOD, its PITCH picked) */
    case S_LFO: go_title("LFO"); break;
    case S_MOD: TSEL->p[P_M1SRC] = 1; TSEL->p[P_M1DST] = 2; TSEL->p[P_M1AMT] = 40; TSEL->p[P_M2SRC] = 6;
        TSEL->p[P_M2DST] = 14; TSEL->p[P_M2AMT] = -64; mod_ui_route = MOD_SLOT0 + 1u; go_title("MOD"); break;
    case S_FX: go_title("FX"); break;
    case S_SLICER: TSEL->p[P_SLCR] = 1; go_title("SLICER"); break;
    case S_DLY: go_page(GR_DELAY); break;   /* ((U3, N4) GLO's, was FX > DLY) */
    case S_SCL: TSEL->p[P_SCALE] = 2; go_title("SCALE"); break;
    case S_CHORD:                                    /* A minor DIA7, the last chord on B: Bm7b5 */
    case S_CHORD_WIDE:                               /* A harmonic minor DIA7 +OCT on G#: G#dim7 over three octaves */
    case S_CHORD_STRUM: case S_CHORD_STRUM_ALT: {    /* ((2.5, the user's 7B) S_CHORD's with STRUM 40 ms: DOWN, ALT */
        uint8_t out[CHORD_MAX];
        int wide = s == S_CHORD_WIDE;
        TSEL->p[P_VOICE] = V_POLY; TSEL->p[P_ROOT] = 9; TSEL->p[P_SCALE] = wide ? 7 : 2;
        TSEL->p[P_CHRD] = CH_DIA7; TSEL->p[P_VOIC] = wide ? VC_BASS : VC_CLOSE;
        if (s == S_CHORD_STRUM || s == S_CHORD_STRUM_ALT) {
            TSEL->p[P_STRUM] = 40;
            TSEL->p[P_SDIR] = s == S_CHORD_STRUM_ALT ? 2 : 0;
        }
        chord_build(TSEL, wide ? 68u : 71u, out);
        go_title("CHORD"); ui.hot_col = s == S_CHORD_STRUM_ALT ? 3 : s == S_CHORD_STRUM ? 2 : 0; ui.hot_t = 30;
        break;
    }
    case S_CHORD_OFF: go_title("CHORD"); break;
    case S_CHORD_KIT: eng(ENGI_DRUM); TSEL->p[P_CHRD] = CH_DIA3; go_title("CHORD"); break;
    case S_ARP: go_title("ARP"); break;
    case S_MOD_GRID:                                 /* (2.0, D 1A) MOD as design/mockups/v2_mod.png 1A: LFO DEST's and
                                                      * ENV DEST's amounts in the grid, the matrix's two slots, LFO to
                                                      * CUT picked and its AMOUNT just turned */
        TSEL->p[P_LD_PIT] = 6; TSEL->p[P_LD_FLT] = 29; TSEL->p[P_LD_AMP] = 25; TSEL->p[P_ED_PIT] = -8;
        TSEL->p[P_M1SRC] = 1; TSEL->p[P_M1DST] = 2; TSEL->p[P_M1AMT] = 40; TSEL->p[P_M2SRC] = 6;
        TSEL->p[P_M2DST] = 14; TSEL->p[P_M2AMT] = -64;
        mod_ui_route = 1; go_title("MOD"); ui.hot_col = 3; ui.hot_t = 30;
        break;
    case S_VOICE2:                                   /* POLY: two voices sounding, the third next */
    case S_VOICE2_UNI:                               /* UNI: DETUNE's spread */
        TSEL->p[P_VOICE] = s == S_VOICE2 ? V_POLY : V_UNISON; TSEL->p[P_DETUNE] = 40; TSEL->p[P_GLIDE] = 0;
        TSEL->v[0].active = TSEL->v[1].active = 1; TSEL->rr = 2;
        go_title("VOICE 2");
        break;
    case S_ARP_ON:                                   /* C E G held, UP over 2 octaves .. */
    case S_ARP2:                                     /* .. CHANCE 80 % just turned, SWING */
        TSEL->p[P_AMODE] = 1; TSEL->p[P_AOCT] = 2;
        TSEL->held[0] = 60; TSEL->held[1] = 64; TSEL->held[2] = 67; TSEL->nheld = 3;
        if (s == S_ARP2) {
            TSEL->p[P_APROB] = 100; TSEL->p[P_ASWING] = 40;
            go_title("ARP 2"); ui.hot_col = 1; ui.hot_t = 30;
        } else
            go_title("ARP");
        break;
    case S_EDIT_FLT: TSEL->p[P_E5] = 100; go_title("EDIT 2"); ui.hot_col = 1; ui.hot_t = 30; break;
    case S_GLOBAL_SWING: song.g[G_SWING] = 60; go_title("GLOBAL"); ui.hot_col = 1; ui.hot_t = 30; break;
    case S_VOICE_GLIDE: TSEL->p[P_GLIDE] = 60; go_title("VOICE"); ui.hot_col = 1; ui.hot_t = 30; break;
    case S_LFO_RUN:                                  /* (Skiff) the LFO 1.4 s after a note: FADE's rise, RATE's cycles */
        TSEL->p[P_LRATE] = 56; TSEL->p[P_LFADE] = 60; TSEL->lfo_t = LFO_WIN * 7u / 10u;
        go_title("LFO");
        break;
    case S_HOME_SCOPE:                               /* (Skiff N8) HOME tapped on HOME: the scope, a note in it (441 Hz
                                                      * and two harmonics, as audio.c would have left it) */
        for (uint32_t i = 0; i < SCOPE_N; i++)
            scope_buf[i] = (int16_t)(12000.0 * sin(6.2831853 * i / 100.0) + 4500.0 * sin(6.2831853 * i / 50.0 + 0.7) +
                                     1800.0 * sin(6.2831853 * i / 33.3 + 1.9));
        scope_w = 0;
        ui.home = 1;
        ui.home_scope = 1;
        break;
    case S_HOME_SCOPE_PLAY: {                        /* (2.5) .. the tracks playing, loud to silent (T5 muted): QUARK's
                                                      * notes (T1's flying out, T3's chord held, T2's released and
                                                      * fading), CRYPT's creatures, SKIFF's sea */
        static const int32_t PK[NTRK] = {30000, 12000, 6000, 1500, 20000, 0};
        static const struct { uint8_t k, i, stage; int32_t env; uint16_t ms; } V[] = {
            {0, 0, 2, 1 << 24, 60}, {2, 0, 2, 1 << 24, 900}, {2, 1, 2, 1 << 24, 900}, {2, 2, 2, 1 << 24, 900},
            {1, 0, 3, 1 << 20, 1500}, {4, 0, 2, 1 << 24, 300}};
        for (uint32_t k = 0; k < NTRK; k++)
            trk[k].peak = PK[k];
        trk[4].p[P_MUTE] = 1;
        for (uint32_t n = 0; n < NELEM(V); n++) {
            voice_t *v = &trk[V[n].k].v[V[n].i];
            v->active = 1; v->gate = V[n].stage < 3u; v->stage = V[n].stage; v->env = V[n].env; v->note = 57;
            v->age = 100u + n;
            scd.id[V[n].k][V[n].i] = (uint16_t)v->age;
            scd.t0[V[n].k][V[n].i] = (uint16_t)(fm1_ms - V[n].ms);
        }
        scd.last = fm1_ms;
        ui.home = 1;
        ui.home_scope = 1;
        break;
    }
    case S_SHIFT_ENV:                                /* (Skiff U5, A1) HOME held: SHIFT's map of ENV, STEP, HOME */
    case S_SHIFT_STEP:
    case S_SHIFT_HOME:
    case S_SHIFT_SONG:                               /* ((2.5) SONG's: + PLAY FROM HERE, + EDIT CLEAR) */
        if (s == S_SHIFT_ENV) go_title("ENV");
        else if (s == S_SHIFT_STEP) go_page(GR_ROLL);
        else if (s == S_SHIFT_SONG) { song_lists(0); go_page(GR_SONG); }
        else ui.home = 1;
        ui.shift = 1;
        break;
    case S_HINT_FREE: go_home(); ui_message("SHIFT + SAVE: FREE TAKE"); ui.msg_t = 130; break;   /* ((2.5) once, free_hint) */
    case S_KIT_TOO: {                               /* (2.8, #172) DEEP KIT browsed on T2 while T1 plays DRUM-X: */
        static dx_lane_t keep[DV_NLANE];            /* said (the project's kit put back after: the screens after) */
        memcpy(keep, dx_kit, sizeof keep);
        sel_set(0); eng(ENGI_DRUMX); sel_set(1); eng(ENGI_DRUMX); go_page(GR_BROWSE);
        apply_preset(3u);
        memcpy(dx_kit, keep, sizeof keep);
        break;
    }
    case S_VOICE: go_title("VOICE"); break;
    case S_GLOBAL: go_title("GLOBAL"); break;
    case S_CHORUS: go_title("CHORUS"); break;   /* ((U3, N4) GLO's; SYSTEM gone, R2) */
    case S_EDIT_ANALOG: go_title("EDIT 1"); break;
    case S_EDIT_DIGITAL: eng(E_FM); go_title("EDIT 1"); break;
    case S_OP_ENV: eng(1); go_title("OP1 ENV"); break;
    case S_EDIT_WHEEL: eng(7); go_title("EDIT 1"); ui.hot_col = 1; ui.hot_t = 30; break;
    case S_EDIT_SAMPLE: {
        uint32_t i;
        eng(4); go_title("EDIT 1"); last_note = 60;
        for (i = 0; i < 4000u && !sample_wave.ready; i++) sample_wave_tick(TSEL);
        break;
    }
    case S_EDIT_GRAIN: eng(8); go_title("EDIT 2"); break;
    case S_EDIT_PHYS: eng(9); go_title("EDIT 1"); break;
    case S_ALG1: case S_ALG2: case S_ALG3: case S_ALG4: case S_ALG5: case S_ALG6: case S_ALG7: case S_ALG8:
        eng(1); TSEL->p[P_E0] = (int16_t)(s - S_ALG1);      /* the 8 DIGITAL charts; FB on the odd ones, IDX high .. 0 */
        TSEL->p[P_E6] = (s - S_ALG1) & 1 ? 40 : 0; TSEL->p[P_E4] = (int16_t)((S_ALG8 - s) * 18);
        go_title("EDIT 2"); break;
    case S_OP_LEVEL: eng(1); TSEL->p[P_E0] = 1; TSEL->p[P_FM4_LEVEL] = 0; go_title("OP LEVEL");   /* op 4 silent, op 3 hot */
        ui.hot_col = 2; ui.hot_t = 30; break;
    /* FM6's algorithm charts: 1 as it is; 5 with FB +3 just turned; 22 on EDIT 2, DTUN just turned (the carriers);
     * 32 with operator 6 at output level 0, MLVL just turned (no routes: nothing in ACCENT but nothing either) */
    case S_FM6_ALG1: eng(ENGI_FM6); TSEL->p[P_E0] = 1; go_title("EDIT 1"); break;
    case S_FM6_ALG5: eng(ENGI_FM6); TSEL->p[P_E0] = 5; TSEL->p[P_E1] = 3; go_title("EDIT 1"); ui.hot_col = 1; ui.hot_t = 30; break;
    case S_FM6_ALG22: eng(ENGI_FM6); TSEL->p[P_E0] = 22; TSEL->p[P_E6] = 40; go_title("EDIT 2"); ui.hot_col = 2; ui.hot_t = 30; break;
    case S_FM6_ALG32:
        eng(ENGI_FM6); TSEL->p[P_E0] = 32; fm6_patch[song.sel][FP_OL] = 0; fm6_pgen[song.sel]++;   /* (op 6: the patch's first) */
        go_title("EDIT 1"); ui.hot_col = 2; ui.hot_t = 30;
        break;
    case S_CONFIRM_SEQ: ui.confirm = CF_CLEAR_SEQ; ui.confirm_trk = 2; break;
    case S_CONFIRM_PROJ: ui.confirm = CF_OVR_PROJ; ui.confirm_trk = 0; break;
    case S_CONFIRM_LOAD: ui.confirm = CF_LOAD_PROJ; ui.confirm_trk = 1; break;   /* (U1) */
    case S_CONFIRM_USER: song.playing = 0; up_store(6, "A VERY LONG SOUND NAME"); ui.confirm = CF_OVR_USER; ui.confirm_trk = 6; break;
    case S_CONFIRM_MOTION: ui.confirm = CF_CLEAR_MOTION; ui.confirm_trk = 3; break;
    case S_CONFIRM_ERASE: song.playing = 0; up_store(6, "A VERY LONG SOUND NAME"); ui.confirm = CF_ERASE_USER; ui.confirm_trk = 6; break;
    case S_CONFIRM_INIT: ui.confirm = CF_INIT_SOUND; ui.confirm_trk = 0; break;     /* (the longest action: INITIALIZE) */
    case S_CONFIRM_INIT_DX:                         /* (Skiff phase 7) on DRUM-X: and the DRUM-X kit */
        sel_set(3); eng(ENGI_DRUMX); ui.confirm = CF_INIT_SOUND; ui.confirm_trk = 3; break;
    case S_TAKE_BOX:                                /* Skiff BLOCKS: the TAKE box over HOME (ui_take.c) */
        take_box.trk = 1; take_box.gen++; take_box.kind = 0; ui.take_t = TB_FRAMES;   /* ((U2) kind: not an undo box left over) */
        str_cpy(take_box.title, "TAKE KEPT", sizeof take_box.title);
        str_cpy(take_box.line, "14 NOTES, 3 KNOB MOVES", sizeof take_box.line);
        break;
    case S_UNDO_BOX:                                /* the undo box, its longest name, both ways open */
        take_box.trk = 2; take_box.gen++; take_box.kind = 1; ui.take_t = UNDO_WIN;
        str_cpy(take_box.title, "REDO LANE REVERSE", sizeof take_box.title);
        str_cpy(take_box.line, "2 OF 8 UNDONE", sizeof take_box.line);
        undo_n = 8; undo_back = 2;
        break;
    case S_CHANCE_FLAM: go_page(GR_FEEL); my_steps(TSEL); step_set_rflam(&TSEL->step[0], 5); nsel.view = 1; ui.hot_col = 1; ui.hot_t = 30; break;
    case S_POOL:                                    /* (Skiff phase 5) SAVE > PATTERNS, the pool view, as the mockup:
                                                     * 23 picked (nothing uses it), CLEAR just turned; its dialog */
    case S_CONFIRM_POOL:
    case S_POOL_EMPTY: case S_POOL_UNUSED: case S_CONFIRM_EMPTY:   /* ((2.0, #46) KNOB 4's ACTION: EMPTY on 21 (four
                                                     * entries use it), CLEAR UNUSED (17 23 33); EMPTY's dialog */
        pool_lists();
        go_page(GR_BANK);
        if (s == S_POOL_EMPTY || s == S_CONFIRM_EMPTY) { ui.bslot = 20; ui.bact = BA_EMPTY; }
        if (s == S_POOL_UNUSED) ui.bact = BA_UNUSED;
        if (s == S_POOL || s == S_POOL_EMPTY || s == S_POOL_UNUSED) { ui.hot_col = 3; ui.hot_t = 30; }
        else if (s == S_CONFIRM_EMPTY) { ui.confirm = CF_EMPTY_BANK; ui.confirm_trk = ui.bslot; }
        else { ui.confirm = CF_ERASE_BANK; ui.confirm_trk = ui.bslot; }
        break;
    case S_DUCK:                                    /* (Skiff) FX > DUCK: T1 under T4's kicks (four a bar: drum()), */
    case S_DUCK_OFF:                                /* DEPTH and REL their defaults (76 %, 199 ms); OFF: the empty box */
        drum(0);
        sel_set(0);
        TSEL->p[P_DKSRC] = s == S_DUCK ? 4 : 0;
        go_title("DUCK");
        break;
    case S_TILES:                                   /* (Skiff) the tiles ((2.0) FEEL's), as the mockup: notes on 1 3 5 */
    case S_TILES_BAR2:                              /* 6 9 11 14 16, 5 the cursor, 3 and 14 a chance, 9 a chord, 10 a tie, */
        {                                           /* 6 a lock, step 10 playing; BAR2: LEN 32, the cursor on 21 (bar 2) */
            static const uint8_t NT[16] = {36, 0, 36, 0, 39, 31, 0, 0, 36, 0, 34, 0, 0, 48, 0, 43};
            track_t *tk = &trk[0];
            uint32_t k;
            sel_set(0);
            for (k = 0; k < 32u; k++)
                tk->step[k] = NT[k % 16u] ? (step_t){{NT[k % 16u]}, 1, ST_NOTE, 0, 96} : (step_t){{0}, 0, ST_REST, 0, 96};
            tk->step[9] = (step_t){{0}, 0, ST_TIE, 0, 96};
            tk->step[8].note[1] = 43; tk->step[8].note[2] = 46; tk->step[8].n = 3;
            step_set_chance(&tk->step[2], 75); step_set_chance(&tk->step[13], 50);
            motion_set_lock(tk, 5, P_SGATE, 32);
            tk->seq_idx = 9;
            go_page(GR_FEEL);
            if (s == S_TILES_BAR2) { tk->p[P_SLEN] = 32; cursor_set(20); } else cursor_set(4);
            ui.hot_col = 0; ui.hot_t = 30;
        }
        break;
    case S_TILES_DRUM: sel_set(3); go_page(GR_FEEL); ui.cursor = 4; ui.lane = 1; trk[3].seq_idx = 9; break;
    case S_SONG:                                    /* (Skiff phase 5) SEQ > SONG as the mockup: stopped, ENTRY turned; */
    case S_SONG_PLAYING:                            /* playing, SONG ON: each track's next outlined; KNOB 2 on COPY: */
    case S_SONG_COPY:                               /* OCT+ makes 17, a copy of 06, for C */
    case S_SONG_CLEAR:                              /* ((U2) KNOB 2's last: CLEAR, OCT+ its dialog) */
        song_lists(s == S_SONG_PLAYING);
        if (s == S_SONG_COPY) {                     /* ((2.0, #34) 04 and 08 free: 06's copy is 08, not 04) */
            pool_put(3u, 0);
            pool_put(7u, 0);
        }
        go_page(GR_SONG);
        ui.hot_col = s >= S_SONG_COPY ? 1 : 0; ui.hot_t = 30;
        if (s >= S_SONG_COPY) { sg.pick = s == S_SONG_COPY ? SPICK_COPY : SPICK_CLEAR; sg.pick_at = 1u + 1u * 16u + 2u; }
        break;
    case S_SONG_ONCE:                               /* ((2.0, #47) playing, KNOB 4 turned to ONCE) */
        song_lists(1);
        lists.song = SONG_ONCE;
        go_page(GR_SONG);
        ui.hot_col = 3; ui.hot_t = 30;
        break;
    case S_SONG_NEW:                                /* ((2.0, #32, #33) KNOB 2 on F (empty): NEW, 22; on C: COPY+, */
    case S_SONG_COPYP:                              /* 06's copy (22) to F, after C D E */
        song_lists(0);
        go_page(GR_SONG);
        sg.entry = s == S_SONG_NEW ? 5 : 2;
        sg.pick = s == S_SONG_NEW ? SPICK_NEW : SPICK_COPYP;
        sg.pick_at = (uint8_t)(1u + 1u * 16u + sg.entry);
        ui.hot_col = 1; ui.hot_t = 30;
        break;
    case S_SONG_CHAIN:                              /* ((2.0, #44) T2's C on CHAIN into D (the join sheet's); A and B on */
    case S_SONG_CHAIN3:                             /* CHAIN, C 2x (3A's): KNOB 3 just turned; ((the chain sheet's A, */
    case S_SONG_CHAINS:                             /* design/mock_v2_chainmark.py) its screen: T1's A-B and C-D side by */
    case S_SONG_CHAIN_COPY:                         /* side, T4's C-E too; KNOB 2 on COPY+: A-C's copies to F-H) */
        song_lists(0);
        go_page(GR_SONG);
        if (s == S_SONG_CHAIN) {
            lists.ent[1][2][1] = REPS_CHAIN;
        } else {
            lists.ent[1][0][1] = lists.ent[1][1][1] = REPS_CHAIN;
            sg.entry = 0;
        }
        if (s == S_SONG_CHAINS)
            lists.ent[0][0][1] = lists.ent[0][2][1] = lists.ent[3][2][1] = lists.ent[3][3][1] = REPS_CHAIN;
        ui.hot_col = 2; ui.hot_t = 30;
        if (s == S_SONG_CHAIN_COPY) {
            sg.pick = SPICK_COPYP;
            sg.pick_at = 1u + 1u * 16u;
            ui.hot_col = 1;
        }
        break;
    case S_NOTES_CHAIN: {                           /* ((2.0, #44) NOTES on T1's B (02), the second of A-B: 64 steps
                                                     * each, the cursor on B's 7th (ROLL_ACID's): step 71 of 128 */
        static uint8_t r[BK_REC];
        roll_scene(S_ROLL_ACID);
        lists_clear();
        TSEL->p[P_SLEN] = 64;
        if (bk_pack(r, TSEL)) {
            pool_put(0, r);
            pool_put(1, r);
        }
        lists.ent[0][0][0] = 1;
        lists.ent[0][0][1] = REPS_CHAIN;
        lists.ent[0][1][0] = 2;
        lists.cur[0] = 1;
        trk_pid[0] = 2;
        break;
    }
    case S_LANE_MIX:                                /* ((2.0, #36, 1A) LANE MIX as the mockup's (design/mock_v2_feats.py): */
    case S_LANE_MIX_DX: {                           /* the kit spread out, SD picked, its PAN turned; DRUM-X on T6 */
        static const int8_t PANS[8] = {0, -20, 12, -36, -48, 40, 24, 0};
        uint32_t i;
        if (s == S_LANE_MIX) {
            drum(0);
            ui.lane = 1;
        } else {
            sel_set(NTRK - 1u);
            eng(ENGI_DRUMX);
            dx_ui_lane = DV_SNARE;
        }
        dx_ui_seen = last_note;                     /* (no key struck since: the lane stays) */
        dx_ui_hits = last_hits;
        for (i = 0; i < 8u; i++)
            TSEL->p[P_LPAN0 + i] = PANS[i];
        TSEL->p[P_LN0 + 4] = 90;                    /* (OP HAT lower) */
        go_title("LANE MIX");
        ui.hot_col = 2; ui.hot_t = 30;
        break;
    }
    case S_FOLLOW:                                  /* ((2.1) SCL > FOLLOW on T1, following T2: its chord F/A (A C F); */
    case S_FOLLOW_SCALE:                            /* KEY by ROOT (F: +5), SCALE by LOW (A: -2 steps), FIT (to A C F); */
    case S_FOLLOW_FIT:                              /* OFF; T2 with no chord yet) */
    case S_FOLLOW_OFF:
    case S_FOLLOW_WAIT:
        sel_set(0);
        set_engine_of(&trk[0], 0);
        set_engine_of(&trk[1], 0);
        TSEL->p[P_FOLLOW] = s == S_FOLLOW_OFF ? 0 : 2;
        TSEL->p[P_FMODE] = s == S_FOLLOW_SCALE ? FM_SCALE : s == S_FOLLOW_FIT ? FM_FIT : FM_KEY;
        TSEL->p[P_FNOTE] = s == S_FOLLOW_SCALE ? FN_LOW : FN_ROOT;
        TSEL->p[P_SCALE] = 1;
        if (s != S_FOLLOW_WAIT) {
            fol_step(&trk[1], (const uint8_t[]){57, 60, 65}, 3u);
        }
        go_title("FOLLOW");
        ui.hot_col = s == S_FOLLOW_SCALE ? 1 : s == S_FOLLOW_FIT ? 1 : 0; ui.hot_t = 30;
        break;
    case S_DLY_MONO:                                /* ((2.5) GLO > DELAY, PRESETS turned: its MODE MONO, PING (dly: */
    case S_DLY_PING:                                /* STEREO, a new project's) */
        song.g[G_DMODE] = s == S_DLY_MONO ? DM_MONO : DM_PING;
        go_page(GR_DELAY);
        break;
    case S_FX_DELAY:                                /* ((2.5, the user's 1A) FX > DELAY: SEND and the bus's TIME FEEDBACK */
    case S_FX_REVERB:                               /* COLOR, PRESETS' MODE its card; FX > REVERB: SEND TYPE SIZE DAMP; */
    case S_FX_SENDS:                                /* FX with the same sends (DELAY 70 %, REVERB 55 %) */
        TSEL->p[P_DLY] = 89;
        TSEL->p[P_REV] = 70;
        song.g[G_RTYPE] = 2;
        go_page(s == S_FX_REVERB ? GR_FXREV : s == S_FX_SENDS ? GR_FX : GR_FXDLY);
        ui.hot_col = 0; ui.hot_t = 30;
        break;
    case S_FREE_TAKE:                               /* ((2.5) a FREE TAKE's picker (ui_take.c) on T1: a riff played */
    case S_FREE_TAKE_TURNED: {                      /* stopped at 97 BPM, twice (T2 has notes: TEMPO KEEP); turned: */
        static const uint8_t POS[7] = {0, 3, 6, 8, 10, 12, 14}, NT[7] = {48, 51, 55, 58, 55, 51, 53};   /* KNOB 1 to
                                                     * the next guess, PLAY listening */
        uint32_t bar, i;
        sel_set(0);
        song.playing = 0;
        track_defaults_steps(TSEL);
        free_n0 = free_n;
        for (bar = 0; bar < 2u; bar++)
            for (i = 0; i < 7u; i++) {
                uint32_t at = 100000u + (uint32_t)((bar * 16u + POS[i]) * 154.64 + 20.0);
                fm1_ms = at;
                input_on(TSEL, NT[i], 100);
                fm1_ms = at + 90u;
                input_off(TSEL, NT[i]);
            }
        take_commit(0);
        if (s == S_FREE_TAKE_TURNED) {
            fr_knob(0, 1);
            song.playing = 1;
            TSEL->seq_idx = 9;
        }
        break;
    }
    case S_SONG_SOUND:                              /* ((2.0, #30, 2A) entries with a sound: T1 A, T2 A C D, T4 E, T6 C */
    case S_SONG_SOUNDS: {                           /* (corners cut); T2 on STRINGS: KNOB 2 at SOUND on C (OCT+: SET
                                                     * SOUND STRINGS); no pick: C's sound named */
        static const uint8_t M[6][2] = {{0, 0}, {1, 0}, {1, 2}, {1, 3}, {3, 4}, {5, 2}};
        uint32_t i;
        song_lists(0);
        set_engine_of(&trk[1], 0);
        apply_preset_to(&trk[1], 11);               /* (STRINGS) */
        for (i = 0; i < 6u; i++)
            if (s == S_SONG_SOUNDS || i != 2u) {
                lists.snd[M[i][0]][M[i][1]][0] = 1;   /* (ANALOG's) */
                lists.snd[M[i][0]][M[i][1]][1] = (uint8_t)(i == 2u ? 11u : i);
            }
        go_page(GR_SONG);
        sg.entry = 2;
        if (s == S_SONG_SOUND) {
            sg.pick = SPICK_SOUND;
            sg.pick_at = 1u + 1u * 16u + 2u;
        }
        ui.hot_col = s == S_SONG_SOUND ? 1 : 0; ui.hot_t = 30;
        break;
    }
    case S_CONFIRM_ENTRY:                           /* EDIT on C: 06 stays (E uses it), T2 on C goes empty; on D: 07 */
    case S_CONFIRM_ENTRY_LAST:                      /* goes too */
        song_lists(0);
        go_page(GR_SONG);
        sg.entry = s == S_CONFIRM_ENTRY ? 2 : 3;
        ui.confirm = CF_CLEAR_ENTRY; ui.confirm_trk = sg.entry;
        break;
    case S_STEP_MARK: {                             /* ((2.0) FEEL) the header says which pattern (C, 06, 2 entries) */
        static const uint8_t NT[16] = {36, 0, 36, 0, 39, 31, 0, 0, 36, 0, 34, 0, 0, 48, 0, 43};
        song_lists(0);
        for (uint32_t k = 0; k < 16u; k++)
            TSEL->step[k] = NT[k] ? (step_t){{NT[k]}, 1, ST_NOTE, 0, 96} : (step_t){{0}, 0, ST_REST, 0, 96};
        step_set_chance(&TSEL->step[4], 75);
        TSEL->p[P_SLEN] = 16;
        go_page(GR_FEEL); cursor_set(4); ui.hot_col = 0; ui.hot_t = 30;
        break;
    }
    /* (Skiff phase 6) the screens of design/mock_p6.py: the last track but one selected (with six T5: the four shown
     * T2..T5, the scroll bar's thumb one down) */
    case S_SIX_HOME: song.octave = 2; song.rec = 1; usb.config = 1; sel_set(NTRK - 2u); break;
    case S_SIX_SONG:                                /* (SEQ > SONG playing, SONG ON: entry B picked) */
        song_lists(1); go_page(GR_SONG); sel_set(NTRK - 2u); sg.entry = 1; break;
    case S_SONG_REST:                               /* (#28) RESTs: T3 starts two passes later (on its A, the REST, */
    case S_SONG_REST_PICK:                          /* picked; B staged), T4 and T6 end sooner; stopped, T2's G: KNOB 2 */
        song_lists(s == S_SONG_REST);               /* turned to REST, OCT+ SET REST */
        memmove(lists.ent[2][1], lists.ent[2][0], 2u * 2u);
        lists.ent[2][0][0] = PAT_REST; lists.ent[2][0][1] = 1;
        lists.ent[3][6][0] = PAT_REST; lists.ent[3][6][1] = 1;
        lists.ent[5][4][0] = PAT_REST; lists.ent[5][4][1] = 3;
        lists.cur[2] = 0; trk_pid[2] = 0; launch_q[2].slot = 1;
        go_page(GR_SONG);
        if (s == S_SONG_REST) {
            sel_set(2); sg.entry = 0;
        } else {
            sg.entry = 6; sg.pick = PAT_REST; sg.pick_at = 1u + 1u * 16u + 6u; ui.hot_col = 1; ui.hot_t = 30;
        }
        break;
    case S_FM_TONE:                                 /* (FM6 LAB) EDIT > OPERATOR and ALL OPS as the mockup's */
    case S_FM_ENV:                                  /* (design/mock_fm6.py, D): TINE EP's OP4 (TONE, OUTPUT turned; */
    case S_FM_KEYS:                                 /* ENV 1, RATE 2 turned); OP2 softer up the keys (R DEPTH 40 */
    case S_FM_ALGO:                                 /* -LIN); ALGO with OP4 picked; BRASS's pitch envelope (PITCH 1) */
    case S_FM_PITCH:                                /* and its LFO (FADE); INIT's bare sine */
    case S_FM_LFO:
    case S_FM_INIT: {
        static const uint8_t HOT[7] = {0, 2, 2, 0, 1, 2, 0xFF}, OP[7] = {3, 3, 1, 3, 0, 0, 0};
        static const uint8_t WIN[7] = {FMW_TONE, FMW_ENV1, FMW_KEYS, FMW_ALGO, FMW_PITCH1, FMW_LFO, FMW_TONE};
        uint32_t i = s - S_FM_TONE, tr = trk_index(TSEL);
        uint8_t v[FP_SIZE + 1u];
        eng(ENGI_FM6);
        if (s == S_FM_PITCH || s == S_FM_LFO)
            apply_preset_to(TSEL, 3);               /* BRASS */
        memcpy(v, fm6_patch[tr], sizeof v);
        if (s == S_FM_KEYS) {
            v[(5u - 1u) * FP_OP + FP_RD] = 40;
            v[(5u - 1u) * FP_OP + FP_RC] = 0;
        }
        if (s == S_FM_INIT)
            fm6_unpack(FM6_INIT, v);
        fm6_set_patch(tr, v);
        fm6_adopt(tr);
        fm_ui[0] = OP[i];
        go_title(i < 3u || s == S_FM_INIT ? "OPERATOR" : "ALL OPS");
        fm_ui[i < 3u || s == S_FM_INIT ? 1 : 2] = WIN[i];
        ui.hot_col = HOT[i] & 3u; ui.hot_t = HOT[i] == 0xFFu ? 0 : 30;
        break;
    }
    case S_DX_SOUND:                                /* (Skiff phase 8) EDIT > SOUND, DRUM-X's sheet on track 6 as the */
    case S_DX_SOUND2:                               /* mockup's (design/mock_p8.py): the snare, its PTCH B turned; its */
    case S_DX_SOUND3:                               /* switches, WAVE turned; the kick's COLR LEVL DRV (DRV ON, PMOD LONG) */
        sel_set(NTRK - 1u);
        eng(ENGI_DRUMX);
        TSEL->p[P_E0] = 40;
        dx_ui_seen = last_note;
        dx_ui_hits = last_hits;
        dx_ui_lane = s == S_DX_SOUND3 ? DV_KICK : DV_SNARE;
        dx_ui_win = s == S_DX_SOUND ? 0u : s == S_DX_SOUND2 ? 3u : 2u;
        memcpy(dx_kit, DX_KIT_DEF, sizeof dx_kit);
        if (s == S_DX_SOUND3)
            dx_kit[DV_KICK].mode = (uint8_t)((dx_kit[DV_KICK].mode & ~0x60u) | DXM_LONG << 5 | DX_DRIVE);
        go_title("SOUND");
        ui.hot_col = s == S_DX_SOUND ? 1 : s == S_DX_SOUND2 ? 0 : 3; ui.hot_t = 30;
        break;
    case S_PERF_SCENES:                             /* (Skiff) PERFORM, KEYS SCENE: 1 3 5 kept, 3 recalled with its */
        song.playing = 0;                           /* patterns still to come (NEXT); the entries: A C on T1 */
        keep_as(0, 0); keep_as(0, 2);
        ent_go(0, 0); scene_store(0);
        trk[3].p[P_MUTE] = 1; scene_store(4);
        ent_go(0, 2); scene_store(2);
        ui_perf_keys = 1; ui_launch = LAUNCH_BAR;
        launch_q[0].slot = 0; launch_q[0].armed = 1;
        song.playing = 1;
        go_home(); ui.layer = LAYER_PERF;
        break;
    case S_PERF_LAYER:                              /* (Skiff) PERFORM: A F P kept (P 64 steps), C playing (saved */
    case S_SIX_PERF:                                /* last), F staged for the next bar. ((phase 6) six_perform: the */
        song.playing = 0;                           /* last track but one selected, as design/mock_p6.py perform) */
        keep_as(0, 0); keep_as(0, 5);
        TSEL->p[P_SLEN] = 64; keep_as(0, 15); TSEL->p[P_SLEN] = 16;
        keep_as(0, 2);
        for (uint32_t k = 1; k < NTRK; k++) {          /* (the other rows: T2 A B C kept, B playing; T3 A B, A; */
            static const uint8_t kept[6] = {0, 3, 2, 4, 2, 4}, last[6] = {0, 1, 0, 3, 0, 2};   /* T4 A .. D, D; */
            trk[k].step[0] = (step_t){{60}, 1, ST_NOTE, 0, 90};                                /* T5 A B, A; */
            for (uint32_t s = 0; s < kept[k]; s++)                                             /* T6 A .. D, C) */
                if (s != last[k]) keep_as(k, s);
            keep_as(k, last[k]);
        }
        ui_launch = LAUNCH_BAR;
        launch_q[0].slot = 5; launch_q[0].armed = 1;
        trk[1].p[P_MUTE] = 1; mute_arm[2] = 2;         /* (T2 muted, T3 to be: the black keys' row) */
        throw_turn(0, 0, 12);                          /* (KNOB 1 thrown: its card the accent) */
        if (s == S_SIX_PERF) {                         /* (T5's B staged, T6's MUTE to turn; scenes 1 and 5 kept) */
            sel_set(NTRK - 2u);
            launch_q[NTRK - 2u].slot = 1; launch_q[NTRK - 2u].armed = 1;
            mute_arm[NTRK - 1u] = 2;
            throw_turn(NTRK - 2u, 0, 12);
            scene_store(0); scene_store(4); scene_forget();
        }
        song.playing = 1;
        go_home(); ui.layer = LAYER_PERF;
        break;
    case S_PLAY_GATE:                               /* (Skiff) notes on 1 3 5 7, 3 its own GATE 25 % ((2.0) NOTES' LENGTH
                                                     * turned; a lock) */
        go_page(GR_ROLL); ui.cursor = 2;
        for (uint32_t k = 0; k < 8u; k += 2u) TSEL->step[k] = (step_t){{(uint8_t)(60u + k * 2u)}, 1, ST_NOTE, 0, 100};
        motion_set_lock(TSEL, 2, P_SGATE, 32);
        ui.hot_col = 2; ui.hot_t = 30; break;
    case S_PLAY_DIR:                                /* (Skiff) PING; notes on 1 3 5 7: 3 nudged +12 ((2.0) FEEL's NUDGE
                                                     * turned), 5 -20, 7 +31 */
        go_page(GR_FEEL); TSEL->p[P_DIR] = 2; ui.cursor = 2;
        for (uint32_t k = 0; k < 8u; k += 2u) TSEL->step[k] = (step_t){{(uint8_t)(60u + k * 2u)}, 1, ST_NOTE, 0, 100};
        TSEL->step[2].nudge = 12; TSEL->step[4].nudge = -20; TSEL->step[6].nudge = NUDGE_MAX;
        nsel.view = 2; ui.hot_col = 2; ui.hot_t = 30; break;
    case S_TAKE_PARTIAL:                            /* .. its longest: the log ran over, the automation full */
        take_box.trk = 3; take_box.gen++; take_box.kind = 0; ui.take_t = TB_FRAMES;
        str_cpy(take_box.title, "TAKE PARTIAL", sizeof take_box.title);
        str_cpy(take_box.line, "256 NOTES, AUTOMATION FULL", sizeof take_box.line);
        break;
    case S_MENU: ui.menu = 1; ui.menu_sel = 0; song.rec = 1; break;
    case S_MENU_SPEAKER: ui.menu = 1; ui.menu_sel = MI_LOWCUT; settings.lowcut = 2; break;
    case S_ABOUT: ui.menu = 2; ui.menu_scroll = 0; break;
    case S_ABOUT_REC: ui.menu = 2; ui.menu_scroll = 0; song.rec = 1; break;          /* the REC mark beside OCT- BACK */
    case S_ABOUT_CREDITS: ui.menu = 2; ui.menu_scroll = 360; break;
    case S_ABOUT_END: ui.menu = 2; ui.menu_scroll = (uint16_t)menu_scroll_max(); break;
    case S_UBOOT: ui.uboot = 3; break;
    /* the header's battery at each stock level (raw ADC: under 531, 531.., 561.., 591..) and on USB power */
    case S_BATT0: usb.config = 0; song.batt_raw = 500; go_home(); break;
    case S_BATT1: usb.config = 0; song.batt_raw = 540; go_home(); break;
    case S_BATT2: usb.config = 0; song.batt_raw = 570; go_home(); break;
    case S_BATT3: usb.config = 0; song.batt_raw = 600; go_home(); break;
    case S_BATT_USB: usb.config = 1; usb.suspended = 0; song.batt_raw = 500; go_home(); break;
    case S_MOTION_REC: song.rec = 1u << song.sel; go_page(GR_EVENTS); break;    /* recording into the motion */
    case S_MOTION_OFF: song.playing = 0; motion_set_enabled(TSEL, 0); go_page(GR_EVENTS); ui.ev_top = 1; ui.act = 4;
        break;                                                          /* stopped, PLAY OFF, CLEAR picked */
    case S_MOTION_CARD: {                                          /* #63: HOME, MOTION drives KNOB 1 and 3 (3 just turned) */
        const engine_t *en = ENGINES[TSEL->eng_req];
        motion_set_event(TSEL, 2, en->knob[0], TSEL->p[en->knob[0]]);
        motion_set_event(TSEL, 6, en->knob[2], TSEL->p[en->knob[2]]);
        go_home(); ui.hot_col = 2; ui.hot_t = 30;
        break;
    }
    /* the FX layer's map: held alone; REPEAT 1/16 + LPF + a mute playing with the macros turned;
     * at 72 BPM: a REPEAT 1/16 waiting for its 1/16 (shown THEME) beside TAPE STOP playing, and REPEAT 1/8
     * held, too long at that tempo (it and REVERSE dimmed) */
    case S_FX_PEEK: go_title("ENV"); ui.layer = LAYER_FX; break;
    case S_FX_HELD:                                 /* ((2.0, D 2A) the macros turned with FX held: they come back, the
                                                     * footer says how, as design/mockups/v2_mutes.png m2a) */
        go_home(); ui.layer = LAYER_FX;
        perf_held = perf_act = PF_BIT(PF_R16) | PF_BIT(PF_LPF) | PF_BIT(PF_M1 + 1);
        (void)mom_hold(&perf_k[0], 0); (void)mom_hold(&perf_k[1], 0); (void)mom_hold(&perf_k[3], 0);
        perf_k[0] = -40; perf_k[1] = 25; perf_k[3] = 30; ui.hot_col = 0; ui.hot_t = 30;
        break;
    case S_FX_WAIT:
        song.playing = 1; song.g[G_BPM] = 72; ui.layer = LAYER_FX;
        perf_held = PF_BIT(PF_R16) | PF_BIT(PF_R8) | PF_BIT(PF_TAPE); perf_act = PF_BIT(PF_TAPE);
        perf_k[2] = 100;
        break;
    case S_FX_HARM:                                 /* OCT UP playing, KNOB 4 its shimmer; OCT DN held under it */
        song.playing = 1; ui.layer = LAYER_FX;
        perf_ord[PF_ODN] = ++perf_seq; perf_ord[PF_OUP] = ++perf_seq;
        perf_held = perf_act = PF_BIT(PF_OUP) | PF_BIT(PF_ODN);
        perf_k[3] = 60; ui.hot_col = 3; ui.hot_t = 30;
        break;
    case S_REVERB: go_page(GR_REVERB); song.g[G_RTYPE] = 1; ui.hot_col = 0; ui.hot_t = 30; break;   /* TYPE: SPRING */
    case S_MENU_HOLD: ui.menu = 1; ui.menu_sel = MI_HOLD; settings_hold = 2; break;
    case S_MENU_LEDS: ui.menu = 1; ui.menu_sel = MI_LEDS; settings_leds = LEDS_INV; break;
    case S_MENU_END: ui.menu = 1; ui.menu_sel = MI_COUNT - 1u; ui_prefs = 0xFF; ui_rec_prefs = 0x2A; break;   /* the last row,
                                                     * every flag set (CLICK ON, LEVEL HIGH, COUNT-IN 2 BARS) */
    /* the MENU's tabs (1.0.5): menu DISPLAY (COLOR), menu_hold CONTROL, menu_speaker AUDIO, menu_system SYSTEM (USB
     * SERIAL); menu_slide: from DISPLAY to CONTROL with ANIM ON, the frame half way (draw) */
    case S_MENU_SYSTEM: ui.menu = 1; ui.menu_sel = (uint8_t)mtab_first(MTAB_SYSTEM); break;   /* ((Skiff 2.0) USB SERIAL, or a
                                                                                         * release's RESTORE LAST) */
    case S_MENU_SLIDE: ui.menu = 1; ui.menu_sel = MI_ACCEL; ui_prefs |= PREF_LATCH; break;
    /* the GLO SCL EDIT layers (ui_layer.c): just opened (a peek), and in use: GLO with T2 muted, T3 soloed (its key
     * held) and KNOB 1 turned; with CLK EXT (TAP dimmed); SCL at D# minor, KNOB 2 turned; EDIT on DIGITAL preset 3,
     * a favourite; a user preset; the hint after a tap */
    case S_GLO_PEEK: go_title("ENV"); ui.layer = LAYER_GLO; break;
    case S_GLO_ACTIVE:
        go_home(); ui.layer = LAYER_GLO; trk[1].p[P_MUTE] = 1; perf_solo = 4; trk[0].p[P_LEVEL] = 90;
        ui.hot_col = 0; ui.hot_t = 30;
        break;
    case S_GLO_EXT: go_home(); ui.layer = LAYER_GLO; song.g[G_CLOCK] = 1; trk[0].p[P_MUTE] = trk[3].p[P_MUTE] = 1; break;
    case S_SIX_GLO:                                 /* ((Skiff phase 6) GLO held, the last track but one selected and */
        go_home(); ui.layer = LAYER_GLO; sel_set(NTRK - 2u);   /* its SOLO held, T2 and T4 muted: design/mock_p6.py */
        trk[1].p[P_MUTE] = trk[3].p[P_MUTE] = 1; perf_solo = (uint8_t)(1u << (NTRK - 2u));    /* glo) */
        break;
    case S_SCL_PEEK: go_title("ENV"); ui.layer = LAYER_SCL; break;
    case S_SCL_ACTIVE: go_home(); ui.layer = LAYER_SCL; TSEL->p[P_ROOT] = 3; TSEL->p[P_SCALE] = 2; ui.hot_col = 1; ui.hot_t = 30; break;
    case S_EDIT_PEEK: go_title("EDIT 1"); ui.layer = LAYER_EDIT; break;
    case S_SIX_EDIT:                                /* ((Skiff phase 6) EDIT held on the last track but one (T5 with */
    case S_SIX_EDIT_SAID:                           /* six: SAMPLE, GRAIN and PHYS dimmed), PHYS pressed: said why */
        sel_set(NTRK - 2u); go_home(); ui.layer = LAYER_EDIT; ui.hot_col = 0; ui.hot_t = 30;
        if (s == S_SIX_EDIT_SAID) edit_load(ENGI_PHYS, 0);
        break;
    case S_EDIT_ACTIVE: eng(E_FM); apply_preset_to(TSEL, 2); favorite_set(E_FM, 2, 1); go_home(); ui.layer = LAYER_EDIT;
        ui.hot_col = 0; ui.hot_t = 30; break;
    case S_EDIT_USER: song.playing = 0; eng(6); up_store(6, "MY LONG TRIO NAME"); up_load(6); favorite_set(NENGINES, 6, 1);
        go_home(); ui.layer = LAYER_EDIT; break;
    case S_LAYER_HINT: go_page(GR_TRK); ui.msg_t = 0; layer_tap(LAYER_GLO); break;
    /* #83: locked open by a double tap (the lock after the header's name): EDIT and FX */
    case S_LAYER_LOCK: go_title("ENV"); ui.layer = ui.lock = LAYER_EDIT; break;
    case S_LAYER_LOCK_FX: go_title("ENV"); ui.layer = ui.lock = LAYER_FX; break;
    case S_SIX_FX: go_title("ENV"); ui.layer = ui.lock = LAYER_FX; sel_set(NTRK - 2u); break;   /* (Skiff phase 6) */
    /* 1.2 SEQ TOOLS (SEQ held on STEP): a melodic track (the sequence's tools), the DRUM grid (+ BEAT, the lane's tools,
     * the lanes; CLAP selected), a song playing (every tool dimmed: STOP TO EDIT) */
    case S_SEQ_TOOLS: go_page(GR_ROLL); ui.layer = LAYER_SEQ; break;
    case S_SEQ_TOOLS_DRUM: drum(0); go_page(GR_ROLL); ui.lane = 2; ui.layer = LAYER_SEQ; break;
    /* NAME (ui_name.c): USER SAVE prefilled; a letter cycling (RS: S, R next); 123 on a project; an empty project name
     * (the placeholder); 12 of the widest letters, the cursor past them; playing (OCT+ dim) */
    case S_NAME_USER: song.playing = 0; go_page(GR_USER); ui.uslot = 6; name_open(NK_USER_SAVE, 6); break;
    case S_NAME_TYPING:
        song.playing = 0; go_page(GR_USER); name_open(NK_USER_SAVE, 6);
        str_cpy(nm.s, "SUB BAS", sizeof nm.s); nm.len = 7; nm.cur = 6; nm.key = 9; nm.tap = 1; nm.t = fm1_ms;
        break;
    case S_NAME_123:
        song.playing = 0; go_page(GR_SLOTS); name_open(NK_PROJ_SAVE, 1);
        str_cpy(nm.s, "LIVE 2026", sizeof nm.s); nm.len = 9; nm.cur = 5; nm.num = 1;
        break;
    case S_NAME_EMPTY: song.playing = 0; go_page(GR_SLOTS); proj_name[0] = 0; name_open(NK_PROJ_SAVE, 2); break;
    case S_NAME_FULL:
        song.playing = 0; up_store(4, "PAD"); go_page(GR_USER); name_open(NK_USER_RENAME, 4);
        str_cpy(nm.s, "MWMWMWMWMWMW", sizeof nm.s); nm.len = nm.cur = 12;
        break;
    case S_NAME_PLAYING: go_page(GR_USER); name_open(NK_USER_SAVE, 6); ui_message("STOP TO SAVE"); break;
    case S_PROJECT_NAMED:
        song.playing = 0; project_save_as(0, "LOFI JAM"); project_save_as(1, "MWMWMWMWMWMW"); project_save_as(2, "");
        song.g[G_SLOT] = 2; go_page(GR_SLOTS); ui.act = 4; ui.msg_t = 0;
        break;
    case S_ROLL_EMPTY: case S_ROLL_ACID: case S_ROLL_CHORDS: case S_ROLL_TIES: case S_ROLL_LEN32: case S_ROLL_HIGH:
    case S_ROLL_LOW: case S_ROLL_WIDE: case S_ROLL_PLAYING: roll_scene(s); break;
    case S_SONG_STRIP:                              /* ((2.5, the user's 2B) HOME while a song plays: the strip under */
        song_lists(1);                              /* the header, where the song is, a notch at each entry's end */
        take_pass[1] = 2; take_p0[1] = 0; trk[1].seq_cnt = 9;
        ui.home = 1;
        break;
    case S_PROJECT_NEW:                             /* ((2.5, the user's 3A) SAVE > PROJECT's KNOB 3 on a used slot: NEW, */
    case S_PROJECT_CLEAR:                           /* CLEAR SONG */
        song.playing = 0; project_save(1); song.g[G_SLOT] = 2; go_page(GR_SLOTS); ui.msg_t = 0;
        ui.act = 3; ui.act2 = s == S_PROJECT_NEW ? 1 : 2;
        ui.hot_col = 2; ui.hot_t = 30;
        break;
    case S_CONFIRM_CLEAR_SONG:                      /* .. OCT+: its dialogs */
    case S_CONFIRM_CLEAR_TRKS:
        song.playing = 0; project_save(1); song.g[G_SLOT] = 2; go_page(GR_SLOTS); ui.msg_t = 0;
        ui.confirm = s == S_CONFIRM_CLEAR_SONG ? CF_CLEAR_SONG : CF_CLEAR_TRKS; ui.confirm_trk = 1;
        break;
    /* (Skiff 2.0, D: design/mockups/v2_notes.png) ROLL_CHORDS' chords: NOTES with steps 5..8 selected (SHIFT + PRESETS,
     * PITCH just turned); the chord on 5 with its C4 picked (its key lit); FEEL over 5..8, 5 and 7 at 1:2 (CHANCE turned) */
    case S_NOTES_RANGE: case S_NOTES_PICK: case S_FEEL_RANGE:
        roll_scene(S_ROLL_CHORDS);
        if (s == S_FEEL_RANGE) {
            go_page(GR_FEEL);
            TSEL->step[4].cond = TSEL->step[6].cond = 3;   /* (TC_NAME: 1:2) */
        }
        ui.cursor = 4;
        if (s == S_NOTES_PICK) { nsel.vp[4] = 1u << 2; nsel.picked = 1; ui.hot_col = 2; }
        else { nsel.a1 = 8; ui.hot_col = 0; }
        ui.hot_t = 30;
        break;
    case S_NOTES_OVERLAP: {                         /* (2.0, #25) E3 held eight steps under a line (A4 two), Am7 with its
                                                     * C4 held four: notes going on drawn on through the step lines */
        track_t *t;
        roll_scene(S_ROLL_EMPTY);
        t = TSEL;
        t->p[P_VOICE] = V_POLY;
        t->step[0] = (step_t){{52, 64}, 2, ST_NOTE, 0, 100};
        t->step[1] = t->step[3] = t->step[7] = (step_t){{52}, 1, ST_NOTE, 0, 0, 0, 1};
        t->step[2] = t->step[6] = (step_t){{52, 67}, 2, ST_NOTE, 0, 100, 0, 1};
        t->step[4] = (step_t){{52, 69}, 2, ST_NOTE, 0, 100, 0, 1};
        t->step[5] = (step_t){{0}, 0, ST_TIE, 0, 0};
        t->step[8] = (step_t){{57, 60, 64, 67}, 4, ST_NOTE, 0, 100};
        t->step[9] = t->step[10] = t->step[11] = (step_t){{60}, 1, ST_NOTE, 0, 0, 0, 1};
        ui.cursor = 4;
        ui.hot_t = 0;
        break;
    }
    case S_MOMENTARY:                               /* ((2.0, D 2A) design/mockups/v2_mutes.png m2a: LFO held, CUTOFF
                                                     * turned on EDIT 2: MOMENTARY said, its footer LET GO / OCT+ KEEP) */
        TSEL->p[P_E5] = 100;
        go_title("EDIT 2");
        (void)mom_hold(&TSEL->p[P_E4], 0);
        TSEL->p[P_E4] = 89;                             /* (2.4 kHz, the mockup's) */
        fm1_in.buttons |= 1u << panel.btn[B_LFO];       /* (setup() lets it go for the next) */
        ui_message("MOMENTARY");
        ui.hot_col = 0; ui.hot_t = 30;
        break;
    /* 1.1 parameter locks (ui_input.c lock_*): the roll's steps with a lock marked under them; a step held (the note
     * key of its entry) shows what KNOB 1..4 lock (HOME's: ANALOG E5 E6 ATK REL), the locked ones bright; the DRUM grid
     * with its marks over the steps; a step key held after FX (DIST CHO DLY REV, REV and DLY locked); AUTOMATION's
     * LOCK count */
    case S_ROLL_LOCKS: case S_ROLL_LOCK_HELD:
        roll_scene(S_ROLL_ACID);
        motion_set_lock(TSEL, 2, P_REV, 100); motion_set_lock(TSEL, 6, P_E4, 20); motion_set_lock(TSEL, 6, P_ATK, 90);
        motion_set_lock(TSEL, 9, P_E5, 110); motion_set_lock(TSEL, 13, P_REV, 80);
        if (s == S_ROLL_LOCK_HELD) {
            ui.plk_src = 0;
            ui.entry_open = 1;
            fm1_in.notes = 1u << 10;
            ui.hot_col = 0; ui.hot_t = 30;
        }
        break;
    case S_DRUM_LOCKS: case S_DRUM_LOCK_HELD:
        drum(0); go_page(GR_ROLL); ui.cursor = 4; ui.lane = 1; trk[3].seq_idx = 9;
        motion_set_lock(TSEL, 2, P_E1, 90); motion_set_lock(TSEL, 4, P_REV, 100); motion_set_lock(TSEL, 4, P_DLY, 70);
        motion_set_lock(TSEL, 8, P_E2, 30); motion_set_lock(TSEL, 15, P_E1, 40);
        if (s == S_DRUM_LOCK_HELD) {
            uint32_t i;
            for (i = 0; i < NPAGES && PAGES[i].graph != GR_FX; i++)
                ;
            ui.plk_src = (uint8_t)(i + 1u);
            fm1_in.notes = 1u << key_at(0, 4);
            ui.hot_col = 3; ui.hot_t = 30;
        }
        break;
    case S_MOTION_LOCKS:
        motion_set_event(TSEL, 1, P_REV, 40); motion_set_lock(TSEL, 2, P_REV, 100); motion_set_lock(TSEL, 6, P_ATK, 90);
        go_page(GR_EVENTS);
        break;
    /* 1.1.5 SEQ > AUTO LIST (ui_events.c): locks and automation events of the track, the 4th row selected, its
     * VALUE just turned; empty (+ ADD LOCK: step 5, the first knob of HOME); a DRUM track's long list, scrolled
     * (its lane levels, E names, the last row), playing */
    case S_AUTO_LIST:
    case S_AUTO_LIST_DEL:                           /* ((U2) KNOB 4 past the value's lowest: DELETE) */
        motion_set_event(TSEL, 0, P_LRATE, 70); motion_set_lock(TSEL, 2, P_REV, 100); motion_set_lock(TSEL, 2, P_ED_FLT, -30);
        motion_set_lock(TSEL, 6, P_ATK, 90); motion_set_lock(TSEL, 6, P_E4, 20); motion_set_event(TSEL, 8, P_PAN, -40);
        motion_set_lock(TSEL, 11, P_LD_FLT, 50); motion_set_lock(TSEL, 13, P_DLY, 80); motion_set_lock(TSEL, 15, P_GLIDE, 60);
        go_page(GR_EVENTS); ui.ev_row = 3; ui.hot_col = 3; ui.hot_t = 30;
        ui.ev_del = s == S_AUTO_LIST_DEL;
        break;
    case S_AUTO_LIST_ADD: ui.cursor = 4; go_page(GR_EVENTS); break;
    case S_AUTO_LIST_DRUM: {
        uint32_t i;
        drum(0); go_page(GR_ROLL);
        for (i = 0; i < 12u; i++)
            motion_set_lock(TSEL, i, i & 1u ? P_LN0 + i % 8u : P_E0 + i % 8u, 100);
        motion_set_event(TSEL, 15, P_REV, 127);
        go_page(GR_EVENTS); ui.ev_row = 13; song.playing = 1;
        break;
    }
    case S_USER_FOOT: song.playing = 0; up_store(3, "MY BASS"); ui.uslot = 3; go_page(GR_USER);   /* ((U2) KNOB 3 one */
        ui.act = 3; ui.act2 = 1; break;                                                              /* past ERASE: NAME) */
#if FELUCCA_SLICE
    /* EDIT > SLICES: BREAK's 16 slices (slice 6 selected); a user sample's slices set by hand: DIV 8 taken as MAN,
     * slice 3's start moved (KNOB 2 hot), SPLIT picked (OCT+ lit) */
    case S_SLICES_BREAK: eng(13u); go_page(GR_SLICES); sp.sel = 5; break;
    case S_SLICES_USR:
        eng(13u); host_slot_make(0); smp_user_scan(0);
        TSEL->p[P_E0] = 1; TSEL->p[P_E1] = 1;
        go_page(GR_SLICES); sp.sel = 0; slice_knob(0, 2); slice_knob(1, 6); ui.act = 3; ui.msg_t = 0;
        ui.hot_col = 1; ui.hot_t = 30;
        break;
    case S_SLICES_NOFILE: eng(13u); TSEL->p[P_E0] = 2; go_page(GR_SLICES); ui.msg_t = 0; break;   /* USR2 empty: SAMPLE NOT FOUND */
#endif
    /* (#21) EDIT > SAMPLES: USR1 a kit of 8 sounds (one key each, C4 up), D#4 played (its sound, 4), its LEVEL 50 %, REVERB
     * 35 % (KNOB 3 hot), DELAY 16 % */
    case S_SAMPLES: {
        smp_user_hdr_t *h = (smp_user_hdr_t *)host_slots;
        uint32_t z;
        eng(ENGI_SAMPLE); host_slot_make(0);
        for (h->nz = 8, z = 0; z < 8u; z++) {
            h->zone[z] = h->zone[0];
            h->zone[z].off = z * (h->data_len / 8u);
            h->zone[z].n = h->data_len / 4u;
            h->zone[z].le = h->zone[z].n - 1u;
            h->zone[z].root16 = (int16_t)((60 + z) * 16);
            h->zone[z].lo = h->zone[z].hi = (uint8_t)(60u + z);
        }
        smp_user_scan(0);
        TSEL->p[P_E0] = (int16_t)SMP_NSETS;
        last_note = 63;
        usr_mix[0][SMX_LVL][3] = 64; usr_mix[0][SMX_REV][3] = 45; usr_mix[0][SMX_DLY][3] = 20;
        go_page(GR_SMIX); ui.msg_t = 0;
        ui.hot_col = 2; ui.hot_t = 30;
        for (z = 0; z < 4000u && !sample_wave.ready; z++) sample_wave_tick(TSEL);
        break;
    }
    default: break;
    }
}
static void draw(int s)
{
    nscr = npend = nrules = 0;
    ntight = 0;
    tight[0] = 0;
    memset(host_screen, 0, sizeof host_screen);
    if (s == S_CALIBRATION) {                     /* the blocking setup screen: its two drawing steps */
        setup_title();
        setup_show("TURN RIGHT", "ALGORITHM");
        return;
    }
    if (s == S_SPLASH) {                          /* the power-on splash (main.c, before the UI): its lines, the version
                                                   * shown FELUCCA_VERSION (run_tests.sh: src/felucca.c's) */
        static const char WANT[] = "Skiff|" FELUCCA_VERSION "|on Felucca 1.1.5|H\xFCgelton + community";
        splash_seen[0] = 0;
        in_splash = 1;
        draw_splash();
        in_splash = 0;
        {   /* the square whole on the screen (176 x 176 at 32,32, more than the canvas): its edges and square corners
             * RAISE, BG just outside; its text's ink 16 px in from the left and the top (the bottom: AL_B, the hook) */
            const int32_t q0 = 32, q1 = 32 + 176 - 1;
            uint16_t bg = host_screen[0], ra = host_screen[(uint32_t)(q0 + 1) * 240u + (uint32_t)q0 + 1];
            int32_t i, x, y, ix = 999, iy = 999, bad = ra == bg;
            for (i = q0 - 1; i <= q1 + 1; i++) {
                int32_t in = i >= q0 && i <= q1;
                bad |= host_screen[(uint32_t)(q0 - 1) * 240u + (uint32_t)i] != bg || host_screen[(uint32_t)(q1 + 1) * 240u + (uint32_t)i] != bg
                    || host_screen[(uint32_t)i * 240u + (uint32_t)(q0 - 1)] != bg || host_screen[(uint32_t)i * 240u + (uint32_t)(q1 + 1)] != bg;
                if (in)
                    bad |= host_screen[(uint32_t)q0 * 240u + (uint32_t)i] != ra || host_screen[(uint32_t)q1 * 240u + (uint32_t)i] != ra
                        || host_screen[(uint32_t)i * 240u + (uint32_t)q0] != ra || host_screen[(uint32_t)i * 240u + (uint32_t)q1] != ra;
            }
            for (y = q0; y <= q1; y++)
                for (x = q0; x <= q1; x++)
                    if (host_screen[(uint32_t)y * 240u + (uint32_t)x] != ra) {
                        if (x - q0 < ix) ix = x - q0;
                        if (y - q0 < iy) iy = y - q0;
                    }
            if (bad || ix != 16 || iy != 16) {
                if (rep) fprintf(rep, "FIND %-26s the splash square not whole (edges %s) or its text not 16 px in (left %d, top %d)\n",
                                 cur_name, bad ? "off" : "ok", (int)ix, (int)iy);
                nfind++;
            }
        }
        if (strcmp(splash_seen, WANT)) {
            if (rep) fprintf(rep, "FIND %-26s the splash shows '%s', not '%s'\n", cur_name, splash_seen, WANT);
            nfind++;
        } else {
            static uint8_t said;
            if (!said++) printf("ui_render: the splash shows the version " FELUCCA_VERSION " (FELUCCA_VERSION) and its lines\n");
        }
        return;
    }
    ui.force = 1;
    mt.frame = ui.frame + 7u;                         /* (the MENU's tabs settled, as when it opens) */
    if (s == S_MENU_SLIDE) mt.pos = 0, mt.frame = ui.frame;   /* (one step of the slide from DISPLAY) */
    ui_draw();
}

/* every value of every column on every page of every engine: labels and values fit their column */
static uint32_t nsweep, nmotion;
/* #63: the page drawn again with MOTION driving each of its cards' track parameters (the motion icon beside
 * every label, the long ones too): the lint over it; the motion cleared again */
static void sweep_motion(void)
{
    uint32_t c, any = 0;
    for (c = 0; c < 4u; c++) {
        int16_t *vp = 0;
        const param_desc_t *d = ui.home ? home_param(c, &vp) : page_desc(cur_page(), c, &vp);
        uintptr_t id = vp ? ((uintptr_t)vp - (uintptr_t)TSEL->p) / sizeof *vp : P_COUNT;
        if (d && d->label && d->label[0] != '-' && id < P_COUNT && !motion_set_event(TSEL, c, (uint32_t)id, *vp))
            any = 1;
    }
    if (!any) return;
    draw(-1);
    for (c = 0; c < 4u; c++) nmotion += (card_mot >> c) & 1u;
    lint();
    memset(&motion, 0, sizeof motion);
}
/* (1.3, Felucca #251) MENU > LARGE: a knob's values keep one face (L, M or S) over its whole range: a knob whose values
 * take two is a finding (BLOCKS' tiles keep a face per value: not counted) */
static uint32_t sp_nknob, sp_njump;
static void sweep_columns(void)
{
    uint32_t e, i, c;
    char name[64];
    for (e = 0; e < NENGINES; e++) {
        if (!eng_ok(e))
            continue;                                    /* (DIGITAL without FELUCCA_FM4: no track has it) */
        for (i = 0; i < NPAGES; i++) {
            state();
            pal(UI_SKIFF_INDEX);
            eng(e);
            ui.home = 0; ui.page = (uint8_t)i; page_entered();
            if (!page_visible(i)) continue;
            snprintf(name, sizeof name, "%s%s/%s", large_on ? "LARGE " : "", ENGINES[e]->name, PAGES[i].title);
            cur_name = name;
            for (c = 0; c < 4u; c++) {
                int16_t *vp;
                const param_desc_t *d = PAGES[i].scope == SC_GLOBAL || PAGES[i].scope == SC_TRACK || PAGES[i].scope == SC_ENGINE
                                        ? page_desc(cur_page(), c, &vp) : 0;
                int32_t v, v0;
                uint32_t mask = 0;
                char ex[3][16] = {"", "", ""};
                if (!d || !d->label || d->label[0] == '-' || PAGES[i].graph == GR_MOD) continue;
                v0 = *vp;
                for (v = d->min; v <= d->max; v++) {
                    *vp = (int16_t)v;
                    nscr = npend = 0;
                    ui.force = 1;
                    sp_face[c] = -1;
                    draw_columns();
                    lint();
                    nsweep++;
                    if (sp_face[c] >= 0) {
                        if (!ex[sp_face[c]][0]) {
                            char vv[12];
                            const char *u;
                            param_format(d, v, vv, &u);
                            snprintf(ex[sp_face[c]], 16, "%s", vv);
                        }
                        mask |= 1u << sp_face[c];
                    }
                    if (v - d->min > 300) v = d->max - 1;      /* wide ranges: the ends */
                }
                *vp = (int16_t)v0;
                sp_nknob += mask != 0u;
                if (mask & (mask - 1u)) {
                    sp_njump++;
                    nfind++;
                    fprintf(rep, "FIND %-26s K%u %s: its values change size (big '%s' M '%s' S '%s')\n", cur_name, c + 1u,
                            d->label, ex[0], ex[1], ex[2]);
                }
            }
            draw(-1);                                    /* the whole page */
            lint();
            sweep_motion();
        }
        state(); pal(UI_SKIFF_INDEX); eng(e); go_home();   /* HOME's four knobs of this engine */
        snprintf(name, sizeof name, "%s%s/HOME", large_on ? "LARGE " : "", ENGINES[e]->name);
        cur_name = name;
        draw(-1);
        lint();
        sweep_motion();
    }
    for (e = 0; e < 4u; e++) {                           /* the MOD page: every source and destination */
        int32_t v;
        state(); pal(UI_SKIFF_INDEX); go_title("MOD");
        cur_name = large_on ? "LARGE MOD sweep" : "MOD sweep";
        for (v = 0; v < MD_N; v++) {
            TSEL->p[P_M1SRC] = (int16_t)(v % MS_N); TSEL->p[P_M1DST] = (int16_t)v; TSEL->p[P_M1AMT] = (int16_t)(e * 40 - 64);
            mod_ui_route = (uint8_t)(v % MOD_ROUTES);
            draw(-1);
            lint();
        }
    }
}

/* the rolling digits (ui_draw.c roll_*): GLOBAL, SELECT and KNOB 4 turned together, BPM 129 -> 130 in the header
 * and TUNE 19 -> 20 on a card, then back. Every frame is linted and (GREY, MONO) checked for gray; with a directory,
 * filmstrips of both (each frame side by side, x4: the static frame before, then the roll's frames) as
 * DIR/<PALETTE>_bpm_roll.ppm and DIR/<PALETTE>_card_roll.ppm, the up roll above the down roll. */
#define FS_N (1u + ROLL_FRAMES)                   /* frames per filmstrip row */
#define FS_Z 4u                                   /* zoom */
#define FS_GAP 2u                                 /* px between frames, before the zoom */
static void roll_turns(int32_t s)                 /* one UI frame with SELECT and KNOB 2 (SWING, U3) turned by s */
{
    host_enc[panel.enc[EN_SELECT]] += s * panel.dir[EN_SELECT];
    host_enc[panel.enc[EN_K2]] += s * panel.dir[EN_K2];
    host_ticks += 16000u; fm1_ms += 16u;
    ui_input();
    ui_draw();
    host_ticks += 200000u;
}
static void roll_film_put(uint8_t *img, uint32_t iw, uint32_t row, uint32_t k, int32_t x0, int32_t y0, uint32_t w, uint32_t h)
{
    uint32_t x, y;
    for (y = 0; y < h * FS_Z; y++)
        for (x = 0; x < w * FS_Z; x++) {
            uint16_t c = swap16(host_screen[(uint32_t)(y0 + (int32_t)(y / FS_Z)) * 240u + (uint32_t)x0 + x / FS_Z]);
            uint8_t *p = img + (((row * (h + FS_GAP) + FS_GAP) * FS_Z + y) * iw + (k * (w + FS_GAP) + FS_GAP) * FS_Z + x) * 3u;
            p[0] = (uint8_t)((c >> 11) * 255u / 31u);
            p[1] = (uint8_t)(((c >> 5) & 63u) * 255u / 63u);
            p[2] = (uint8_t)((c & 31u) * 255u / 31u);
        }
}
static void roll_film_save(const char *dir, const char *pal, const char *name, const uint8_t *img, uint32_t iw, uint32_t ih)
{
    char path[512];
    FILE *f;
    snprintf(path, sizeof path, "%s/%s_%s.ppm", dir, pal, name);
    f = fopen(path, "wb");
    if (!f) { fprintf(stderr, "cannot write %s\n", path); return; }
    fprintf(f, "P6\n%u %u\n255\n", iw, ih);
    fwrite(img, 1, (size_t)iw * ih * 3u, f);
    fclose(f);
}
static void roll_frames(const char *dir)
{
    enum { HX = 56, HW = 48, HH = H_HEAD };       /* the header crop: the tempo icon and the BPM strip */
    static uint8_t bimg[(FS_N * (HW + FS_GAP) + FS_GAP) * FS_Z * (2u * (HH + FS_GAP) + FS_GAP) * FS_Z * 3u];
    static uint8_t cimg[(FS_N * (COL_W + FS_GAP) + FS_GAP) * FS_Z * (2u * (COL_H + FS_GAP) + FS_GAP) * FS_Z * 3u];
    const uint32_t biw = (FS_N * (HW + FS_GAP) + FS_GAP) * FS_Z, bih = (2u * (HH + FS_GAP) + FS_GAP) * FS_Z;
    const uint32_t ciw = (FS_N * (COL_W + FS_GAP) + FS_GAP) * FS_Z, cih = (2u * (COL_H + FS_GAP) + FS_GAP) * FS_Z;
    uint32_t p, row, k;
    for (p = 0; p < NPALETTES; p++) {
        char name[64];
        memset(bimg, 90, sizeof bimg);
        memset(cimg, 90, sizeof cimg);
        state(); song.playing = 0; pal(p);
        song.g[G_BPM] = 129; song.g[G_SWING] = 19;
        go_title("GLOBAL");
        snprintf(name, sizeof name, "%s/roll", UI_PALETTES[p].name);
        cur_name = name;
        draw(-1);
        for (k = 0; k < 8u; k++) { ui.hot_t = 0; ui.bpm_t = 0; ui_draw(); }   /* settled, nothing hot */
        lint();
        for (row = 0; row < 2u; row++) {
            roll_film_put(bimg, biw, row, 0, HX, 0, HW, HH);
            roll_film_put(cimg, ciw, row, 0, CARD_X(1), Y_LABEL, COL_W, COL_H);
            for (k = 1; k < FS_N; k++) {
                if (k == 1u) roll_turns(row ? -1 : 1);
                else ui_draw();
                lint();
                roll_film_put(bimg, biw, row, k, HX, 0, HW, HH);
                roll_film_put(cimg, ciw, row, k, CARD_X(1), Y_LABEL, COL_W, COL_H);
            }
            if (ui.roll[1].from[0] || ui.roll[ROLL_BPM].from[0] || song.g[G_BPM] != (row ? 129 : 130) ||
                song.g[G_SWING] != (row ? 19 : 20)) {
                fprintf(rep, "ROLL %s: not over after %u frames (BPM %d SWING %d)\n", name, ROLL_FRAMES, song.g[G_BPM], song.g[G_SWING]);
                nfind++;
            }
            for (k = 0; k < 8u; k++) ui_draw();
        }
        if (p == UI_SKIFF_INDEX || p == UI_CRYPT_INDEX || p == UI_NEON_INDEX || p == UI_QUARK_INDEX) {
            ug_add(UI_PALETTES[p].name, "bpm_roll", bimg, sizeof bimg);
            ug_add(UI_PALETTES[p].name, "card_roll", cimg, sizeof cimg);
            if (dir) {
                roll_film_save(dir, UI_PALETTES[p].name, "bpm_roll", bimg, biw, bih);
                roll_film_save(dir, UI_PALETTES[p].name, "card_roll", cimg, ciw, cih);
            }
        }
    }
}
/* the host cost of a roll frame: the header and the cards (draw_head, draw_columns) while both strips roll,
 * against the same calls on an idle frame (nothing drawn) and a full redraw of the four cards and the header */
static void roll_cost(void)
{
    enum { N = 400 };
    uint32_t i, k;
    double t_roll = 0, t_full = 0;
    uint64_t px_roll = 0, bl_roll = 0, nroll = 0, px_full = 0, bl_full = 0;
    for (i = 0; i < N; i++) {
        clock_t c0;
        state(); song.playing = 0; pal(1);
        song.g[G_BPM] = 129; song.g[G_SWING] = 19;
        go_title("GLOBAL");
        draw(-1);
        for (k = 0; k < 8u; k++) { ui.hot_t = 0; ui.bpm_t = 0; ui_draw(); }
        px_visited = 0; blit_px = 0;
        c0 = clock();
        ui.force = 1; ui.frame++; draw_head(); draw_columns(); ui.force = 0;
        t_full += (double)(clock() - c0); px_full += px_visited; bl_full += blit_px;
        nscr = npend = 0;
        roll_turns(i & 1u ? -1 : 1);                /* the change: the card and the header redrawn whole */
        for (k = 2; k < ROLL_FRAMES; k++) {         /* the strip-only frames */
            px_visited = 0; blit_px = 0;
            c0 = clock();
            ui.frame++; draw_head(); draw_columns();
            t_roll += (double)(clock() - c0); px_roll += px_visited; bl_roll += blit_px; nroll++;
            nscr = npend = 0;
        }
    }
    fprintf(rep, "  roll frame (header BPM 129->130 and card TUNE 19->20, strips only): %.2f us, %llu glyph px, %llu px blitted;"
            " header + 4 cards redrawn whole: %.2f us, %llu glyph px, %llu px blitted\n",
            t_roll / CLOCKS_PER_SEC / (double)nroll * 1e6, (unsigned long long)(px_roll / nroll), (unsigned long long)(bl_roll / nroll),
            t_full / CLOCKS_PER_SEC / N * 1e6, (unsigned long long)(px_full / N), (unsigned long long)(bl_full / N));
}

/* the alignment check over every value its places can show, beyond the screens above (FLAT and LINE, GREY): the
 * track cushions 1..4 at 12 16 24 px; every icon in a card's icon slot; the dialogs of every kind; every menu row with
 * each of its values; NAME's every key, letter and cycle in ABC and 123, the field holding every character; the
 * piano roll's C labels C-1 .. C9; the drum lanes of every kit; the mixer's LEVEL, PAN and REV over their ranges */
static void align_sweeps(void)
{
    uint32_t i, k, nf = nfind;
    FILE *r0 = rep, *nul = fopen("/dev/null", "w");
    int32_t v;
    if (nul) rep = nul;                              /* (not lint scenes: their draws pile up) */
    {                                                   /* ((Skiff U2) BLOCKS, the only look) */
        state(); pal(UI_SKIFF_INDEX);
        cur_name = "sweep: cushions";
        for (k = 0; k < NTRK; k++)
            for (i = 0; i < 3u; i++) {
                cv_begin(40, 40, T_SURF);
                cv_icon_on(4, 4, i == 0u ? 12u : i == 1u ? 16u : 24u, trk_icon(k, 1), T_ACCENT, T_SURF);
            }
        cur_name = "sweep: card icons";
        for (i = 0; i < ICON_COUNT; i++) {
            ui.force = 1;
            draw_column(i & 3u, "LVL", "64", "", VR_THEME, 500, i);
            ui.col[i & 3u][0] = 0;
        }
        cur_name = "sweep: LARGE card icons";
        ui_prefs = PREF_LARGE; ui.home = 1;             /* (tall: HOME) */
        for (i = 0; i < ICON_COUNT; i++) {
            ui.force = 1; ui.hot_col = (uint8_t)(i & 3u); ui.hot_t = (uint8_t)(i & 4u);
            draw_column(i & 3u, "LVL", i & 8u ? "OFF" : "64", i & 16u ? "%" : "", VR_THEME, 500, i);
            ui.col[i & 3u][0] = 0;
        }
        ui.layer = LAYER_FX;                            /* (the labels in M: a layer's cards) */
        for (i = 0; i < ICON_COUNT; i++) {
            ui.force = 1; ui.hot_col = (uint8_t)(i & 3u); ui.hot_t = (uint8_t)(i & 4u);
            draw_column(i & 3u, "LVL", "64", "", VR_THEME, 500, i);
            ui.col[i & 3u][0] = 0;
        }
        ui.layer = 0; ui.hot_t = 0; ui_prefs = 0;
        cur_name = "sweep: dialogs";
        for (i = CF_CLEAR_SEQ; i < CF_COUNT; i++)
            for (k = 0; k < 4u; k++) {
                ui.confirm = (uint8_t)i; ui.confirm_trk = (uint8_t)k;
                draw_confirm();
            }
        ui.confirm = 0;
        cur_name = "sweep: menu rows";
        ui.menu = 1;
        for (i = 0; i < MI_COUNT; i++)
            for (k = 0; k < 4u; k++) {
                ui.menu_sel = (uint8_t)i; ui_prefs = k & 1u ? 0xFFu : 0u; settings_hold = (uint8_t)k; settings.lowcut = (uint8_t)(k % 3u);
                ui_rec_prefs = (uint8_t)((k % 3u) | (k % 3u) << 2 | ((k + 1u) % 3u) << 4);   /* (CLICK, LEVEL, COUNT-IN: each value) */
                settings_leds = (uint8_t)(k % LEDS_COUNT); ui.force = 1;   /* (every LEDS name) */
                draw_menu();
            }
        cur_name = "sweep: menu tabs sliding";
        for (i = 0; i < MI_COUNT; i++)                  /* every tab, from every place of the bar, S and M */
            for (k = 0; k <= (MTAB_COUNT - 1u) * 16u; k++) {
                ui.menu_sel = (uint8_t)i; ui_prefs = k & 1u ? PREF_LARGE : 0u;
                mt.pos = (int16_t)(k * 4u); mt.frame = ui.frame - 1u; ui.force = 1;
                draw_menu();
            }
        ui.menu = 0; ui_prefs = 0; ui_rec_prefs = 0; settings_hold = 0; settings.lowcut = 0; settings_leds = 0;
        cur_name = "sweep: REC layer values";
        ui.home = 1; ui.layer = LAYER_REC;              /* (the map and the cards: every value of the three, each track) */
        for (k = 0; k < 27u * 2u; k++) {
            rp_put(RP_CLICK, k % 3u); rp_put(RP_COUNTIN, k / 3u % 3u); rp_put(RP_LEVEL, k / 9u % 3u);
            sel_set((uint8_t)(k % NTRK)); ui_prefs = k >= 27u ? PREF_LARGE : 0u;
            ui.force = 1; draw_layer(); ui.force = 0;
        }
        ui.layer = 0; sel_set(0); ui_prefs = 0; ui_rec_prefs = 0;
        cur_name = "sweep: count-in";
        for (i = 1; i <= 2u; i++)                       /* 1 and 2 bars, every beat */
            for (k = 4u * i; k >= 1u; k--) {
                cin_total = (uint8_t)(4u * i); cin_left = (uint8_t)k; ui.force = 1;
                draw_countin();
            }
        cin_total = cin_left = 0;
        state(); pal(UI_SKIFF_INDEX);
        cur_name = "sweep: NAME";
        song.playing = 0; go_page(GR_USER); name_open(NK_USER_SAVE, 6);
        for (k = 0; k < 2u; k++) {                       /* ABC, 123: every key cycling, every letter typed next */
            nm.num = (uint8_t)k;
            for (i = 0; i <= 16u; i++) {
                uint32_t n = i ? str_len(nm_group(i - 1u)) : 1u, j;
                for (j = 0; j < n; j++) {
                    nm.key = (uint8_t)i; nm.tap = (uint8_t)j;
                    nm_draw_panel();
                }
            }
        }
        nm.key = 0;
        for (i = 0; i < sizeof NM_SET - 1u; i += NM_LEN) {   /* the field: every character */
            for (k = 0; k < NM_LEN; k++) nm.s[k] = NM_SET[(i + k) % (sizeof NM_SET - 1u)];
            nm.s[NM_LEN] = 0; nm.len = NM_LEN; nm.cur = 0;
            nm_draw_field();
        }
        name_close();
        cur_name = "sweep: piano roll";
        roll_scene(S_ROLL_ACID);
        for (v = 0; v + PR_ROWS <= 128; v++) {
            proll.lo = (uint8_t)v;
            cv_begin(240, H_GRAPH, T_SURF);
            graph_roll(TSEL, T_THEME);
        }
        state(); pal(UI_SKIFF_INDEX);
        cur_name = "sweep: drum kits";
        for (k = 0; k < 4u; k++) {
            drum(k);
            for (i = 0; i < NLANE; i++) {
                ui.lane = (uint8_t)i;
                cv_begin(240, H_GRAPH, T_SURF);
                graph_grid(TSEL, T_THEME);
            }
        }
        state(); pal(UI_SKIFF_INDEX);
        cur_name = "sweep: mixer";
        go_page(GR_TRK);
        for (v = 0; v < 256; v++) {                    /* (then with LARGE: the strip) */
            ui_prefs = v >= 128 ? PREF_LARGE : 0u;
            trk[0].p[P_LEVEL] = (int16_t)(v & 127); trk[0].p[P_PAN] = (int16_t)((v & 127) - 64); trk[0].p[P_REV] = (int16_t)(v & 127);
            trk[1].p[P_MUTE] = (int16_t)(v & 1); song.rec = v & 2 ? 2u : 0u; ui.hot_t = (uint8_t)(v & 4); ui.hot_col = 3;
            ts.meter[0] = (uint8_t)(v % (TS_MH - 1));
            ui.force = 1;
            draw_tracks();
        }
        ui_prefs = 0; ui.hot_t = 0;
        ui.force = 0;
    }
    state();
    nscr = npend = nrules = 0;
    nfind = nf;
    rep = r0;
    if (nul) fclose(nul);
}

/* the keycaps' labels in their pills (tools/gen_aa_keycaps.py), from the data: the label's ink (nibbles 6..15) in the
 * pill (KC_H rows, its width) */
static void al_keycaps(void)
{
    uint32_t id;
    cur_name = "keycap data";
    for (id = 0; id < KC_COUNT; id++) {
        const kc_t *k = &KC[id];
        int32_t x, y, x0 = 999, y0 = 999, x1 = -1, y1 = -1, w = k->w;
        uint32_t i = 0;
        for (y = 0; y < KC_H; y++)
            for (x = 0; x < w; x++, i++)
                if (((KC_DATA[k->off + (i >> 1)] >> ((i & 1u) ? 0 : 4)) & 15u) >= 6u) {
                    if (x < x0) x0 = x;
                    if (y < y0) y0 = y;
                    if (x + 1 > x1) x1 = x + 1;
                    if (y + 1 > y1) y1 = y + 1;
                }
        al_record("keycap label in its pill", (x0 + x1) - w, (y0 + y1) - KC_H, k->label, 0, 0, w, KC_H, x0, y0, x1, y1);
        if (al_rep) fprintf(al_rep, "keycap %-8s w %2d  ink x %2d..%2d y %d..%d  across %+.1f up/down %+.1f\n", k->label, w, x0, x1, y0, y1,
                            ((x0 + x1) - w) / 2.0, ((y0 + y1) - KC_H) / 2.0);
    }
}
static void al_table(void)
{
    uint32_t i;
    if (!al_rep) return;
    fprintf(al_rep, "\n%-30s %8s %5s %5s %5s %6s %6s\n", "place", "measured", "1px+", "-0.5", "+0.5", "across", "up/dn");
    for (i = 0; i < al_nst; i++) {
        const alstat_t *a = &al_st[i];
        if (!strcmp(a->tag, "self-test")) continue;
        fprintf(al_rep, "%-30s %8u %5u %5u %5u %6.1f %6.1f\n", a->tag, a->n, a->nfail, a->half_lo, a->half_hi, a->wh2 / 2.0,
                a->wv2 / 2.0);
        if (a->ex_h[0]) fprintf(al_rep, "    across  worst %s\n", a->ex_h);
        if (a->ex_v[0]) fprintf(al_rep, "    up/down worst %s\n", a->ex_v);
    }
    fprintf(al_rep, "\n%u measurements, %u places, %u off by 1 px or more; %u declared places drawn without their items\n",
            al_count, al_nst, al_fail, al_lost);
}

int main(int argc, char **argv)
{
    const char *out = argc > 1 ? argv[1] : "build/ui_new";
    char path[600];
    uint32_t p, s;
    static const char *const SHOW[] = {"SKIFF", "HI-CON", "PAPER", "CRYPT", "NEON", "QUARK"};   /* ((Skiff, R1) THEME's) */
    snprintf(path, sizeof path, "%s/report.txt", out);
    rep = fopen(path, "w");
    if (!rep) { fprintf(stderr, "cannot write %s\n", path); return 1; }
    {
        char ap[600];
        snprintf(ap, sizeof ap, "%s/align.txt", out);
        al_rep = fopen(ap, "w");
        if (al_rep) fprintf(al_rep, "alignment: the ink of each centred text / icon / keycap against its box (gfx.c GFX_HOOK_ALIGN);"
                            " offsets in px, + right / down\n\n");
    }
    {
        char ap[600];
        snprintf(ap, sizeof ap, "%s/text_audit.tsv", out);
        audf = fopen(ap, "w");
    }
    if (audf) fprintf(audf, "screen\ttexts\ttext_px\ticons\ticon_px\tkeycaps\tkeycap_px\tellipsised\ttight\twords\ttight_list\n");
    {   /* the lint itself: an overlap, a value too wide for its column, a text past its canvas, one past its cell */
        state(); pal(0); cur_name = "self-test";
        nscr = npend = 0;
        cv_begin(COL_W, COL_H, T_BG);
        cv_text(0, 0, &AF_S, "AAAA", T_TEXT);
        cv_text(10, 4, &AF_S, "BBBB", T_TEXT);
        cv_text_fit(0, 15, &AF_M, "WWWWWWWW", T_THEME, T_BG, COL_W);
        cv_text(40, 30, &AF_M, "CUT", T_THEME);
        cv_rrect(2, 31, 20, 13, 3, T_SURF, T_BG);          /* a cell narrower than its word */
        cv_text(4, 31, &AF_S, "SPILL", T_TEXT);
        cv_blit(4, Y_LABEL);
        lint();
        {   /* the alignment check: a word 2 px right of its box's centre, one centred */
            uint32_t f0 = al_fail;
            cv_begin(60, 20, T_BG);
            GFX_HOOK_ALIGN(0, 0, 60, 20, AL_HV, "self-test");
            cv_text_in(4, 0 + CAP_IN(S, 20), 60, &AF_S, "OFF", T_TEXT, T_BG);
            GFX_HOOK_ALIGN(0, 0, 60, 20, AL_HV, "self-test");
            cv_text_in(0, 0 + CAP_IN(S, 20), 60, &AF_S, "MID", T_TEXT, T_BG);
            if (al_fail - f0 != 1u) { fprintf(stderr, "ui_render: the alignment check missed its self-test (%u)\n", al_fail - f0); return 1; }
            al_fail = f0;
            al_count -= 2u;
            npend = 0;
        }
        if (nfind < 5u || !nspill) { fprintf(stderr, "ui_render: the lint missed its self-test (%u)\n", nfind); return 1; }
        fprintf(rep, "(self-test: %u findings above are expected)\n\n", nfind);
        nfind = 0;
    }
    for (p = 0; p < NPALETTES; p++)
        for (s = 0; s < S_COUNT; s++) {
            char name[64];
            uint32_t k;
            if (!FELUCCA_FM4 && (s == S_OP_ENV || (s >= S_ALG1 && s <= S_OP_LEVEL)))
                continue;                           /* (DIGITAL's own screens: FELUCCA_FM4=1 only) */
            snprintf(name, sizeof name, "%s/%s", UI_PALETTES[p].name, S_NAME[s]);
            cur_name = name;
            setup((int)s);
            pal(p);
            if (p == UI_SKIFF_INDEX) aud = audf;
            draw((int)s);
            lint();
            if (p == UI_SKIFF_INDEX) { audit_scene(S_NAME[s]); aud = 0; }
            for (k = 0; k < sizeof SHOW / sizeof SHOW[0]; k++)
                if (!strcmp(UI_PALETTES[p].name, SHOW[k])) write_ppm(out, SHOW[k], S_NAME[s]);
        }
    {   /* (Skiff #27) THEME CUSTOM: every screen in a set of the user's (a dusk: slate, warm white, orange, mint; the six
         * tracks' own), stored and in use as the editor's COLORS leaves it, in each look's faces and widgets, linted;
         * OUTDIR/ppm/CUSTOM_<look>_<screen>.ppm. MENU > PLAYHEAD LINE: HOME without CRYPT's torch, NEON's car, QUARK's
         * collision, PHLINE_<palette>_<screen>.ppm (design/mock_c27.py) */
        static const uint16_t CC[11] = {RGB(16, 24, 32), RGB(28, 40, 54), RGB(242, 232, 216), RGB(255, 154, 60),
                                        RGB(127, 224, 200), RGB(255, 107, 107), RGB(255, 209, 102), RGB(6, 214, 160),
                                        RGB(76, 201, 240), RGB(199, 125, 255), RGB(244, 162, 97)};
        static const uint8_t LOOKS[4] = {UI_SKIFF_INDEX, UI_CRYPT_INDEX, UI_NEON_INDEX, UI_QUARK_INDEX};
        uint32_t n0 = nfind, k, l;
        for (l = 0; l < 4u; l++)
            for (s = 0; s < S_COUNT; s++) {
                char name[64], tag[24];
                if (!FELUCCA_FM4 && (s == S_OP_ENV || (s >= S_ALG1 && s <= S_OP_LEVEL)))
                    continue;
                snprintf(tag, sizeof tag, "CUSTOM_%s", UI_PALETTES[LOOKS[l]].name);
                snprintf(name, sizeof name, "%s/%s", tag, S_NAME[s]);
                cur_name = name;
                setup((int)s);
                for (k = 0; k < 11u; k++) {
                    CPAL_COLS[2u * k] = (uint8_t)CC[k];
                    CPAL_COLS[2u * k + 1u] = (uint8_t)(CC[k] >> 8);
                }
                CPAL_BYTE = (uint8_t)(3u | LOOKS[l] << 2);
                settings.palette = LOOKS[l];
                theme_apply();
                draw((int)s);
                lint();
                write_ppm(out, tag, S_NAME[s]);
            }
        CPAL_BYTE = 0;
        ux_cpal = 0;
        for (p = UI_CRYPT_INDEX; p <= UI_QUARK_INDEX; p++) {
            static const int HOMES[2] = {S_HOME, S_SIX_HOME};
            for (k = 0; k < 2u; k++) {
                char name[64], tag[24];
                snprintf(tag, sizeof tag, "PHLINE_%s", UI_PALETTES[p].name);
                snprintf(name, sizeof name, "%s/%s", tag, S_NAME[HOMES[k]]);
                cur_name = name;
                setup(HOMES[k]);
                ui_ph_line = 1;
                pal(p);
                draw(HOMES[k]);
                lint();
                write_ppm(out, tag, S_NAME[HOMES[k]]);
            }
        }
        ui_ph_line = 0;
        fprintf(rep, "(#27) THEME CUSTOM (every screen, four looks) and PLAYHEAD LINE (HOME): %u lint findings\n", nfind - n0);
    }
    {   /* MENU > LARGE (ui.c large_kind): every screen in every palette, linted (GREY: gray, MONO: neutral); GREY MONO
         * SKIFF as OUTDIR/ppm/LARGE_<PALETTE>_<screen>.ppm (ui_render.py: sheet_LARGE_<PALETTE>.png); the tall cards'
         * value faces counted (lg_hook) */
        uint32_t n0 = nfind, ntall = 0;
        large_on = 1;
        {
            for (p = 0; p < NPALETTES; p++)
                for (s = 0; s < S_COUNT; s++) {
                    char name[64], tag[24];
                    if (!FELUCCA_FM4 && (s == S_OP_ENV || (s >= S_ALG1 && s <= S_OP_LEVEL)))
                        continue;
                    snprintf(tag, sizeof tag, "LARGE_%s", UI_PALETTES[p].name);
                    snprintf(name, sizeof name, "%s/%s", tag, S_NAME[s]);
                    cur_name = name;
                    setup((int)s);
                    ui_prefs |= PREF_LARGE;
                    pal(p);
                    draw((int)s);
                    ntall += !ui.menu && !ui.confirm && !name_on() && large_kind() == LK_TALL;
                    lint();
                    if (p == UI_SKIFF_INDEX || p == UI_CRYPT_INDEX || p == UI_NEON_INDEX || p == UI_QUARK_INDEX)
                        write_ppm(out, tag, S_NAME[s]);
                }
        }
        sweep_columns();                                /* every value of every column, tall */
        large_on = 0;
        if (ntall < 100u) { fprintf(stderr, "ui_render: LARGE drew %u screens with tall cards only\n", ntall); return 1; }
        fprintf(rep, "MENU > LARGE (every palette, the page / value sweep): %u lint findings; %u screens with tall"
                " cards\n", nfind - n0, ntall);
        fprintf(rep, "  tall card values: %llu in L, %llu in M (a glyph not in L: \"%s\"), %llu in M (L too wide), %llu in S\n",
                (unsigned long long)lg_n[0], (unsigned long long)lg_n[1], lg_miss, (unsigned long long)lg_n[2],
                (unsigned long long)lg_n[3]);
        fprintf(rep, "  too wide for L, e.g.:");
        for (s = 0; s < lg_nwide; s++) fprintf(rep, " '%s'", lg_wide[s]);
        fprintf(rep, "\n  in S, e.g.:");
        for (s = 0; s < lg_nsmall; s++) fprintf(rep, " '%s'", lg_small[s]);
        fprintf(rep, "\n");
    }
    {   /* every FM6 chart (the lint above, fmp_check, runs on each), in GREY: gray */
        uint32_t a, c0 = fmp_charts;
        for (a = 1; a <= 32u; a++) {
            char name[32];
            snprintf(name, sizeof name, "FM6 ALG %u", a);
            cur_name = name;
            state(); pal(UI_SKIFF_INDEX); eng(ENGI_FM6); TSEL->p[P_E0] = (int16_t)a; go_title("EDIT 1");
            draw(-1);
            lint();
        }
        if (fmp_charts - c0 != 32u) { fprintf(stderr, "ui_render: %u FM6 charts drawn of 32\n", fmp_charts - c0); return 1; }
    }
    sweep_columns();
    roll_frames(argc > 2 ? argv[2] : 0);
    al_off = 1;                                     /* (the alignment check is not timed) */
    /* draw cost: a full redraw of a screen (all strips), and HOME frame by frame (the scope, every other frame) */
    {
        static const int COST[] = {S_HOME, S_PRESETS, S_STEP, S_ROLL_CHORDS, S_DRUM, S_MIXER, S_MENU, S_ABOUT_CREDITS, S_CONFIRM_PROJ};
        enum { N = 200 };
        uint32_t i, k;
        fprintf(rep, "\ndraw cost on the host (cc -O1; only the ratios mean anything on the device):\n");
        fprintf(rep, "  screen            full redraw us   texts+icons   glyph px read\n");
        for (k = 0; k < sizeof COST / sizeof COST[0]; k++) {
            clock_t c0;
            uint64_t px, nt;
            setup(COST[k]); pal(1);
            draw(COST[k]);
            px_visited = n_text = 0;
            c0 = clock();
            for (i = 0; i < N; i++) draw(COST[k]);
            px = px_visited / N; nt = n_text / N;
            fprintf(rep, "  %-16s %15.1f %13llu %15llu\n", S_NAME[COST[k]], (double)(clock() - c0) / CLOCKS_PER_SEC / N * 1e6,
                    (unsigned long long)nt, (unsigned long long)px);
        }
        {
            clock_t c0;
            setup(S_HOME); pal(1); draw(S_HOME);
            px_visited = n_text = 0;
            c0 = clock();
            for (i = 0; i < N * 4; i++) { ui_draw(); nscr = npend = 0; }
            fprintf(rep, "  HOME, a frame without force (lazy strips): %.1f us, %llu texts\n",
                    (double)(clock() - c0) / CLOCKS_PER_SEC / (N * 4) * 1e6, (unsigned long long)(n_text / (N * 4)));
        }
        {   /* the STEP page's piano roll: its panel alone redrawn, and a frame that changes nothing (the signature only) */
            static const int G[] = {S_ROLL_CHORDS, S_ROLL_PLAYING, S_DRUM};
            for (k = 0; k < 3u; k++) {
                clock_t c0;
                double tg, ti;
                setup(G[k]); pal(1); draw(G[k]);
                c0 = clock();
                for (i = 0; i < N * 4; i++) { ui.force = 1; draw_graph(); ui.force = 0; nscr = npend = 0; }
                tg = (double)(clock() - c0) / CLOCKS_PER_SEC / (N * 4) * 1e6;
                song.playing = 0;                        /* (no playhead moving) */
                ui_draw(); ui_draw(); nscr = npend = 0;
                c0 = clock();
                for (i = 0; i < N * 4; i++) { ui.frame++; draw_graph(); nscr = npend = 0; }
                ti = (double)(clock() - c0) / CLOCKS_PER_SEC / (N * 4) * 1e6;
                fprintf(rep, "  %s: the panel redrawn %.1f us; an unchanged frame (signature only) %.2f us\n", S_NAME[G[k]], tg, ti);
            }
        }
        roll_cost();
        {   /* MENU > LARGE: the same full redraws, tall cards and the strip */
            static const int LC[] = {S_HOME, S_EDIT_ANALOG, S_ENV, S_LFO, S_MIXER, S_FX, S_PATTERN};
            fprintf(rep, "  MENU > LARGE:\n");
            large_on = 1;
            for (k = 0; k < sizeof LC / sizeof LC[0]; k++) {
                clock_t c0;
                uint64_t px, nt;
                setup(LC[k]); pal(1);
                draw(LC[k]);
                px_visited = n_text = 0;
                c0 = clock();
                for (i = 0; i < N; i++) draw(LC[k]);
                px = px_visited / N; nt = n_text / N;
                fprintf(rep, "  %-16s %15.1f %13llu %15llu\n", S_NAME[LC[k]], (double)(clock() - c0) / CLOCKS_PER_SEC / N * 1e6,
                        (unsigned long long)nt, (unsigned long long)px);
            }
            {
                clock_t c0;
                setup(S_HOME); pal(1); draw(S_HOME);
                px_visited = n_text = 0;
                c0 = clock();
                for (i = 0; i < N * 4; i++) { ui_draw(); nscr = npend = 0; }
                fprintf(rep, "  LARGE HOME, a frame without force (lazy strips): %.1f us, %llu texts\n",
                        (double)(clock() - c0) / CLOCKS_PER_SEC / (N * 4) * 1e6, (unsigned long long)(n_text / (N * 4)));
                setup(S_ENV); pal(1); draw(S_ENV);
                px_visited = n_text = 0;
                c0 = clock();
                for (i = 0; i < N * 4; i++) { ui_draw(); nscr = npend = 0; }
                fprintf(rep, "  LARGE ENV, a frame without force (lazy strips): %.1f us, %llu texts\n",
                        (double)(clock() - c0) / CLOCKS_PER_SEC / (N * 4) * 1e6, (unsigned long long)(n_text / (N * 4)));
            }
            large_on = 0;
        }
    }
    al_off = 0;
    al_keycaps();
    align_sweeps();
    al_table();
    if (al_rep) fclose(al_rep);
    fprintf(rep, "\nalignment: %u measurements of %u places, %u off by 1 px or more (OUTDIR/align.txt)\n", al_count, al_nst - 1u, al_fail);
    if (audf) fclose(audf);
    fprintf(rep, "\n%u lint findings, %u inks on their own colour, %u ellipsised free texts; %u column values swept; %u FM6 "
            "charts linted; %u cards linted with MOTION's icon\n", nfind, nink, nfree, nsweep, fmp_charts, nmotion);
    if (!nmotion) { fprintf(stderr, "ui_render: the MOTION sweep marked no card\n"); nfind++; }
    fprintf(rep, "one face per knob (Felucca #251): %u knobs swept tall, %u whose values change size\n",
            sp_nknob, sp_njump);
    printf("ui_render: one face per knob: %u knobs swept, %u whose values change size\n", sp_nknob, sp_njump);
    if (sp_nknob < 200u) { fprintf(stderr, "ui_render: the face sweep saw %u knobs only\n", sp_nknob); nfind++; }
    fclose(rep);
    printf("ui_render: %u screens x %u palettes + the page/value sweep; %u lint findings, %u ellipsised free texts (%u distinct), "
           "%u inks on their own colour; report %s\n",
           (unsigned)(S_COUNT - (FELUCCA_FM4 ? 0 : 1 + S_OP_LEVEL - S_ALG1 + 1)), (unsigned)NPALETTES, nfind, nfree, nfree_seen, nink,
           path);
    printf("ui_render: alignment: %u measurements of %u places, %u off by 1 px or more%s\n", al_count, al_nst - 1u, al_fail,
           al_fail ? " (see align.txt)" : "");
    return ug_check() || nfind || nink || al_fail ? 1 : 0;
}
