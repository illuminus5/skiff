/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments */
/* MENU's rows and their settings: what ui_menu.c draws and steps, and what the editor reads and sets (editor_menu.c
 * MENU_DESC / MENU_SET). One apply path for both: menu_put. Grouped: the screen (COLOR, LARGE, ANIM, LEDS; 1.1.5:
 * SCREEN OFF), the
 * controls (HOLD: the layer threshold, KNOB ACCEL, FX LATCH, BPM LOCK; 1.2: SCALE LEDS, the keys), the sound (SPEAKER EQ: FLAT LOWCUT BASS+,
 * USB LEVEL; 1.1: CLICK, CLICK LEVEL, COUNT-IN), USB SERIAL, RESTORE LAST (1.2), then CALIBRATION (the setup screen: HARDWARE CALIBRATION) and ABOUT, the two rows with no
 * value (MI_VALUES: the rows before them hold one). 1.0.5: in four tabs (MI_TAB). */
/* (Skiff 2.0) a build without the serial console (FELUCCA_CDC=0: (2.7) build.py's but --console's) has no USB SERIAL row:
 * MI_SERIAL past MI_COUNT, as the SMK's LEDS, so its setting stays and no tab shows it */
#if FELUCCA_CDC
#define MI_SERIAL_IN MI_SERIAL,
#define MI_SERIAL_OUT
#define MI_SERIAL_NAME "USB SERIAL",
#define MI_SERIAL_TAB MTAB_SYSTEM,
#else
#define MI_SERIAL_IN
#define MI_SERIAL_OUT , MI_SERIAL
#define MI_SERIAL_NAME
#define MI_SERIAL_TAB
#endif
#if BOARD_SMK37
/* (SMK-37 Pro, SMK37_UX.md) KEY VELOCITY in CONTROL (question 8); no LEDS row (button LEDs A: on or off only): MI_LEDS
 * past MI_COUNT, so its setting stays and no tab shows it */
enum { MI_COLOR, MI_PHEAD, MI_LARGE, MI_ANIM, MI_SCROFF, MI_HINTS, MI_HOLD, MI_ACCEL, MI_BPMLOCK, MI_SCLLED, MI_PREVIEW,
       MI_RETURN, MI_KEEPS, MI_KVEL, MI_LOWCUT, MI_USB, MI_CLICK, MI_CLKLVL, MI_COUNTIN, MI_CLICK_TO, MI_TUNE, MI_SYNC, MI_PPQN, MI_SYNCINV, MI_CLOCK, MI_CLKOUT, MI_ROUTE,
       MI_AUTOCH, MI_TCH1, MI_TCH2, MI_TCH3, MI_TCH4, MI_TCH5, MI_TCH6, MI_NOTES, MI_CCOUT, MI_THRU, MI_REMOTE, MI_LEARN,
       MI_LCLEAR, MI_SERIAL_IN MI_RESTORE, MI_CPU, MI_CLK, MI_PANEL, MI_RESET, MI_ABOUT, MI_COUNT, MI_LEDS MI_SERIAL_OUT };
static const char *const KVEL_N[SMK_KV_N] = {"DYNAMIC", "SOFT", "HARD", "FIXED 64", "FIXED 100", "FIXED 127"};
#else
enum { MI_COLOR, MI_PHEAD, MI_LARGE, MI_ANIM, MI_LEDS, MI_SCROFF, MI_HINTS, MI_HOLD, MI_ACCEL, MI_BPMLOCK, MI_SCLLED,
       MI_PREVIEW, MI_RETURN, MI_KEEPS, MI_LOWCUT, MI_USB, MI_CLICK, MI_CLKLVL, MI_COUNTIN, MI_CLICK_TO, MI_TUNE, MI_SYNC, MI_PPQN, MI_SYNCINV, MI_CLOCK, MI_CLKOUT, MI_ROUTE,
       MI_AUTOCH, MI_TCH1, MI_TCH2, MI_TCH3, MI_TCH4, MI_TCH5, MI_TCH6, MI_NOTES, MI_CCOUT, MI_THRU, MI_REMOTE, MI_LEARN,
       MI_LCLEAR, MI_SERIAL_IN MI_RESTORE, MI_CPU, MI_CLK, MI_PANEL, MI_RESET, MI_ABOUT, MI_COUNT MI_SERIAL_OUT };
#endif   /* ((Skiff U4, A3) HINTS; RESET SETTINGS, a row with no value: its dialog) */   /* ((Skiff U3, R8, R2) CLOCK, MIDI IN, TUNE: the unit's, GLOBAL's and SYSTEM's before; CPU: read) */   /* (1.1: the metronome's rows in
                                                                                             * AUDIO; 1.2: RESTORE LAST in SYSTEM, SCALE LEDS
                                                                                             * in CONTROL) */
