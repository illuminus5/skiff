/* SPDX-License-Identifier: GPL-3.0-only */
/* (Skiff Studio) the screen in high resolution, for the browser's copy of Skiff (felucca_web.c with -DFELUCCA_HIRES=1:
 * the editor's Screen tab, web/emu/cast_follow.c).
 *
 * The unit's panel is 240 x 240 pixels and the firmware draws exactly those: text and icons from 4-bit bitmaps made
 * for that size. On a computer the picture is shown several times larger, and enlarging pixels cannot add what they
 * never held. So the copy draws a second picture beside the 240 x 240 one, at a whole multiple s of its size
 * (web_hi_scale(s): 240 s pixels a side, RGBA), from what the drawing code asked for rather than from its pixels:
 *   - gfx.c's calls leave a record here through its HI_ hooks (hires.h): a canvas's rectangles, lines, glyphs, icons
 *     and knob rings since cv_begin, in panel pixels;
 *   - when the canvas goes to the screen (cv_blit) the record becomes a piece: where it lies on the panel and its
 *     commands. A piece is kept for as long as any of its pixels is still on top (hi_own: the piece on top at each
 *     panel pixel), so the whole screen can be drawn again at another size without the firmware drawing anything;
 *   - a piece is drawn at s: rectangles as they are, a slanted line as a line of the same width, text and icons from
 *     their outlines (build/gen/ui_outlines.h, tools/gen_outlines.py) at the glyph's true pen position, a knob's ring
 *     as a ring. A bitmap without an outline (the pixel faces of THEME CRYPT and NEON, and (2.8) those themes' icons,
 *     a sprite) keeps its pixels: the ones it changed, as rectangles.
 * The 240 x 240 picture is untouched by all of this: it stays what the unit shows, pixel for pixel, and the cast's
 * frame check (cast.c cast_px) is still made on it. Layout is the firmware's: where a text starts, its advances and
 * kerning come from the same tables, so nothing moves; only the shapes are finer.
 *   web_hi_scale(s)  the multiple (0: off, no picture kept; up to HI_MAX), the whole screen drawn again; returns it
 *   web_hi_screen()  the picture, 240 s x 240 s RGBA
 *   web_hi_dirty()   {x, y, w, h}: what changed in it since the last call (w 0: nothing) */
#define HI_MAX 16u                                  /* 3840 pixels a side */
#define HI_NP 1024u                                 /* pieces kept at most (the oldest goes) */

typedef struct { uint32_t off; uint16_t n; int16_t dx; } ol_glyph_t;
typedef struct { uint16_t upm, px, n; int16_t asc; const ol_glyph_t *g; const int16_t *p; } ol_face_t;
#include "ui_outlines.h"

/* ------------------------------------------------------------- the record --- */
/* a command: its code, then its words (HO_LEN with the code), all in the canvas's panel pixels (cv_oy applied) */
enum { HO_RECT = 1,          /* x y w h colour */
       HO_LINE,              /* x0 y0 x1 y1 (its middle line's ends, 1/2 px) width colour glow, glow's background */
       HO_GLYPH,             /* face glyph x (1/16 px) baseline colour row0 row1 light */
       HO_ICON,              /* id x y size colour flip row0 row1 light */
       HO_ARC };             /* x y r lo hi track value light */
static const uint8_t HO_LEN[] = {0, 6, 9, 9, 10, 9};

static int32_t *hi_c;                               /* the canvas's commands since cv_begin */
static uint32_t hi_cn, hi_ccap;
static int32_t hi_last = -1;                        /* the last command, a rectangle: grown instead of a new one */
static struct { uint16_t w, h, bg; } hi_cv;
static uint32_t hi_mute, hi_stack;                  /* inside a line, a glyph, an icon, a ring: its pixels are its own */
static uint8_t hi_bopen;

static int32_t *hi_put(uint32_t n)
{
    if (hi_cn + n > hi_ccap) {
        uint32_t cap = hi_ccap ? hi_ccap : 4096u;
        int32_t *p;
        while (cap < hi_cn + n)
            cap *= 2u;
        if (!(p = realloc(hi_c, cap * sizeof *p)))
            return 0;
        hi_c = p;
        hi_ccap = cap;
    }
    hi_cn += n;
    hi_last = -1;
    return hi_c + hi_cn - n;
}
static void hi_push(uint32_t muted) { hi_stack = hi_stack << 1 | muted; hi_mute += muted; }
static void hi_end(void) { hi_mute -= hi_stack & 1u; hi_stack >>= 1; }

static void hi_begin(uint32_t w, uint32_t h, uint16_t bg)
{
    hi_cn = 0;
    hi_last = -1;
    hi_mute = hi_stack = 0;
    hi_bopen = 0;
    hi_cv.w = (uint16_t)w;
    hi_cv.h = (uint16_t)h;
    hi_cv.bg = bg;
}

