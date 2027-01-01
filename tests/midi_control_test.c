/* SPDX-License-Identifier: GPL-3.0-only
 * End-to-end channel input and external-clock tests using the real queues,
 * UART parser, ownership model, sequencer, voice renderer and UI source. */
#define UI_TEST_NO_MAIN 1
#include "ui_test.c"

static void midi_test_reset(void)
{
    ui_power_on();
    memset(midi_ch, 0, sizeof midi_ch); memset(midi_sel_on, 0, sizeof midi_sel_on);
    memset(midi_owners, 0, sizeof midi_owners); memset(midi_bend_q8, 0, sizeof midi_bend_q8);
    memset(midi_bend_target, 0, sizeof midi_bend_target); memset(&midi_clock, 0, sizeof midi_clock);
    memset(&um, 0, sizeof um); memset(midi_in_source, 0, sizeof midi_in_source);
    mi_r = mi_w = 0; midi_in_overflow = 0; midi_beat_samples = 0;
    fm1_in.notes = kb_prev = 0; fm1_ms = 0; sel_set(0);
    events_block(CTL);
}
static void queued(uint32_t st, uint32_t d1, uint32_t d2, uint32_t source)
{
    midi_enqueue((st >= 0xF8u ? 0xFu : st >> 4) | st << 8 | d1 << 16 | d2 << 24, source);
    events_block(CTL);
}
static int gate_note(const track_t *t, uint32_t note)
{
    for (uint32_t i = 0; i < NVOICE; i++) if (t->v[i].active && t->v[i].gate && t->v[i].note == note) return 1;
    return 0;
}
static int program_change_filter_test(void)
{
    int bad = 0;
    track_t *t = &trk[0];
    midi_test_reset();
    uint32_t engine = t->eng_req;
    queued(0xC0, 1, 0, 1);
    frame();
    bad += check("Program Change defaults to ON and loads the USB program", t->preset == 1u &&
                 str_eq(menu_vname(MI_PC, menu_get(MI_PC)), "ON"));

    menu_put(MI_PC, menu_step(MI_PC, -1));
    queued(0xB0, 0, 2, 1);                            /* Bank Select MSB/LSB from a sequencer */
    queued(0xB0, 32, 0, 1);
    fm1_ms += 25;
    frame();
    queued(0xC0, 0, 0, 1);                           /* USB */
    um_byte(0xC0); um_byte(2);                        /* TRS */
    events_block(CTL);
    queued(0x90, 64, 100, 1);
    queued(0xB0, 1, 75, 2);
    frame();
    bad += check("Program Change OFF keeps the preset through USB and TRS while notes and CCs play",
                 str_eq(menu_vname(MI_PC, menu_get(MI_PC)), "OFF") && t->eng_req == engine && t->preset == 1u &&
                 gate_note(t, 64) && t->mw == 75u);
    queued(0x80, 64, 0, 1);
    queued(0xC0, 0, 0, 1);                           /* enabling before the next frame must not replay it */
    menu_put(MI_PC, menu_step(MI_PC, 1));
    frame();
    bad += check("Turning Program Change back on keeps the sound until another program arrives",
                 t->preset == 1u && !gate_note(t, 64));
    um_byte(0xC0); um_byte(2);
    events_block(CTL);
    frame();
    return bad + check("TRS Program Change loads again when enabled", t->preset == 2u);
}
static int controls_test(void)
{
    int bad = program_change_filter_test();
    midi_test_reset(); track_t *t = &trk[0];
    queued(0xE0, 127, 127, 1);
    bad += check("USB maximum bend is exactly the default +2 semitones", midi_bend_target[0] == 512);
    queued(0xE0, 0, 0, 1);
    bad += check("USB minimum bend is exactly the default -2 semitones", midi_bend_target[0] == -512);
    queued(0xE0, 0, 64, 1);
    bad += check("bend centre is zero", midi_bend_target[0] == 0);
    queued(0xB0, 101, 0, 1); queued(0xB0, 100, 0, 1); queued(0xB0, 6, 12, 1); queued(0xB0, 38, 50, 1);
    queued(0xE0, 127, 127, 1);
    bad += check("RPN0 supports semitone and cent bend sensitivity", midi_ch[0].semis == 12 && midi_ch[0].cents == 50 && midi_bend_target[0] == 3200);
    queued(0xB0, 99, 0, 1); queued(0xB0, 6, 24, 1);
    bad += check("selecting NRPN cancels RPN data entry", midi_ch[0].semis == 12);
    queued(0x90, 60, 100, 1); int32_t out[CTL]; int32_t before = midi_bend_q8[0];
    track_render(t, out, CTL);
    bad += check("bend is smoothed toward the target in the real voice renderer", midi_bend_q8[0] > before && midi_bend_q8[0] < midi_bend_target[0]);
    for (uint32_t i = 0; i < 64; i++) track_render(t, out, CTL);
    bad += check("bend smoothing reaches the exact target without changing saved pitch", midi_bend_q8[0] == 3200 && t->p[P_TRANS] == 0 && t->v[0].note == 60);
    queued(0xB0, 121, 0, 1);
    bad += check("Reset Controllers centres bend and preserves RPN sensitivity", !midi_bend_target[0] && midi_ch[0].semis == 12 && gate_note(t, 60));
    queued(0xB0, 1, 87, 1); queued(0xB0, 11, 23, 1); queued(0xD0, 90, 0, 1);
    bad += check("existing modwheel/expression/aftertouch stay routed to the track", t->mw == 87 && t->ex_off == 104 && t->at == 90);
    queued(0xE3, 127, 127, 1);
    bad += check("drum track ignores pitch bend", !midi_bend_target[3]);
    return bad;
}
static int sustain_test(void)
{
    int bad = 0; midi_test_reset(); track_t *t = &trk[0];
    queued(0x90, 60, 100, 1); queued(0xB0, 64, 127, 1); queued(0x80, 60, 0, 1);
    bad += check("pedal holds a released synth note and its owner", gate_note(t, 60) && midi_owner(0, 60) == (1u | MIDI_PEDAL_NOTE));
    queued(0xB0, 64, 0, 1);
    bad += check("pedal release releases its held note", !gate_note(t, 60) && !midi_owner(0, 60) && !midi_owners[0]);
    queued(0x90, 60, 100, 1); queued(0x90, 61, 100, 1);
    queued(0xB0, 64, 127, 1); queued(0x80, 61, 0, 1);
    bad += check("adjacent keys keep distinct owners and sustain flags",
                 midi_owner(0, 60) == 1u && midi_owner(0, 61) == (1u | MIDI_PEDAL_NOTE));
    queued(0xB0, 64, 0, 1);
    bad += check("pedal-up clears only the sustained half of a pair",
                 midi_owner(0, 60) == 1u && !midi_owner(0, 61) && gate_note(t, 60) && !gate_note(t, 61));
    queued(0x80, 60, 0, 1);
    queued(0x90, 62, 100, 1); queued(0xB0, 64, 127, 1); queued(0xB0, 123, 0, 1);
    bad += check("All Notes Off honours sustain rather than hard-killing", gate_note(t, 62) && (midi_owner(0, 62) & MIDI_PEDAL_NOTE));
    queued(0xB0, 121, 0, 1);
    bad += check("Reset Controllers releases pedal-held notes", !gate_note(t, 62) && !midi_owner(0, 62));
    queued(0x93, 36, 100, 1); queued(0xB3, 64, 127, 1); queued(0x83, 36, 0, 1);
    bad += check("drum note-offs do not accumulate pedal-held owners", !midi_owner(3, 36) && !midi_owners[3]);
    queued(0x90, 67, 100, 1); queued(0xB0, 64, 127, 1); queued(0x80, 67, 0, 1); queued(0xB0, 120, 0, 1);
    bad += check("All Sound Off ignores pedal and discards all track ownership", !midi_owner(0, 67) && !midi_owners[0] && !t->nheld && !gate_note(t, 67));
    return bad;
}
static int ownership_test(void)
{
    int bad = 0; midi_test_reset(); song.g[G_ROUTE] = 1; track_t *t = &trk[0];
    queued(0x94, 60, 100, 1); queued(0x95, 60, 100, 2);
    bad += check("USB/TRS channels can share one sounding note with independent owners", midi_owners[0] == 2u && gate_note(t, 60));
    queued(0x84, 60, 0, 1);
    bad += check("one channel's note-off preserves another channel's hold", midi_owners[0] == 1u && gate_note(t, 60));
    queued(0x85, 60, 0, 2);
    bad += check("last channel owner releases the shared note", !midi_owners[0] && !gate_note(t, 60));
    fm1_in.notes = 1u; events_block(CTL); uint32_t local = kb_note[0];
    queued(0x94, local, 100, 1); queued(0x84, local, 0, 1);
    bad += check("MIDI release cannot cut a still-held local keyboard note", gate_note(t, local));
    fm1_in.notes = 0; events_block(CTL);
    bad += check("local release after MIDI release ends the shared note", !gate_note(t, local));
    queued(0x94, 65, 100, 1); sel_set(1); queued(0x84, 65, 0, 1);
    bad += check("note-off follows its note-on across selected-track changes", !gate_note(&trk[0], 65) && !midi_owner(4, 65));
    sel_set(0); queued(0x94, 67, 100, 1); queued(0xB4, 64, 127, 1); queued(0x84, 67, 0, 1);
    panic_req |= 1u; events_block(CTL);
    queued(0x90, 67, 100, 1); queued(0xB4, 64, 0, 1);
    bad += check("preset panic forgets old pedal owners so later pedal-up preserves new notes", !midi_owner(4, 67) && gate_note(&trk[0], 67));
    for (uint32_t i = 0; i <= MQ; i++) midi_enqueue(0x09u | 0x90u << 8 | 70u << 16 | 100u << 24, 1);
    events_block(CTL);
    bad += check("queue overflow recovers ownership and releases stuck notes", !midi_in_overflow && mi_r == mi_w && !midi_owners[0] && !gate_note(&trk[0], 67));
    return bad;
}
static void clock_setup(uint32_t mode)
{
    midi_test_reset(); song.g[G_CLOCK] = (int16_t)mode;
    trk[0].p[P_SLEN] = 16; trk[0].p[P_SDIV] = 2;
    for (uint32_t i = 0; i < 16; i++) trk[0].step[i] = (step_t){{(uint8_t)(60 + i)}, 1, ST_NOTE, 0, 100};
    events_block(CTL);
}
static void clock_packet(uint32_t source, uint32_t status, uint32_t ms)
{
    fm1_ms = ms;
    if (source == 2u) { um_byte(status); events_block(CTL); }
    else queued(status, 0, 0, source);
}
static void clock_to(uint32_t source, uint32_t start, uint32_t count)
{
    for (uint32_t i = 0; i < count; i++) clock_packet(source, 0xF8, start + (i * 125u) / 6u);
}
static int clock_test(uint32_t source)
{
    int bad = 0; clock_setup(source);
    clock_packet(source == 1u ? 2u : 1u, 0xFA, 1);
    bad += check(source == 1 ? "USB mode ignores TRS Start" : "TRS mode ignores USB Start", !song.playing);
    clock_packet(source, 0xFA, 2);
    bad += check(source == 1 ? "USB Start begins at step zero" : "TRS Start begins at step zero", song.playing && trk[0].seq_idx == 0u);
    clock_to(source, 2, 7);
    bad += check(source == 1 ? "USB six pulses advance exactly one 16th step" : "TRS six pulses advance exactly one 16th step", trk[0].seq_idx == 1u && song.g[G_BPM] == 120);
    fm1_ms = 132; events_block(CTL); uint16_t idx = trk[0].seq_idx; uint32_t pos = trk[0].seq_pos;
    clock_packet(source, 0xFC, 133);
    bad += check("external Stop preserves step position and releases sequence notes", !song.playing && trk[0].seq_idx == idx && trk[0].seq_pos == pos && !trk[0].seq_n);
    clock_packet(source, 0xFB, 150);
    bad += check("external Continue resumes the existing step position", song.playing && trk[0].seq_idx == idx && trk[0].seq_pos == pos);
    clock_packet(source, 0xF8, 151); fm1_ms = 672; events_block(CTL);
    bad += check("lost clock times out and releases transport notes", !song.playing && !trk[0].seq_n);
    clock_packet(source, 0xFA, 700); clock_to(source, 700, 7);
    bad += check("Start after timeout restarts cleanly at the master's phase", song.playing && trk[0].seq_idx == 1u);
    /* Original base values remain after MIDI Stop even while motion sounds. */
    trk[0].p[P_REV] = 23; motion_clear(&trk[0]); motion_set_event(&trk[0], 0, P_REV, 100);
    clock_packet(source, 0xFA, 1000); clock_packet(source, 0xF8, 1000);
    bad += check("external-clock playback applies recorded motion", trk[0].p[P_REV] == 100);
    clock_packet(source, 0xFC, 1010);
    bad += check("external Stop restores the musical parameter base", trk[0].p[P_REV] == 23);
    return bad;
}
static int clock_arp_and_boundaries(void)
{
    int bad = 0; clock_setup(1); trk[0].p[P_AMODE] = 1; trk[0].p[P_ARATE] = 2;
    queued(0x90, 60, 100, 1); queued(0x90, 64, 100, 1);
    clock_packet(1, 0xFA, 10); clock_to(1, 10, 1); uint32_t before = trk[0].arp_idx;
    clock_to(2, 20, 7);
    bad += check("wrong-source clocks cannot advance the ARP", trk[0].arp_idx == before);
    clock_to(1, 10, 7);
    bad += check("selected-source MIDI clock advances the ARP", trk[0].arp_idx > before);
    clock_setup(2); fm1_ms = 100; um_byte(0x90); um_byte(60); um_byte(0xFA); um_byte(100); events_block(CTL);
    bad += check("TRS realtime interleaving preserves the incomplete note message", gate_note(&trk[0], 60) && song.playing);
    /* Millisecond counter wraps naturally during external-clock operation. */
    clock_setup(1); clock_packet(1, 0xFA, 0xFFFFFFF0u); clock_packet(1, 0xF8, 0xFFFFFFF0u);
    clock_packet(1, 0xF8, 5u); fm1_ms = 10; events_block(CTL);
    bad += check("external clock timestamps survive uint32 millisecond wrap", song.playing && midi_clock.last_ms == 5u);
    clock_setup(1); transport_req = 1; events_block(CTL); fm1_ms = 501; events_block(CTL);
    bad += check("local PLAY waiting for missing external clock also times out", !song.playing);
    return bad;
}
/* ARP HOLD latched on an external clock: a Stop, a lost clock or a tap while stopped must not leave the arp note
 * sounding; Continue plays the latched chord again; the internal clock's free-running arp is unchanged by STOP */
