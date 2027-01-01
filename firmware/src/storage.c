/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments */
/* Persistent storage on the SPI NOR.
 *
 * Every object has an A/B sector pair. A save goes to the copy that is not
 * the current one: erase the sector, program the payload pages (from offset
 * 256), then the 32-byte header at offset 0 LAST. The header is the commit
 * record (magic, seq, length, payload CRC, header CRC); on load the valid
 * copy with the newest seq wins (including wrap), so a write torn at any point leaves the
 * previous copy in charge.
 *
 * Flash access goes through three hooks (also used by the host test):
 *   st_read(off, dst, n)   st_erase(off)   st_prog(off, src, n)
 */
#define ST_MAGIC 0x554C4546u                   /* "FELU" */
#define ST_SECTOR 4096u
#define ST_PAYLOAD_OFF 256u
#define ST_PAYLOAD_MAX (ST_SECTOR - ST_PAYLOAD_OFF)

/* flash map (FL_DATA 0x97000..0xDFFFF, FL_GLOB 0xFC000.., FL_AUTO 0xE5000..0xE6FFF): settings 0xFC000, projects
 * 0x97000..0x9EFFF, user sample slots 0xA0000..0xDBFFF (eng_sample.c), user preset banks 0xDC000..0xDFFFF (upreset.c),
 * the user presets' FM6 patches (up_fm6.c, since 1.0.3): copy A 0x9F000, copy B 0xFE000; the autosave (project.c,
 * 1.2): A 0xE5000, B 0xE6000, above the OTA staging (0xE0000..0xE4FFF), in the margin the stock firmware's own update
 * stages into (only ever while the stock firmware runs: a later Felucca finds no valid copy and starts as without one).
 * Those two sectors held the FM6 patch bank of 1.0..1.0.2 (OBJ_FM6BANK, retired): both objects use the same pair,
 * told apart by the commit record's type. The bank is only read, once, to move its patches into the user presets
 * (up_fm6.c upf_boot); the first write of the new object goes to the sector that does not hold the bank's newest
 * copy (st_save_to), so a power cut never loses both. */
enum { OBJ_SETTINGS, OBJ_PROJECT0, OBJ_UPRESET0 = OBJ_PROJECT0 + 4, OBJ_FM6BANK = OBJ_UPRESET0 + 2, OBJ_UPFM6,
       OBJ_AUTOSAVE, OBJ_COUNT };

typedef struct {
    uint32_t magic;
    uint16_t type, slot;
    uint32_t seq, len, crc, rsv[2];
    uint32_t hcrc;
} st_hdr_t;
_Static_assert(sizeof(st_hdr_t) == 32u, "storage commit record layout");

static int st_read(uint32_t off, void *dst, uint32_t n);
static int st_erase(uint32_t off);
static int st_prog(uint32_t off, const void *src, uint32_t n);

static uint32_t st_crc32(const void *p, uint32_t n)   /* zlib CRC-32, 4 bits per step */
{
    static const uint32_t T[16] = {
        0x00000000u, 0x1DB71064u, 0x3B6E20C8u, 0x26D930ACu, 0x76DC4190u, 0x6B6B51F4u, 0x4DB26158u, 0x5005713Cu,
        0xEDB88320u, 0xF00F9344u, 0xD6D6A3E8u, 0xCB61B38Cu, 0x9B64C2B0u, 0x86D3D2D4u, 0xA00AE278u, 0xBDBDF21Cu};
    const uint8_t *b = p;
    uint32_t c = 0xFFFFFFFFu;
    while (n--) {
        c ^= *b++;
        c = (c >> 4) ^ T[c & 15u];
        c = (c >> 4) ^ T[c & 15u];
    }
    return ~c;
}

#if BOARD_SMK37
/* SMK-37 Pro (fm1_flash_map.h; after genkigenki's SMK-37 layer): every object an A/B pair in FL_DATA 0x9D000..0xBAFFF
 * (the stock VM), in this order: projects 0x9D000..0xA4FFF, user preset banks 0xA5000..0xA8FFF, the autosave 0xA9000 /
 * 0xAA000, the user presets' FM6 patches (OBJ_UPFM6, the pair of the retired OBJ_FM6BANK) 0xAB000 / 0xAC000, settings
 * 0xAD000 / 0xAE000; the owner tag 0xAF000 (st_owner_check); 0xB0000..0xBAFFF spare (eleven sectors). The pattern
 * pool (bank.c) and the user sample slot (eng_sample.c) are in USRFLASH (FL_SMP): twenty sectors each. */