static void hi_rect(int32_t x, int32_t y, int32_t w, int32_t h, uint16_t c)
{
    int32_t *q;
    if (hi_mute || w <= 0 || h <= 0)
        return;
    if (hi_last >= 0) {                             /* (a run of cv_psets, a curve's columns) */
        q = hi_c + hi_last;
        if (q[5] == c && q[2] == y && q[4] == h && q[1] + q[3] == x) {
            q[3] += w;
            return;
        }
        if (q[5] == c && q[1] == x && q[3] == w && q[2] + q[4] == y) {
            q[4] += h;
            return;
        }
    }
    if (!(q = hi_put(6)))
        return;
    q[0] = HO_RECT, q[1] = x, q[2] = y, q[3] = w, q[4] = h, q[5] = c;
    hi_last = (int32_t)(hi_cn - 6u);
}

/* a line through the middles of its end pixels, w px wide (cv_line: 1) */
static void hi_line_w(int32_t x0, int32_t y0, int32_t x1, int32_t y1, int32_t w, uint16_t c, uint32_t glow)
{
    int32_t *q = hi_mute ? 0 : hi_put(9);
    if (q) {
        q[0] = HO_LINE, q[1] = 2 * x0 + 1, q[2] = 2 * (y0 + cv_oy) + 1, q[3] = 2 * x1 + 1, q[4] = 2 * (y1 + cv_oy) + 1;
        q[5] = w, q[6] = c, q[7] = (int32_t)glow, q[8] = cv_bg;   /* (cv_bg: what a glow may paint on, as it is now) */
    }
}
static void hi_line(int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint16_t c, uint32_t glow)
{
    hi_line_w(x0, y0, x1, y1, 1, c, glow);
    hi_push(1);
}
/* cv_line_t: thick lines one below the other, a curve's chord. Here one stroke of that width down their middle, so a
 * curve is as wide where it climbs as where it runs flat; NEON's glow (gfx.c): a wider one under it, on the
 * background only */
static void hi_stroke(int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint16_t c, int32_t thick)
{
    int32_t *q, pass;
    for (pass = ux.neon && thick >= 2 ? 0 : 1; pass < 2 && !hi_mute; pass++) {
        if (!(q = hi_put(9)))
            break;
        q[0] = HO_LINE, q[1] = 2 * x0 + 1, q[2] = 2 * (y0 + cv_oy) + thick, q[3] = 2 * x1 + 1, q[4] = 2 * (y1 + cv_oy) + thick;
        q[5] = pass ? thick : thick + 2, q[6] = pass ? c : ux_mix(c, cv_bg, 62), q[7] = !pass, q[8] = cv_bg;
    }
    hi_push(1);
}

/* text_run: a glyph of one of Barlow's faces (the pixel faces have no outline: their bitmaps' pixels). One with
 * phases sits at its true pen; a figure or a point (one phase) at the rounded pen, where the firmware puts it, so a
 * number drawn a character at a time (the rolling digits) stays in one piece */
static void hi_glyph(const void *fv, uint32_t ch, int32_t x, int32_t pen, int32_t pos, int32_t y, const uint16_t *rv)
{
    const aafont_t *f = fv;
    aag_t g0, g1;
    uint32_t k, gi;
    int32_t *q;
    for (k = 0; k < 4u && UF_FACE[0][k] != f; k++)
        ;
    if (!rv || hi_mute || k == 4u || (gi = glyph(f, ch) >> f->psh) >= OL_TEXT[k]->n || gi >= 128u ||
        !OL_TEXT[k]->g[gi].n || !(q = hi_put(9))) {
        hi_push(0);
        return;
    }
    aag_get(f, gi << f->psh, &g0);
    if (f->psh)
        aag_get(f, (gi << f->psh) + 1u, &g1);
    q[0] = HO_GLYPH, q[1] = (int32_t)k, q[2] = (int32_t)gi;
    q[3] = x * 16 + (f->psh && g1.off != g0.off ? pen : pos);
    q[4] = y + f->asc + cv_oy;
    q[5] = swap16(rv[15]);                          /* (the ramp's last step: the ink) */
    q[6] = cv_cy0, q[7] = cv_cy1, q[8] = ux.light;
    hi_push(1);
}

/* (2.8) THEME CRYPT and NEON: an icon as their text, the pixels the unit draws (hi_bitmap). Their icons are inked
 * through a ramp from fg to a bg that is not the colour under them (NEON's cyan eye, CRYPT's two-tone gear): an
 * outline in fg alone lost both the second colour and the themes' pixel look */
static void hi_icon(int32_t x, int32_t y, uint32_t size, uint32_t id, uint16_t fg)
{
    int32_t *q;
    if (hi_mute || ux.crypt || ux.neon || id >= OL_ICON.n || !OL_ICON.g[id].n || !(q = hi_put(10))) {
        hi_push(0);
        return;
    }
    q[0] = HO_ICON, q[1] = (int32_t)id, q[2] = x, q[3] = y + cv_oy, q[4] = (int32_t)size, q[5] = fg, q[6] = cv_flip;
    q[7] = cv_cy0, q[8] = cv_cy1, q[9] = ux.light;
    hi_push(1);
}

static void hi_arc(int32_t x, int32_t y, int32_t r, int32_t lo, int32_t hi, uint16_t tr, uint16_t vc)
{
    int32_t *q = hi_mute ? 0 : hi_put(9);
    if (q)
        q[0] = HO_ARC, q[1] = x, q[2] = y + cv_oy, q[3] = r, q[4] = lo, q[5] = hi, q[6] = tr, q[7] = vc, q[8] = ux.light;
    hi_push(1);
}

