/* SPDX-License-Identifier: GPL-3.0-only */
/* Skiff: the update loader's screen (loader.c; tests/ldr_screen_test.c). A unit whose install was cut off comes back
 * to the loader at every power-on, and showed a black screen while M-Upgrade can't see "Felucca Update": UPDATE MODE
 * and what it waits for, then WRITING and a bar while the app area is written. Drawn with the loader's own 5 x 7
 * letters (the app area may be half written: never read), before USB starts (USB is polled: the panel's ~0.3 s init
 * would leave the host's enumeration unanswered) */
static const uint8_t LDR_FONT[23][7] = {                        /* 'A'..'W', rows, bit 4 the left dot; J/Q/V empty */
    {0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11}, {0x1E, 0x11, 0x11, 0x1E, 0x11, 0x11, 0x1E},   /* A B */
    {0x0E, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0E}, {0x1E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x1E},   /* C D */
    {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F}, {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10},   /* E F */
    {0x0E, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0F}, {0x11, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11},   /* G H */
    {0x0E, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E}, {0},                                           /* I J */
    {0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11}, {0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F},   /* K L */
    {0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11}, {0x11, 0x11, 0x19, 0x15, 0x13, 0x11, 0x11},   /* M N */
    {0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E}, {0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10, 0x10},   /* O P */
    {0},                                        {0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11},   /* Q R */
    {0x0F, 0x10, 0x10, 0x0E, 0x01, 0x01, 0x1E}, {0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04},   /* S T */
    {0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E}, {0},                                           /* U V */
    {0x11, 0x11, 0x11, 0x15, 0x15, 0x15, 0x0A},                                                /* W */
};
#define LDR_INK 0xFFFFu
#define LDR_TITLE 0x2616u                /* teal, #22C3B4: calm (the orange read as an error) */
#define LDR_BAR 0x2616u                  /* teal, #22C3B4 */
#define LDR_DIM 0x2104u                  /* the bar's track */
#define LDR_BAR_X 20u
#define LDR_BAR_Y 190u
#define LDR_BAR_W 200u

#ifndef FELUCCA_LOADER
static uint32_t ldr_missing;                        /* letters drawn as gaps: 0 (ldr_screen_test) */
#endif
static void ldr_text(uint32_t y, uint32_t s, uint16_t c, const char *t)   /* centred, a dot s x s px */
{
    uint32_t n = 0, x, r, k, i;
    while (t[n])
        n++;
    if (!n)
        return;
    for (x = (240u - (n * 6u - 1u) * s) / 2u; *t; t++, x += 6u * s) {
        k = (uint32_t)(uint8_t)*t - 'A';
        if (k >= 23u || !LDR_FONT[k][0]) {
#ifndef FELUCCA_LOADER
            ldr_missing += *t != ' ';                   /* (a letter the font lacks: a gap) */
#endif
            continue;
        }
        for (r = 0; r < 7u; r++) {
            uint32_t m = LDR_FONT[k][r];
            for (i = 0; i < 5u; i++, m <<= 1)
                if (m & 0x10u)
                    lcd_fill(x + i * s, y + r * s, s, s, c);
        }
    }
}
static void ldr_lines(const char *a, const char *b, const char *c)   /* the three lines under the title */
{
    lcd_fill(0, 106, 240, 66, 0);
    ldr_text(110, 2, LDR_INK, a);
    ldr_text(130, 2, LDR_INK, b);
    ldr_text(150, 2, LDR_INK, c);
}
static void ldr_screen(void)
{
    lcd_init();                                     /* (the panel cleared, on) */
    ldr_text(70, 3, LDR_TITLE, "UPDATE MODE");
    ldr_lines("WAITING FOR THE", "SKIFF INSTALLER", "KEEP USB CONNECTED");   /* (an install on its way, or one cut
                                                                              * off: words for both, no alarm) */
    lcd_sync();
}
static uint32_t ldr_bar_w;                          /* the bar's px drawn */
static uint8_t ldr_writing;                         /* WRITING is on the screen */
static void ldr_bar_fill(uint32_t x, uint32_t w, uint16_t c)
{
    lcd_fill(LDR_BAR_X + x, LDR_BAR_Y, w, 8, c);
}
static void ldr_bar(uint32_t done, uint32_t total)
{
    uint32_t w = done * LDR_BAR_W / total;          /* (the app area: below 2^32 / 200) */
    if (!ldr_writing || w < ldr_bar_w) {            /* a write starts (again) */
        ldr_lines("WRITING", "DO NOT SWITCH OFF", "");
        ldr_bar_fill(0, LDR_BAR_W, LDR_DIM);
        ldr_bar_w = 0;
        ldr_writing = 1;
    }
    if (w > ldr_bar_w) {
        ldr_bar_fill(ldr_bar_w, w - ldr_bar_w, LDR_BAR);
        ldr_bar_w = w;
    }
    lcd_sync();
}
static void ldr_failed(void)                        /* a session that wrote nothing or stopped: the way out */
{
    ldr_lines("UPDATE FAILED", "INSTALL AGAIN WITH", "THE SKIFF INSTALLER");
    ldr_bar_fill(0, LDR_BAR_W, 0);
    lcd_sync();
    ldr_writing = 0;
}