#define ST_SMK_BASE FL_DATA_LO
#define ST_SMK_PAIRS 9u
#define ST_SMK_SECTORS (2u * ST_SMK_PAIRS)
#define ST_OWNER_OFF (ST_SMK_BASE + ST_SMK_SECTORS * ST_SECTOR)
_Static_assert(OBJ_COUNT == 10u && OBJ_UPFM6 == OBJ_FM6BANK + 1u, "SMK store: a new object needs a place");
_Static_assert(ST_OWNER_OFF == 0xAF000u && ST_OWNER_OFF + ST_SECTOR <= FL_DATA_HI, "SMK store: past FL_DATA");
static const uint8_t ST_SMK_ORDER[OBJ_COUNT] = {
    [OBJ_PROJECT0] = 0, [OBJ_PROJECT0 + 1] = 1, [OBJ_PROJECT0 + 2] = 2, [OBJ_PROJECT0 + 3] = 3,
    [OBJ_UPRESET0] = 4, [OBJ_UPRESET0 + 1] = 5, [OBJ_AUTOSAVE] = 6, [OBJ_FM6BANK] = 7, [OBJ_UPFM6] = 7,
    [OBJ_SETTINGS] = 8};
static uint32_t st_sector(uint32_t obj, uint32_t copy)  /* flash offset of copy A (0) / B (1) */
{
    return ST_SMK_BASE + (ST_SMK_ORDER[obj % OBJ_COUNT] * 2u + (copy & 1u)) * ST_SECTOR;
}
#else
static uint32_t st_sector(uint32_t obj, uint32_t copy)  /* flash offset of copy A (0) / B (1) */
{
    if (obj == OBJ_SETTINGS)
        return 0xFC000u + copy * ST_SECTOR;
    if (obj == OBJ_FM6BANK || obj == OBJ_UPFM6)          /* (the same pair: see the flash map) */
        return copy ? 0xFE000u : 0x9F000u;
    if (obj == OBJ_AUTOSAVE)
        return 0xE5000u + copy * ST_SECTOR;
    if (obj >= OBJ_UPRESET0)
        return 0xDC000u + (obj - OBJ_UPRESET0) * 2u * ST_SECTOR + copy * ST_SECTOR;
    return 0x97000u + (obj - OBJ_PROJECT0) * 2u * ST_SECTOR + copy * ST_SECTOR;
}
#endif

#define ST_BUF_SHARED 1
static union {
    uint8_t raw[ST_PAYLOAD_MAX];
#ifdef MOTION_MAX   /* bank.c decodes one record in place. Standalone storage tests have no sequencer. */
    struct { uint8_t record[1024]; step_t steps[NSTEP]; motion_store_t motion; } pattern;
#endif
} st_scratch __attribute__((aligned(4)));
_Static_assert(sizeof st_scratch == ST_PAYLOAD_MAX, "storage scratch fits one payload");
#define st_buf (st_scratch.raw)
static uint8_t st_bk_bufc;
static void st_buf_inval(void) { st_bk_bufc = 0; }

static int st_head(uint32_t obj, uint32_t copy, st_hdr_t *h)   /* commit record valid: 0 */
{
    if (obj >= OBJ_COUNT || copy > 1u)
        return -1;
    if (st_read(st_sector(obj, copy), h, sizeof *h))
        return -1;
    if (h->magic != ST_MAGIC || h->type != obj || h->slot != copy || h->len > ST_PAYLOAD_MAX ||
        h->hcrc != st_crc32(h, sizeof *h - 4u))
        return -1;
    return 0;
}

static int st_body(uint32_t obj, uint32_t copy, const st_hdr_t *h)   /* payload -> st_buf, CRC ok: 0 */
{
    st_buf_inval();
    if (st_read(st_sector(obj, copy) + ST_PAYLOAD_OFF, st_buf, h->len) || st_crc32(st_buf, h->len) != h->crc)
        return -1;
    return 0;
}

/* the current copy: the newest valid sequence (A on a tie), -1 when
 * neither is valid. Headers first, so only the winner's payload is read (it
 * is left in st_buf); *h gets its header. */