/* a bitmap with no outline: the canvas pixels it changes, as rectangles of what they became */
static uint16_t hi_snap[CV_MAX];
static int32_t hi_b[4];
static void hi_bitmap(int32_t x, int32_t y, int32_t w, int32_t h)
{
    int32_t x1 = x + w, y1 = y + h, j;
    hi_bopen = 0;
    if (hi_mute)
        return;
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    if (x1 > (int32_t)cv_w) x1 = (int32_t)cv_w;
    if (y1 > (int32_t)cv_h) y1 = (int32_t)cv_h;
    if (x >= x1 || y >= y1)
        return;
    for (j = y; j < y1; j++)
        memcpy(hi_snap + (uint32_t)j * cv_w + (uint32_t)x, cv_px + (uint32_t)j * cv_w + (uint32_t)x, (size_t)(x1 - x) * 2u);
    hi_b[0] = x, hi_b[1] = y, hi_b[2] = x1, hi_b[3] = y1;
    hi_bopen = 1;
}
static void hi_bitmap_end(void)
{
    int32_t i, j, n;
    if (!hi_bopen)
        return;
    hi_bopen = 0;
    for (j = hi_b[1]; j < hi_b[3]; j++) {
        const uint16_t *now = cv_px + (uint32_t)j * cv_w, *was = hi_snap + (uint32_t)j * cv_w;
        for (i = hi_b[0]; i < hi_b[2]; i += n) {
            n = 1;
            if (now[i] == was[i])
                continue;
            while (i + n < hi_b[2] && now[i + n] == now[i] && now[i + n] != was[i + n])
                n++;
            hi_rect(i, j, n, 1, swap16(now[i]));
        }
    }
}

/* ------------------------------------------------------------- the pieces --- */
typedef struct {
    int16_t x, y, w, h;                             /* the panel pixels it covers */
    int16_t cx, cy;                                 /* its canvas's top-left on the panel */
    uint16_t bg, vhs, prev, next;                   /* bg: what its canvas was cleared to; prev, next: + 1 */
    uint8_t used, vhs_on;                           /* vhs_on: NEON's paused page (gfx.c cv_vhs), towards vhs */
    uint32_t live, n;                               /* pixels still on top; command words */
    int32_t *cmd;
} hi_piece_t;
static hi_piece_t hi_p[HI_NP];
static uint16_t hi_own[240 * 240];                  /* the piece on top at each panel pixel, + 1 (0: none) */
static uint16_t hi_head, hi_tail;                   /* in the order drawn, + 1 */
static uint16_t hi_free[HI_NP], hi_nfree;
static uint8_t hi_init;
static uint32_t hi_np, hi_words;

static void hi_drop(uint32_t i)                     /* out of the list, its commands freed */
{
    hi_piece_t *p = &hi_p[i];
    if (p->prev) hi_p[p->prev - 1u].next = p->next; else hi_head = p->next;
    if (p->next) hi_p[p->next - 1u].prev = p->prev; else hi_tail = p->prev;
    free(p->cmd);
    hi_words -= p->n;
    hi_np--;
    p->cmd = 0;
    p->used = 0;
    hi_free[hi_nfree++] = (uint16_t)i;
}

static void hi_draw(const hi_piece_t *p);
static void hi_piece(int32_t x, int32_t y, int32_t w, int32_t h, int32_t cx, int32_t cy, uint16_t bg,
                     const int32_t *cmd, uint32_t n, uint32_t vhs)
{
    hi_piece_t *p;
    uint32_t i, k;
    int32_t a, b;
    if (x < 0) w += x, x = 0;
    if (y < 0) h += y, y = 0;
    if (x + w > 240) w = 240 - x;
    if (y + h > 240) h = 240 - y;
    if (w <= 0 || h <= 0)
        return;
    if (!hi_init) {
        for (i = 0; i < HI_NP; i++)
            hi_free[i] = (uint16_t)(HI_NP - 1u - i);
        hi_nfree = HI_NP;
        hi_init = 1;
    }
    if (!hi_nfree) {                                /* (never seen: the oldest piece is let go, its pixels nobody's) */
        i = hi_head - 1u;
        for (k = 0; k < 240u * 240u; k++)
            if (hi_own[k] == i + 1u)
                hi_own[k] = 0;
        hi_drop(i);
    }
    i = hi_free[--hi_nfree];
    p = &hi_p[i];
    p->x = (int16_t)x, p->y = (int16_t)y, p->w = (int16_t)w, p->h = (int16_t)h;
    p->cx = (int16_t)cx, p->cy = (int16_t)cy;
    p->bg = bg;
    p->vhs_on = vhs != 0u;
    p->vhs = ux.bg;
    p->used = 1;
    p->live = (uint32_t)(w * h);
    p->cmd = n ? malloc(n * sizeof *cmd) : 0;
    p->n = p->cmd ? n : 0u;
    if (p->n)
        memcpy(p->cmd, cmd, n * sizeof *cmd);
    hi_words += p->n;
    hi_np++;
    for (b = y; b < y + h; b++)                     /* on top of what was there: a piece with nothing left goes */
        for (a = x; a < x + w; a++) {
            uint16_t *o = &hi_own[b * 240 + a];
            if (*o && !--hi_p[*o - 1u].live)
                hi_drop(*o - 1u);
            *o = (uint16_t)(i + 1u);
        }
    p->prev = hi_tail;
    p->next = 0;
    if (hi_tail) hi_p[hi_tail - 1u].next = (uint16_t)(i + 1u); else hi_head = (uint16_t)(i + 1u);
    hi_tail = (uint16_t)(i + 1u);
    hi_draw(p);
}