static void arp_latch(uint32_t mode)
{
    midi_test_reset(); song.g[G_CLOCK] = (int16_t)mode; events_block(CTL);
    trk[0].p[P_AMODE] = 1; trk[0].p[P_AHOLD] = 1; trk[0].p[P_ARATE] = 2; trk[0].p[P_AGATE] = 120; trk[0].p[P_AOCT] = 2;
    events_block(CTL);
}
static uint32_t arp_ext_run(uint32_t ms)       /* Start, tap 60 (latched), clocks until the arp plays 72 */
{
    uint32_t i;
    clock_packet(1, 0xFA, ms); queued(0x90, 60, 100, 1); queued(0x80, 60, 0, 1);
    for (i = 0; i < 400 && trk[0].arp_note != 72; i++) clock_packet(1, 0xF8, ms + i * 21u);
    return ms + i * 21u;
}
static void idle_ms(uint32_t ms)               /* about ms of audio blocks, no MIDI */
{
    uint32_t i, ms0 = fm1_ms;
    for (i = 0; i < ms * 23u / 16u; i++) { fm1_ms = ms0 + i * 16u / 23u; events_block(CTL); }
}
static int arp_ext_stop_test(void)
{
    int bad = 0; uint32_t ms, i, off;
    arp_latch(1); ms = arp_ext_run(10);
    bad += check("ARP HOLD on the external clock plays the upper octave", trk[0].arp_note == 72 && gate_note(&trk[0], 72));
    clock_packet(1, 0xFC, ms + 5); idle_ms(2000);
    bad += check("external Stop ends the sounding ARP note", !trk[0].arp_note && !gate_note(&trk[0], 72) && !gate_note(&trk[0], 60));
    bad += check("external Stop keeps the latched HOLD chord", trk[0].nheld == 1u && trk[0].held[0] == 60u);
    ms = fm1_ms; clock_packet(1, 0xFB, ms);
    for (i = 1; i < 40 && !trk[0].arp_note; i++) clock_packet(1, 0xF8, ms + i * 21u);
    bad += check("Continue plays the latched chord again", trk[0].arp_note != 0);
    arp_latch(1); arp_ext_run(10); idle_ms(2000);
    bad += check("a lost external clock stops the transport and ends the ARP note", !song.playing && !trk[0].arp_note && !gate_note(&trk[0], 72));
    arp_latch(1); queued(0x90, 64, 100, 1); queued(0x80, 64, 0, 1);
    bad += check("a tap while the external transport is stopped sounds", trk[0].arp_note == 64);
    idle_ms(2000);
    bad += check("its ARP gate still ends in real time", !trk[0].arp_note && !gate_note(&trk[0], 64));
    arp_latch(0); transport_req = 1; events_block(CTL); queued(0x90, 60, 100, 1); queued(0x80, 60, 0, 1);
    for (i = 0; i < 4000 && trk[0].arp_note != 72; i++) events_block(CTL);
    off = trk[0].arp_off;
    transport_req = 2; events_block(CTL);
    bad += check("internal clock: STOP leaves the free-running ARP note to its gate", trk[0].arp_note == 72 && gate_note(&trk[0], 72) && trk[0].arp_off == off - CTL);
    for (i = 0; i < 4000 && (!trk[0].arp_note || trk[0].arp_note == 72); i++) events_block(CTL);
    bad += check("internal clock: the ARP keeps stepping after STOP", trk[0].arp_note && trk[0].arp_note != 72 && trk[0].nheld == 1u);
    return bad;
}
/* USB-MIDI back-pressure: full 64-byte bulk packets (16 events) faster than the audio ISR drains the ring are
 * left in the endpoint (NAK) instead of overflowing it, which would panic every sounding note */
