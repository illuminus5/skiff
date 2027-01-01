/* SPDX-License-Identifier: GPL-3.0-only */
/* Skiff: ducking (DESIGN.md, FX > DUCK). A track ducks under another track's hits: each note its source (BY,
 * P_DKSRC: T1..T6, OFF; itself counts as OFF) starts pulls the track's level down by DEPTH (P_DKAMT, 100 %: silent)
 * within DUCK_ATK, and it comes back in a straight line over RELEASE (P_DKREL, as the envelopes' times). A DRUM
 * track's KICK lane is its only hit (its hats never duck anything). A muted source strikes nothing (voice.c).
 * The gain is on the track's own signal, after its DIST and SLICER and before its LEVEL, PAN and sends (fx.c
 * mix_part): its sends dip with it, the delay and reverb tails already there ring on. Ramped through each block:
 * no click. Included by fx.c; voice.c trk_note_on marks the hits (duck_note), mix_block runs duck_block once a
 * block after the events, mix_part duck_apply for a track whose gain is not 1. Nothing ducked: the mix bit for
 * bit as without it. */
#define DUCK_ATK 132u                                   /* samples (3 ms) to its depth */
static volatile uint8_t duck_hits;                       /* bit k: track k struck since the last block */
static struct { int32_t env, r0, r1; uint8_t atk; } duck[NPART];   /* env Q15 (1: down); what the gain is below 1,
                                                                      * Q15 (0: not ducked) */
static uint8_t duck_on;                                  /* bit k: track k's gain this block is not 1 */

/* exact 32768 * CTL / max(1, TIME_MS_X10[i] * 441 / 100) for CTL == 32 (0 divides per block) */
_Static_assert(CTL == 32, "DUCK_REL_STEP: CTL == 32");
static const uint16_t DUCK_REL_STEP[128] = {
    23831, 21845, 20164, 20164, 18396, 17189, 15887, 14169, 13273, 12633, 11397, 10810, 9986, 9198, 8525, 7943,
    7436, 7037, 6432, 5957, 5548, 5190, 4854, 4500, 4177, 3898, 3603, 3350, 3130, 2904, 2702, 2508,
    2335, 2184, 2016, 1872, 1750, 1630, 1515, 1407, 1307, 1213, 1132, 1052, 979, 911, 846, 787,
    731, 681, 632, 588, 548, 509, 473, 440, 410, 381, 354, 329, 306, 285, 265, 246,
    229, 213, 198, 184, 171, 159, 148, 138, 128, 119, 111, 103, 96, 89, 83, 77,
    71, 66, 62, 57, 53, 50, 46, 43, 40, 37, 34, 32, 30, 27, 26, 24,
    22, 20, 19, 18, 16, 15, 14, 13, 12, 11, 10, 10, 9, 8, 8, 7,
    7, 6, 6, 5, 5, 4, 4, 4, 3, 3, 3, 3, 2, 2, 2, 2,
};

/* a note track t starts (voice.c trk_note_on) */
static void duck_note(const track_t *t, uint32_t note)
{
    uint32_t e = t->engine < NENGINES ? t->engine : 0u;
    if (!drum_engine(e) || !drum_lane(note))            /* (a kit, DRUM or DRUM-X: its KICK lane only) */
        duck_hits |= (uint8_t)(1u << trk_index(t));
}

static __attribute__((noinline)) int32_t duck_rel_step_n(int32_t rel, uint32_t n)
{
    uint32_t len = TIME_MS_X10[rel & 127] * 441u / 100u;
    return (int32_t)(32768u * n / (len ? len : 1u));
}

/* once a block, after its events: each track's envelope (a hit of its source: down, else back) and its gain, from
 * the last block's (r0 below 1) to this one's (r1) */
static __attribute__((noinline)) void duck_block(uint32_t n)
{
    uint32_t k, hits = duck_hits, on = 0;
    int32_t atk_step = (int32_t)(n == CTL ? 32768u * CTL / DUCK_ATK : 32768u * n / DUCK_ATK);
    duck_hits = 0;
    for (k = 0; k < NPART; k++) {
        const track_t *t = &trk[k];
        uint32_t src = (uint32_t)t->p[P_DKSRC];
        int32_t e = duck[k].env;
        duck[k].r0 = duck[k].r1;
        if (!src || src > NPART || src - 1u == k)
            e = duck[k].atk = 0;
        else if ((hits >> (src - 1u)) & 1u)
            duck[k].atk = 1;
        if (duck[k].atk) {
            e += atk_step;
            if (e >= 32768) {
                e = 32768;
                duck[k].atk = 0;
            }
        } else if (e) {
            e -= n == CTL ? (int32_t)DUCK_REL_STEP[t->p[P_DKREL] & 127] : duck_rel_step_n(t->p[P_DKREL], n);
            e = e > 0 ? e : 0;
        }
        duck[k].env = e;
        duck[k].r1 = (t->p[P_DKAMT] * 258 * e) >> 15;
        if (duck[k].r0 || duck[k].r1)
            on |= 1u << k;
    }
    duck_on = (uint8_t)on;
}

/* track k's signal this block, its gain ramped from 1 - r0 to 1 - r1 */
static __attribute__((noinline)) AUDIO_RAM void duck_apply(uint32_t k, int32_t *b, uint32_t n)
{
    uint32_t i;
    int32_t diff = duck[k].r0 - duck[k].r1;
    int32_t g = 32768 - duck[k].r0;
    int32_t d = n == CTL ? (diff + ((diff >> 31) & (CTL - 1))) >> 5 : diff / (int32_t)n;
    for (i = 0; i < n; i++, g += d)
        b[i] = mulq16(b[i], (uint32_t)g << 1);
}