static void hi_blit(uint32_t x, uint32_t y, uint32_t r0, uint32_t vhs)
{
    if (r0 < hi_cv.h)
        hi_piece((int32_t)x, (int32_t)(y + r0), hi_cv.w, (int32_t)(hi_cv.h - r0), (int32_t)x, (int32_t)y, hi_cv.bg,
                 hi_c, hi_cn, vhs);
}
static void hi_fill(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint16_t c)
{
    if (x < 240u && y < 240u)
        hi_piece((int32_t)x, (int32_t)y, (int32_t)(w > 240u ? 240u : w), (int32_t)(h > 240u ? 240u : h), (int32_t)x,
                 (int32_t)y, c, 0, 0, 0);
}

/* ------------------------------------------------------------ the picture --- */
static uint32_t *hi_fb;                             /* 240 s x 240 s, RGBA (R the low byte) */
static uint32_t hi_s;
static int32_t hi_k[4];                             /* the piece being drawn: its box in the picture (x0 y0 x1 y1) */
static int32_t hi_ox, hi_oy;                        /* .. and its canvas's top-left */
static int32_t hi_d[4], hi_dout[4];                 /* what changed (x0 y0 x1 y1) */
static uint32_t hi_drawn[HO_ARC + 1];               /* commands drawn so far, by their code (web_hi_stat: the test's) */

static uint32_t hi_rgba(uint32_t c)                 /* RGB565 -> RGBA, as the page's own conversion */
{
    return 0xFF000000u | ((c & 31u) * 255u + 15u) / 31u << 16 | ((c >> 5 & 63u) * 255u + 31u) / 63u << 8 |
           ((c >> 11 & 31u) * 255u + 15u) / 31u;
}
static inline uint32_t hi_mix(uint32_t d, uint32_t s, uint32_t a)   /* d towards s by a / 256 (a 0..256) */
{
    uint32_t rb = d & 0xFF00FFu, g = d & 0xFF00u;
    rb = (((s & 0xFF00FFu) - rb) * a + (rb << 8)) >> 8 & 0xFF00FFu;
    g = (((s & 0xFF00u) - g) * a + (g << 8)) >> 8 & 0xFF00u;
    return 0xFF000000u | rb | g;
}
/* coverage 0..255 -> how much ink, 0..256: gfx.c's curves (a little heavier for light ink on dark), between their steps */
static uint16_t hi_cu[2][256];
static void hi_curves(void)
{
    uint32_t a, l;
    for (l = 0; l < 2u; l++)
        for (a = 0; a < 256u; a++) {
            const uint8_t *cv = l ? CURVE_LIGHT : CURVE_DARK;
            uint32_t t = a * 15u, i = t / 255u, v = cv[i] * 255u + (i < 15u ? (cv[i + 1u] - cv[i]) * (t % 255u) : 0u);
            hi_cu[l][a] = (uint16_t)((v * 256u + 32512u) / 65025u);
        }
}

static void hi_box(int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint32_t v)   /* picture pixels, in the piece's box */
{
    const int32_t W = 240 * (int32_t)hi_s;
    int32_t x, y;
    if (x0 < hi_k[0]) x0 = hi_k[0];
    if (y0 < hi_k[1]) y0 = hi_k[1];
    if (x1 > hi_k[2]) x1 = hi_k[2];
    if (y1 > hi_k[3]) y1 = hi_k[3];
    for (y = y0; y < y1; y++) {
        uint32_t *r = hi_fb + y * W;
        for (x = x0; x < x1; x++)
            r[x] = v;
    }
}

/* a shape's coverage, made from its outline at the picture's size: kept until the size changes */
typedef struct { uint8_t *cov; int32_t bx, by, bw, bh; uint8_t done; } hi_bm_t;
static hi_bm_t hi_gt[4][128];                       /* the faces' glyphs */
#define HI_ISZ 4u
static struct { uint16_t size; hi_bm_t g[ICON_COUNT]; } hi_gi[HI_ISZ];   /* the icons, by the cell sizes met */
static uint32_t hi_cache;
static float *hi_acc;
static uint32_t hi_acap;