static int usb_burst_test(void)
{
    int bad = 0; uint8_t pkt[64]; uint32_t e, k, taken = 0;
    midi_test_reset();
    queued(0x90, 48, 100, 1);
    for (e = 0; e < 16; e++) {                       /* CC7 = 100 on 16 channels */
        pkt[4 * e] = 0x0B; pkt[4 * e + 1] = (uint8_t)(0xB0 | e); pkt[4 * e + 2] = 7; pkt[4 * e + 3] = 100;
    }
    for (k = 0; k < 5; k++)                          /* 5 polls at 2 kHz before the next half drains */
        taken += (uint32_t)ep1_take(pkt, sizeof pkt);
    bad += check("a USB burst fills the MIDI ring without overflowing it", taken == 3u && !midi_in_overflow && mi_w - mi_r == 48u);
    bad += check("the packet that does not fit is refused (left for the next poll)", !ep1_take(pkt, sizeof pkt) && mi_w - mi_r == 48u);
    for (e = 0; e < 8; e++)                          /* TRS MIDI meanwhile: its 8 slots are free */
        midi_in_event(0x0Bu | 0xB1u << 8 | 1u << 16 | e << 24);
    bad += check("TRS MIDI into a ring full of USB still fits (no overflow)", !midi_in_overflow && mi_w - mi_r == 56u);
    events_block(CTL);
    bad += check("the ring drains with no panic: the held note keeps sounding", gate_note(&trk[0], 48) && mi_r == mi_w);
    bad += check("the refused packet is taken once the ring has room", ep1_take(pkt, sizeof pkt) && mi_w - mi_r == 16u);
    events_block(CTL);
    bad += check("the held note survives all 88 events", gate_note(&trk[0], 48) && !midi_in_overflow);
    for (k = 0; k < 3; k++) ep1_take(pkt, sizeof pkt);
    midi_in_event(0x09u | 0x90u << 8 | 50u << 16 | 100u << 24);   /* one more event: 49 used, 15 free */
    bad += check("free space below one packet refuses a whole packet", !ep1_take(pkt, sizeof pkt) && !midi_in_overflow);
    events_block(CTL);
    return bad;
}
/* GLO > SYSTEM ROUT (#68): CH1-N listens to the tracks' channels only (1..4; (Skiff phase 6) 1..6, CH1-6), the
 * channels past them are free for other instruments (notes, bend, CCs, aftertouch, panic and reset all ignored, from
 * USB and TRS); SEL plays the selected track from every channel; a switch to CH1-N lets go of what the channels past
 * the tracks' held. F: the first of those (channel 7 with six tracks) */