#define MI_VALUES MI_PANEL
static const char *const MI_NAME[MI_COUNT] = {"THEME", "PLAYHEAD", "LARGE", "ANIM",
#if !BOARD_SMK37
                                              "LEDS",
#endif
                                              "SCREEN OFF", "HINTS", "HOLD", "KNOB ACCEL", "BPM LOCK",
                                              "SCALE LEDS", "STEP PREVIEW", "RETURN", "KEEP SENDS",
#if BOARD_SMK37
                                              "KEY VELOCITY",
#endif
                                              "SPEAKER EQ", "USB LEVEL", "CLICK", "CLICK LEVEL", "COUNT-IN", "CLICK TO", "TUNE",
                                              "SYNC OUT", "SYNC PPQN", "SYNC INVERT",
                                              "CLOCK", "CLOCK OUT", "MIDI IN", "AUTO CHANNEL",
                                              "T1 CHANNEL", "T2 CHANNEL", "T3 CHANNEL", "T4 CHANNEL", "T5 CHANNEL", "T6 CHANNEL",
                                              "NOTES OUT", "CC OUT", "THRU", "REMOTE", "MIDI LEARN", "LEARN CLEAR",
                                              MI_SERIAL_NAME "RESTORE LAST", "CPU", "CPU CLOCK", "CALIBRATION", "RESET SETTINGS",
                                              "ABOUT"};
/* 1.0.5: the MENU's tabs (ui_menu.c: ALGORITHM steps between them, PRESETS among one tab's rows; the editor gets a
 * row's tab after its MENU_DESC reply). A tab's rows follow each other in MI order (tests/ui_test.c checks it); the
 * page shows MTAB_ROWS of them (ui_menu.c fits them; (1.3) MIDI's ten scroll, the cursor's row the last shown). A new
 * row joins a tab here, a new tab is appended (its index is what the editor is told) */
enum { MTAB_DISPLAY, MTAB_CONTROL, MTAB_AUDIO, MTAB_SYSTEM, MTAB_MIDI, MTAB_COUNT };   /* ((Skiff 1.3) MIDI, appended: its
                                                         * rows sit before SYSTEM's in MI order, as value rows must) */
#define MTAB_ROWS 6u
static const char *const MTAB_NAME[MTAB_COUNT] = {"DISPLAY", "CONTROL", "AUDIO", "SYSTEM", "MIDI"};
static const uint8_t MI_TAB[MI_COUNT] = {
    MTAB_DISPLAY, MTAB_DISPLAY, MTAB_DISPLAY, MTAB_DISPLAY,                 /* COLOR (Skiff #27) PLAYHEAD LARGE ANIM */
#if !BOARD_SMK37
    MTAB_DISPLAY,                                                           /* LEDS ((Skiff U2) STYLE gone: BLOCKS is the
                                                                             * only look) */
#endif
    MTAB_DISPLAY,                                                           /* SCREEN OFF (1.1.5) */
    MTAB_DISPLAY,                                                           /* (Skiff U4) HINTS */
    MTAB_CONTROL, MTAB_CONTROL, MTAB_CONTROL,                               /* HOLD KNOB ACCEL BPM LOCK ((Skiff U2) FX
                                                                             * LATCH gone: a locked FX layer latches) */
    MTAB_CONTROL,                                                           /* SCALE LEDS (1.2) */
    MTAB_CONTROL,                                                           /* (Skiff 1.3) STEP PREVIEW */
    MTAB_CONTROL,                                                           /* (2.0, D 2A) RETURN */
    MTAB_CONTROL,                                                           /* (2.5) KEEP SENDS */
#if BOARD_SMK37
    MTAB_CONTROL,                                                           /* (SMK-37) KEY VELOCITY */
#endif
    MTAB_AUDIO, MTAB_AUDIO, MTAB_AUDIO, MTAB_AUDIO, MTAB_AUDIO,             /* SPEAKER EQ, USB LEVEL, CLICK, CLICK LEVEL,
                                                                             * COUNT-IN */
    MTAB_AUDIO, MTAB_AUDIO,                                                 /* (Skiff) CLICK TO, TUNE */
    MTAB_AUDIO, MTAB_AUDIO, MTAB_AUDIO,                                     /* SYNC OUT, SYNC PPQN, SYNC INVERT
                                                                             * (sync_out.c; AUDIO's ten scroll) */
    MTAB_MIDI, MTAB_MIDI, MTAB_MIDI, MTAB_MIDI,                             /* (Skiff U3) CLOCK, ((2.2) CLOCK OUT), MIDI
                                                                             * IN ((1.3) from CONTROL), ((2.2) AUTO
                                                                             * CHANNEL) */
    MTAB_MIDI, MTAB_MIDI, MTAB_MIDI, MTAB_MIDI, MTAB_MIDI, MTAB_MIDI,       /* (1.3) T1..T6 CHANNEL */
    MTAB_MIDI, MTAB_MIDI, MTAB_MIDI, MTAB_MIDI,                             /* (2.2) NOTES OUT, CC OUT, THRU, REMOTE */
    MTAB_MIDI, MTAB_MIDI,                                                   /* (1.3) MIDI LEARN, LEARN CLEAR */
    MI_SERIAL_TAB MTAB_SYSTEM, MTAB_SYSTEM, MTAB_SYSTEM,                    /* USB SERIAL, RESTORE LAST, (Skiff U3) CPU,
                                                                             * (Skiff) CPU CLOCK (SYSTEM's seven scroll) */
    MTAB_SYSTEM, MTAB_SYSTEM, MTAB_SYSTEM,                                  /* CALIBRATION, (U4) RESET SETTINGS, ABOUT */
};
typedef char mtab_fits_ui[sizeof ui.menu_row >= MTAB_COUNT ? 1 : -1];   /* (ui.c: the row last picked per tab) */
static uint32_t mtab_first(uint32_t t)                 /* a tab's first row */
{
    uint32_t i = 0;
    while (i < MI_COUNT && MI_TAB[i] != t)
        i++;
    return i;
}
static uint32_t mtab_rows(uint32_t t)                  /* .. and how many it has */
{
    uint32_t i, n = 0;
    for (i = 0; i < MI_COUNT; i++)
        n += MI_TAB[i] == t;
    return n;
}
/* a row OCT+ acts on, with no value to step: CALIBRATION, RESET SETTINGS, ABOUT; (1.3) MIDI LEARN (on, the MENU closed;
 * midi_learn.c), LEARN CLEAR */
