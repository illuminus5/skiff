/* SPDX-License-Identifier: GPL-3.0-only */
/* (2.8, #163) The whole path of a user slot's sounds' LEVEL / REVERB / DELAY (#21) on the firmware's own sources: the
 * unit's EDIT > SAMPLES knobs (button presses and knob turns through ui_input) or the editor's SysEx (SMP_BEGIN / WRITE /
 * END, SMP_MIX through ed_service), the main loop's settings_poll (slice_store.c), a 1 MiB NOR, then a power cycle
 * through project.c persist_boot (slot scans, smx_load). Kept when the page is left or after 10 s on it without panel
 * input (as settings are), never while playing; a slot too long for its record says TOO LONG TO SAVE once, and only
 * when it is the one changed. Built like tests/ui_test.c, with FELUCCA_FLASH 1 (so project.c includes slice_store.c)
 * and editor.c as tests/editor_test.c builds it.   tests/smx_path_test */
#ifndef FELUCCA_CDC
#define FELUCCA_CDC 1
#endif
#define FELUCCA_OTA 1
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
static uint8_t nor[0x100000];                           /* the FM-1's flash (slots at 0xA0000, read as through XIP) */
#define SMP_USER_XIP(k) ((const uint8_t *)nor + 0xA0000u + (k) * 0x14000u)
#define main hostsim_main
#include "hostsim.c"
#undef main
#include "../firmware/hal/fm1_flash_map.h"

/* ------------------------------------------------------------ HAL stubs (ui_test.c's) --- */
#define FM1_NCOL 11u
static const int8_t FM1_KEYMAP[6][FM1_NCOL];
static uint8_t fm1_led[FM1_NCOL], fm1_led_dim[FM1_NCOL], fm1_led_breath[FM1_NCOL], fm1_led_mid[FM1_NCOL];
static void fm1_led_dim_level(uint32_t lo) { (void)lo; }
static int fm1_led_anim_on(void) { return 0; }
#define FM1_TICKS_PER_US 1u
static uint32_t host_ticks, host_pressed, host_notes;
static int32_t host_enc[7];
static uint32_t fm1_ticks(void) { return host_ticks; }
static uint32_t fm1_input_edges(int x) { uint32_t p = host_pressed; (void)x; host_pressed = 0; return p; }
static uint32_t fm1_input_note_edges(void) { uint32_t n = host_notes; host_notes = 0; return n; }
static int32_t fm1_enc_take(uint32_t e) { int32_t s = host_enc[e % 7u]; host_enc[e % 7u] = 0; return s; }
static void fm1_wdt_feed(void)
{
    fm1_ms++;
    if (transport_req == 2u) { seq_stop(); transport_req = 0; }   /* (editor.c ed_flash_stop: the ISR stops it) */
}
static void fm1_irq_off(void) {}
static void fm1_irq_on(void) {}
static uint16_t host_screen[240 * 240];
static void lcd_fill(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint16_t c)
{
    uint32_t i, j;
    for (j = 0; j < h && y + j < 240u; j++)
        for (i = 0; i < w && x + i < 240u; i++)
            host_screen[(y + j) * 240u + x + i] = (uint16_t)((c >> 8) | (c << 8));
}
static void lcd_sync(void) {}
static void lcd_power(uint32_t s) { (void)s; }
static void lcd_wake_now(void) {}
#define SCOPE_N 512u
static int16_t scope_buf[SCOPE_N];
static uint32_t scope_w;
static void lcd_blit(uint32_t x, uint32_t y, uint32_t w, uint32_t h, const uint16_t *p)
{
    uint32_t i, j;
    for (j = 0; j < h && y + j < 240u; j++)
        for (i = 0; i < w && x + i < 240u; i++) host_screen[(y + j) * 240u + x + i] = p[j * w + i];
}
static struct { uint32_t stage; } felucca_dbg;
#define FELUCCA_FLASH 1
#define FELUCCA_VERSION "TEST"