/* signed area of one edge into the accumulation rows (exact coverage: a running sum along a row gives each pixel's) */
static void hi_edge(float *a, int32_t w, int32_t h, float x0, float y0, float x1, float y1)
{
    float dir = 1.0f, dxdy, x, t;
    int32_t y, yb;
    if (y0 == y1)
        return;
    if (y0 > y1) {
        t = x0, x0 = x1, x1 = t;
        t = y0, y0 = y1, y1 = t;
        dir = -1.0f;
    }
    dxdy = (x1 - x0) / (y1 - y0);
    x = x0;
    yb = (int32_t)__builtin_ceilf(y1);
    if (yb > h)
        yb = h;
    for (y = (int32_t)y0; y < yb; y++) {
        float *l = a + y * w;
        float dy = ((float)(y + 1) < y1 ? (float)(y + 1) : y1) - ((float)y > y0 ? (float)y : y0);
        float xn = x + dxdy * dy, d = dy * dir, xa = x < xn ? x : xn, xb = x < xn ? xn : x;
        float xaf = __builtin_floorf(xa), xbc = __builtin_ceilf(xb);
        int32_t xi = (int32_t)xaf, xj = (int32_t)xbc, k;
        if (xj <= xi + 1) {
            float xm = 0.5f * (x + xn) - xaf;
            l[xi] += d - d * xm;
            l[xi + 1] += d * xm;
        } else {
            float s = 1.0f / (xb - xa), f0 = xa - xaf, a0 = 0.5f * s * (1.0f - f0) * (1.0f - f0);
            float f1 = xb - xbc + 1.0f, am = 0.5f * s * f1 * f1;
            l[xi] += d * a0;
            if (xj == xi + 2) {
                l[xi + 1] += d * (1.0f - a0 - am);
            } else {
                float a1 = s * (1.5f - f0);
                l[xi + 1] += d * (a1 - a0);
                for (k = xi + 2; k < xj - 1; k++)
                    l[k] += d * s;
                l[xj - 1] += d * (1.0f - a1 - (float)(xj - xi - 3) * s - am);
            }
            l[xj] += d * am;
        }
        x = xn;
    }
}

/* glyph g of face f at sc picture pixels a font unit, its origin fx right of a pixel's edge: o, relative to the
 * origin (y: the baseline) */
static void hi_raster(const ol_face_t *f, const ol_glyph_t *g, float sc, float fx, hi_bm_t *o)
{
    const int16_t *p = f->p + g->off, *e = p + g->n, *q;
    float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f, px = 0, py = 0, sx = 0, sy = 0;
    int32_t w, h, i, j, open = 0;
    o->done = 1;
    o->cov = 0;
    o->bw = o->bh = 0;
    for (q = p; q < e;) {
        int32_t n = *q++ == 2 ? 2 : 1;
        for (; n--; q += 2) {
            float X = (float)q[0] * sc + fx, Y = -(float)q[1] * sc;
            if (X < x0) x0 = X;
            if (X > x1) x1 = X;
            if (Y < y0) y0 = Y;
            if (Y > y1) y1 = Y;
        }
    }
    if (x1 < x0)
        return;
    o->bx = (int32_t)__builtin_floorf(x0) - 1;
    o->by = (int32_t)__builtin_floorf(y0);
    w = (int32_t)__builtin_ceilf(x1) - o->bx + 2;
    h = (int32_t)__builtin_ceilf(y1) - o->by + 1;
    if ((uint32_t)(w * h) > hi_acap) {
        free(hi_acc);
        hi_acap = (uint32_t)(w * h);
        if (!(hi_acc = malloc(hi_acap * sizeof *hi_acc))) {
            hi_acap = 0;
            return;
        }
    }
    if (!(o->cov = malloc((size_t)(w * h))))
        return;
    memset(hi_acc, 0, (size_t)(w * h) * sizeof *hi_acc);
#define OX(v) ((float)(v) * sc + fx - (float)o->bx)
#define OY(v) (-(float)(v) * sc - (float)o->by)
    for (q = p; q < e;) {
        int32_t op = *q++;
        if (op == 0) {
            if (open)
                hi_edge(hi_acc, w, h, px, py, sx, sy);
            sx = px = OX(q[0]), sy = py = OY(q[1]);
            open = 1;
            q += 2;
        } else if (op == 1) {
            float X = OX(q[0]), Y = OY(q[1]);
            hi_edge(hi_acc, w, h, px, py, X, Y);
            px = X, py = Y;
            q += 2;
        } else {                                     /* a quadratic: as many chords as keep it within 0.1 px */
            float cx = OX(q[0]), cy = OY(q[1]), X = OX(q[2]), Y = OY(q[3]), ax = px, ay = py;
            float ddx = ax - 2.0f * cx + X, ddy = ay - 2.0f * cy + Y, dev = __builtin_sqrtf(ddx * ddx + ddy * ddy);
            int32_t n = dev > 0.4f ? (int32_t)__builtin_ceilf(__builtin_sqrtf(dev / 0.4f)) : 1, k;
            if (n > 64)
                n = 64;
            for (k = 1; k <= n; k++) {
                float t = (float)k / (float)n, u = 1.0f - t;
                float qx = k == n ? X : u * u * ax + 2.0f * u * t * cx + t * t * X;
                float qy = k == n ? Y : u * u * ay + 2.0f * u * t * cy + t * t * Y;
                hi_edge(hi_acc, w, h, px, py, qx, qy);
                px = qx, py = qy;
            }
            q += 4;
        }
    }
#undef OX
#undef OY
    if (open)
        hi_edge(hi_acc, w, h, px, py, sx, sy);
    for (j = 0; j < h; j++) {
        float s = 0.0f;
        for (i = 0; i < w; i++) {
            float v;
            s += hi_acc[j * w + i];
            v = s < 0.0f ? -s : s;
            o->cov[j * w + i] = (uint8_t)(v >= 1.0f ? 255 : (int32_t)(v * 255.0f + 0.5f));
        }
    }
    o->bw = w;
    o->bh = h;
    hi_cache += (uint32_t)(w * h);
}