static int menu_act(uint32_t row) { return row >= MI_VALUES || row == MI_LEARN || row == MI_LCLEAR; }
#define MI_TCH(row) ((row) >= MI_TCH1 && (row) <= MI_TCH6)   /* (1.3) T1..T6 CHANNEL: 0..15, seq.c trk_midi_ch */
/* the two-valued rows: a bit of ui_prefs (PREF_REC: of ui_rec_prefs, ui.c PREF_SCALE_LEDS) and its names (bit clear =
 * the default, bit set). A step up (a knob right,
 * OCT+) = ON on the ON / OFF rows (the switch's knob to the right; ANIM, USB SERIAL: their bit clears), else the
 * second name (STYLE LINE, USB LEVEL FIXED); a step down the other (menu_step) */
typedef struct { uint8_t row; uint32_t bit; const char *name[2]; } menu_flag_t;
static const menu_flag_t MENU_FLAGS[] = {
    {MI_CLKOUT, MO_CLOCK_OFF << 16, {"ON", "OFF"}},   /* (2.2) MIDI clock out from the internal clock (seq.c clock_out) */
    {MI_CCOUT, MO_CC_ON << 16, {"OFF", "ON"}},        /* (2.2) a knob's CC out (midi_learn.c cc_knob) */
    {MI_THRU, MO_THRU_ON << 16, {"OFF", "ON"}},       /* (2.2) TRS IN to USB OUT ((SMK-37) USB IN to TRS OUT) */
    {MI_LARGE, PREF_LARGE, {"OFF", "ON"}},            /* #15 / Discussion #80: ON, big knob labels and values (ui.c large_kind) */
    {MI_ANIM, PREF_ANIM_OFF, {"ON", "OFF"}},          /* #46: OFF, values snap (ui_draw.c roll_note, ui_graph.c pr_follow) */
    {MI_ACCEL, PREF_ACCEL, {"OFF", "ON"}},            /* #52: ui_input.c accel */
    {MI_USB, PREF_USB_FIXED, {"MASTER", "FIXED"}},     /* fx.c fx_usb_fixed: FIXED, USB at the full level */
    {MI_CLICK_TO, PREF_CLICK_USB, {"DAC", "DAC+USB"}},  /* (Skiff) click.c click_usb */
    {MI_BPMLOCK, PREF_BPM_LOCK, {"OFF", "ON"}},        /* #58: ON, SELECT sets the tempo with GLO held only (ui_input.c) */
    {MI_SERIAL, PREF_SERIAL_OFF, {"ON", "OFF"}},       /* #67: OFF, no serial console (usb_serial_apply) */
    {MI_RESTORE, PREF_RESTORE_OFF, {"ON", "OFF"}},     /* 1.2, #130: OFF, no autosave, power-on as new (project.c) */
    {MI_SCLLED, PREF_SCALE_LEDS, {"OFF", "ON"}},      /* 1.2, Discussion #127: ON, the keys show the scale (ui_input.c) */
    {MI_KEEPS, PREF_KEEP_SENDS, {"OFF", "ON"}},       /* (2.5) ON: a sound load keeps the sends (params.c param_kept) */
};
/* SPEAKER EQ (settings.lowcut, fx.c fx_lowcut): an EQ on the master for the small speaker, not a speaker switch
 * (#42: "OFF" read as the speaker off). FLAT is the old OFF (0, stored as before). The built-in speaker cannot be
 * turned off from the firmware (no amp enable or mute line is known); the EQ reaches
 * the headphone / line out and USB audio too (one DAC, uac_tap reads the master) */