#define F NTRK
static int any_gate(void)
{
    for (uint32_t i = 0; i < NTRK * NVOICE; i++) if (trk[i / NVOICE].v[i % NVOICE].active && trk[i / NVOICE].v[i % NVOICE].gate) return 1;
    return 0;
}
static int route_test(void)
{
    int bad = 0; uint32_t ch, src, owned = 0;
    midi_test_reset(); sel_set(2);
    bad += check("ROUT defaults to CH1-N (the tracks' channels)", song.g[G_ROUTE] == 0);
    for (src = 1; src <= 2u; src++)
        for (ch = F; ch < 16u; ch++) queued(0x90 | ch, 60 + ch, 100, src);
    for (ch = F; ch < 16u; ch++) owned |= midi_owner(ch, 60 + ch);
    bad += check("CH1-N: note-ons on the channels past the tracks' (USB and TRS) play nothing", !any_gate() && !owned && !midi_owners[2] && !midi_hint);
    queued(0x91, 62, 100, 1); queued(0x93, 40, 100, 2);
    bad += check("CH1-N: channels 2 and 4 still play parts 2 and 4", gate_note(&trk[1], 62) && midi_owner(1, 62) == 2u && midi_owner(3, 40) == 4u);
    queued(0x90 | (NTRK - 1u), 66, 100, 1); queued(0x90 | F, 67, 100, 2);
    bad += check("CH1-N: the last track's channel plays it (channel 6, T6), the one after it nothing",
                 midi_owner(NTRK - 1u, 66) == NTRK && !midi_owner(F, 67) && midi_owners[NTRK - 1u] == 1u);
    queued(0x80 | (NTRK - 1u), 66, 0, 1);
    queued(0xE0 | F, 127, 127, 1); queued(0xEF, 0, 0, 2); queued(0xE9, 127, 127, 1);
    bad += check("CH1-N: pitch bend on channels 7, 10, 16 bends no part", !midi_bend_target[0] && !midi_bend_target[1] && !midi_bend_target[2] && !midi_ch[F].bend && !midi_ch[15].bend);
    queued(0xB0 | F, 1, 99, 1); queued(0xB9, 11, 10, 2); queued(0xDF, 77, 0, 1);
    bad += check("CH1-N: CC1 / CC11 and aftertouch on the channels past the tracks' reach no MOD source", !trk[2].mw && !trk[2].ex_off && !trk[2].at && !trk[0].mw && !trk[0].at);
    queued(0xB0 | F, 101, 0, 1); queued(0xB0 | F, 100, 0, 1); queued(0xB0 | F, 6, 24, 1);
    bad += check("CH1-N: RPN on channel 7 changes nothing", midi_ch[F].semis != 24u);
    queued(0xB0 | F, 64, 127, 1); queued(0x81, 62, 0, 1);
    bad += check("CH1-N: a channel 7 sustain pedal does not hold channel 2's note", !gate_note(&trk[1], 62) && !midi_owner(1, 62));
    queued(0x91, 62, 100, 1); queued(0xB1, 1, 50, 1);
    queued(0xB0 | F, 120, 0, 1); queued(0xB9, 123, 0, 2); queued(0xBF, 121, 0, 1);
    bad += check("CH1-N: CC120 / CC123 / CC121 on the channels past the tracks' leave the parts sounding", gate_note(&trk[1], 62) && gate_note(&trk[3], 40) && midi_owners[1] == 1u && trk[1].mw == 50);
    queued(0xB1, 123, 0, 1); queued(0x83, 40, 0, 2);
    bad += check("CH1-N: panic on channel 2 still works", !gate_note(&trk[1], 62) && !midi_owners[1] && !midi_owners[3]);

    midi_test_reset(); sel_set(2); song.g[G_ROUTE] = 1; trk[2].p[P_VOICE] = V_POLY; trk[2].p[P_SUS] = 127; events_block(CTL);
    queued(0x90, 60, 100, 1); queued(0x90 | F, 62, 100, 2); queued(0x99, 64, 100, 1); queued(0x9F, 65, 100, 2);
    bad += check("SEL: channels 1, 7, 10, 16 all play the selected track", gate_note(&trk[2], 60) && gate_note(&trk[2], 62) && gate_note(&trk[2], 64) && gate_note(&trk[2], 65) && !gate_note(&trk[0], 60) && midi_owners[2] == 4u);
    queued(0xEF, 127, 127, 1); queued(0xB9, 1, 66, 2); queued(0xD0 | F, 33, 0, 1);
    bad += check("SEL: bend, CC1 and aftertouch from the channels past the tracks' reach the selected track", midi_bend_target[2] == 512 && trk[2].mw == 66 && trk[2].at == 33);
    queued(0xB0 | F, 64, 127, 1); queued(0x80 | F, 62, 0, 2);
    bad += check("SEL: channel 7 pedal holds its note", gate_note(&trk[2], 62) && (midi_owner(F, 62) & MIDI_PEDAL_NOTE));
    song.g[G_ROUTE] = 0; events_block(CTL);
    bad += check("SEL -> CH1-N releases the notes of the channels past the tracks' (pedal-held too), keeps channel 1's",
                 !gate_note(&trk[2], 62) && !gate_note(&trk[2], 64) && !gate_note(&trk[2], 65) && gate_note(&trk[2], 60) &&
                 !midi_owner(F, 62) && !midi_owner(9, 64) && !midi_owner(15, 65) && midi_owners[2] == 1u && !midi_ch[F].pedal);
    bad += check(".. and resets their bend: each part follows its own channel", !midi_bend_target[2] && !midi_ch[15].bend);
    queued(0x80, 60, 0, 1);
    bad += check("channel 1's note-off still releases its note after the switch", !any_gate() && !midi_owners[2]);
    return bad;
}
#undef F
/* #103: the standard CC map, on the track the channel plays, as a knob turn (and as AUTOMATION records one) */
static int cc_map_test(void)
{
    static const struct { uint8_t cc; uint8_t id; } COMMON[] = {
        {5, P_GLIDE}, {7, P_LEVEL}, {72, P_REL}, {73, P_ATK}, {75, P_DEC}, {91, P_REV}, {93, P_CHOR}, {94, P_DLY},
    };
    int bad = 0, ok = 1; uint32_t i, e; int16_t before[P_COUNT];
    midi_test_reset();
    bad += check("power-on parts: ANALOG, FM6, LOFI, DRUM, SAMPLE, DRUM", trk[0].eng_req == 0u && trk[1].eng_req == ENGI_FM6 &&
                 trk[2].eng_req == 3u && trk[3].eng_req == ENGI_DRUM && trk[4].eng_req == ENGI_SAMPLE && trk[5].eng_req == ENGI_DRUM);
    for (i = 0; i < NELEM(COMMON); i++) {
        queued(0xB0, COMMON[i].cc, 127, 1);
        ok &= trk[0].p[COMMON[i].id] == TP[COMMON[i].id].max;
        queued(0xB0, COMMON[i].cc, 0, 1);
        ok &= trk[0].p[COMMON[i].id] == TP[COMMON[i].id].min;
        queued(0xB0, COMMON[i].cc, 37, 1);
        ok &= trk[0].p[COMMON[i].id] == 37;
    }
    bad += check("CC5 7 72 73 75 91 93 94: GLIDE LEVEL REL ATK DEC REV CHO DLY, 0..127 over their range", ok);
    queued(0xB0, 10, 0, 1); ok = trk[0].p[P_PAN] == -64;
    queued(0xB0, 10, 127, 1); ok &= trk[0].p[P_PAN] == 63;
    queued(0xB0, 10, 64, 1); ok &= trk[0].p[P_PAN] == 0;
    bad += check("CC10 PAN: 0 left, 64 centre, 127 right", ok);
    queued(0xB0, 74, 127, 1); queued(0xB0, 71, 0, 1);
    bad += check("CC74 / CC71 on ANALOG: CUT / RES", trk[0].p[P_E4] == 127 && trk[0].p[P_E5] == 0);
    queued(0xB1, 74, 64, 1); queued(0xB1, 74, 127, 1);
    bad += check("CC74 on FM6 (channel 2): MLVL, bipolar (127: +63)", trk[1].p[P_E2] == 63);
    memcpy(before, trk[1].p, sizeof before); queued(0xB1, 71, 99, 1);
    bad += check("CC71 on FM6 (no resonance): ignored", !memcmp(before, trk[1].p, sizeof before));
    queued(0xB3, 74, 10, 1);
    bad += check("CC74 on DRUM (channel 4): TONE", trk[3].p[P_E2] == 10);
    for (e = 0, ok = 1; e < NENGINES; e++) {   /* the table names a continuous EDIT value of every engine */
        uint32_t m = MIDI_CC_ENG[e], k;
        for (k = 0; k < 2u; k++) {
            uint32_t n = (m >> (k ? 0 : 4)) & 15u;
            const param_desc_t *d = n ? &ENGINES[e]->edit[n - 1u] : 0;
            ok &= n <= 8u && (!d || (d->fmt != F_ENUM && d->max - d->min >= 24));
        }
    }
    bad += check("every engine's CC74 / CC71 target is a continuous EDIT value (or none)", ok);
    trk[2].eng_req = trk[2].engine = 7u;               /* WHEEL: no brightness, no resonance */
    memcpy(before, trk[2].p, sizeof before); queued(0xB2, 74, 3, 1); queued(0xB2, 71, 3, 1);
    bad += check("CC74 / CC71 on WHEEL: ignored", !memcmp(before, trk[2].p, sizeof before));
    memcpy(before, trk[0].p, sizeof before);
    queued(0xB0, 121, 0, 1);
    bad += check("CC121 resets no mapped parameter (RP-015)", !memcmp(before, trk[0].p, sizeof before));
    queued(0xB0, 20, 99, 1); queued(0xB0, 76, 99, 1); queued(0xB0, 95, 99, 1);
    bad += check("CCs outside the map change nothing", !memcmp(before, trk[0].p, sizeof before));
    memcpy(before, trk[2].p, sizeof before);
    queued(0xB4, 7, 5, 1); queued(0xB9, 74, 5, 2); queued(0xBF, 91, 5, 1);
    ok = !memcmp(before, trk[2].p, sizeof before) && trk[0].p[P_LEVEL] != 5 && trk[3].p[P_LEVEL] != 5;
    bad += check("ROUT CH1-4: mapped CCs on channels 5..16 reach no part", ok);
    song.g[G_ROUTE] = 1; sel_set(2); events_block(CTL);
    queued(0xB9, 7, 5, 2);
    bad += check("ROUT SEL: channel 10's CC7 sets the selected track's LEVEL", trk[2].p[P_LEVEL] == 5 && trk[0].p[P_LEVEL] != 5);
    song.g[G_ROUTE] = 0; sel_set(0); events_block(CTL);

    /* AUTOMATION: the selected track armed and playing records the CC as a knob move; else it is the new base */
    midi_test_reset();
    song.rec = 1; seq_start(); events_block(CTL);
    queued(0xB0, 74, 20, 1);
    bad += check("armed and playing: CC74 records a motion event of CUT on the selected track", motion.count == 1u &&
                 (motion.event[0].id == P_E4 && !motion.event[0].lock) && motion.event[0].value == 20 && (motion.event[0].place >> 6) == 0u);
    queued(0xB1, 74, 20, 1);
    bad += check("  another track (channel 2, not selected): not recorded", motion.count == 1u && trk[1].p[P_E2] != 0);
    seq_stop(); events_block(CTL);
    bad += check("  stopped: the patch's own CUT comes back", trk[0].p[P_E4] == ANALOG_PRESETS[trk[0].preset].e[4]);
    song.rec = 0;
    queued(0xB0, 74, 77, 1);
    bad += check("not armed: the CC is the new value, no event", trk[0].p[P_E4] == 77 && motion.count == 1u);
    return bad;
}
/* (2.5, #111) the tempo a clock shows: steady but jittery (each pulse +-3 ms: the master, USB, a render it waits for),
 * a pulse lost, a new tempo, then 16ths swung 60:40 (as some masters send their clock). BPM settles and stays (2.2
 * read a 16th at a time: 125..131 with the jitter, 110 at the lost pulse, 100 and 150 in turn with the swing), a real
 * change shows within three beats, and the beat the tempo's followers use stays within 0.5 % of the master's */
