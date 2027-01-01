#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""(Skiff) THEME CRYPT's pixel faces (run by tools/build.py generate()): one 5 x 7 glyph set of our own (as
design/mock_crypt.py drew it), as the firmware's antialiased faces are laid out (src/gfx.c aafont_t; every pixel
either off or full, so no blend shows), so the text code draws them as it draws Barlow:

  S  the glyphs 1x              labels, small text (32 .. 96: lower case folds to capitals; the extras)
  M  1x bold (each stroke 2 px wide)   names, values set smaller
  V  2x                         the cards' values (the sparse set of Barlow's V: a value with another
                                character is set in M, ui_blocks.c)
  L  3x                         MENU > LARGE's values and titles (Barlow's L's set)

Each face keeps its Barlow face's line height (h), so the rows and boxes stay where they are, and centres its
capitals on Barlow's capitals' band (a pixel left over up), so text placed against Barlow's capitals' rows sits as
it did; its baseline (asc) is under them. The rows are AF_x_PX_CAP_Y / _CAP_H, for the centring (gfx.c CAP_IN). Digits are all 5 wide: the figures of a value don't move as it changes.
(Skiff 2.0) Only S keeps pixels: M V L are S's drawn at their size (aafont_t sc: the scale, PX_BOLD; gfx.c
cv_alpha_px), their glyphs' boxes as before; each glyph is checked here to come out as its own pixels did.

  gen_pixel_font.py OUT.h
