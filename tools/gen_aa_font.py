#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
"""Pre-rasterise TTF fonts into anti-aliased 4-bit alpha glyph tables for the UI (run by
tools/build.py generate() with --preset inter-tight).

  gen_aa_font.py OUT.h --preset standin|inter-tight [--tracking EM] [--gamma G] [--kern-min N]
  gen_aa_font.py OUT.h --face NAME=FONT[#index]:PX:FIRST-LAST[+0xNN,...] ...   (explicit faces)

Faces of the presets (S labels, M values/headers, L big numerals / titles):
  standin     an installed Inter (~/Library/Fonts/Inter.ttc, else Inter in fonts/ next to tools/) with
              -2.5 % tracking: a stand-in for Inter Tight, for previews only.
  inter-tight assets/fonts/InterTight[wght].ttf (SIL OFL 1.1, Google Fonts) at weights 400 / 500 / 600.

Output (a C header; the glyph / font types live in the renderer, firmware/src/gfx.c):
  AF_<N>_DATA   4-bit alpha, trimmed to the ink box, rows back to back, each glyph a byte-aligned bit stream
                (MSB first) of canonical Huffman codes (AF_<N>_HC); a symbol is a value and a repeat count:
                a run of 1..16 zeros or 15s, or one value 1..14 (huff_pack; about 28 % less than 2 px per byte)
  AF_<N>_HC     the code: the number of codes of each length 1..15, then the symbols in code order
                ((count - 1) << 4 | value)
  AF_<N>_G      aag_t {off, adv (1/16 px), bx, by, bw, bh} per glyph and phase (PHASES of S M, PHASES_L of L:
                the glyph drawn at a pen of +0, +1/phases .. px, next to each other), ASCII 32..126, then the
                extras (Latin-1 by their code; the ellipsis U+2026 as code 0x85, as in Windows-1252)
  AF_<N>_KERN / _KD  kerning pairs (key = a<<8|b, sorted) and their deltas in 1/16 px (GPOS of the weight)
  AF_<N>        aafont_t (its last field: log2 of the phases)
Prints the byte cost of every face.
"""
import argparse
import heapq
import os
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import aa_raster as ar  # noqa: E402

FONTS = Path(__file__).resolve().parents[1] / "fonts"
LOCAL_INTER = os.path.expanduser("~/Library/Fonts/Inter.ttc")   # 4.001: 0 Regular, 10 Medium, 12 SemiBold
# (Skiff 2.0) the extras a text holds: the middle dot, u: (Hügelton) and the ellipsis; names are printable ASCII (the
# editor, NAME, FM6 patch names: editor_project.c, ui_name.c, editor_fm6.c), so (c) deg A: O: U: a: o: went
EXTRAS = [0xB7, 0xFC, 0x2026]                  # (Latin-1), ...
CODE = {0x2026: 0x85}                  # characters outside Latin-1 -> their one-byte code in the firmware
PHASES, PHASES_L = 2, 1                # horizontal phases per glyph (aa_raster.raster_font): S M, L V ((Skiff 2.0)
                                       # were 4 and 2: a glyph within 1/4 px of its place, 20 KB more flash)
# faces stored Huffman-coded (--huff): all 4 faces (S, M, L, V) sharing one canonical Huffman table AF_HC
HUFF = [("S", "M", "L", "V")]
# L draws only "FELUCCA", the UPDATE MODE countdown digit, the calibration's control names (panel.c
# B_NAME / E_NAME) and MENU > LARGE's card values and page titles (ui_draw.c draw_column_tall, ui_graph.c
# graph_title: # . / J W too; a value with another character is set in M): a sparse face of those glyphs, the
# space as its range and the rest as extras
# (ui_test.c checks that every L string is covered)
L_CHARS = " #+-./0123456789ABCDEFGHIJKLMNOPQRSTUVWXY"
# V (Skiff): STYLE BLOCKS' knob card values (ui_blocks.c), between M and L so three figures and a unit fit a card;
# sparse as L, with ! : Z for the trig conditions ("!FILL", "1:2"); another character sets the value in M
V_CHARS = " !#+-./0123456789:ABCDEFGHIJKLMNOPQRSTUVWXYZ"