/* ------------------------------------------------------------ the NOR (storage_hw.c's rules) --- */
static uint8_t flash_ok = 1;
static uint32_t nor_erases, nor_progs, nor_refused;
static int st_read(uint32_t off, void *dst, uint32_t n) { memcpy(dst, nor + off, n); return 0; }
static int st_erase(uint32_t off)
{
    if (!FL_STORE_OK(off, 0x1000u)) { nor_refused++; return -8; }
    memset(nor + off, 0xFF, 0x1000u);
    nor_erases++;
    return 0;
}
static int st_prog(uint32_t off, const void *src, uint32_t n)
{
    uint32_t i;
    if (!FL_STORE_OK(off, n)) { nor_refused++; return -8; }
    for (i = 0; i < n; i++) nor[off + i] &= ((const uint8_t *)src)[i];   /* NOR: 1 -> 0 only */
    nor_progs++;
    return 0;
}
static uint32_t irq_save(void) { return 0; }
static void irq_restore(uint32_t f) { (void)f; }
static uint32_t fl_jedec_ram(void) { return 0x856014u; }   /* the Puya P25Q80: flash_ok */
static void fl_plain_window_init(void) {}
#define FL_FAR(fn) (fn)
/* the RAM flash driver editor.c's sample upload uses (hal/fm1_flash.h) */
static void audio_silence(void) {}
static void fl_inval(uint32_t off, uint32_t n) { (void)off; (void)n; }
static int fl_erase4k(uint32_t off, uint32_t *took) { *took = 0; return st_erase(off); }
static int fl_write(uint32_t off, const void *p, uint32_t n) { return st_prog(off, p, n); }

#include "../firmware/src/gfx.c"
#include "../firmware/src/panel.c"
#include "../firmware/src/ui.c"
#include "../firmware/src/menu_items.c"
#include "../firmware/src/icons.c"
#include "../firmware/src/ui_graph.c"
#include "../firmware/src/ui_draw.c"
#include "../firmware/src/ui_menu.c"
#include "../firmware/src/ui_input.c"
#include "../firmware/src/ui_layer.c"
#include "../firmware/src/storage.c"
#include "../firmware/src/upreset.c"
#include "../firmware/src/project.c"
#include "../firmware/src/bank.c"
#include "phrases.h"

/* the editor (editor_test.c's wire) */
static uint8_t host_wire[4096];
static uint32_t host_wire_n;
static void host_drain(void)
{
    while (so_r != so_w) {
        uint32_t p = sx_out_q[so_r++ % SXQ], cin = p & 15u, i;
        uint32_t n = cin == 4u || cin == 7u ? 3u : cin == 6u ? 2u : 1u;
        for (i = 0; i < n && host_wire_n < sizeof host_wire; i++)
            host_wire[host_wire_n++] = (uint8_t)(p >> (8u * (i + 1u)));
    }
}
static uint32_t ota_now_ms(void) { return fm1_ms; }
static void ota_idle(void) { host_drain(); fm1_ms++; }
#include "../firmware/src/editor.c"

static int fails;
static void check(const char *what, int ok, const char *fmt, ...)
{
    printf("smx_path: %-76s %s", what, ok ? "ok" : "FAIL");
    if (fmt) {
        va_list ap;
        va_start(ap, fmt);
        printf("  (");
        vprintf(fmt, ap);
        printf(")");
        va_end(ap);
    }
    printf("\n");
    fails += !ok;
}

/* ------------------------------------------------------------ the main loop --- */
static char said[16][24];                                /* the messages a run of frames showed */
static uint32_t nsaid;
static void note_msg(void)
{
    if (ui.msg_t && ui.msg[0] && (!nsaid || strcmp(said[(nsaid - 1u) % 16u], ui.msg)))
        snprintf(said[nsaid++ % 16u], sizeof said[0], "%s", ui.msg);
}
static int was_said(const char *s)
{
    uint32_t i;
    for (i = 0; i < nsaid && i < 16u; i++)
        if (!strcmp(said[i], s))
            return 1;
    return 0;
}
static void frame(void)                                  /* main.c's loop: ed_service, ui_input, settings_poll, ui_draw */
{
    host_ticks += 16000u;
    fm1_ms += 16u;
    {   /* the audio ISR meanwhile: 16 ms of blocks (the transport's requests, the sequencer) */
        int32_t o[2 * CTL];
        uint32_t b;
        for (b = 0; b < 16u * 441u / 10u / CTL; b++)
            mix_block(o, CTL);
    }
    ed_service();
    host_drain();
    ui_input();
    note_msg();
    settings_poll();
    note_msg();
    ui_draw();
    note_msg();
}
static void frames(uint32_t ms) { uint32_t i; for (i = 0; i < ms / 16u; i++) frame(); }
static void press(uint32_t label)
{
    fm1_in.buttons |= 1u << panel.btn[label];
    host_pressed |= 1u << panel.btn[label];
    frame();
    fm1_in.buttons &= ~(1u << panel.btn[label]);
    frame();
}
static void turn(uint32_t role, int32_t s)
{
    host_enc[panel.enc[role]] += s * panel.dir[role];
    frame();
    host_ticks += 200000u;
}

