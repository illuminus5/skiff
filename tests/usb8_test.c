/* SPDX-License-Identifier: GPL-3.0-only */
#define FELUCCA_USB8 1
#define FELUCCA_UAC 1
#define main hostsim_main
#include "hostsim.c"
#undef main
#include <assert.h>

static int16_t slot(const uint32_t *frame, uint32_t channel)
{
    return (int16_t)(frame[channel / 2u] >> (16u * (channel & 1u)));
}

static void descriptors(void)
{
    const uint8_t *desc = CFG_DESC;
    uint32_t channels = 0, format = 0, packet = 0;
    for (size_t i = 0; i < sizeof CFG_DESC; i += desc[i]) {
        const uint8_t *d = desc + i;
        assert(d[0] >= 2 && i + d[0] <= sizeof CFG_DESC);
        if (d[0] == 12 && d[1] == 0x24 && d[2] == 2 && d[4] == 3 && d[5] == 6)
            channels = d[7];
        if (d[0] == 11 && d[1] == 0x24 && d[2] == 2 && d[3] == 1 &&
            d[5] == 2 && d[6] == 16 && d[7] == 1 &&
            (d[8] | d[9] << 8 | d[10] << 16) == 44100)
            format = d[4];
        if (d[0] == 9 && d[1] == 5 && d[2] == 0x84 && d[3] == 5 && d[6] == 1)
            packet = d[4] | d[5] << 8;
    }
    assert(channels == 8 && format == 8 && packet == 736);
}

static void ring(void)
{
    uint32_t packet[UA_MAXF * UAC_WORDS];
    usb.config = uac.alt = uac.flowing = 1;
    ua_r = UA_N - 3;
    uac_render_start();
    assert(uac.go && uac.feed && ua_w - ua_r == UA_PRIME);
    for (uint32_t f = 0; f < UA_PRIME; ++f)
        for (uint32_t p = 0; p < UAC_WORDS; ++p)
            assert(ua_ring[((ua_r + f) & (UA_N - 1)) * UAC_WORDS + p] == 0);

    ua_w = ua_r; /* Start with tagged signal at the wrap point. */
    for (uint32_t i = 0; i < CTL; ++i)
        for (uint32_t ch = 0; ch < UAC_CHANNELS; ++ch)
            usb8_store(ch, i, (int32_t)(1000 * (ch + 1) + i) * (ch & 1 ? -1 : 1));
    uac_tap(NULL, NULL, CTL);
    uint32_t frames = uac_packet(packet);
    assert(frames > CTL && ua_r == ua_w && uac.underruns == 1);
    for (uint32_t i = 0; i < frames; ++i)
        for (uint32_t ch = 0; ch < UAC_CHANNELS; ++ch) {
            uint32_t sample = i < CTL ? i : CTL - 1;
            int32_t expected = (int32_t)(1000 * (ch + 1) + sample) * (ch & 1 ? -1 : 1);
            assert(slot(&packet[i * UAC_WORDS], ch) == expected);
        }

    frames = uac_packet(packet);
    for (uint32_t i = 0; i < frames; ++i)
        for (uint32_t ch = 0; ch < UAC_CHANNELS; ++ch)
            assert(slot(&packet[i * UAC_WORDS], ch) == (int32_t)(1000 * (ch + 1) + CTL - 1) * (ch & 1 ? -1 : 1));
    ua_w = ua_r + UA_N;
    uac_tap(NULL, NULL, CTL);
    assert(uac.overruns == 1 && ua_w - ua_r == UA_N);
    uac.flowing = 0;
    uac_render_start();
    assert(!uac.go && !uac.feed);
}

static void track_isolation(void)
{
    int32_t master[2 * CTL];
    usb8_active = 1;
    for (uint32_t active = 0; active < NPART; ++active) {
        uint32_t energy = 0;
        memset(trk, 0, sizeof trk);
        host_tracks_init();
        for (uint32_t ch = 0; ch < NPART; ++ch) {
            host_preset(&trk[ch], 0, 0);
            trk[ch].p[P_E0] = AW_SUPERSAW;
            trk[ch].p[P_CHOR] = trk[ch].p[P_DLY] = trk[ch].p[P_REV] = 0;
        }
        trk_note_on(&trk[active], 60, 96);
        for (uint32_t block = 0; block < 16; ++block) {
            mix_block(master, CTL);
            for (uint32_t ch = 0; ch < UAC_CHANNELS; ++ch)
                for (uint32_t i = 0; i < CTL; ++i)
                    if (ch == active)
                        energy |= (uint32_t)usb8_stems[ch][i];
                    else
                        assert(usb8_stems[ch][i] == 0);
        }
        assert(energy);
    }
}

