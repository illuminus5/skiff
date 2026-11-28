/* SPDX-License-Identifier: GPL-3.0-only */
/* (Skiff Studio) the high-resolution screen's hooks into the firmware's drawing (gfx.c "HI_HOOKS"; icons.c, ui_graph.c):
 * declared here, before the firmware's sources; what they do is hires.c, after them. */
#define HI_HOOKS 1
static void hi_begin(uint32_t w, uint32_t h, uint16_t bg);
static void hi_blit(uint32_t x, uint32_t y, uint32_t r0, uint32_t vhs);
static void hi_fill(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint16_t c);
static void hi_rect(int32_t x, int32_t y, int32_t w, int32_t h, uint16_t c);
static void hi_line(int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint16_t c, uint32_t glow);
static void hi_stroke(int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint16_t c, int32_t thick);
static void hi_glyph(const void *f, uint32_t ch, int32_t x, int32_t pen, int32_t pos, int32_t y, const uint16_t *rv);
static void hi_icon(int32_t x, int32_t y, uint32_t size, uint32_t id, uint16_t fg);
static void hi_arc(int32_t x, int32_t y, int32_t r, int32_t lo, int32_t hi, uint16_t tr, uint16_t vc);
static void hi_bitmap(int32_t x, int32_t y, int32_t w, int32_t h);
static void hi_bitmap_end(void);
static void hi_end(void);
#define HI_BEGIN(w, h, bg) hi_begin(w, h, bg)
#define HI_BLIT(x, y, r0) hi_blit(x, y, r0, cv_vhs)
#define HI_FILL(x, y, w, h, c) hi_fill(x, y, w, h, c)
#define HI_RECT(x, y, w, h, c) hi_rect(x, y, w, h, c)
#define HI_LINE(x0, y0, x1, y1, c) hi_line(x0, y0, x1, y1, c, cv_glow)
#define HI_LINE_END() hi_end()
#define HI_STROKE(x0, y0, x1, y1, c, thick) hi_stroke(x0, y0, x1, y1, c, thick)
#define HI_STROKE_END() hi_end()
#define HI_GLYPH(f, ch, x, pen, pos, y, rv) hi_glyph(f, ch, x, pen, pos, y, rv)
#define HI_GLYPH_END() hi_end()
#define HI_ICON(x, y, size, id, fg) hi_icon(x, y, size, id, fg)
#define HI_ICON_END() hi_end()
#define HI_ARC(x, y, r, lo, hi, tr, vc) hi_arc(x, y, r, lo, hi, tr, vc)
#define HI_ARC_END() hi_end()
#define HI_BITMAP(x, y, w, h) hi_bitmap(x, y, w, h)
#define HI_BITMAP_END() hi_bitmap_end()