static uint32_t tj_seed;
static int32_t tj(int32_t a)                        /* -a..a, a fixed sequence */
{
    tj_seed = tj_seed * 1103515245u + 12345u;
    return (int32_t)((tj_seed >> 16) % (uint32_t)(2 * a + 1)) - a;
}
/* beats of clock at bpm from us0 (us): each pulse at its ms +-jit; swing: the first 16th's share of each 8th in % (50
 * straight); lose: the pulse (1 = the first) left out, 0 none. BPM's lowest and highest at every pulse from beat
 * `from` on; returns the time after the last pulse */
static uint64_t tempo_run(uint64_t us0, uint32_t bpm, uint32_t beats, int32_t jit, uint32_t swing, uint32_t lose,
                          uint32_t from, int32_t *lo, int32_t *hi)
{
    uint64_t eighth = 30000000ull / bpm, t = us0;
    uint32_t p;
    *lo = 999; *hi = 0;
    for (p = 0; p < beats * 24u; p++) {
        if (p + 1u != lose)
            clock_packet(2, 0xF8, (uint32_t)((int64_t)(t / 1000u) + tj(jit)));
        t += eighth * (p % 12u < 6u ? swing : 100u - swing) / 600u;
        if (p >= from * 24u) {
            if (song.g[G_BPM] < *lo) *lo = song.g[G_BPM];
            if (song.g[G_BPM] > *hi) *hi = song.g[G_BPM];
        }
    }
    return t;
}
static int clock_tempo_test(void)
{
    int bad = 0; int32_t lo, hi; uint64_t t; uint32_t beat = (uint32_t)FS * 60u / 128u;
    tj_seed = 1u;
    clock_setup(2); clock_packet(2, 0xFA, 1000);
    t = tempo_run(1000000ull, 128, 16, 3, 50, 0, 8, &lo, &hi);
    bad += check("(2.5, #111) TRS clock at 128 BPM, each pulse +-3 ms: 128 once settled, and it stays (2.2: 125..131)",
                 lo == 128 && hi == 128 && (midi_beat_samples > beat ? midi_beat_samples - beat : beat - midi_beat_samples) <= beat / 200u);
    t = tempo_run(t, 128, 8, 3, 50, 4u * 24u + 7u, 0, &lo, &hi);
    bad += check("  a pulse lost on the way: still 128 (2.2: 110 for a 16th)", lo == 128 && hi == 128);
    t = tempo_run(t, 100, 8, 0, 50, 0, 3, &lo, &hi);
    bad += check("  the master to 100: shown within three beats, then steady", lo == 100 && hi == 100);
    for (uint32_t b = 0; b < 24u; b++)               /* a ramp: a BPM up every 4 beats (each beat < half a pulse off) */
        t = tempo_run(t, 100u + b / 4u, 1, 2, 50, 0, 0, &lo, &hi);
    t = tempo_run(t, 106, 8, 2, 50, 0, 0, &lo, &hi);
    bad += check("  a ramp from 100 to 106, +-2 ms: followed, 106 at its end", song.g[G_BPM] == 106 && lo >= 104);
    clock_setup(2); clock_packet(2, 0xFA, 1000);
    tempo_run(1000000ull, 120, 12, 0, 60, 0, 1, &lo, &hi);
    bad += check("  16ths swung 60:40 at 120: 120 from the first beat on (2.2: 100 and 150 in turn)", lo == 120 && hi == 120);
    return bad;
}
/* (Skiff) the ARP on the tempo's grid: each step leaves what the block ran past it to the next, so 256 steps at a tempo
 * whose 1/16 is no whole number of blocks each fire in the block that holds their line (before: up to a block late a
 * step, adding up); the first key starts it on the grid's nearest line (from PLAY), SWING's lines too */