static const char *const SPK_EQ[3] = {"FLAT", "LOWCUT", "BASS+"};
static const char *const HOLD_N[4] = {"0.3 s", "0.4 s", "0.5 s", "0.6 s"};   /* (the editor's names; the menu draws its own) */
/* 1.1 (Discussion #131): the metronome (click.c) and the count-in (seq.c); ui.c ui_rec_prefs holds them */
static const char *const CLICK_N[3] = {"OFF", "REC", "ON"};          /* REC: while a track is armed and playing */
static const char *const CLKLVL_N[3] = {"LOW", "MID", "HIGH"};
static const char *const COUNTIN_N[3] = {"OFF", "1 BAR", "2 BARS"};
/* 1.1.5: SCREEN OFF (ui.c scr_*: the screen dark after this long without panel input; 30 MIN the default) */
static const char *const SCROFF_N[5] = {"NEVER", "5 MIN", "15 MIN", "30 MIN", "60 MIN"};
/* (2.0, D 2A) RETURN (ui.c ret_mode): MOMENTARY's values, FX's macros and PERFORM's throws come back at once or over
 * this long; 1 BAR the default */
static const char *const RET_N[3] = {"SNAP", "1 BEAT", "1 BAR"};
/* SYNC OUT (sync_out.c SO_*): the line out as it was, or the music in mono on one side and the sync's pulses on the
 * other (a Pocket Operator's SY4: LEFT); SYNC PPQN 1..24; SYNC INVERT ON (the default: the FM-1's headphone amp inverts,
 * so a PO sees a rising edge) or OFF (the emulator's). ui.c ui_sync holds them: 0 = NO SYNC, 2 PPQN, INVERT ON */
static const char *const SYNC_N[3] = {"NO SYNC: STEREO", "L SYNC: MONO/SYNC", "R SYNC: SYNC/MONO"};
static uint32_t sync_get(uint32_t row)                 /* (PPQN - 1 stored XOR 1: 0 is 2 PPQN; INVERT ON is 0) */
{
    return row == MI_SYNC ? ui_sync >> 5 & 3u : row == MI_PPQN ? (ui_sync & 31u) ^ 1u : ui_sync >> 7;
}

/* MENU > USB SERIAL (#67). The serial console is a developer tool (README: FELUCCA_CDC). ON (the default) presents it,
 * the descriptors byte for byte as before; OFF re-enumerates as audio + MIDI only, device class 0 (the bytes of a
 * FELUCCA_CDC=0 build): macOS 13-15 then attach their USB audio driver (with the console Apple's CDC composite driver
 * takes the device and the audio input never appears). USB-MIDI stays, and with it the editor, the update installer
 * and the soft key (SysEx on EP1). Applied at boot before USB starts (main.c: enumerated with it from the start, never
 * on then off) and while the menu is closed (ui_input: one re-enumeration when it closes, not one per KNOB 1 step).
 * A change from the editor (MENU_SET) waits 200 ms (menu_serial_at) so its reply leaves before the device drops off
 * the bus: the whole device re-enumerates, USB-MIDI and audio too */
static uint32_t menu_serial_at;                        /* fm1_ms | 1 of the editor's change; 0 none */
static void usb_serial_apply(void)
{
#if FELUCCA_CDC
    if (menu_serial_at && fm1_ms - menu_serial_at < 200u)
        return;
    menu_serial_at = 0;
    usb_cdc_switch(FELUCCA_CDC_DEFAULT && !(ui_prefs & PREF_SERIAL_OFF));   /* (a FELUCCA_CDC_DEFAULT=0 build: off) */
#endif
}
static const menu_flag_t *menu_flag(uint32_t row)
{
    uint32_t i;
    for (i = 0; i < NELEM(MENU_FLAGS); i++)
        if (MENU_FLAGS[i].row == row)
            return &MENU_FLAGS[i];
    return 0;
}