/* main.c felucca_init (ui_test.c ui_power_on, the parts a cold boot has) */
static void ui_power_on(void)
{
    uint32_t i;
    memset(trk, 0, sizeof trk);
    memset(&song, 0, sizeof song); sel_set(0);
    memset(&ui, 0, sizeof ui);
    memset(&nm, 0, sizeof nm);
    proj_name[0] = 0;
    proj_cur = PROJ_NO_SLOT;
    memset(undo_ring, 0, sizeof undo_ring);
    memcpy(dx_kit, DX_KIT_DEF, sizeof dx_kit);
    undo_clear();
    lists_clear();
    for (i = 0; i < G_COUNT; i++)
        song.g[i] = GP[i].def;
    undo_depth++;
    for (i = 0; i < NTRK; i++) {
        track_t *t = &trk[i];
        track_defaults(t);
        set_engine_of(t, TRK_DEF[i][0]);
        apply_preset_to(t, TRK_DEF[i][1]);
        t->engine = t->eng_req;
        track_defaults_steps(t);
    }
    undo_depth--;
    sel_set(0);
    ui.home = 1;
    ui.force = 1;
    panel = PANEL_DEFAULT;
    settings.palette = UI_SKIFF_INDEX;
    palette_set(UI_SKIFF_INDEX);
    transport_req = 0;
    panic_req = 0;
    perf_mask = 1u << panel.btn[B_FX];
    kb_mask = layer_bits();
    settings_hold = HOLD_DEF;
    fm1_in.buttons = fm1_in.notes = 0;
    memset(&scrn, 0, sizeof scrn);
    scrn.idle = fm1_ms;
}

/* a power cycle: RAM gone (.bss / .pool zero), then main.c fm1_main's persist_boot, bank_boot, felucca_init */
static void power_cycle(void)
{
    memset(usr_mix, 0, sizeof usr_mix);
    memset(usr_nz, 0, sizeof usr_nz);
    memset(usr_zone, 0, sizeof usr_zone);
    smx_load = 0;
    slc_man_load = 0;
    smx_save = 0;
    slc_man_save = 0;
    memset(&persist_saved, 0, sizeof persist_saved);
    persist_pending = 0;
    flash_ok = 0;
    persist_boot();
    bank_boot();
    ui_power_on();
    nsaid = 0;
}

/* slot k in the NOR: nz sounds of zb ADPCM bytes each, sound i on key 60 + i (lo = hi), as an editor upload leaves it
 * (the slot's sectors erased as the data reaches them, the header last) */