def preset(name):
    if name == "inter-tight":
        v = str(FONTS.parent / "assets" / "fonts" / "InterTight[wght].ttf")   # SIL OFL 1.1, Google Fonts
        return [("S", v + "@400", 12, (32, 126), EXTRAS, 0.0, PHASES),
                ("M", v + "@500", 15, (32, 126), EXTRAS, 0.0, PHASES),
                ("L", v + "@600", 28, (32, 32), [ord(c) for c in L_CHARS[1:]], 0.0, PHASES_L),
                ("V", v + "@600", 24, (32, 32), [ord(c) for c in V_CHARS[1:]], 0.0, PHASES_L)]
    if name == "barlow-condensed":            # Skiff's BLOCKS look (DESIGN.md): condensed, bold numerals
        md = str(FONTS.parent / "assets" / "fonts" / "BarlowCondensed-Medium.ttf")    # SIL OFL 1.1, Google Fonts
        bd = str(FONTS.parent / "assets" / "fonts" / "BarlowCondensed-Bold.ttf")
        return [("S", md, 13, (32, 126), EXTRAS, 0.0, PHASES),
                ("M", bd, 16, (32, 126), EXTRAS, 0.0, PHASES),
                ("L", bd, 28, (32, 32), [ord(c) for c in L_CHARS[1:]], 0.0, PHASES_L),
                ("V", bd, 24, (32, 32), [ord(c) for c in V_CHARS[1:]], 0.0, PHASES_L)]
    if name == "standin":
        if os.path.exists(LOCAL_INTER):
            reg, med, semi = LOCAL_INTER + "#0", LOCAL_INTER + "#10", LOCAL_INTER + "#12"
        else:                                  # the repo's Inter 3.019 (only Regular + Light)
            reg = med = semi = str(FONTS / "Inter-Regular.ttf")
        t = -0.025                             # Inter Tight is Inter with tighter spacing
        return [("S", reg, 12, (32, 126), EXTRAS, t, PHASES), ("M", med, 15, (32, 126), EXTRAS, t, PHASES),
                ("L", semi, 28, (32, 32), [ord(c) for c in L_CHARS[1:]], t, PHASES_L),
                ("V", semi, 24, (32, 32), [ord(c) for c in V_CHARS[1:]], t, PHASES_L)]
    raise SystemExit(f"unknown preset {name}")


def parse_face(s):
    name, _, rest = s.partition("=")
    font, px, rng = rest.rsplit(":", 2)
    extras = []
    if "+" in rng:
        rng, ex = rng.split("+", 1)
        extras = [int(x, 0) for x in ex.split(",") if x]
    a, b = rng.split("-")
    return (name, font, int(px), (int(a), int(b)), extras, None, PHASES)


HC_MAXLEN = 15


def huff_symbols(v):
    """a glyph's alpha values -> symbols (count - 1) << 4 | value: runs of 1..16 zeros or 15s, single others"""
    out, i = [], 0
    while i < len(v):
        j = i + 1
        if v[i] in (0, 15):
            while j < len(v) and v[j] == v[i] and j - i < 16:
                j += 1
        out.append((j - i - 1) << 4 | v[i])
        i = j
    return out


def huff_lengths(count):
    """symbol -> code length (Huffman), at most HC_MAXLEN"""
    heap = [(c, k, (s,)) for k, (s, c) in enumerate(sorted(count.items()))]
    heapq.heapify(heap)
    length = {s: 0 for s in count}
    if len(heap) == 1:
        return {s: 1 for s in count}
    k = len(heap)
    while len(heap) > 1:
        a, b = heapq.heappop(heap), heapq.heappop(heap)
        for s in a[2] + b[2]:
            length[s] += 1
        k += 1
        heapq.heappush(heap, (a[0] + b[0], k, a[2] + b[2]))
    assert max(length.values()) <= HC_MAXLEN, "code too long: limit the lengths"
    return length


