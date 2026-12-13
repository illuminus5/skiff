/* SPDX-License-Identifier: GPL-3.0-only */
#define main hostsim_main
#include "hostsim.c"
#undef main
#include <assert.h>

int main(void)
{
    /* The fast PWM path must keep the legacy edge corrections bit-exact. */
    uint32_t rng = 128471u;
    for (unsigned i = 0; i < 100000; ++i) {
        rng = rng * 1664525u + 1013904223u;
        uint32_t phase = rng;
        rng = rng * 1664525u + 1013904223u;
        uint32_t step = rng;
        rng = rng * 1664525u + 1013904223u;
        assert(analog_pwm(phase, step, rng) == osc_pulse(phase, step, rng));
    }
    track_t *t = &trk[0];
    vmod_t mod = {.amp0 = 24000, .amp1 = 24000, .pitch16 = 69 * 16, .shape = 64 * 256};
    mod.inc = pitch_inc(mod.pitch16);
    for (int mode = AW_SUPERSAW; mode <= AW_ARC; ++mode) {
        voice_t voice = {.pitch16 = mod.pitch16, .age = 17};
        int32_t peak = 0;
        t->p[P_E0] = (int16_t)mode;
        t->p[P_E1] = 22;
        t->p[P_E2] = 64;
        t->p[P_E3] = 72;
        t->p[P_E4] = 100;
        analog_note_on(t, &voice);
        for (unsigned block = 0; block < 32; ++block) {
            int32_t out[CTL] = {0};
            analog_select(t, &voice, out, CTL, &mod);
            for (unsigned i = 0; i < CTL; ++i) {
                assert(out[i] >= -65536 && out[i] <= 65536);
                if (out[i] > peak)
                    peak = out[i];
            }
        }
        assert(peak > 100);
    }
    t->p[P_E0] = PM_MALLET;
    t->p[P_E2] = 80;
    t->p[P_E3] = 40;
    t->p[P_E4] = 80;
    t->p[P_E5] = 100;
    for (unsigned body = 0; body < 8; ++body) {
        voice_t *voice = &t->v[0];
        int32_t peak = 0;
        memset(voice, 0, sizeof *voice);
        voice->vel = 100;
        t->p[P_E1] = body * 16;
        phys_note_on(t, voice);
        for (unsigned block = 0; block < 64; ++block) {
            int32_t out[CTL] = {0};
            phys_render(t, voice, out, CTL, &mod);
            for (unsigned i = 0; i < CTL; ++i) {
                assert(out[i] >= -65536 && out[i] <= 65536);
                if (out[i] > peak)
                    peak = out[i];
            }
        }
        assert(peak > 0);
    }
    for (int mode = CM_ENSEMBLE; mode <= CM_PALME; ++mode) {
        if (mode == CM_TAPE_ECHO)
            continue;
        uint32_t energy = 0;
        memset(&fx, 0, sizeof fx);
        memset(cho_buf, 0, sizeof cho_buf);
        song.g[G_BPM] = 120;
        song.g[G_CMODE] = (int16_t)mode;
        song.g[G_CDEPTH] = 127;
        song.g[G_CFDBK] = 127;
        for (unsigned block = 0; block < 128; ++block) {
            int32_t input[CTL] = {0}, silence[CTL] = {0}, out[CTL];
            input[0] = block == 0 ? 24000 : 0;
            fx_buses(input, silence, silence, silence, out, CTL);
            for (unsigned i = 0; i < CTL; ++i) {
                assert(out[i] >= -65536 && out[i] <= 65536);
                energy |= (uint32_t)out[i];
            }
        }
        assert(energy);
    }
    memset(&fx, 0, sizeof fx);
    memset(dly_buf, 0, sizeof dly_buf);
    memset(cho_buf, 0, sizeof cho_buf);
    song.g[G_CMODE] = CM_TAPE_ECHO;
    song.g[G_DTIME] = 1;
    song.g[G_DCOLOR] = 64;
    song.g[G_DFDBK] = 70;
    song.g[G_DMIX] = 110;
    uint32_t tape_energy = 0;
    uint32_t blocks = delay_samples() * 3u / CTL;
    for (uint32_t block = 0; block < blocks; ++block) {
        int32_t in[CTL] = {0}, silence[CTL] = {0}, out[CTL];
        in[0] = block == 0 ? 30000 : 0;
        fx_buses(silence, in, silence, silence, out, CTL);
        for (unsigned i = 0; i < CTL; ++i) {
            tape_energy |= (uint32_t)out[i];
        }
    }
    assert(tape_energy);
    memset(&fx, 0, sizeof fx);
    memset(dly_buf, 0, sizeof dly_buf);
    song.g[G_CMODE] = CM_PING_PONG;
    uint32_t stereo_energy = 0;
    for (uint32_t block = 0; block < blocks; ++block) {
        int32_t in[CTL] = {0}, silence[CTL] = {0}, out[CTL];
        in[0] = block == 0 ? 30000 : 0;
        fx_buses(silence, in, silence, silence, out, CTL);
        for (unsigned i = 0; i < CTL; ++i)
            stereo_energy |= (uint32_t)rev_side[i];
    }
    assert(stereo_energy);
    memset(&fx, 0, sizeof fx);
    memset(cho_buf, 0, sizeof cho_buf);
    song.g[G_CMODE] = CM_CLOUDS;
    song.g[G_CRATE] = 127;
    song.g[G_CDEPTH] = 127;
    song.g[G_CFDBK] = 127;
    uint32_t cloud_energy = 0;
    for (unsigned block = 0; block < 256; ++block) {
        int32_t in[CTL], silence[CTL] = {0}, out[CTL];
        for (unsigned i = 0; i < CTL; ++i)
            in[i] = block < 40 ? osc_sine((block * CTL + i) * 42852281u) : 0;
        fx_buses(in, silence, silence, silence, out, CTL);
        for (unsigned i = 0; i < CTL; ++i) {
            assert(out[i] >= -65536 && out[i] <= 65536);
            if (block >= 40)
                cloud_energy |= (uint32_t)out[i];
        }
    }
    assert(cloud_energy && fx.grains_active);
    memset(&fx, 0, sizeof fx);
    memset(&hl, 0, sizeof hl);
    rev_clear();
    song.g[G_RSIZE] = 60;
    song.g[G_RDAMP] = 50;
    uint32_t shimmer_energy = 0;
    for (unsigned block = 0; block < 128; ++block) {
        int32_t in[CTL] = {0}, out[CTL] = {0};
        in[0] = block == 0 ? 30000 : 0;
        rev_model(3u, in, out, CTL);
        for (unsigned i = 0; i < CTL; ++i)
            shimmer_energy |= (uint32_t)out[i];
    }
    assert(shimmer_energy && hl.side);
    puts("Sound+ oscillator, mallet, and wet return checks passed");
}
