/* SPDX-License-Identifier: GPL-3.0-only */
/* One cache line per track, written by either render core and read after the join. */
_Static_assert(NPART == 6 && CTL * sizeof(int32_t) == 128, "USB stems use six isolated track blocks");
static uint8_t usb8_active;
static int32_t usb8_stems[8][CTL] __attribute__((section(".ramx"), aligned(128)));

static __attribute__((noinline)) void usb8_clear(void)
{
    for (uint32_t ch = 0; ch < 6; ++ch)
        for (uint32_t i = 0; i < CTL; ++i)
            usb8_stems[ch][i] = 0;
}

/* Store track stereo sums and double the mono buses into the same format. */
static inline void usb8_store(uint32_t ch, uint32_t i, int32_t sample)
{
    usb8_stems[ch][i] = sample * 2;
}

static inline uint32_t usb8_pair(uint32_t ch, uint32_t i)
{
    uint32_t l = (uint16_t)clamp(usb8_stems[ch][i] >> 1, -32768, 32767);
    uint32_t r = (uint16_t)clamp(usb8_stems[ch + 1][i] >> 1, -32768, 32767);
    return l | r << 16;
}