static void hi_cache_clear(void)
{
    uint32_t k, i;
    for (k = 0; k < 4u; k++)
        for (i = 0; i < 128u; i++) {
            free(hi_gt[k][i].cov);
            memset(&hi_gt[k][i], 0, sizeof hi_gt[k][i]);
        }
    for (k = 0; k < HI_ISZ; k++) {
        for (i = 0; i < ICON_COUNT; i++)
            free(hi_gi[k].g[i].cov);
        memset(&hi_gi[k], 0, sizeof hi_gi[k]);
    }
    hi_cache = 0;
}

/* a shape's coverage as ink c over what is there: its origin at (x, y) of the picture, picture rows r0 .. r1 - 1
 * only; mir >= 0: mirrored left <-> right, a column x going to mir - x */
static void hi_ink(const hi_bm_t *b, int32_t x, int32_t y, uint32_t c, int32_t r0, int32_t r1, uint32_t light, int32_t mir)
{
    const int32_t W = 240 * (int32_t)hi_s;
    const uint16_t *cu = hi_cu[light ? 1 : 0];
    int32_t i, j, i0 = 0, i1 = b->bw, j0 = 0, j1 = b->bh;
    x += b->bx;
    y += b->by;
    if (r0 < hi_k[1]) r0 = hi_k[1];
    if (r1 > hi_k[3]) r1 = hi_k[3];
    if (y + j0 < r0) j0 = r0 - y;
    if (y + j1 > r1) j1 = r1 - y;
    if (mir < 0) {
        if (x + i0 < hi_k[0]) i0 = hi_k[0] - x;
        if (x + i1 > hi_k[2]) i1 = hi_k[2] - x;
    }
    for (j = j0; j < j1; j++) {
        const uint8_t *s = b->cov + j * b->bw;
        uint32_t *r = hi_fb + (y + j) * W;
        for (i = i0; i < i1; i++) {
            int32_t at = mir < 0 ? x + i : mir - (x + i);
            if (s[i] && at >= hi_k[0] && at < hi_k[2])
                r[at] = hi_mix(r[at], c, cu[s[i]]);
        }
    }
}

/* a line, its middle line from (x0, y0) to (x1, y1) (canvas, 1/2 px), wd px wide. One pixel wide along the grid:
 * those pixels, as the panel's. Else a line of that width with round ends (a curve's chords join without a seam).
 * glow: only where the canvas is still bg (gfx.c) */
static void hi_seg(int32_t x0, int32_t y0, int32_t x1, int32_t y1, int32_t wd, uint32_t c, uint32_t glow, uint32_t bg)
{
    const int32_t S = (int32_t)hi_s, W = 240 * S;
    const float r = 0.5f * (float)(S * wd);
    float ax, ay, vx, vy, il;
    int32_t x, y, ya, yb;
    if (wd == 1 && (x0 == x1 || y0 == y1)) {
        int32_t bx0, by0, bx1, by1;
        x0 >>= 1, y0 >>= 1, x1 >>= 1, y1 >>= 1;       /* (odd: a pixel's middle) */
        bx0 = hi_ox + (x0 < x1 ? x0 : x1) * S, by0 = hi_oy + (y0 < y1 ? y0 : y1) * S;
        bx1 = hi_ox + ((x0 < x1 ? x1 : x0) + 1) * S, by1 = hi_oy + ((y0 < y1 ? y1 : y0) + 1) * S;
        if (!glow) {
            hi_box(bx0, by0, bx1, by1, c);
            return;
        }
        if (bx0 < hi_k[0]) bx0 = hi_k[0];
        if (by0 < hi_k[1]) by0 = hi_k[1];
        if (bx1 > hi_k[2]) bx1 = hi_k[2];
        if (by1 > hi_k[3]) by1 = hi_k[3];
        for (y = by0; y < by1; y++)
            for (x = bx0; x < bx1; x++)
                if (hi_fb[y * W + x] == bg)
                    hi_fb[y * W + x] = c;
        return;
    }
    ax = (float)hi_ox + 0.5f * (float)(x0 * S);
    ay = (float)hi_oy + 0.5f * (float)(y0 * S);
    vx = 0.5f * (float)((x1 - x0) * S);
    vy = 0.5f * (float)((y1 - y0) * S);
    il = vx != 0.0f || vy != 0.0f ? 1.0f / (vx * vx + vy * vy) : 0.0f;
    ya = (int32_t)__builtin_floorf((vy < 0 ? ay + vy : ay) - r - 1.0f);
    yb = (int32_t)__builtin_ceilf((vy < 0 ? ay : ay + vy) + r + 1.0f);
    if (ya < hi_k[1]) ya = hi_k[1];
    if (yb > hi_k[3]) yb = hi_k[3];
    for (y = ya; y < yb; y++) {
        float t0 = 0.0f, t1 = 1.0f, xa, xb;
        int32_t xl, xr;
        uint32_t *row = hi_fb + y * W;
        if (vy != 0.0f) {                            /* (the part of the line this row can meet) */
            t0 = ((float)y - r - 1.0f - ay) / vy, t1 = ((float)y + r + 2.0f - ay) / vy;
            t0 = t0 < 0 ? 0 : t0 > 1 ? 1 : t0;
            t1 = t1 < 0 ? 0 : t1 > 1 ? 1 : t1;
        }
        xa = ax + t0 * vx, xb = ax + t1 * vx;
        xl = (int32_t)__builtin_floorf((xa < xb ? xa : xb) - r - 1.0f);
        xr = (int32_t)__builtin_ceilf((xa < xb ? xb : xa) + r + 1.0f);
        if (xl < hi_k[0]) xl = hi_k[0];
        if (xr > hi_k[2]) xr = hi_k[2];
        for (x = xl; x < xr; x++) {
            float px = (float)x + 0.5f - ax, py = (float)y + 0.5f - ay, t = (px * vx + py * vy) * il, dx, dy, cov;
            t = t < 0 ? 0 : t > 1 ? 1 : t;
            dx = px - t * vx, dy = py - t * vy;
            cov = r + 0.5f - __builtin_sqrtf(dx * dx + dy * dy);
            if (cov <= 0.0f || (glow && row[x] != bg))
                continue;
            row[x] = hi_mix(row[x], c, cov >= 1.0f ? 256u : (uint32_t)(cov * 256.0f));
        }
    }
}