static uint32_t ag_at[300], ag_n;                  /* the block start (samples from PLAY) each arp step fired in */
static void ag_blocks(uint32_t blocks, uint32_t *s)
{
    for (uint32_t b = 0; b < blocks; b++, *s += CTL) {
        uint32_t idx = trk[0].arp_idx;
        events_block(CTL);
        if (trk[0].arp_idx != idx && trk[0].arp_idx != 0xFFFFFFFFu && ag_n < 300u)   /* (arp_add: 0xFFFFFFFF) */
            ag_at[ag_n++] = *s;
    }
}
static void ag_setup(uint32_t swing)
{
    midi_test_reset();
    song.g[G_BPM] = 133;
    trk[0].p[P_AMODE] = 1; trk[0].p[P_AHOLD] = 0; trk[0].p[P_ARATE] = 2; trk[0].p[P_AGATE] = 60;
    trk[0].p[P_AOCT] = 1; trk[0].p[P_APROB] = 127; trk[0].p[P_ASWING] = (int16_t)swing;
    trk[0].arp_idx = 777;                          /* (not what the first step leaves: 0) */
    ag_n = 0;
}
static uint32_t ag_line(uint32_t k, uint32_t period, uint32_t sw)   /* grid line k from PLAY */
{
    return (k / 2u) * 2u * period + (k & 1u ? period - sw : 0u);
}
static int ag_on_lines(uint32_t first, uint32_t from, uint32_t period, uint32_t sw)   /* fires from..: lines first.. */
{
    for (uint32_t i = from; i < ag_n; i++) {
        uint32_t l = ag_line(first + i - from, period, sw);
        if (l < ag_at[i] || l > ag_at[i] + CTL)
            return 0;
    }
    return ag_n > from;
}
static int arp_grid_test(void)
{
    int bad = 0;
    uint32_t s = 0, period, sw, press, ph;
    ag_setup(0);
    period = div_samples(2);
    transport_req = 1;
    midi_enqueue(0x9u | 0x90u << 8 | 60u << 16 | 100u << 24, 1);
    ag_blocks(256u * period / CTL + 4u, &s);
    bad += check("ARP: 256 steps of 1/16 at 133 BPM, each in the block of its line (no drift)",
                 period % CTL && ag_n >= 256u && ag_on_lines(0, 0, period, 0));

    ag_setup(0);                                   /* a key just after a line: played now, then on the lines */
    s = 0; transport_req = 1; events_block(CTL); s += CTL;
    while ((s % period) < period / 5u || (s % period) > period / 3u) { events_block(CTL); s += CTL; }
    press = s; ph = s % period;
    midi_enqueue(0x9u | 0x90u << 8 | 60u << 16 | 100u << 24, 1);
    ag_blocks(20u * period / CTL, &s);
    bad += check("ARP: a key just after a grid line plays at once, then on the lines",
                 ag_n > 4u && ag_at[0] == press && ag_on_lines(press / period + 1u, 1, period, 0) && ph < period / 2u);

    ag_setup(0);                                   /* just before one: from that line */
    s = 0; transport_req = 1; events_block(CTL); s += CTL;
    while ((s % period) < period * 2u / 3u || (s % period) > period * 4u / 5u) { events_block(CTL); s += CTL; }
    press = s;
    midi_enqueue(0x9u | 0x90u << 8 | 60u << 16 | 100u << 24, 1);
    ag_blocks(20u * period / CTL, &s);
    bad += check("ARP: a key just before a grid line waits for it, then on the lines",
                 ag_n > 4u && ag_at[0] > press && ag_on_lines(press / period + 1u, 0, period, 0));

    ag_setup(50);                                  /* SWING 50: the even steps a fifth shorter, the odd ones longer */
    sw = 50 * period / 250u;
    s = 0; transport_req = 1; events_block(CTL); s += CTL;
    while ((s % (2u * period)) < period + period / 2u || (s % (2u * period)) > period + period * 3u / 4u) {
        events_block(CTL); s += CTL;                /* (in an odd step, past its middle) */
    }
    press = s;
    midi_enqueue(0x9u | 0x90u << 8 | 60u << 16 | 100u << 24, 1);
    ag_blocks(40u * period / CTL, &s);
    bad += check("ARP: SWING's lines kept, the start waiting for the next even one",
                 ag_n > 8u && ag_on_lines((press / (2u * period) + 1u) * 2u, 0, period, sw));
    return bad;
}
/* (Skiff) MIDI Bank Select: the bank picks the engine (ENGINE_ORDER), Program its n-th factory preset (PRESETS order,
 * aliases skipped); Bank P is the user presets. A Bank alone takes the engine's first sound once the Program Change
 * that may follow has had MIDI_BANK_SETTLE_MS; a Program Change without a Bank keeps the 1.3 rule; a bank a light
 * track may not play changes nothing. MIDI IN SEL: the selected track, as Program Change alone */