def huff_build(glyph_values):
    """[alpha values per glyph] -> (hc table bytes, code map, length map): canonical Huffman, MSB first"""
    count = {}
    for v in glyph_values:
        for s in huff_symbols(v):
            count[s] = count.get(s, 0) + 1
    length = huff_lengths(count)
    order = sorted(count, key=lambda s: (length[s], s))
    code, c, prev = {}, 0, length[order[0]]
    for s in order:                                    # canonical: by length, then symbol
        c <<= length[s] - prev
        prev = length[s]
        code[s] = c
        c += 1
    hc = [sum(1 for s in order if length[s] == n) for n in range(1, HC_MAXLEN + 1)] + order
    return hc, code, length


def huff_pack_stream(glyph_values, code, length):
    """Pack alpha arrays back-to-back into a bit-packed stream (no per-glyph byte padding).
    Returns (data bytes with 3 spare bytes at end, [bit offset per glyph])."""
    data, offs = bytearray(), []
    acc = nb = bit_pos = 0
    for v in glyph_values:
        offs.append(bit_pos)
        for s in huff_symbols(v):
            ln = length[s]
            acc = (acc << ln) | code[s]
            nb += ln
            bit_pos += ln
            while nb >= 8:
                nb -= 8
                data.append((acc >> nb) & 255)
                acc &= (1 << nb) - 1
    if nb:
        data.append((acc << (8 - nb)) & 255)
    data += bytes(3)                                   # gfx.c cv_alpha_hc reads up to 3 bytes ahead
    assert bit_pos < 65536, f"bit stream over 65535 bits: {bit_pos}"
    return bytes(data), offs


def huff_pack(glyph_values):
    """[alpha values per glyph] -> (hc table bytes, [bytes per glyph]): canonical Huffman, MSB first"""
    hc, code, length = huff_build(glyph_values)
    out = []
    for v in glyph_values:
        acc, nb, b = 0, 0, bytearray()
        for s in huff_symbols(v):
            acc, nb = (acc << length[s]) | code[s], nb + length[s]
            while nb >= 8:
                nb -= 8
                b.append((acc >> nb) & 255)
        if nb:
            b.append((acc << (8 - nb)) & 255)
        out.append(bytes(b))
    return hc, out


def huff_unpack_bits(hc, data, bit_off, n):
    """the decoder (gfx.c cv_alpha_hc), for the self-check: n values from data starting at bit_off"""
    out, pos = [], bit_off
    while len(out) < n:
        code = first = idx = 0
        for ln in range(HC_MAXLEN):
            code |= (data[pos >> 3] >> (7 - (pos & 7))) & 1
            pos += 1
            if code - first < hc[ln]:
                break
            idx += hc[ln]
            first = (first + hc[ln]) << 1
            code <<= 1
        s = hc[HC_MAXLEN + idx + code - first]
        out += [s & 15] * ((s >> 4) + 1)
    assert len(out) == n
    return out


def huff_unpack(hc, data, n):
    """byte-aligned wrapper around huff_unpack_bits"""
    return huff_unpack_bits(hc, data, 0, n)