/* a row's value as 0..menu_n(row) - 1 in the order the menu steps it (LEDS: OFF DIM LO DIM HI INV, LEDS_MENU) */
static uint32_t menu_n(uint32_t row)
{
    return row == MI_COLOR ? NPALETTES + (uint32_t)cpal_stored() :   /* ((Skiff #27) CUSTOM, while stored) */
           row == MI_LOWCUT || row == MI_RETURN || (row >= MI_CLICK && row <= MI_COUNTIN) ? 3u :
           row == MI_HOLD ? 4u : row == MI_LEDS ? LEDS_COUNT : row == MI_SCROFF ? NELEM(SCROFF_N) :
           row == MI_CLOCK ? NELEM(N_CLOCK) : row == MI_TUNE ? 101u : row == MI_SYNC ? 3u : row == MI_PPQN ? 24u : row == MI_CPU ? 1u + FELUCCA_CPU2 :
           MI_TCH(row) ? 33u : row == MI_LEARN || row == MI_LCLEAR ? 1u :
           row == MI_AUTOCH || row == MI_REMOTE ? 17u : row == MI_NOTES ? 3u :
#if BOARD_SMK37
           row == MI_KVEL ? SMK_KV_N :
#endif
           2u;
}
static uint32_t menu_get(uint32_t row)
{
    const menu_flag_t *f = menu_flag(row);
    uint32_t i = 0;
    if (f)
        return ((ui_prefs | (uint32_t)ui_rec_prefs << 8 | (uint32_t)MIDI_BYTE << 16) & f->bit) != 0;
    switch (row) {
    case MI_COLOR: return cpal_on() ? NPALETTES : settings.palette % NPALETTES;   /* ((Skiff #27) CUSTOM: last) */
    case MI_PHEAD: return ui_ph_line != 0;
    case MI_LOWCUT: return settings.lowcut % 3u;
    case MI_HOLD: return settings_hold % 4u;
    case MI_SCROFF: return scr_get();
    case MI_CLICK: case MI_CLKLVL: case MI_COUNTIN: return rp_get(row - MI_CLICK);
    case MI_CLOCK: return (uint32_t)song.g[G_CLOCK] % NELEM(N_CLOCK);
    case MI_ROUTE: return song.g[G_ROUTE] != 0;
    case MI_TCH1: case MI_TCH2: case MI_TCH3: case MI_TCH4: case MI_TCH5: case MI_TCH6:   /* ((2.2) OFF, CH 1..16, then */
        return trk_moff(row - MI_TCH1) ? 0u : 1u + trk_midi_ch(row - MI_TCH1) + 16u * trk_ext(row - MI_TCH1);   /* EXT */
    case MI_NOTES: return 2u - notes_out();            /* ((2.2) OFF KEYS ALL: stored ALL 0, KEYS 1, OFF 2) */
    case MI_AUTOCH: return mset_ch(AUTO_BYTE & 31u);
    case MI_REMOTE: return mset_ch(CPU2_BYTE >> 3);
    case MI_HINTS: return ui_hints_off != 0;
    case MI_PREVIEW: return PREVIEW_SET ? 1u : 0u;
    case MI_RETURN: return ret_mode();
    case MI_TUNE: return (uint32_t)clamp(song.g[G_TUNE] + 50, 0, 100);
    case MI_SYNC: case MI_PPQN: case MI_SYNCINV: return sync_get(row);
#if FELUCCA_CPU2
    case MI_CPU: return CPU2_SET ? 1u : 0u;            /* ((Skiff 1.3) 1 CORE, 2 CORES (BETA): from the next power-on) */
#endif
    case MI_CLK: return CLK320_SET ? 1u : 0u;          /* ((Skiff) 360 MHZ, 320 MHZ: from the next power-on) */
#if BOARD_SMK37
    case MI_KVEL: return SMK_KV_BYTE % SMK_KV_N;
#endif
    case MI_LEDS:
        while (i + 1u < LEDS_COUNT && LEDS_MENU[i] != settings_leds)
            i++;
        return i;
    }
    return 0;
}
static const char *menu_vname(uint32_t row, uint32_t v)
{
    const menu_flag_t *f = menu_flag(row);
    if (f)
        return f->name[v & 1u];
    switch (row) {
    case MI_COLOR: return v < NPALETTES ? UI_PALETTES[v].name : "CUSTOM";
    case MI_PHEAD: return v & 1u ? "LINE" : "THEME";
    case MI_LOWCUT: return SPK_EQ[v % 3u];
    case MI_HOLD: return HOLD_N[v & 3u];
    case MI_CLICK: return CLICK_N[v % 3u];
    case MI_CLKLVL: return CLKLVL_N[v % 3u];
    case MI_COUNTIN: return COUNTIN_N[v % 3u];
    case MI_SCROFF: return SCROFF_N[v % NELEM(SCROFF_N)];
    case MI_LEDS: return LEDS_NAME[LEDS_MENU[v % LEDS_COUNT]];
    case MI_CLOCK: return N_CLOCK[v % NELEM(N_CLOCK)];
    case MI_ROUTE:                                     /* ((1.3) CH1-6 with a track set elsewhere: TRACK) */
        if (!(v & 1u) && ((ui_mch(0) | ui_mch(1) | ui_mch(2) | ui_mch(3) | ui_mch(4) | ui_mch(5)) & 15u))
            return "TRACK";
        return N_ROUTE[v & 1u];
    case MI_NOTES: return v == 0u ? "OFF" : v == 1u ? "KEYS" : "ALL";
    case MI_LCLEAR: case MI_TCH1: case MI_TCH2: case MI_TCH3: case MI_TCH4: case MI_TCH5: case MI_TCH6:
    case MI_AUTOCH: case MI_REMOTE: {
        static char c[12] __attribute__((section(".pool")));  /* ((1.3) "CH 10"; LEARN CLEAR: "3 CC", "NONE"; (2.2) "OFF",
                                                               * "CH 10 EXT") */
        if (row == MI_LCLEAR && !ml_count())
            return "NONE";
        if (row != MI_LCLEAR && !v)
            return "OFF";
        str_cpy(c, row == MI_LCLEAR ? "" : "CH ", sizeof c);
        fmt_int(c + str_len(c), row == MI_LCLEAR ? (int32_t)ml_count() : (int32_t)(v - 1u) % 16 + 1);
        str_cpy(c + str_len(c), row == MI_LCLEAR ? " CC" : v > 16u ? " EXT" : "", sizeof c - str_len(c));
        return c;
    }
    case MI_LEARN: return ui.ml.on ? "ON" : "";
#if BOARD_SMK37
    case MI_KVEL: return KVEL_N[v % SMK_KV_N];
#endif
    case MI_HINTS: case MI_SYNCINV: return v & 1u ? "OFF" : "ON";   /* (SYNC INVERT: ON 0, as HINTS) */
    case MI_PREVIEW: return v & 1u ? "ON" : "OFF";
    case MI_RETURN: return RET_N[v % 3u];
    case MI_SYNC: return SYNC_N[v % 3u];
    case MI_TUNE: case MI_CPU: case MI_PPQN: {        /* ((SYNC PPQN) "2") */                       /* "+12 CT"; the audio's share of each half-buffer ("14 %") */
        static char b[20] __attribute__((section(".pool")));
        int32_t c = row == MI_TUNE ? (int32_t)v - 50 : row == MI_PPQN ? (int32_t)v + 1 : (int32_t)ui_cpu;
        b[0] = row == MI_TUNE && c > 0 ? '+' : 0;
        b[1] = 0;
#if FELUCCA_CPU2
        if (row == MI_CPU) {                           /* ((Skiff 1.3) the cores, then the load: "2 CORES 9 %"; set
                                                        * another way than this power-on runs: "1 CORE: RESTART", and
                                                        * playing "1 CORE: STOP" (the settings are written stopped:
                                                        * a restart before would lose it) */
            str_cpy(b, v ? "2 CORES" : "1 CORE", sizeof b);
            if ((v != 0u) != (C1_ON() != 0)) {
                str_cpy(b + str_len(b), transport_busy() ? ": STOP" : ": RESTART", sizeof b - str_len(b));
                return b;
            }
            str_cpy(b + str_len(b), " ", sizeof b - str_len(b));
        }
#endif
        fmt_int(b + str_len(b), c);
        str_cpy(b + str_len(b), row == MI_TUNE ? " CT" : row == MI_PPQN ? "" : " %", sizeof b - str_len(b));
        return b;
    }
    case MI_CLK: {                                     /* ((Skiff) "320 MHZ"; set another way than this power-on runs, as
                                                        * CPU's: ": RESTART" (playing ": STOP"), and 320 refused at boot
                                                        * (main.c; its header message said why): ": REFUSED" */
        static char m[20] __attribute__((section(".pool")));
        str_cpy(m, v ? "320 MHZ" : "360 MHZ", sizeof m);
        if (CLK_MHZ() != (v ? 320u : 360u))
            str_cpy(m + str_len(m), transport_busy() ? ": STOP" : v && clk320.state >= CLK_REFUSED ? ": REFUSED" :
                    ": RESTART", sizeof m - str_len(m));
        return m;
    }
    }
    return "";
}
/* set a row (v below menu_n(row)) and do what the menu does on a change: the palette, the EQ and USB LEVEL at once;
 * LARGE, ANIM, LEDS, HOLD, the flags are read where they are used, every frame;
 * USB SERIAL when the menu has closed (usb_serial_apply). Saved by the caller (menu_close, the editor) */
