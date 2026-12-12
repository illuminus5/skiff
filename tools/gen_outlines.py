#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""The UI's faces and icons as outlines, for the browser build's high-resolution screen (web/emu/hires.c;
run by tools/build.py generate()).

  gen_outlines.py OUT.h [--preset barlow-condensed|inter-tight|standin] [--font web/fukiai.ttf]

The firmware draws text and icons from 4-bit bitmaps made for the panel's 240 x 240 pixels (gen_aa_font.py,
gen_aa_icons.py). The copy of Skiff behind the editor's Screen tab can draw the same screen at any whole multiple of
that size; for that it needs the shapes themselves. This writes them: the same faces, the same glyphs in the same
order, the same icons, as the paths the fonts hold. Layout stays the firmware's: advances, kerning and line metrics
come from gen_aa_font.py's tables, so a text is as wide and sits where it does on the unit.

Output (the types live in web/emu/hires.c):
  OL_<N>_P      a face's paths, font units, y up: 0 x y (move to), 1 x y (line to), 2 cx cy x y (curve to: a
                quadratic Bezier); a contour closes at the next move or at the path's end
  OL_<N>_G      ol_glyph_t {off, n, dx} per glyph, as AF_<N>_G's glyphs (one per glyph, no phases): n words of
                OL_<N>_P from off; dx: the glyph's shift right in 1/64 px (a figure centred in its tabular advance,
                aa_raster.raster_font)
  OL_<N>        ol_face_t {units per em, px, glyphs, ascender, OL_<N>_G, OL_<N>_P}
  OL_TEXT       the faces S M L V
  OL_ICON_P / _G / OL_ICON   the same for the icons, by ICON_<NAME> (n 0: no icon); the ascender places the em
                in an icon's cell (aa_raster.raster_icon)
"""
import argparse
import json
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import gen_aa_font as gf  # noqa: E402
import gen_aa_icons as gi  # noqa: E402

FIXED = "0123456789."                  # (aa_raster.WHOLE: an advance in whole pixels, the glyph centred in it)


def open_font(spec):
    """spec = "path[#index][@wght]" (aa_raster.open_font): a variable font is instanced at its weight"""
    from fontTools.ttLib import TTFont
    spec, _, wght = spec.partition("@")
    path, _, idx = spec.partition("#")
    f = TTFont(path, fontNumber=int(idx) if idx else 0)
    if wght:
        from fontTools.varLib import instancer
        f = instancer.instantiateVariableFont(f, {"wght": float(wght)})
    return f


def tnum_map(font):
    """glyph name -> its tabular figure (GSUB tnum, single substitutions), as Raqm shapes a digit"""
    m = {}
    if "GSUB" not in font or not font["GSUB"].table.FeatureList:
        return m
    gsub = font["GSUB"].table
    for fr in gsub.FeatureList.FeatureRecord:
        if fr.FeatureTag != "tnum":
            continue
        for li in fr.Feature.LookupListIndex:
            for st in gsub.LookupList.Lookup[li].SubTable:
                st = getattr(st, "ExtSubTable", st)
                m.update(getattr(st, "mapping", {}))
    return m


def path_of(glyphset, name):
    """a glyph's outline as words: 0 x y, 1 x y, 2 cx cy x y (components resolved, cubics as quadratics)"""
    from fontTools.pens.basePen import decomposeQuadraticSegment
    from fontTools.pens.cu2quPen import Cu2QuPen
    from fontTools.pens.recordingPen import DecomposingRecordingPen
    rec = DecomposingRecordingPen(glyphset)
    glyphset[name].draw(Cu2QuPen(rec, max_err=0.5, reverse_direction=False))
    out, start, cur = [], None, None
    r = lambda p: (int(round(p[0])), int(round(p[1])))
    for op, args in rec.value:
        if op == "moveTo":
            start = cur = r(args[0])
            out += [0, *cur]
        elif op == "lineTo":
            cur = r(args[0])
            out += [1, *cur]
        elif op == "qCurveTo":
            pts = list(args)
            if pts[-1] is None:                    # (a contour of off-curve points only: it starts between two)
                a, b = pts[-2], pts[0]
                start = cur = r(((a[0] + b[0]) / 2, (a[1] + b[1]) / 2))
                out += [0, *cur]
                pts[-1] = start
            for c, p in decomposeQuadraticSegment(pts):
                cur = r(p)
                out += [2, *r(c), *cur]
        elif op in ("closePath", "endPath"):
            if start is not None and cur != start:
                out += [1, *start]
            start = cur = None
        else:
            raise SystemExit(f"outlines: {name}: {op} not handled")
    assert all(-32768 <= v <= 32767 for v in out), f"{name}: outside 16 bits"
    return out


def ascender(font):
    """the ascender FreeType gives a face (hhea's; OS/2's typographic one when the font asks for it)"""
    os2, hhea = font.get("OS/2"), font["hhea"]
    if os2 is not None and os2.version != 0xFFFF and os2.fsSelection & 128:
        return os2.sTypoAscender
    if hhea.ascent or hhea.descent:
        return hhea.ascent
    return os2.sTypoAscender if os2 is not None else font["head"].unitsPerEm