def pack_kern_csr(chars, kern_dict):
    """Exact GPOS class-based CSR kerning blob:
      [nL] + lcls[ng] + rcls[ng] + row_off[nL+1] + interleaved (r_cls, (uint8_t)delta) * nz
    Indexed by glyph index 0..ng-1; 100% bit-exact for every (a, b) pair."""
    kern = {(ord(a), ord(b)): d for (a, b), d in kern_dict.items() if ord(a) < 256 and ord(b) < 256}
    if not kern:
        return [], 0
    ng = len(chars)
    code_to_gi = {CODE.get(ord(ch), ord(ch)): i for i, ch in enumerate(chars)}
    lchars = sorted({a for a, _ in kern})
    rchars = sorted({b for _, b in kern})
    lprof, rprof = {}, {}
    for a in lchars:
        p = tuple((b, kern[(a, b)]) for b in rchars if (a, b) in kern)
        lprof.setdefault(p, []).append(a)
    for b in rchars:
        p = tuple((a, kern[(a, b)]) for a in lchars if (a, b) in kern)
        rprof.setdefault(p, []).append(b)
    lcls, rcls = [0] * ng, [0] * ng
    lmap, rmap = {}, {}
    for idx, grp in enumerate(lprof.values(), 1):
        for a in grp:
            lmap[a] = idx
            lcls[code_to_gi[a]] = idx
    for idx, grp in enumerate(rprof.values(), 1):
        for b in grp:
            rmap[b] = idx
            rcls[code_to_gi[b]] = idx
    nL, nR = len(lprof), len(rprof)
    mat = [[0] * nR for _ in range(nL)]
    for (a, b), d in kern.items():
        mat[lmap[a] - 1][rmap[b] - 1] = d
    row_off, pairs = [0], []
    for row in mat:
        for rc_idx, d in enumerate(row, 1):
            if d:
                pairs.append((rc_idx, d & 0xFF))
        row_off.append(len(pairs))
    assert nL <= 255 and nR <= 255 and len(pairs) <= 255
    blob = [nL] + lcls + rcls + row_off + [x for pair in pairs for x in pair]
    # self-check 100% exactness against every pair over the face's characters
    for a_ch in chars:
        ac = CODE.get(ord(a_ch), ord(a_ch))
        ga = code_to_gi[ac]
        lc = blob[1 + ga]
        for b_ch in chars:
            bc = CODE.get(ord(b_ch), ord(b_ch))
            gb = code_to_gi[bc]
            rc = blob[1 + ng + gb]
            got = 0
            if lc and rc:
                ro = 1 + 2 * ng
                p0 = ro + nL + 1
                for idx in range(blob[ro + lc - 1], blob[ro + lc]):
                    if blob[p0 + 2 * idx] == rc:
                        v = blob[p0 + 2 * idx + 1]
                        got = v - 256 if v >= 128 else v
                        break
            want = kern.get((ord(a_ch), ord(b_ch)), 0)
            assert got == want, f"kern mismatch ({a_ch!r}, {b_ch!r}): got {got}, want {want}"
    return blob, len(kern)