static int st_current(uint32_t obj, st_hdr_t *h)
{
    st_hdr_t hd[2];
    int v[2], i, first;
    v[0] = st_head(obj, 0, &hd[0]) == 0;
    v[1] = st_head(obj, 1, &hd[1]) == 0;
    first = v[1] && (!v[0] || (hd[1].seq != hd[0].seq && hd[1].seq - hd[0].seq < 0x80000000u));
    for (i = 0; i < 2; i++) {
        int c = first ^ i;
        if (v[c] && st_body(obj, (uint32_t)c, &hd[c]) == 0) {
            *h = hd[c];
            return c;
        }
    }
    return -1;
}

/* load the whole object into dst; returns its length, or -1 if it does not fit */
static int st_load(uint32_t obj, void *dst, uint32_t max)
{
    st_hdr_t h;
    if (obj >= OBJ_COUNT || st_current(obj, &h) < 0 || h.len > max)
        return -1;
    memcpy(dst, st_buf, h.len);
    return (int)h.len;
}

/* save into copy `to` (0 A, 1 B; -1: the one that is not the current copy, as st_save) */
static int st_save_to(uint32_t obj, const void *src, uint32_t len, int to)
{
    uint32_t seq, base, off;
    int cur, rc;
    st_hdr_t h;
    if (obj >= OBJ_COUNT || len > ST_PAYLOAD_MAX || to > 1)
        return -1;
    cur = st_current(obj, &h);
    seq = cur < 0 ? 0u : h.seq;
    if (to < 0)
        to = cur == 0 ? 1 : 0;                        /* write the other copy */
    base = st_sector(obj, (uint32_t)to);
    st_buf_inval();
    memcpy(st_buf, src, len);                         /* the driver wants RAM sources */
    if ((rc = st_erase(base)) != 0)
        return rc;
    for (off = 0; off < len; off += 256u) {
        uint32_t n = len - off > 256u ? 256u : len - off;
        if ((rc = st_prog(base + ST_PAYLOAD_OFF + off, st_buf + off, n)) != 0)
            return rc;
    }
    h.magic = ST_MAGIC;
    h.type = (uint16_t)obj;
    h.slot = (uint16_t)to;
    h.seq = seq + 1u;
    h.len = len;
    h.crc = st_crc32(st_buf, len);
    h.rsv[0] = h.rsv[1] = 0xFFFFFFFFu;
    h.hcrc = st_crc32(&h, sizeof h - 4u);
    if ((rc = st_prog(base, &h, sizeof h)) != 0)       /* the commit record, last */
        return rc;
    {   /* read back: a write-protected or failing part must not report SAVED */
        st_hdr_t chk;
        uint32_t c = (uint32_t)to;
        if (st_head(obj, c, &chk) || memcmp(&chk, &h, sizeof h) || st_body(obj, c, &chk))
            return -7;
    }
    return 0;
}

static int st_save(uint32_t obj, const void *src, uint32_t len) { return st_save_to(obj, src, len, -1); }

#if BOARD_SMK37
/* (SMK-37 Pro, after genkigenki's SMK-37 layer) The store's owner. The store window is the stock firmware's VM, so
 * after an install it may hold the stock firmware's (or another port's) data, which Skiff must never parse as its own.
 * The sector after the objects (ST_OWNER_OFF) holds the tag "SMK37DATA" + the data family (SMK_DATA_FAMILY, zero
 * padded to 16 B). Tagged: load as ever. Anything else (another family, or none): erase the nine pairs and the pattern
 * pool's sectors that hold one of its chunks (an "SKB1" record, bank.c BK_MAGIC: a stale chunk would come back as the
 * pool's newest copy), then write the tag. Sectors of the pool with anything else in them (the stock mapping, another
 * firmware's sample) are left for the pool's own erase before its first write, so an intact stock mapping stays until
 * then. The user sample (FL_SLOT) checks itself (eng_sample.c). Calibration, pairing and key_mac lie outside every
 * window: never touched. FELUCCA_DATA_UNTAGGED_OK 1 would keep a store with an erased tag (0: the SMK build never
 * wrote untagged data). Called first in persist_boot (project.c), before any store read. */