static void menu_put(uint32_t row, uint32_t v)
{
    const menu_flag_t *f = menu_flag(row);
    if (f) {
        if (f->bit & PREF_MIDI)                        /* ((2.2) the ISR reads it at its next block) */
            MIDI_BYTE = (uint8_t)(v ? MIDI_BYTE | f->bit >> 16 : MIDI_BYTE & ~(f->bit >> 16));
        else if (f->bit & PREF_REC)
            ui_rec_prefs = (uint8_t)(v ? ui_rec_prefs | f->bit >> 8 : ui_rec_prefs & ~(f->bit >> 8));
        else
            ui_prefs = (uint8_t)(v ? ui_prefs | f->bit : ui_prefs & ~f->bit);
        fx_usb_fixed = (ui_prefs & PREF_USB_FIXED) != 0u;   /* (at once; every frame too: ui_input) */
        if (row == MI_CLICK_TO)
            rp_apply();                                   /* (Skiff) MENU and the editor apply routing at once */
        return;
    }
    switch (row) {
    case MI_COLOR:                                     /* ((Skiff #27) CUSTOM: the stored colours in their look) */
        CPAL_BYTE = (uint8_t)(v >= NPALETTES ? CPAL_BYTE | 2u : CPAL_BYTE & ~2u);
        settings.palette = v >= NPALETTES ? CPAL_BYTE >> 2 & 7u : v;   /* (a look past QUARK: palette_set wraps it) */
        theme_apply();                                 /* (the menu signature redraws) */
        ui.force = 1;
        break;
    case MI_PHEAD: ui_ph_line = (uint8_t)(v & 1u); ui.force = 1; break;
    case MI_LOWCUT: settings.lowcut = v; fx_lowcut = (uint8_t)v; break;
    case MI_HOLD: settings_hold = (uint8_t)v; break;
    case MI_SCROFF: scr_put(v); break;                 /* (read every frame: ui.c scr_frame) */
    case MI_LEDS: settings_leds = LEDS_MENU[v]; break;
    case MI_CLICK: case MI_CLKLVL: case MI_COUNTIN: rp_put(row - MI_CLICK, v); break;   /* (at once: click.c, seq.c) */
    case MI_CLOCK: song.g[G_CLOCK] = (int16_t)v; break;   /* ((Skiff U3) the unit's: ui.c unit_g_poll keeps them) */
    case MI_ROUTE: song.g[G_ROUTE] = (int16_t)v; break;
    case MI_TCH1: case MI_TCH2: case MI_TCH3: case MI_TCH4: case MI_TCH5: case MI_TCH6:   /* ((1.3) the ISR reads it */
        ui_mch(row - MI_TCH1) = (uint8_t)(v ? ((v - 1u - (row - MI_TCH1)) & 15u) | (v > 16u ? MCH_EXT : 0u) :   /* at */
                                          (ui_mch(row - MI_TCH1) & 15u) | MCH_OFF);   /* its next block; (2.2) OFF keeps */
        break;                                                                        /* the channel, EXT a flag) */
    case MI_NOTES: MIDI_BYTE = (uint8_t)((MIDI_BYTE & ~3u) | (2u - v % 3u)); break;   /* ((2.2) OFF KEYS ALL: 2 1 0) */
    case MI_AUTOCH: AUTO_BYTE = (uint8_t)((AUTO_BYTE & ~31u) | v); break;
    case MI_REMOTE: CPU2_BYTE = (uint8_t)((CPU2_BYTE & 7u) | v << 3); break;
    case MI_TUNE: song.g[G_TUNE] = (int16_t)((int32_t)v - 50); break;
    case MI_SYNC: case MI_PPQN: case MI_SYNCINV:       /* (the ISR reads it at its next block: sync_out.c) */
        ui_sync = (uint8_t)((row == MI_SYNCINV ? v : sync_get(MI_SYNCINV)) << 7 | (row == MI_SYNC ? v : sync_get(MI_SYNC)) << 5 |
                            ((row == MI_PPQN ? v : sync_get(MI_PPQN)) ^ 1u));
        break;
#if BOARD_SMK37
    case MI_KVEL: SMK_KV_BYTE = (uint8_t)(v % SMK_KV_N); smk_kv_mode = SMK_KV_BYTE; break;
#endif
    case MI_HINTS: ui_hints_off = (uint8_t)(v & 1u); ui.force = 1; break;
    case MI_PREVIEW:                                   /* ((Skiff 1.3) a bit of CPU2_BYTE) */
        CPU2_BYTE = (uint8_t)(v & 1u ? CPU2_BYTE | 2u : CPU2_BYTE & ~2u);
        break;
    case MI_RETURN: RET_BYTE = (uint8_t)(RET_BAR - v % 3u); break;   /* ((2.0) ui.c ret_mode) */
#if FELUCCA_CPU2
    case MI_CPU:                                       /* ((Skiff 1.3) the second core: started at power-on only, main.c) */
        CPU2_BYTE = (uint8_t)(v ? CPU2_BYTE | 1u : CPU2_BYTE & ~1u);
        settings_save();                               /* (at once, not at the menu's close: a restart follows; playing,
                                                        * at STOP, and the row says STOP till then) */
        break;
#endif
    case MI_CLK:                                       /* ((Skiff) the clock: switched at boot only, main.c; saved as CPU) */
        CPU2_BYTE = (uint8_t)(v ? CPU2_BYTE | 4u : CPU2_BYTE & ~4u);
        settings_save();
        break;
    }
}
/* (Skiff U4, the review's A3) MENU > SYSTEM > RESET SETTINGS, after its dialog (ui_input.c): every MENU setting as a new
 * unit has it (Skiff's palette, BPM LOCK ON, the rest their defaults: CLOCK INT, MIDI IN CH1-6, TUNE 0 ct, HINTS ON);
 * the calibration, the favourites and the music stay. Saved at once */