/* a knob's ring (ui_graph.c knob_arc): its box's top-left (x, y), outer radius r, 2 px wide, the 270 degrees round
 * 12 o'clock (1/1024 turn, clockwise: -384 .. 384); lo .. hi of it in the value's colour, the rest in the track's */
static void hi_ring(int32_t x, int32_t y, int32_t r, int32_t lo, int32_t hi, uint32_t tr, uint32_t vc, uint32_t light)
{
    const int32_t S = (int32_t)hi_s, W = 240 * S;
    const uint16_t *cu = hi_cu[light ? 1 : 0];
    const float cx = (float)(hi_ox + (x + r) * S), cy = (float)(hi_oy + (y + r) * S), r1 = (float)(r * S), r0 = (float)((r - 2) * S);
    int32_t x0 = hi_ox + x * S - 1, y0 = hi_oy + y * S - 1, x1 = hi_ox + (x + 2 * r) * S + 1, y1 = hi_oy + (y + 2 * r) * S + 1, i, j;
    if (x0 < hi_k[0]) x0 = hi_k[0];
    if (y0 < hi_k[1]) y0 = hi_k[1];
    if (x1 > hi_k[2]) x1 = hi_k[2];
    if (y1 > hi_k[3]) y1 = hi_k[3];
    for (j = y0; j < y1; j++)
        for (i = x0; i < x1; i++) {
            float dx = (float)i + 0.5f - cx, dy = (float)j + 0.5f - cy, d = __builtin_sqrtf(dx * dx + dy * dy);
            float a = r1 - d < d - r0 ? r1 - d + 0.5f : d - r0 + 0.5f, ang, e;
            if (a <= 0.0f)
                continue;
            ang = __builtin_atan2f(dx, -dy) * (512.0f / 3.14159265f);
            e = (384.0f - (ang < 0 ? -ang : ang)) * d * (3.14159265f / 512.0f) + 0.5f;   /* (the ring's two ends) */
            if (e <= 0.0f)
                continue;
            if (a > 1.0f) a = 1.0f;
            if (e < 1.0f) a *= e;
            hi_fb[j * W + i] = hi_mix(hi_fb[j * W + i], ang >= (float)lo - 0.5f && ang <= (float)hi + 0.5f ? vc : tr,
                                      cu[(uint32_t)(a * 255.0f)]);
        }
}