#ifndef SMK_DATA_FAMILY
#define SMK_DATA_FAMILY "SKIFF"                     /* 1..7 characters: Skiff's settings bytes are its own */
#endif
#ifndef FELUCCA_DATA_UNTAGGED_OK
#define FELUCCA_DATA_UNTAGGED_OK 0
#endif
_Static_assert(sizeof SMK_DATA_FAMILY >= 2u && sizeof SMK_DATA_FAMILY <= 8u, "SMK data family: 1..7 characters");
/* The stock firmware's mapping in USRFLASH (its settings at 0xC2000, magic A3 3A; 8 presets from 0xC3000 every
 * 0x5000, 0x29E3 bytes each, the rest erased; the end marker "usrdata\0" at 0xEAFF8, FL_STOCKTAG): it trusts the area
 * while the marker is there and never rebuilds it, so after a return to stock Skiff's sample and patterns would be
 * read as its key, knob and fader mapping. So: an intact stock mapping is kept (it reads as an empty slot and pool),
 * and the marker is released (its sector erased: the stock firmware rebuilds its factory mapping at its next start)
 * before the first erase in USRFLASH (storage_hw.c st_erase, editor.c) and at boot when it stands over anything else
 * (st_owner_check). */
static int st_stock_tagged(void)
{
    static const uint8_t TAG[8] = {'u', 's', 'r', 'd', 'a', 't', 'a', 0};
    uint8_t t[8];
    return !st_read(FL_STOCKTAG_OFF, t, 8) && !memcmp(t, TAG, 8);
}
static int st_stock_intact(void)                /* the marker over the stock layout */
{
    uint8_t b[8];
    uint32_t n, k, i, ff;
    if (!st_stock_tagged() || st_read(FL_SMP_LO, b, 2) || b[0] != 0xA3u || b[1] != 0x3Au)
        return 0;
    for (n = 0; n < 8u; n++)                    /* each preset: its head written, its last two sectors erased */
        for (k = 0; k < 3u; k++) {
            if (st_read(FL_SMP_LO + 0x1000u + n * 0x5000u + (k ? 0x2000u + k * 0x1000u : 0u), b, 8))
                return 0;
            for (ff = 1, i = 0; i < 8u; i++)
                ff &= b[i] == 0xFFu;
            if (ff != (k != 0u))
                return 0;
        }
    return 1;
}
static void st_stock_release(void)              /* erase the marker's sector, once: later calls find no marker */
{
    if (st_stock_tagged())
        st_erase(FL_STOCKTAG_LO);
}
static int st_in_usrflash(uint32_t off) { return off >= FL_SMP_LO && off < FL_SMP_HI; }
static uint8_t st_owner_cleared;                /* (the console says so) */
static void st_owner_tag(uint8_t *want)         /* the tag this build writes: 16 bytes */
{
    static const char FAM[] = SMK_DATA_FAMILY;
    uint32_t i;
    for (i = 0; i < 16u; i++)
        want[i] = i < 9u ? (uint8_t)"SMK37DATA"[i] : i - 9u < sizeof FAM - 1u ? (uint8_t)FAM[i - 9u] : 0u;
}
static void st_owner_check(void)
{
    uint8_t tag[16], want[16], m[4];
    uint32_t i, erased = 1, s;
    st_owner_tag(want);
    if (!st_stock_intact())
        st_stock_release();                     /* the marker over anything but the stock mapping: let it rebuild */
    if (st_read(ST_OWNER_OFF, tag, 16) || !memcmp(tag, want, 16))
        return;
    for (i = 0; i < 16u; i++)                   /* (16 bytes, not a string: a 7-letter family has no NUL) */
        erased &= tag[i] == 0xFFu;
    if (!erased || !FELUCCA_DATA_UNTAGGED_OK) {     /* not ours (or untagged data): clear it */
        for (s = 0; s < ST_SMK_SECTORS; s++)
            st_erase(ST_SMK_BASE + s * ST_SECTOR);
        for (s = FL_BANK_LO; s < FL_BANK_HI; s += ST_SECTOR)
            if (!st_read(s, m, 4) && (m[0] | m[1] << 8 | m[2] << 16 | (uint32_t)m[3] << 24) == 0x31424B53u)
                st_erase(s);                    /* ("SKB1": a pattern pool chunk, bank.c BK_MAGIC) */
        st_owner_cleared = 1;
    }
    st_erase(ST_OWNER_OFF);
    st_prog(ST_OWNER_OFF, want, 16);
}
#endif