static void settings_reset(void)
{
    uint32_t i;
    menu_put(MI_COLOR, UI_SKIFF_INDEX);
    ui_prefs = PREF_BPM_LOCK;
    fx_usb_fixed = 0;
    ui_rec_prefs &= (uint8_t)~(PREF_SCALE_LEDS >> 8);
    menu_put(MI_CLICK, 0);
    menu_put(MI_CLKLVL, 1);
    menu_put(MI_COUNTIN, 0);
    menu_put(MI_CLICK_TO, 0);
    menu_put(MI_LEDS, 2);                              /* (LEDS_MENU: DIM HI) */
#if BOARD_SMK37
    menu_put(MI_KVEL, SMK_KV_DYN);
#endif
    menu_put(MI_HOLD, HOLD_DEF);
    menu_put(MI_LOWCUT, 0);
    menu_put(MI_SCROFF, 3);                            /* (30 MIN) */
    menu_put(MI_CLOCK, 0);
    menu_put(MI_ROUTE, 0);
    for (i = 0; i < NTRK; i++)                         /* ((1.3) T1..T6 on channels 1..6; nothing learned) */
        menu_put(MI_TCH1 + i, i + 1u);
    MIDI_BYTE = 0;                                     /* ((2.2) NOTES OUT ALL, CLOCK OUT ON, CC OUT and THRU OFF; */
    menu_put(MI_AUTOCH, 0);                            /* AUTO CHANNEL and REMOTE OFF) */
    menu_put(MI_REMOTE, 0);
    ml_off();
    (void)ml_clear_all();
    menu_put(MI_TUNE, 50);
    ui_sync = 0;                                       /* (NO SYNC, 2 PPQN, INVERT ON) */
    menu_put(MI_HINTS, 0);
    menu_put(MI_PHEAD, 0);
    menu_put(MI_PREVIEW, 0);
    menu_put(MI_RETURN, RET_BAR);
#if FELUCCA_CPU2
    menu_put(MI_CPU, CPU2_DEFAULT);                    /* ((2.5) 2 CORES on the FM-1, 1 CORE on the SMK-37: ui.c) */
#endif
    menu_put(MI_CLK, CPU2_DEFAULT);                    /* ((2.7.1, #126) 320 MHZ with 2 CORES, 360 on the SMK-37) */
    settings_save();
}
/* the menu's step, any of KNOB 1..4 or OCT+ (s > 0) / OCT- (s < 0): the next / previous value, stopping at the ends;
 * THEME (MI_COLOR) wraps round its palettes. On an ON / OFF row up is ON (MENU_FLAGS) */
static uint32_t menu_step(uint32_t row, int32_t s)
{
    const menu_flag_t *f = menu_flag(row);
    uint32_t v = menu_get(row), n = menu_n(row);
    if ((f && str_eq(f->name[0], "ON")) || row == MI_HINTS || row == MI_SYNCINV)   /* (ANIM, USB SERIAL, RESTORE LAST,
                                                                                    * HINTS, SYNC INVERT: ON is their
                                                                                    * value 0) */
        s = -s;
    if (s > 0)
        return v + 1u < n ? v + 1u : row == MI_COLOR ? 0u : v;
    if (s < 0)
        return v ? v - 1u : row == MI_COLOR ? n - 1u : 0u;
    return v;
}