def raster_prep(face, tracking, gamma, kern_min):
    name, font, px, (first, last), extras, ftrack, phases = face
    chars = [chr(c) for c in range(first, last + 1)] + [chr(c) for c in extras]
    r = ar.raster_font(font, px, chars, tracking if ftrack is None else ftrack, gamma, True, kern_min, phases)
    raw, table = bytearray(), []
    for ch in chars:
        adv16, ph = r["glyphs"][ch]
        off = len(raw)
        for bx, by, bw, bh, b in ph:
            table.append((len(raw), adv16, bx, by, bw, bh))
            raw += b
        table += [(off,) + table[-1][1:]] * (phases - len(ph))   # one phase (aa_raster.FIXED): the same bitmap
    raw = bytes(raw)
    offs, vals = [], []
    if name in HUFF[0]:
        offs = sorted({e[0] for e in table if e[4]})
        for off in offs:
            e = next(t for t in table if t[0] == off and t[4])
            v = []
            for byte in raw[off:off + (e[4] * e[5] + 1) // 2]:
                v += [byte >> 4, byte & 15]
            vals.append(v[:e[4] * e[5]])
    return {"face": face, "chars": chars, "r": r, "raw": raw, "table": table, "offs": offs, "vals": vals}


def emit(prep, shared_huff):
    name, font, px, (first, last), extras, _, phases = prep["face"]
    chars, r, raw, table = prep["chars"], prep["r"], prep["raw"], prep["table"]
    use_hc = name in HUFF[0] and shared_huff is not None
    if use_hc:
        hc, code, length = shared_huff
        data, bit_offs = huff_pack_stream(prep["vals"], code, length)
        newoff = {}
        for old_off, v, boff in zip(prep["offs"], prep["vals"], bit_offs):
            assert huff_unpack_bits(hc, data, boff, len(v)) == v
            newoff[old_off] = boff
        table = [(newoff.get(t[0], 0),) + t[1:] for t in table]
    else:
        data = raw
        assert len(data) < 65536, "glyph data over 64 KiB: split the face"
    kern_blob, npairs = pack_kern_csr(chars, r["kern"])
    psh = phases.bit_length() - 1
    advs = [table[i * phases][1] for i in range(len(chars))]
    adv0 = max(0, max(advs) - 255)
    # check if face fits in compact aagc_t (4 B/phase + 1 B/glyph adv)
    if psh > 0:
        compact = (adv0 <= 255 and min(advs) >= adv0 and
                   all(-1 <= bx <= 2 and 0 <= by <= 15 and 0 <= bw <= 15 and 0 <= bh <= 31
                       for _, _, bx, by, bw, bh in table))
    else:
        compact = (adv0 <= 255 and min(advs) >= adv0 and
                   all(0 <= bx <= 1 and 0 <= by <= 31 and 0 <= bw <= 31 and 0 <= bh <= 31
                       for _, _, bx, by, bw, bh in table))
    lines = []
    lines.append(f"/* {name}: {os.path.basename(font.split('#')[0])} {px}px, h {r['h']}, baseline {r['asc']}, "
                 f"{len(chars)} glyphs x {phases} phases, {len(data)} B data"
                 + (f" (Huffman bit-packed; {len(raw)} B as nibbles) */" if use_hc else " */"))
    lines.append(ar.c_array(f"AF_{name}_DATA", "uint8_t", list(data), 24, "0x{:02x}"))
    if compact:
        adv_b = [a - adv0 for a in advs]
        lines.append(ar.c_array(f"AF_{name}_ADV", "uint8_t", adv_b, 24))
        gc_entries = []
        for idx, (off, adv, bx, by, bw, bh) in enumerate(table):
            if psh > 0:
                box = (bx + 1) | (by << 2) | (bw << 6) | (bh << 10)
                ubx, uby, ubw, ubh = (box & 3) - 1, (box >> 2) & 15, (box >> 6) & 15, (box >> 10) & 31
            else:
                box = bx | (by << 1) | (bw << 6) | (bh << 11)
                ubx, uby, ubw, ubh = box & 1, (box >> 1) & 31, (box >> 6) & 31, (box >> 11) & 31
            assert (ubx, uby, ubw, ubh) == (bx, by, bw, bh)
            assert adv0 + adv_b[idx >> psh] == adv
            gc_entries.append(f"{{{off}, 0x{box:04x}}}")
        lines.append(f"static const aagc_t AF_{name}_GC[{len(table)}] = {{")
        for i in range(0, len(gc_entries), 8):
            lines.append("    " + ", ".join(gc_entries[i:i + 8]) + ",")
        lines.append("};")
        g_bytes = 4 * len(table) + len(adv_b)
    else:
        lines.append(f"static const aag_t AF_{name}_G[{len(table)}] = {{")
        for off, adv, bx, by, bw, bh in table:
            lines.append(f"    {{{off}, {adv}, {bx}, {by}, {bw}, {bh}}},")
        lines.append("};")
        g_bytes = 8 * len(table)
    if kern_blob:
        lines.append(ar.c_array(f"AF_{name}_KERN", "uint8_t", kern_blob, 24))
    ex = ", ".join(str(CODE.get(c, c)) for c in extras) or "0"
    lines.append(f"static const uint8_t AF_{name}_EX[{max(1, len(extras))}] = {{{ex}}};")
    lines.append(f"static const aafont_t AF_{name} = {{{r['h']}, {r['asc']}, {first}, {last}, {len(extras)}, "
                 f"{adv0 if compact else 0}, {'0' if compact else f'AF_{name}_G'}, AF_{name}_DATA, "
                 f"{f'AF_{name}_KERN' if kern_blob else '0'}, {f'AF_{name}_ADV' if compact else '0'}, "
                 f"AF_{name}_EX, {psh}, {'AF_HC' if use_hc else '0'}, 0, {f'AF_{name}_GC' if compact else '0'}}};")
    if "H" in chars:                                  # the capitals' band (gfx.c CAP_IN: centring text by it)
        cap = table[chars.index("H") * phases]
        lines.append(f"#define AF_{name}_CAP_Y {cap[3]}   /* the ink of H: rows {cap[3]} .. {cap[3] + cap[5] - 1} of the line */")
        lines.append(f"#define AF_{name}_CAP_H {cap[5]}")
    cost = {"data": len(data), "glyph_table": g_bytes, "kern": len(kern_blob), "extras": len(extras),
            "glyphs": len(chars), "phases": phases, "pairs": npairs, "h": r["h"], "asc": r["asc"], "px": px,
            "font": os.path.basename(font.split("#")[0]), "adv_digit": r["glyphs"]["0"][0] / 16}
    cost["total"] = cost["data"] + cost["glyph_table"] + cost["kern"] + cost["extras"]
    return "\n".join(lines) + "\n", cost


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("out")
    ap.add_argument("--preset", choices=["standin", "inter-tight", "barlow-condensed"])
    ap.add_argument("--face", action="append", default=[])
    ap.add_argument("--tracking", type=float, default=0.0, help="extra advance per glyph in em")
    ap.add_argument("--gamma", type=float, default=1.0, help="coverage curve; <1 thickens light-on-dark text")
    ap.add_argument("--kern-min", type=int, default=4,
                    help="smallest kerning pair kept, in 1/16 px (0 pairs = no kerning); (Skiff 2.0) 1/4 px, was 1")
    ap.add_argument("--huff", default=",".join(HUFF[0]), help="faces stored Huffman-coded (comma list, '' = none)")
    a = ap.parse_args()
    HUFF[0] = tuple(x for x in a.huff.split(",") if x)
    faces = ([parse_face(s) for s in a.face] if a.face else []) or (preset(a.preset) if a.preset else None)
    if not faces:
        ap.error("--preset or --face is required")
    who = ("Barlow Condensed, SIL OFL 1.1, Copyright 2017 The Barlow Project Authors; see LICENSES/OFL-BarlowCondensed.txt"
           if a.preset == "barlow-condensed" else
           "Inter Tight, SIL OFL 1.1, Copyright 2022 The Inter Project Authors; see assets/fonts/OFL.txt")
    out = [f"/* generated by tools/gen_aa_font.py: 4-bit alpha glyphs ({who}) */",
           "#pragma once", "#include <stdint.h>", ""]
    preps = [raster_prep(f, a.tracking, a.gamma, a.kern_min) for f in faces]
    all_huff_vals = [v for p in preps for v in p["vals"]]
    shared_huff = huff_build(all_huff_vals) if all_huff_vals else None
    total = 0
    if shared_huff:
        out.append("/* shared canonical Huffman code across Huffman-coded faces (gfx.c cv_alpha_hc) */")
        out.append(ar.c_array("AF_HC", "uint8_t", shared_huff[0], 24))
        out.append("")
        total += len(shared_huff[0])
    for p in preps:
        text, c = emit(p, shared_huff)
        out.append(text)
        total += c["total"]
        print(f"face {p['face'][0]}: {c['font']} {c['px']}px h{c['h']} base{c['asc']}  {c['glyphs']} glyphs x {c['phases']}  "
              f"data {c['data']} B + table {c['glyph_table']} B + kern {c['kern']} B ({c['pairs']} pairs) "
              f"= {c['total']} B   digit adv {c['adv_digit']:.2f}px")
    if shared_huff:
        print(f"shared AF_HC: {len(shared_huff[0])} B")
    Path(a.out).write_text("\n".join(out))
    print(f"fonts total {total} B  -> {a.out}")


if __name__ == "__main__":
    main()