static void nor_slot(uint32_t k, uint32_t nz, uint32_t zb)
{
    uint8_t *b = nor + 0xA0000u + k * 0x14000u;
    smp_user_hdr_t h;
    uint32_t i;
    memset(b, 0xFF, 0x14000u);                           /* (a clean slot: no record of an earlier case) */
    memset(&h, 0, sizeof h);
    h.magic = SMP_USER_MAGIC;
    h.version = 1;
    h.nz = (uint8_t)nz;
    memcpy(h.name, "INSTR", 5);
    h.data_len = nz * zb;
    for (i = 0; i < h.data_len; i++)
        b[SMP_USER_DATA + i] = (uint8_t)(i * 37u + 11u);
    for (i = 0; i < nz; i++) {
        smp_zone_t *z = &h.zone[i];
        z->off = i * zb;
        z->n = 2u * zb;
        z->le = z->n - 1u;
        z->rate = 32768u;
        z->root16 = (int16_t)((60 + (int32_t)i) * 16);
        z->lo = z->hi = (uint8_t)(60u + i);
    }
    h.crc = st_crc32(b + SMP_USER_DATA, h.data_len);
    memcpy(b, &h, sizeof h);
}
static int16_t want[3][16];
static void want_now(uint32_t k) { memcpy(want, usr_mix[k], sizeof want); }
static int mix_back(uint32_t k) { return !memcmp(want, usr_mix[k], sizeof want); }
static int some_set(void)                               /* the values set differ from as uploaded (127, 0, 0) */
{
    uint32_t z, n = 0;
    for (z = 0; z < 16u; z++)
        n += want[0][z] != 127 || want[1][z] || want[2][z];
    return n != 0;
}
static void dump(const char *what, uint32_t k, uint32_t nz)
{
    uint32_t z;
    printf("    %s:", what);
    for (z = 0; z < nz; z++)
        printf(" [%d %d %d]", usr_mix[k][0][z], usr_mix[k][1][z], usr_mix[k][2][z]);
    printf("\n");
}
static void saids(void)
{
    uint32_t i;
    printf("    said:");
    for (i = 0; i < nsaid && i < 16u; i++)
        printf(" \"%s\"", said[i]);
    printf("\n");
}

/* track 1 SAMPLE on USR1, EDIT tapped from HOME till the SAMPLES page; each sound: KNOB 1 to it, KNOB 2..4 */
static int to_samples_page(void)
{
    uint32_t i;
    set_engine_of(TSEL, ENGI_SAMPLE);
    TSEL->p[P_E0] = (int16_t)SMP_NSETS;                    /* SET USR1 */
    frames(320);
    go_home(); frame();
    for (i = 0; i < 6u && !(!ui.home && cur_page()->graph == GR_SMIX); i++) {
        press(B_EDIT);
        frames(320);
    }
    return !ui.home && cur_page()->graph == GR_SMIX;
}
static void knob_mix(uint32_t nz)
{
    uint32_t z;
    turn(EN_K1, -16); frame();
    for (z = 0; z < nz; z++) {
        turn(EN_K2, -(int32_t)(10 + 5 * z)); turn(EN_K3, (int32_t)(20 + 7 * z)); turn(EN_K4, (int32_t)(5 + 3 * z));
        frame();
        turn(EN_K1, 1); frame();
    }
}

/* the editor's upload (web/editor.html smpUpload): SMP_BEGIN, SMP_WRITE x n, SMP_END, then SMP_MIX with the mix */
static uint32_t request(uint32_t cmd, const uint8_t *a, uint32_t n)
{
    uint32_t i;
    host_wire_n = 0; ota_frame_done();
    sysex_byte(0xF0); sysex_byte(ED_HDR0); sysex_byte(ED_HDR1); sysex_byte(ED_HDR2); sysex_byte((uint8_t)cmd);
    for (i = 0; i < n; i++) sysex_byte(a[i]);
    sysex_byte(0xF7);
    frame();                                             /* (the main loop's ed_service takes it, then the rest of a frame) */
    return host_wire_n;
}
static uint32_t pack7(const uint8_t *p, uint32_t n, uint8_t *a)
{
    uint32_t o = 0, i;
    while (n) {
        uint32_t k = n > 7u ? 7u : n, m = o++;
        a[m] = 0;
        for (i = 0; i < k; i++, n--) { a[m] |= (*p >> 7) << i; a[o++] = *p++ & 127u; }
    }
    return o;
}
static int ed_upload(uint32_t k, uint32_t nz, uint32_t zb)
{
    static uint8_t img[0x14000], a[1200];
    smp_user_hdr_t h;
    uint32_t i, off, len = nz * zb, n;
    memset(&h, 0, sizeof h);
    h.magic = SMP_USER_MAGIC;
    h.version = 1;
    h.nz = (uint8_t)nz;
    memcpy(h.name, "INSTR", 5);
    h.data_len = len;
    for (i = 0; i < len; i++)
        img[i] = (uint8_t)(i * 37u + 11u);
    for (i = 0; i < nz; i++) {
        smp_zone_t *z = &h.zone[i];
        z->off = i * zb;
        z->n = 2u * zb;
        z->le = z->n - 1u;
        z->rate = 32768u;
        z->root16 = (int16_t)((60 + (int32_t)i) * 16);
        z->lo = z->hi = (uint8_t)(60u + i);
    }
    h.crc = st_crc32(img, len);
    a[0] = (uint8_t)k;
    request(ED_SMP_BEGIN, a, 1);
    if (host_wire[6]) return 0;
    for (off = 0; off < len; off += 256u) {
        uint32_t m = len - off > 256u ? 256u : len - off, at = SMP_USER_DATA + off;
        a[0] = (uint8_t)k; a[1] = at & 127u; a[2] = (at >> 7) & 127u; a[3] = (at >> 14) & 127u;
        n = pack7(img + off, m, a + 4);
        request(ED_SMP_WRITE, a, 4u + n);
        if (host_wire[9]) return 0;
    }
    a[0] = (uint8_t)k;
    n = pack7((const uint8_t *)&h, sizeof h, a + 1);
    request(ED_SMP_END, a, 1u + n);
    return !host_wire[6] && usr_nz[k] == nz;
}
static int ed_mix(uint32_t k, uint32_t nz, uint32_t *rc)
{
    uint8_t a[49];
    uint32_t i, z;
    a[0] = (uint8_t)k;
    for (i = 0; i < 48u; i++) {
        z = i % 16u;
        a[1 + i] = (uint8_t)(i < 16u ? (z < nz ? 100u - 9u * z : 127u) : i < 32u ? (z < nz ? 20u + 11u * z : 0u)
                                     : (z < nz ? 5u + 13u * z : 0u));
    }
    request(ED_SMP_MIX, a, 49);
    *rc = host_wire[6];
    return host_wire[4] == ED_SMP_MIX;
}