def c_array(name, ctype, values, per_line):
    lines = [f"static const {ctype} {name}[{max(1, len(values))}] = {{"]
    for i in range(0, max(1, len(values)), per_line):
        lines.append("    " + ", ".join(str(v) for v in (values[i:i + per_line] or [0])) + ",")
    lines.append("};")
    return "\n".join(lines)


def emit(name, upm, px, asc, glyphs):
    """glyphs: [(path words, dx)] -> the C text and the bytes it takes"""
    pts, table = [], []
    for words, dx in glyphs:
        table.append((len(pts), len(words), dx))
        pts += words
    out = [c_array(f"OL_{name}_P", "int16_t", pts, 20),
           f"static const ol_glyph_t OL_{name}_G[{len(table)}] = {{"]
    out += [f"    {{{off}, {n}, {dx}}}," for off, n, dx in table]
    out += ["};", f"static const ol_face_t OL_{name} = {{{upm}, {px}, {len(table)}, {asc}, OL_{name}_G, OL_{name}_P}};", ""]
    return "\n".join(out), 2 * len(pts) + 8 * len(table)


def text_face(face):
    name, spec, px, (first, last), extras, ftrack, _ = face
    font = open_font(spec)
    upm, cmap, gs, hmtx, tnum = font["head"].unitsPerEm, font.getBestCmap(), font.getGlyphSet(), font["hmtx"], tnum_map(font)
    chars = [chr(c) for c in range(first, last + 1)] + [chr(c) for c in extras]
    gname = {}
    for ch in chars:
        g = cmap.get(ord(ch))
        gname[ch] = tnum.get(g, g) if ch.isdigit() else g
    nat = {ch: (hmtx[gname[ch]][0] * px / upm if gname[ch] else 0.0) + (ftrack or 0.0) * px for ch in chars}
    adv = dict(nat)                                # (aa_raster.raster_font, tabular: the figures share the widest)
    digits = [c for c in chars if c.isdigit()]
    for c in digits:
        adv[c] = max(nat[d] for d in digits)
    glyphs = []
    for ch in chars:
        dx = 0
        if ch in FIXED:
            dx = int(round((float(max(1, round(adv[ch]))) - nat[ch]) / 2 * 64))
        glyphs.append((path_of(gs, gname[ch]) if gname[ch] and ch != " " else [], dx))
    return emit(name, upm, px, 0, glyphs)


def icon_face(font_path, names_json):
    from fontTools.ttLib import TTFont
    cps = gi.glyph_table(font_path)
    legacy = json.loads(Path(names_json).read_text())["names"]
    names = list(legacy) + list(gi.EXTRA)             # (the ICON_ enum's order: gen_aa_icons.py)
    glyph_of = {n: gi.resolve(g, cps) for n, g in {**gi.LEGACY, **gi.EXTRA}.items()}
    with tempfile.TemporaryDirectory() as tmp:         # (a mended copy of its own: gen_aa_icons.py writes one beside
        mended_path, fixed = gi.fitted_font(font_path, tmp, set(glyph_of.values()))   # the header at the same time)
        plain, mended = TTFont(str(font_path)), TTFont(mended_path)
    fixed = {g for g, _ in fixed}
    glyphs = []
    for n in names:
        g = glyph_of.get(n)
        if g not in cps or n in gi.NOT_DRAWN:
            glyphs.append(([], 0))
            continue
        f = mended if g in fixed else plain
        glyphs.append((path_of(f.getGlyphSet(), f.getBestCmap()[cps[g]]), 0))
    return emit("ICON", plain["head"].unitsPerEm, 0, ascender(plain), glyphs)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("out")
    ap.add_argument("--preset", default="barlow-condensed", choices=["standin", "inter-tight", "barlow-condensed"])
    ap.add_argument("--font", default=str(gi.ROOT / "web" / "fukiai.ttf"), help="the icon font")
    ap.add_argument("--json", default=str(gi.ROOT / "assets" / "icons.json"), help="legacy icon names (order = enum)")
    a = ap.parse_args()
    faces = gf.preset(a.preset)
    out = ["/* generated by tools/gen_outlines.py: the UI's faces (gen_aa_font.py's, the same glyphs) and icons (Fukiai, MIT,",
           " * (c) 2026 Hügelton Instruments) as outlines; the fonts' licences: LICENSING.md */", "#pragma once",
           "#include <stdint.h>", ""]
    total = 0
    for f in faces:
        text, cost = text_face(f)
        out.append(text)
        total += cost
        print(f"outline face {f[0]}: {cost} B")
    text, cost = icon_face(a.font, a.json)
    out.append(text)
    total += cost
    print(f"outline icons: {cost} B")
    out.append("static const ol_face_t *const OL_TEXT[%d] = {%s};\n" % (len(faces), ", ".join(f"&OL_{f[0]}" for f in faces)))
    Path(a.out).write_text("\n".join(out))
    print(f"outlines total {total} B -> {a.out}")


if __name__ == "__main__":
    main()