"""
import sys
from pathlib import Path

# the glyphs: 7 rows each, '#' a pixel; the width is the rows' (equal); spacing 1 px after each
G = {
    ' ': ["   "] * 7,
    '!': ["#", "#", "#", "#", "#", " ", "#"],
    '"': ["# #", "# #", "   ", "   ", "   ", "   ", "   "],
    '#': [" # # ", "#####", " # # ", " # # ", " # # ", "#####", " # # "],
    '$': ["  #  ", " ####", "# #  ", " ### ", "  # #", "#### ", "  #  "],
    '%': ["##  #", "##  #", "   # ", "  #  ", " #   ", "#  ##", "#  ##"],
    '&': [" ##  ", "#  # ", " ##  ", " ## #", "#  # ", "#  # ", " ## #"],
    "'": ["#", "#", " ", " ", " ", " ", " "],
    '(': ["  #", " # ", "#  ", "#  ", "#  ", " # ", "  #"],
    ')': ["#  ", " # ", "  #", "  #", "  #", " # ", "#  "],
    '*': ["     ", "# # #", " ### ", "#####", " ### ", "# # #", "     "],
    '+': ["     ", "  #  ", "  #  ", "#####", "  #  ", "  #  ", "     "],
    ',': [" ", " ", " ", " ", " ", "#", "#"],
    '-': ["   ", "   ", "   ", "###", "   ", "   ", "   "],
    '.': [" ", " ", " ", " ", " ", " ", "#"],
    '/': ["    #", "    #", "   # ", "  #  ", " #   ", "#    ", "#    "],
    '0': [" ### ", "#   #", "#  ##", "# # #", "##  #", "#   #", " ### "],
    '1': ["  #  ", " ##  ", "  #  ", "  #  ", "  #  ", "  #  ", " ### "],
    '2': [" ### ", "#   #", "    #", "   # ", "  #  ", " #   ", "#####"],
    '3': ["#####", "   # ", "  #  ", "   # ", "    #", "#   #", " ### "],
    '4': ["   # ", "  ## ", " # # ", "#  # ", "#####", "   # ", "   # "],
    '5': ["#####", "#    ", "#### ", "    #", "    #", "#   #", " ### "],
    '6': ["  ## ", " #   ", "#    ", "#### ", "#   #", "#   #", " ### "],
    '7': ["#####", "    #", "   # ", "  #  ", " #   ", " #   ", " #   "],
    '8': [" ### ", "#   #", "#   #", " ### ", "#   #", "#   #", " ### "],
    '9': [" ### ", "#   #", "#   #", " ####", "    #", "   # ", " ##  "],
    ':': [" ", " ", "#", " ", " ", "#", " "],
    ';': [" ", " ", "#", " ", " ", "#", "#"],
    '<': ["   #", "  # ", " #  ", "#   ", " #  ", "  # ", "   #"],
    '=': ["     ", "     ", "#####", "     ", "#####", "     ", "     "],
    '>': ["#   ", " #  ", "  # ", "   #", "  # ", " #  ", "#   "],
    '?': [" ### ", "#   #", "    #", "   # ", "  #  ", "     ", "  #  "],
    '@': [" ### ", "#   #", "# ###", "# # #", "# ###", "#    ", " ####"],
    'A': [" ### ", "#   #", "#   #", "#####", "#   #", "#   #", "#   #"],
    'B': ["#### ", "#   #", "#   #", "#### ", "#   #", "#   #", "#### "],
    'C': [" ### ", "#   #", "#    ", "#    ", "#    ", "#   #", " ### "],
    'D': ["#### ", "#   #", "#   #", "#   #", "#   #", "#   #", "#### "],
    'E': ["#####", "#    ", "#    ", "#### ", "#    ", "#    ", "#####"],
    'F': ["#####", "#    ", "#    ", "#### ", "#    ", "#    ", "#    "],
    'G': [" ### ", "#   #", "#    ", "# ###", "#   #", "#   #", " ####"],
    'H': ["#   #", "#   #", "#   #", "#####", "#   #", "#   #", "#   #"],
    'I': ["###", " # ", " # ", " # ", " # ", " # ", "###"],
    'J': ["  ###", "   # ", "   # ", "   # ", "   # ", "#  # ", " ##  "],
    'K': ["#   #", "#  # ", "# #  ", "##   ", "# #  ", "#  # ", "#   #"],
    'L': ["#    ", "#    ", "#    ", "#    ", "#    ", "#    ", "#####"],
    'M': ["#   #", "## ##", "# # #", "# # #", "#   #", "#   #", "#   #"],
    'N': ["#   #", "##  #", "# # #", "#  ##", "#   #", "#   #", "#   #"],
    'O': [" ### ", "#   #", "#   #", "#   #", "#   #", "#   #", " ### "],
    'P': ["#### ", "#   #", "#   #", "#### ", "#    ", "#    ", "#    "],
    'Q': [" ### ", "#   #", "#   #", "#   #", "# # #", "#  # ", " ## #"],
    'R': ["#### ", "#   #", "#   #", "#### ", "# #  ", "#  # ", "#   #"],
    'S': [" ####", "#    ", "#    ", " ### ", "    #", "    #", "#### "],
    'T': ["#####", "  #  ", "  #  ", "  #  ", "  #  ", "  #  ", "  #  "],
    'U': ["#   #", "#   #", "#   #", "#   #", "#   #", "#   #", " ### "],
    'V': ["#   #", "#   #", "#   #", "#   #", "#   #", " # # ", "  #  "],
    'W': ["#   #", "#   #", "#   #", "# # #", "# # #", "# # #", " # # "],
    'X': ["#   #", "#   #", " # # ", "  #  ", " # # ", "#   #", "#   #"],
    'Y': ["#   #", "#   #", " # # ", "  #  ", "  #  ", "  #  ", "  #  "],
    'Z': ["#####", "    #", "   # ", "  #  ", " #   ", "#    ", "#####"],
    '[': ["###", "#  ", "#  ", "#  ", "#  ", "#  ", "###"],
    '\\': ["#    ", "#    ", " #   ", "  #  ", "   # ", "    #", "    #"],
    ']': ["###", "  #", "  #", "  #", "  #", "  #", "###"],
    '^': ["  #  ", " # # ", "#   #", "     ", "     ", "     ", "     "],
    '_': ["     ", "     ", "     ", "     ", "     ", "     ", "#####"],
    '`': ["# ", " #", "  ", "  ", "  ", "  ", "  "],
    # the extras: code -> glyph (Latin-1, the ellipsis as 0x85 as in gen_aa_font.py), and | ~ past the range
    0x7C: ["#"] * 7,
    0x7E: ["     ", "     ", " #  #", "# ## ", "     ", "     ", "     "],
    0x85: ["     ", "     ", "     ", "     ", "     ", "     ", "# # #"],
    0xB7: [" ", " ", " ", "#", " ", " ", " "],
    0xFC: ["#   #", "     ", "#   #", "#   #", "#   #", "#   #", " ### "],   # (no lower case: u: as its capital)
}
# (Skiff 2.0) the extras a text holds, as gen_aa_font.py's (c) deg A: O: U: a: o: went
EXTRAS = [0x7C, 0x7E, 0x85, 0xB7, 0xFC]
L_CHARS = " #+-./0123456789ABCDEFGHIJKLMNOPQRSTUVWXY"            # gen_aa_font.py's L and V sets
V_CHARS = " !#+-./0123456789:ABCDEFGHIJKLMNOPQRSTUVWXYZ"
# name, scale, bold, (h, Barlow's capitals' first row, their rows) of the Barlow face it stands for, range, extras
FACES = [("S", 1, False, (16, 3, 10), (32, 96), EXTRAS),
         ("M", 1, True, (20, 4, 12), (32, 96), EXTRAS),
         ("V", 2, False, (29, 7, 17), (32, 32), [ord(c) for c in V_CHARS[1:]]),
         ("L", 3, False, (34, 8, 20), (32, 32), [ord(c) for c in L_CHARS[1:]])]


def rows_of(code):
    return G[chr(code)] if chr(code) in G else G[code]


def bitmap(rows, scale, bold):
    """the glyph as rows of 0 / 1 at its size (bold: each pixel doubled to the right)"""
    w = len(rows[0])
    bits = [[1 if c == '#' else 0 for c in r] for r in rows]
    if bold:
        bits = [[1 if r[x] or (x and r[x - 1]) else 0 for x in range(w)] + [r[w - 1]] for r in bits]
    return [[b for b in r for _ in range(scale)] for r in bits for _ in range(scale)]


PX_BOLD = 0x80                                         # gfx.c: aafont_t sc's bold bit


def drawn_1bpp(data, bit_off, bw, bh, scale, bold):
    """what gfx.c cv_alpha_px draws for a glyph box bw x bh from 1-bpp MSB-first S pixels at bit_off"""
    sw = (bw - bold) // scale

    def bit(k):
        b = bit_off + k
        return (data[b >> 3] >> (7 - (b & 7))) & 1

    out = []
    for gy in range(bh):
        k = (gy // scale) * sw
        for gx in range(bw):
            i = gx // scale
            v = (bit(k + i) if i < sw else 0) | (bit(k + i - 1) if bold and i else 0)
            out.append(15 if v else 0)
    return out


def build_s_packed():
    """Pack S's 70 glyphs into 1-bpp MSB-first bit stream + 3 B/glyph descriptor array:
      w = bit_off (11b) | sw (3b) | sh (3b) | y0 (3b)  (little-endian 3 bytes)"""
    codes = list(range(32, 97)) + EXTRAS
    bits = []
    g_bytes = []
    entries = {}
    for code in codes:
        rows = rows_of(code)
        assert len(rows) == 7 and len({len(r) for r in rows}) == 1, ("S", code)
        bm = bitmap(rows, 1, False)
        sw = len(bm[0])
        ink = [y for y, r in enumerate(bm) if any(r)]
        if not ink:
            bit_off, sh, y0 = 0, 0, 0
        else:
            y0, y1 = ink[0], ink[-1] + 1
            sh = y1 - y0
            bit_off = len(bits)
            for y in range(y0, y1):
                for x in range(sw):
                    bits.append(1 if bm[y][x] else 0)
        assert bit_off < 2048 and 1 <= sw <= 7 and 0 <= sh <= 7 and 0 <= y0 <= 7
        w = bit_off | (sw << 11) | (sh << 14) | (y0 << 17)
        g_bytes += [w & 255, (w >> 8) & 255, (w >> 16) & 255]
        entries[code] = (bit_off, sw, sh, y0)
    data = bytearray()
    for i in range(0, len(bits), 8):
        byte = 0
        for j in range(8):
            if i + j < len(bits) and bits[i + j]:
                byte |= 1 << (7 - j)
        data.append(byte)
    return codes, bytes(g_bytes), bytes(data), entries


def verify_face(name, scale, bold, band, rng, extras, s_entries, s_data):
    """Verify 100% bit-exact metrics and pixels derived from AF_S_PX_G + 1-bpp AF_S_PX_DATA."""
    h, by, bh = band
    asc = by + (bh - 7 * scale) // 2 + 7 * scale
    cy = asc - 7 * scale
    b = 1 if bold else 0
    codes = list(range(rng[0], rng[1] + 1)) + extras
    for code in codes:
        rows = rows_of(code)
        bm = bitmap(rows, scale, bold)
        w, gh = len(bm[0]), len(bm)
        ink = [y for y, r in enumerate(bm) if any(r)]
        want_adv = (w + scale) * 16
        bit_off, sw, sh, y0 = s_entries[code]
        got_adv = (sw * scale + b + scale) * 16
        assert got_adv == want_adv, (name, code, got_adv, want_adv)
        if not ink:
            assert sh == 0, (name, code)
            continue
        iy0, iy1 = ink[0], ink[-1] + 1
        want_by, want_bw, want_bh = asc - gh + iy0, w, iy1 - iy0
        got_by, got_bw, got_bh = cy + y0 * scale, sw * scale + b, sh * scale
        assert (got_by, got_bw, got_bh) == (want_by, want_bw, want_bh), (name, code)
        px = [15 if bm[y][x] else 0 for y in range(iy0, iy1) for x in range(w)]
        assert drawn_1bpp(s_data, bit_off, got_bw, got_bh, scale, b) == px, (name, code)
    return cy, 7 * scale


def main():
    out = ["/* generated by tools/gen_pixel_font.py: THEME CRYPT's pixel faces (src/gfx.c aafont_t) */", "#pragma once", ""]
    s_codes, g_bytes, data, s_entries = build_s_packed()
    out.append("/* 3 B/glyph packed S descriptors: bit_off (11b) | sw (3b) | sh (3b) | y0 (3b) */")
    out.append(f"static const uint8_t AF_S_PX_G[{len(g_bytes)}] = {{" + ", ".join(str(b) for b in g_bytes) + "};")
    out.append("/* 1-bpp MSB-first bit-packed S glyph pixels */")
    out.append(f"static const uint8_t AF_S_PX_DATA[{len(data)}] = {{" + ", ".join(str(b) for b in data) + "};")
    out.append(f"static const uint8_t AF_S_PX_EX[{len(EXTRAS)}] = {{" + ", ".join(str(c) for c in EXTRAS) + "};")
    out.append("")
    ex_sym = {"S": "AF_S_PX_EX", "M": "AF_S_PX_EX", "V": "AF_V_EX", "L": "AF_L_EX"}
    for name, scale, bold, band, rng, extras in FACES:
        cy, ch = verify_face(name, scale, bold, band, rng, extras, s_entries, data)
        n = f"AF_{name}_PX"
        sc = scale | (PX_BOLD if bold else 0)
        out.append(f"static const aafont_t {n} = {{{band[0]}, {cy + ch}, {rng[0]}, {rng[1]}, {len(extras)}, 0, 0, "
                   f"AF_S_PX_DATA, 0, 0, {ex_sym[name]}, 0, 0, {sc}, AF_S_PX_G}};")
        out.append(f"#define {n}_CAP_Y {cy}   /* the capitals: rows {cy} .. {cy + ch - 1} of the line */")
        out.append(f"#define {n}_CAP_H {ch}")
        out.append("")
        print(f"pixel face {name}: {rng[1] - rng[0] + 1 + len(extras)} glyphs, "
              + (f"{len(data)} B 1-bpp pixels + {len(g_bytes)} B packed table + {len(EXTRAS)} B ex = {len(data) + len(g_bytes) + len(EXTRAS)} B"
                 if name == "S" else f"derived from AF_S_PX at {scale}x{' bold' if bold else ''} (0 B extra)"))
    Path(sys.argv[1]).write_text("\n".join(out))


if __name__ == "__main__":
    main()