static void synth_and_effects(void)
{
    static const int16_t waves[NPART] = {AW_SUPERSAW, AW_WAVETABLE, AW_PALETTE, AW_MIXTUR, AW_BRASS, AW_ARC};
    uint32_t energy[UAC_CHANNELS] = {0};
    int32_t master[2 * CTL];

    memset(trk, 0, sizeof trk);
    host_tracks_init();
    usb8_active = 1;
    uac.feed = 1;
    song.g[G_CMODE] = CM_CLOUDS;
    song.g[G_RTYPE] = 3;
    song.g[G_CDEPTH] = 70;
    song.g[G_CRATE] = 64;
    song.g[G_CFDBK] = 45;
    song.g[G_RSIZE] = 60;
    song.g[G_RDAMP] = 50;
    for (uint32_t ch = 0; ch < NPART; ++ch) {
        host_preset(&trk[ch], 0, 0);
        trk[ch].p[P_E0] = waves[ch];
        trk[ch].p[P_CHOR] = 70;
        trk[ch].p[P_REV] = 70;
        trk_note_on(&trk[ch], 44 + ch * 5, 96);
    }
    for (uint32_t block = 0; block < 192; ++block) {
        mix_block(master, CTL);
        ua_r = ua_w = 0;
        uac_tap(master, dac_lo, CTL);
        assert(ua_w == CTL);
        for (uint32_t f = 0; f < CTL; ++f)
            for (uint32_t ch = 0; ch < UAC_CHANNELS; ++ch) {
                int32_t sample = slot(&ua_ring[f * UAC_WORDS], ch);
                assert(sample == clamp(usb8_stems[ch][f] >> 1, -32768, 32767));
                energy[ch] |= (uint32_t)sample;
            }
    }
    for (uint32_t ch = 0; ch < UAC_CHANNELS; ++ch)
        assert(energy[ch]);
}

static void effect_slots(void)
{
    int32_t silence[CTL] = {0};
    song.g[G_DMODE] = DM_MONO;
    song.g[G_RTYPE] = 0;
    song.g[G_CDEPTH] = 100;
    song.g[G_CFDBK] = 100;
    song.g[G_CRATE] = 100;
    song.g[G_DTIME] = 1;
    song.g[G_DMIX] = 100;
    for (int16_t mode = CM_ENSEMBLE; mode <= CM_CLOUDS; ++mode) {
        uint32_t energy = 0;
        memset(&fx, 0, sizeof fx);
        memset(cho_buf, 0, sizeof cho_buf);
        memset(dly_buf, 0, sizeof dly_buf);
        rev_clear();
        song.g[G_CMODE] = mode;
        int delay = mode == CM_TAPE_ECHO || mode == CM_PING_PONG;
        uint32_t blocks = delay ? (2 * delay_samples() + CTL - 1) / CTL : 320;
        for (uint32_t block = 0; block < blocks; ++block) {
            int32_t input[CTL] = {0};
            int32_t wet[CTL] = {0};
            if (block < 40) {
                for (uint32_t i = 0; i < CTL; ++i)
                    input[i] = osc_sine((block * CTL + i) * 42852281u);
            }
            fx_buses(delay ? silence : input, delay ? input : silence, silence, silence, wet, CTL);
            ua_r = ua_w = 0;
            uac_tap(NULL, NULL, CTL);
            for (uint32_t i = 0; i < CTL; ++i) {
                const uint32_t *frame = &ua_ring[i * UAC_WORDS];
                assert(slot(frame, 6) == 0);
                energy |= (uint16_t)slot(frame, 7);
            }
        }
        if (!energy)
            fprintf(stderr, "USB channel 8 silent for %s\n", N_CMODE[mode]);
        assert(energy);
    }
}

int main(void)
{
    descriptors();
    ring();
    track_isolation();
    synth_and_effects();
    effect_slots();
    puts("USB8: eight distinct slots, wrap, underrun, overrun, six Sound+ track stems and two FX returns passed");
    return 0;
}