static void hi_draw(const hi_piece_t *p)
{
    const int32_t S = (int32_t)hi_s, W = 240 * S;
    const int32_t *q = p->cmd, *e = q + p->n;
    int32_t x, y;
    if (!S)
        return;
    hi_k[0] = p->x * S, hi_k[1] = p->y * S, hi_k[2] = (p->x + p->w) * S, hi_k[3] = (p->y + p->h) * S;
    hi_ox = p->cx * S, hi_oy = p->cy * S;
    hi_box(hi_k[0], hi_k[1], hi_k[2], hi_k[3], hi_rgba(p->bg));
    for (; q < e; q += HO_LEN[q[0]]) {
        hi_drawn[q[0]]++;
        if (q[0] == HO_RECT) {
            hi_box(hi_ox + q[1] * S, hi_oy + q[2] * S, hi_ox + (q[1] + q[3]) * S, hi_oy + (q[2] + q[4]) * S, hi_rgba((uint32_t)q[5]));
        } else if (q[0] == HO_LINE) {
            hi_seg(q[1], q[2], q[3], q[4], q[5], hi_rgba((uint32_t)q[6]), (uint32_t)q[7], hi_rgba((uint32_t)q[8]));
        } else if (q[0] == HO_GLYPH) {
            const ol_face_t *f = OL_TEXT[q[1]];
            hi_bm_t *b = &hi_gt[q[1]][q[2]];
            if (!b->done)
                hi_raster(f, &f->g[q[2]], (float)(f->px * S) / (float)f->upm, (float)(f->g[q[2]].dx * S) / 64.0f, b);
            if (b->cov)                             /* (the origin: the pen to the nearest picture pixel) */
                hi_ink(b, hi_ox + ((q[3] * S + 8) >> 4), hi_oy + q[4] * S, hi_rgba((uint32_t)q[5]), hi_oy + q[6] * S,
                       hi_oy + q[7] * S, (uint32_t)q[8], -1);
        } else if (q[0] == HO_ICON) {
            uint32_t k;
            hi_bm_t *b;
            for (k = 0; k < HI_ISZ - 1u && hi_gi[k].size && hi_gi[k].size != (uint32_t)q[4]; k++)
                ;
            if (hi_gi[k].size != (uint32_t)q[4]) {  /* (a fourth size: the last slot is made again) */
                uint32_t i;
                for (i = 0; i < ICON_COUNT; i++) {
                    hi_cache -= (uint32_t)(hi_gi[k].g[i].bw * hi_gi[k].g[i].bh);
                    free(hi_gi[k].g[i].cov);
                }
                memset(&hi_gi[k], 0, sizeof hi_gi[k]);
                hi_gi[k].size = (uint16_t)q[4];
            }
            b = &hi_gi[k].g[q[1]];
            if (!b->done)
                hi_raster(&OL_ICON, &OL_ICON.g[q[1]], (float)(q[4] * S) / (float)OL_ICON.upm, 0.0f, b);
            if (b->cov) {                           /* (the em in its cell: aa_raster.raster_icon's ascender, 1/16 px up) */
                int32_t asc16 = (OL_ICON.asc * q[4] * 16 + OL_ICON.upm - 1) / OL_ICON.upm;
                int32_t ix = hi_ox + q[2] * S, iy = hi_oy + q[3] * S + ((asc16 * S + 8) >> 4);
                hi_ink(b, ix, iy, hi_rgba((uint32_t)q[5]), hi_oy + q[7] * S, hi_oy + q[8] * S, (uint32_t)q[9],
                       q[6] ? 2 * ix + q[4] * S - 1 : -1);
            }
        } else {
            hi_ring(q[1], q[2], q[3], q[4], q[5], hi_rgba((uint32_t)q[6]), hi_rgba((uint32_t)q[7]), (uint32_t)q[8]);
        }
    }
    if (p->vhs_on) {                                /* (gfx.c cv_vhs_rows: every other panel row 55 % towards BG) */
        uint32_t c = hi_rgba(p->vhs);
        for (y = hi_k[1]; y < hi_k[3]; y++)
            if ((y / S) & 1)
                for (x = hi_k[0]; x < hi_k[2]; x++)
                    hi_fb[y * W + x] = hi_mix(hi_fb[y * W + x], c, 141u);
    }
    if (hi_d[2] <= hi_d[0]) {
        memcpy(hi_d, hi_k, sizeof hi_d);
    } else {
        if (hi_k[0] < hi_d[0]) hi_d[0] = hi_k[0];
        if (hi_k[1] < hi_d[1]) hi_d[1] = hi_k[1];
        if (hi_k[2] > hi_d[2]) hi_d[2] = hi_k[2];
        if (hi_k[3] > hi_d[3]) hi_d[3] = hi_k[3];
    }
}

/* --------------------------------------------------------------- the page's --- */
EXPORT uint32_t web_hi_scale(uint32_t s)
{
    uint32_t i, n;
    if (s > HI_MAX)
        s = HI_MAX;
    if (s == hi_s)
        return s;
    free(hi_fb);
    hi_fb = 0;
    hi_s = 0;
    hi_cache_clear();
    memset(hi_d, 0, sizeof hi_d);
    if (!s)
        return 0;
    n = 240u * s * 240u * s;
    if (!(hi_fb = malloc((size_t)n * 4u)))
        return 0;
    if (!hi_cu[0][255])
        hi_curves();
    for (i = 0; i < n; i++)
        hi_fb[i] = 0xFF000000u;
    hi_s = s;
    for (i = hi_head; i; i = hi_p[i - 1u].next)     /* every piece kept, in the order drawn */
        hi_draw(&hi_p[i - 1u]);
    hi_d[0] = hi_d[1] = 0;
    hi_d[2] = hi_d[3] = (int32_t)(240u * s);
    return s;
}
EXPORT uint32_t *web_hi_screen(void) { return hi_fb; }
EXPORT int32_t *web_hi_dirty(void)
{
    hi_dout[0] = hi_d[0], hi_dout[1] = hi_d[1];
    hi_dout[2] = hi_d[2] > hi_d[0] ? hi_d[2] - hi_d[0] : 0;
    hi_dout[3] = hi_d[3] > hi_d[1] ? hi_d[3] - hi_d[1] : 0;
    memset(hi_d, 0, sizeof hi_d);
    return hi_dout;
}
/* 0 the multiple, 1 pieces kept, 2 their command words, 3 bytes of coverage kept; drawn so far: 4 rectangles, 5 lines,
 * 6 glyphs from outlines, 7 icons from outlines, 8 knob rings */
EXPORT uint32_t web_hi_stat(uint32_t k)
{
    return k == 0u ? hi_s : k == 1u ? hi_np : k == 2u ? hi_words : k == 3u ? hi_cache : k <= 8u ? hi_drawn[k - 3u] : 0u;
}