int main(void)
{
    uint32_t rc;
    setvbuf(stdout, NULL, _IONBF, 0);
    memset(nor, 0xFF, sizeof nor);

    /* A1: the unit alone. A 3-sound instrument in USR1 (2 s); boot; EDIT > SAMPLES by EDIT taps; each sound's LEVEL
     * REVERB DELAY by the knobs; HOME; a second of the main loop; a power cycle */
    nor_slot(0, 3, 22050u / 2u * 2u / 3u);
    power_cycle();
    check("A1 boot: USR1 read (3 sounds), as uploaded", usr_nz[0] == 3 && usr_mix[0][0][0] == 127, 0);
    check("A1 EDIT taps reach EDIT > SAMPLES on a SAMPLE track on USR1", to_samples_page(), "%s", cur_page()->title);
    knob_mix(3);
    want_now(0);
    dump("set", 0, 3);
    frames(1000);
    check("A1 nothing written while the page is on", !was_said("MIX SAVED") && smx_save, "smx_save %u", smx_save);
    press(B_HOME);
    frames(1000);
    saids();
    check("A1 HOME: MIX SAVED", was_said("MIX SAVED"), 0);
    power_cycle();
    dump("after the power cycle", 0, 3);
    check("A1 after a power cycle: every sound's values back", some_set() && mix_back(0), 0);

    /* A2: the same, left by SAVE, and the sound kept as a user preset (SAVE, OCT+, OCT+): "Save the custom instrument" */
    nor_slot(0, 3, 22050u / 2u * 2u / 3u);
    power_cycle();
    to_samples_page();
    knob_mix(3);
    turn(EN_K2, -7); frame();
    want_now(0);
    press(B_SAVE);
    frames(200);
    press(B_OCTUP);
    frames(200);
    press(B_OCTUP);
    frames(1000);
    saids();
    check("A2 SAVE > USER saved, MIX SAVED", up_used(0) && was_said("MIX SAVED"), "up_used %d", up_used(0));
    power_cycle();
    check("A2 after a power cycle: back", some_set() && mix_back(0), 0);

    /* A3: set while playing, the transport stopped later, HOME */
    nor_slot(0, 3, 22050u / 2u * 2u / 3u);
    power_cycle();
    to_samples_page();
    press(B_PLAY);
    frames(200);
    knob_mix(3);
    want_now(0);
    press(B_HOME);
    frames(500);
    check("A3 playing: nothing written yet", song.playing && !was_said("MIX SAVED"), "playing %d", song.playing);
    press(B_PLAY);
    frames(1000);
    saids();
    check("A3 stopped: MIX SAVED", was_said("MIX SAVED"), "playing %d", song.playing);
    power_cycle();
    check("A3 after a power cycle: back", some_set() && mix_back(0), 0);

    /* A4: power gone while the page is still on, 2 s after the last turn (under the 10 s: not yet kept, by design) */
    nor_slot(0, 3, 22050u / 2u * 2u / 3u);
    power_cycle();
    to_samples_page();
    knob_mix(3);
    want_now(0);
    frames(2000);
    power_cycle();
    check("A4 the page never left, power off 2 s after the last turn: not yet kept (as uploaded)",
          usr_mix[0][0][0] == 127, 0);
    /* A4b: (#163) the page never left, 12 s without panel input: kept there; then 30 s more: written once */
    nor_slot(0, 3, 7350u);
    power_cycle();
    to_samples_page();
    knob_mix(3);
    want_now(0);
    frames(12000);
    saids();
    {
        uint32_t e = nor_erases;
        int kept = was_said("MIX SAVED") && !smx_save;
        frames(30000);
        check("A4b 12 s on the page without input: MIX SAVED; 30 s more: nothing written again",
              kept && nor_erases == e && !smx_save, "erases %u -> %u", e, nor_erases);
    }
    check("A4b after a power cycle: back", (power_cycle(), some_set() && mix_back(0)), 0);

    /* A5: an instrument that fills the slot's last sector (7.1 s: 78,000 B of ADPCM) */
    nor_slot(0, 4, 19500u);
    power_cycle();
    to_samples_page();
    knob_mix(4);
    want_now(0);
    press(B_HOME);
    frames(1000);
    saids();
    check("A5 7.1 s: TOO LONG TO SAVE", was_said("TOO LONG TO SAVE"), 0);
    power_cycle();
    check("A5 after a power cycle: as uploaded", usr_mix[0][0][0] == 127 && usr_mix[0][1][1] == 0, 0);
    /* A5b: (#163) the same left alone on the page: TOO LONG TO SAVE once after 10 s, then the message goes (the page
     * drawn again and again marks nothing) */
    to_samples_page();
    knob_mix(4);
    frames(12000);
    saids();
    {
        int once = was_said("TOO LONG TO SAVE") && !smx_save;
        frames(20000);
        check("A5b on the page 10 s: TOO LONG TO SAVE once; 20 s more: the message gone, nothing marked",
              once && !ui.msg_t && !smx_save, "msg_t %u (%s), smx_save %u", ui.msg_t, ui.msg, smx_save);
    }

    /* B1: the editor alone: an upload (3 sounds, 2 s), then SMP_MIX (the builder's values), the main loop, power */
    memset(nor + 0xA0000u, 0xFF, 3u * 0x14000u);
    power_cycle();
    check("B1 upload through SMP_BEGIN / WRITE / END", ed_upload(0, 3, 14700u), 0);
    check("B1 SMP_MIX rc 0", ed_mix(0, 3, &rc) && rc == 0u, "rc %u", rc);
    want_now(0);
    frames(1000);
    saids();
    check("B1 MIX SAVED", was_said("MIX SAVED"), 0);
    power_cycle();
    dump("after the power cycle", 0, 3);
    check("B1 after a power cycle: back", some_set() && mix_back(0), 0);

    /* B2: the same upload again (the instrument "saved" again): the values as the builder sends them */
    check("B2 the same upload again", ed_upload(0, 3, 14700u), 0);
    dump("after END", 0, 3);
    check("B2 SMP_MIX rc 0", ed_mix(0, 3, &rc) && rc == 0u, "rc %u", rc);
    want_now(0);
    frames(1000);
    power_cycle();
    check("B2 after a power cycle: back", some_set() && mix_back(0), 0);

    /* B3: the editor's upload while the unit shows EDIT > SAMPLES on that slot */
    memset(nor + 0xA0000u, 0xFF, 3u * 0x14000u);
    nor_slot(0, 3, 14700u);
    power_cycle();
    to_samples_page();
    check("B3 upload while the unit shows SAMPLES", ed_upload(0, 3, 14000u), "%s", cur_page()->title);
    check("B3 SMP_MIX rc 0", ed_mix(0, 3, &rc) && rc == 0u, "rc %u", rc);
    want_now(0);
    frames(1000);
    saids();
    printf("    page now %s, home %d\n", cur_page()->title, ui.home);
    power_cycle();
    check("B3 after a power cycle: back", some_set() && mix_back(0), 0);

    /* B4: a long instrument from the editor (7.1 s): rc 2 */
    memset(nor + 0xA0000u, 0xFF, 3u * 0x14000u);
    power_cycle();
    check("B4 upload 7.1 s", ed_upload(0, 4, 19500u), 0);
    check("B4 SMP_MIX rc 2 (set, not kept)", ed_mix(0, 4, &rc) && rc == 2u, "rc %u", rc);
    frames(1000);
    saids();
    power_cycle();
    check("B4 after a power cycle: as uploaded", usr_mix[0][0][0] == 127, 0);

    /* A6: left by an EDIT tap (the next page) */
    nor_slot(0, 3, 7350u);
    power_cycle();
    to_samples_page();
    knob_mix(3);
    want_now(0);
    press(B_EDIT);
    frames(1000);
    saids();
    check("A6 EDIT tap to the next page: MIX SAVED", was_said("MIX SAVED"), "%s", cur_page()->title);
    power_cycle();
    check("A6 after a power cycle: back", some_set() && mix_back(0), 0);

    /* C1: the editor's Samples tab changes the values while the unit shows EDIT > SAMPLES; the sound kept as a user
     * preset from the editor's library (UP_STORE): the unit never leaves the page, then the power goes */
    nor_slot(0, 3, 7350u);
    power_cycle();
    to_samples_page();
    check("C1 SMP_MIX rc 0 while the unit shows SAMPLES", ed_mix(0, 3, &rc) && rc == 0u, 0);
    want_now(0);
    {
        uint8_t a[2] = {0, 0};
        request(ED_UP_STORE, a, 2);
        check("C1 UP_STORE (the editor's library) rc 0", !host_wire[6] && up_used(0), "rc %u", host_wire[6]);
    }
    frames(12000);
    saids();
    check("C1 12 s on SAMPLES without panel input: MIX SAVED", was_said("MIX SAVED"), "page %s", cur_page()->title);
    power_cycle();
    check("C1 after a power cycle: back", some_set() && mix_back(0), 0);

    /* C2: the editor's SMP_MIX while the unit plays (from HOME), the power gone before a stop */
    nor_slot(0, 3, 7350u);
    power_cycle();
    press(B_PLAY);
    frames(300);
    check("C2 playing", song.playing, 0);
    check("C2 SMP_MIX rc 0 while playing", ed_mix(0, 3, &rc) && rc == 0u, 0);
    frames(3000);
    check("C2 playing: nothing written", !was_said("MIX SAVED") && smx_save, "smx_save %u", smx_save);
    power_cycle();
    check("C2 after a power cycle: LOST (as uploaded)", usr_mix[0][0][0] == 127, 0);

    /* C3: USR1 (short) edited on the unit, USR2 a 7.1 s instrument: leaving the page says MIX SAVED (until 2.7.2 it
     * marked all three slots and said TOO LONG TO SAVE, though USR1's values were kept) */
    nor_slot(0, 3, 7350u);
    nor_slot(1, 4, 19500u);
    power_cycle();
    to_samples_page();
    knob_mix(3);
    want_now(0);
    press(B_HOME);
    frames(1000);
    saids();
    check("C3 USR2 long, USR1 edited: MIX SAVED, no TOO LONG", !was_said("TOO LONG TO SAVE") && was_said("MIX SAVED"), 0);
    power_cycle();
    check("C3 after a power cycle: USR1's values back all the same", some_set() && mix_back(0), 0);
    memset(nor + 0xA0000u + 0x14000u, 0xFF, 0x14000u);

    printf("nor: %u erases, %u programs, %u refused\n", nor_erases, nor_progs, nor_refused);
    printf("%s\n", fails ? "SMX PATH TEST FAILED" : "smx_path test passed");
    return fails != 0;
}