static uint32_t engine_named(const char *name)
{
    uint32_t e;
    for (e = 0; e < NENGINES && !str_eq(ENGINES[e]->name, name); e++)
        ;
    return e < NENGINES ? e : 0u;
}
static uint32_t bank_of(uint32_t e)
{
    uint32_t b;
    for (b = 0; b < NENG_SHOWN && ENGINE_ORDER[b] != e; b++)
        ;
    return b;
}
static uint32_t shown_preset(uint32_t e, uint32_t n)
{
    uint32_t k = 0;
    for (; k < ENGINES[e]->npresets; k++)
        if (preset_orig(ENGINES[e], k) == k && n-- == 0u)
            break;
    return k;
}
static int bank_select_test(void)
{
    int bad = 0, ok;
    uint32_t e, b, e_phase = engine_named("PHASE"), e_analog = engine_named("ANALOG");
    uint32_t e_lofi = engine_named("LOFI"), e_trio = engine_named("TRIO"), e_phys = engine_named("PHYS");
    midi_test_reset();
    song.g[G_ROUTE] = 0;
    sel_set(0);

    /* Bank C + Program 5 on channel 2: engine and preset together */
    b = bank_of(e_phase);
    midi_event(0xB0u, 1, 0, b);                       /* CC0: Bank Select MSB */
    midi_event(0xB0u, 1, 32, 0);                      /* CC32: LSB 0, as Wysiwyl sends it */
    midi_event(0xC0u, 1, 4, 0);                       /* Program 5 (0-based 4) */
    frame();
    ok = b < NENG_SHOWN && trk[1].eng_req % NENGINES == e_phase &&
         trk[1].preset == shown_preset(e_phase, 4);
    bad += check("BANK SELECT: Bank + Program picks the engine and its n-th preset", ok);

    /* the same through the real USB/TRS queue, whole messages */
    midi_test_reset();
    song.g[G_ROUTE] = 0;
    queued(0xB1, 0, b, 1);
    queued(0xB1, 32, 0, 1);
    queued(0xC1, 4, 0, 1);
    frame();
    ok = trk[1].eng_req % NENGINES == e_phase && trk[1].preset == shown_preset(e_phase, 4);
    bad += check("BANK SELECT: the USB/TRS queue carries Bank Select and Program Change", ok);

    /* Bank alone: the engine's first sound once the settle window has passed, not before */
    b = bank_of(e_analog);
    midi_event(0xB0u, 2, 0, b);                       /* channel 3: track 3, LOFI at power-on */
    frame();
    ok = trk[2].eng_req % NENGINES != e_analog;       /* 16 ms: the Program Change may still come */
    frame();
    ok &= b < NENG_SHOWN && trk[2].eng_req % NENGINES == e_analog &&
          trk[2].preset == shown_preset(e_analog, 0);
    bad += check("BANK SELECT: a Bank alone loads the engine's first sound after the settle window", ok);

    /* Program alone: the 1.3 rule, the current engine's n-th preset */
    midi_test_reset();
    song.g[G_ROUTE] = 0;
    e = trk[0].eng_req;
    midi_event(0xC0u, 0, 2, 0);
    frame();
    ok = e < NENGINES && trk[0].eng_req == e && trk[0].preset == shown_preset(e, 2);
    bad += check("BANK SELECT: Program Change without a Bank keeps the 1.3 rule", ok);

    /* a light track may not play PHYS: the bank and its program change nothing */
    midi_test_reset();
    song.g[G_ROUTE] = 0;
    e = trk[4].eng_req;
    midi_event(0xB0u, 4, 0, bank_of(e_phys));
    midi_event(0xC0u, 4, 0, 0);
    frame();
    ok = trk[4].eng_req == e;
    bad += check("BANK SELECT: T5 refuses PHYS, as the UI does", ok);

    /* Bank P: a user preset on any track (not only the selected one) */
    midi_test_reset();
    song.g[G_ROUTE] = 0;
    sel_set(0);
    set_engine_of(&trk[0], e_lofi);
    {
        int rc = up_store(0, "BANK TEST");
        ok = rc == 0 || rc == 3;                      /* (3: no flash in the host build, kept in RAM) */
    }
    sel_set(2);
    midi_event(0xB0u, 2, 0, MIDI_BANK_USER);          /* channel 3: track 3 */
    midi_event(0xC0u, 2, 0, 0);                       /* user slot 1 */
    frame();
    ok &= trk[2].eng_req % NENGINES == e_lofi && trk[2].user == 1u;
    bad += check("BANK SELECT: Bank P loads a user preset on the channel's track", ok);

    /* MIDI IN SEL: any channel plays the selected track */
    midi_test_reset();
    song.g[G_ROUTE] = 1;
    sel_set(4);
    midi_event(0xB0u, 9, 0, bank_of(e_trio));         /* channel 10 */
    midi_event(0xC0u, 9, 1, 0);
    frame();
    ok = trk[4].eng_req % NENGINES == e_trio && trk[4].preset == shown_preset(e_trio, 1);
    song.g[G_ROUTE] = 0;
    bad += check("BANK SELECT: MIDI IN SEL, any channel's Bank + Program plays the selected track", ok);

    /* (2.8) one undo: SAVE held puts back the engine and the sound a Bank + Program loaded (TEST-2.8 test 7) */
    midi_test_reset();
    song.g[G_ROUTE] = 0;
    undo_clear();
    {
        uint32_t e_fm6 = engine_named("FM6");
        track_t before = trk[0];
        ok = before.eng_req % NENGINES != e_fm6;
        midi_event(0xB0u, 0, 0, bank_of(e_fm6));
        midi_event(0xB0u, 0, 32, 0);
        midi_event(0xC0u, 0, 2, 0);
        frame();
        ok &= trk[0].eng_req % NENGINES == e_fm6 && trk[0].preset == shown_preset(e_fm6, 2) &&
              str_eq(ENGINES[e_fm6]->presets[trk[0].preset].name, "FM BASS");
        undo_step(0);
        ok &= trk[0].eng_req == before.eng_req && trk[0].preset == before.preset &&
              !memcmp(trk[0].p, before.p, sizeof before.p);
        bad += check("BANK SELECT: FM6 FM BASS from Bank B + Program 3; one undo puts the old engine and sound back", ok);

        /* a CC32 other than 0: no bank, so the Program Change keeps the 1.3 rule (README: CC32 must be 0) */
        midi_test_reset();
        song.g[G_ROUTE] = 0;
        e = trk[0].eng_req;
        midi_event(0xB0u, 0, 0, bank_of(e_fm6));
        midi_event(0xB0u, 0, 32, 1);
        midi_event(0xC0u, 0, 2, 0);
        frame();
        frame();
        ok = e % NENGINES != e_fm6 && trk[0].eng_req == e && trk[0].preset == shown_preset(e % NENGINES, 2);
        bad += check("BANK SELECT: CC32 not 0 drops the bank; the Program Change picks from the track's own engine", ok);
    }
    return bad;
}
int main(void)
{
    int bad = controls_test() + sustain_test() + ownership_test() + clock_test(1) + clock_test(2) + clock_arp_and_boundaries() +
              arp_ext_stop_test() + arp_grid_test() + usb_burst_test() + route_test() + cc_map_test() + clock_tempo_test() +
              bank_select_test();
    printf("%s\n", bad ? "MIDI CONTROL/CLOCK TEST FAILED" : "MIDI control/clock integration tests passed"); return bad != 0;
}
