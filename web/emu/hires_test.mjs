// SPDX-License-Identifier: GPL-3.0-only
// (Skiff Studio) the Screen tab's high-resolution picture (web/emu/hires.c) in Node: the cast's copy
// (build/cast/felucca_cast.wasm) run by itself, as Try Skiff runs the web build: no unit, no cast, the panel worked
// through web_buttons / web_enc.
//   node web/emu/hires_test.mjs build/cast/felucca_cast.wasm [OUTDIR]
// Checks: off until asked for; the 240 x 240 frame is the same, byte for byte, with the picture on; at several
// multiples and on several screens (HOME, pages with curves, the FX layer's icons, MENU, a knob's ring), in every
// THEME, the picture averaged back down to 240 x 240 is the frame (text and icons from outlines land where the bitmaps
// do), and it holds more than the frame does (a pixel of the frame is not one flat square in it); a change of the multiple draws the
// same picture as a copy that had it from power-on (the pieces kept are all it takes); only what changed is
// reported; up to 16 (3840 pixels a side) the memory grows as needed; what is kept stays small while a song plays.
// OUTDIR: each screen as PNG, the frame enlarged (NAME_240.png) and the picture (NAME_hi.png).
import fs from "node:fs";
import zlib from "node:zlib";

const [wasmPath = "build/cast/felucca_cast.wasm", outDir] = process.argv.slice(2);
const bytes = fs.readFileSync(wasmPath);
const B = { FX: 0, SEL: 1, ENV: 2, LFO: 3, EDIT: 4, GLO: 5, HOME: 6, SAVE: 7, ARP: 8, SEQ: 9, PLAY: 10, REC: 11, OCTDN: 12, OCTUP: 13 };
const EN = { SELECT: 0, ALGO: 1, PRESETS: 2, K1: 3, K2: 4, K3: 5, K4: 6 };
let fails = 0;
const check = (what, ok) => { console.log(`hires: ${what.padEnd(88)} ${ok ? "ok" : "FAIL"}`); if (!ok) fails++; };

async function device(scale) {
  const { instance } = await WebAssembly.instantiate(bytes, { env: { emscripten_notify_memory_growth() {} } });
  const ex = instance.exports, d = { ex };
  ex._initialize();
  ex.web_nor_erase();
  ex.web_boot();
  if (scale) ex.web_hi_scale(scale);
  d.render = (ms) => { for (let n = Math.round(ms * 44.1); n > 0; n -= 128) ex.web_render(Math.min(128, n)); };
  d.tap = (b) => { ex.web_buttons(1 << b); d.render(60); ex.web_buttons(0); d.render(140); };
  d.hold = (b, ms) => { ex.web_buttons(1 << b); d.render(ms); };
  d.letGo = () => { ex.web_buttons(0); d.render(300); };
  d.turn = (role, n) => { for (let i = 0; i < Math.abs(n); i++) { ex.web_enc(role, Math.sign(n)); d.render(40); } };
  d.frame = () => new Uint16Array(ex.memory.buffer, ex.web_screen(), 240 * 240).slice();
  d.picture = () => { const n = 240 * ex.web_hi_stat(0); return new Uint8Array(ex.memory.buffer, ex.web_hi_screen(), n * n * 4).slice(); };
  d.dirty = () => Array.from(new Int32Array(ex.memory.buffer, ex.web_hi_dirty(), 4));
  return d;
}
// the frame's pixel i as R G B (the panel's byte order; the page's conversion, editor.html scrDraw)
function rgb(fb, i) {
  const v = fb[i], p = ((v >> 8) | (v << 8)) & 0xFFFF;
  return [Math.round((p >> 11 & 31) * 255 / 31), Math.round((p >> 5 & 63) * 255 / 63), Math.round((p & 31) * 255 / 31)];
}
// the picture (multiple s) against the frame: the mean and the share of panel pixels far off (> 96 of 255) once
// averaged down, and the share of panel pixels that are more than one colour in the picture
function compare(fb, pic, s) {
  const W = 240 * s;
  let sum = 0, far = 0, fine = 0;
  for (let y = 0; y < 240; y++)
    for (let x = 0; x < 240; x++) {
      const want = rgb(fb, y * 240 + x), at = 4 * (y * s * W + x * s);
      let e = 0, flat = true;
      for (let c = 0; c < 3; c++) {
        let t = 0;
        for (let j = 0; j < s; j++)
          for (let i = 0; i < s; i++) {
            const v = pic[4 * ((y * s + j) * W + x * s + i) + c];
            t += v;
            if (v !== pic[at + c]) flat = false;
          }
        e = Math.max(e, Math.abs(t / (s * s) - want[c]));
      }
      sum += e;
      if (e > 96) far++;
      if (!flat) fine++;
    }
  return { mean: sum / 57600, far: far / 57600, fine: fine / 57600 };
}
function png(path, w, h, rgba) {
  const raw = Buffer.alloc((w * 4 + 1) * h);
  for (let y = 0; y < h; y++) Buffer.from(rgba.buffer, rgba.byteOffset + y * w * 4, w * 4).copy(raw, y * (w * 4 + 1) + 1);
  const chunk = (type, data) => {
    const len = Buffer.alloc(4), td = Buffer.concat([Buffer.from(type), data]), crc = Buffer.alloc(4);
    len.writeUInt32BE(data.length);
    crc.writeUInt32BE(zlib.crc32(td) >>> 0);
    return Buffer.concat([len, td, crc]);
  };
  const ihdr = Buffer.alloc(13);
  ihdr.writeUInt32BE(w, 0); ihdr.writeUInt32BE(h, 4); ihdr[8] = 8; ihdr[9] = 6;
  fs.writeFileSync(path, Buffer.concat([Buffer.from([137, 80, 78, 71, 13, 10, 26, 10]), chunk("IHDR", ihdr),
    chunk("IDAT", zlib.deflateSync(raw)), chunk("IEND", Buffer.alloc(0))]));
}
function save(name, fb, pic, s) {
  if (!outDir) return;
  fs.mkdirSync(outDir, { recursive: true });
  const W = 240 * s, big = new Uint8Array(W * W * 4);
  for (let y = 0; y < W; y++)
    for (let x = 0; x < W; x++) big.set([...rgb(fb, (y / s | 0) * 240 + (x / s | 0)), 255], 4 * (y * W + x));
  png(`${outDir}/${name}_240.png`, W, W, big);
  png(`${outDir}/${name}_hi.png`, W, W, pic);
}
const same = (a, b) => a.length === b.length && a.every((v, i) => v === b[i]);

// ---- the screens: the same gestures on every device (name, what to do before the picture is taken)
const SCREENS = [
  ["home", (d) => d.render(1800)],
  ["env", (d) => d.tap(B.ENV)],
  ["lfo", (d) => d.tap(B.LFO)],
  ["edit", (d) => d.tap(B.EDIT)],
  ["seq", (d) => d.tap(B.SEQ)],
  ["fx_layer", (d) => d.hold(B.FX, 500), (d) => d.letGo()],
  ["mixer", (d) => d.tap(B.GLO)],
  ["shift", (d) => d.hold(B.HOME, 900)],            // (HOME held: SHIFT's map; let go: MENU)
  ["menu", (d) => d.letGo(), (d) => d.tap(B.HOME)],
  ["insert", (d) => { d.tap(B.FX); d.tap(B.FX); }],  // (FX's second page: PRESETS' card, a knob's ring)
];

// ---- off until asked for; the frame the same with it on
const plain = await device(0);
check("off until the page asks: no picture, nothing reported", plain.ex.web_hi_screen() === 0 && plain.ex.web_hi_stat(0) === 0 &&
      plain.dirty()[2] === 0);
const S = 6, hi = await device(S);
let framesAlike = true, worst = { mean: 0, far: 0 }, least = 1, n = 0;
for (const [name, go, after] of SCREENS) {
  go(plain);
  go(hi);
  const fa = plain.frame(), fb = hi.frame(), pic = hi.picture();
  framesAlike &&= same(fa, fb);
  const r = compare(fb, pic, S);
  worst = { mean: Math.max(worst.mean, r.mean), far: Math.max(worst.far, r.far) };
  least = Math.min(least, r.fine);
  save(name, fb, pic, S);
  n++;
  if (after) { after(plain); after(hi); }
}
check(`the 240 x 240 frame with the picture on: the same bytes on ${n} screens`, framesAlike);
check(`x${S}, ${n} screens: averaged down it is the frame (mean off by ${worst.mean.toFixed(2)} of 255 at most, ` +
      `${(100 * worst.far).toFixed(1)} % of pixels far off)`, worst.mean < 5 && worst.far < 0.04);
check(`  and finer than it: ${(100 * least).toFixed(0)} % of the panel's pixels and more are not one flat square`, least > 0.03);
{
  const [lines, glyphs, icons, rings] = [5, 6, 7, 8].map((k) => hi.ex.web_hi_stat(k));
  check(`  drawn as what they are: ${glyphs} glyphs and ${icons} icons from outlines, ${lines} lines, ${rings} knob ring(s)`,
        glyphs > 500 && icons > 10 && lines > 100 && rings > 0);
}

// ---- other multiples: the picture a copy draws from power-on at s is the one this copy draws when changed to s
for (const s of [1, 2, 3, 5, 9]) {
  const a = await device(s);
  for (const [, go, after] of SCREENS.slice(0, 4)) { go(a); if (after) after(a); }
  const b = await device(7);                        // (another multiple first, then s)
  for (const [, go, after] of SCREENS.slice(0, 4)) { go(b); if (after) after(b); }
  const got = b.ex.web_hi_scale(s), full = b.dirty();
  const r = compare(a.frame(), a.picture(), s);
  check(`x${s}: as the frame (mean ${r.mean.toFixed(2)}); changed to from x7: the same picture, all of it reported`,
        got === s && r.mean < 6 && r.far < 0.04 && same(a.picture(), b.picture()) && same(full, [0, 0, 240 * s, 240 * s]));
}

// ---- every THEME (MENU > DISPLAY > THEME: OCT+): Barlow's themes from outlines, CRYPT's and NEON's pixel faces as they are
{
  const d = await device(4);
  d.render(1800);
  const first = d.frame();
  let themes = 0, worstT = 0, farT = 0, exact = 0, pxThemes = 0, pxIcons = 0, pxMean = 0, icons = 0;
  for (; themes < 16; themes++) {
    d.hold(B.HOME, 900); d.letGo();                 // MENU, THEME under the cursor
    const g0 = d.ex.web_hi_stat(6), i0 = d.ex.web_hi_stat(7);
    d.tap(B.OCTUP);
    const r0 = compare(d.frame(), d.picture(), 4), di = d.ex.web_hi_stat(7) - i0;
    if (d.ex.web_hi_stat(6) === g0) {               // (2.8) no glyph from outlines: a pixel face's THEME (CRYPT, NEON):
      pxThemes++;                                   // its icons as the unit draws them, its pixels, none from outlines
      pxIcons += di;
      pxMean = Math.max(pxMean, r0.mean);
    } else icons += di;
    save(`theme${themes + 1}_menu`, d.frame(), d.picture(), 4);
    d.tap(B.HOME);
    d.tap(B.LFO);
    const r1 = compare(d.frame(), d.picture(), 4);
    save(`theme${themes + 1}_lfo`, d.frame(), d.picture(), 4);
    d.tap(B.HOME);
    d.render(300);
    worstT = Math.max(worstT, r0.mean, r1.mean);
    farT = Math.max(farT, r0.far, r1.far);
    if (r0.mean < 0.6) exact++;                     // (a pixel face: the menu's text is the panel's pixels, only its icons finer)
    if (same(d.frame(), first)) { themes++; break; }   // (round to the first one)
  }
  check(`${themes} THEMEs, MENU and LFO: as the frame (mean ${worstT.toFixed(2)} at most, ${(100 * farT).toFixed(1)} % far off); ` +
        `${exact} with pixel faces kept as pixels`, themes >= 2 && themes < 16 && worstT < 5 && farT < 0.04 && exact >= 1);
  check(`(2.8) CRYPT and NEON's MENU: ${pxIcons} icons from outlines (the others' ${icons}), the unit's pixels ` +
        `(mean off ${pxMean.toFixed(3)})`, pxThemes === 2 && pxIcons === 0 && icons > 0 && pxMean < 0.05);
}

// ---- only what changed is reported; nothing when nothing did
{
  const d = await device(5);
  d.render(1800);
  d.dirty();
  d.render(500);
  const idle = d.dirty();
  d.turn(EN.K1, 1);
  const knob = d.dirty();
  check(`at rest nothing is reported; KNOB 1: a part of the picture (${knob[2]} x ${knob[3]} of 1200 x 1200)`,
        idle[2] === 0 && idle[3] === 0 && knob[2] > 0 && knob[3] > 0 && knob[2] * knob[3] < 1200 * 1200 / 2);
}

// ---- up to 16: the memory grows as needed; off: the picture is given back; what is kept stays small while a song plays
{
  const d = await device(0);
  d.render(1800);
  const m0 = d.ex.memory.buffer.byteLength, got = d.ex.web_hi_scale(16), m1 = d.ex.memory.buffer.byteLength;
  const r = got === 16 ? compare(d.frame(), d.picture(), 16) : { mean: 99 };
  const over = d.ex.web_hi_scale(99);
  check(`x16 (3840 pixels a side): memory ${m0 >> 20} -> ${m1 >> 20} MB, as the frame (mean ${r.mean.toFixed(2)}); more than 16: 16`,
        got === 16 && m1 >= 3840 * 3840 * 4 && r.mean < 5 && over === 16);
  check("off again: no picture", d.ex.web_hi_scale(0) === 0 && d.ex.web_hi_screen() === 0);
  d.ex.web_hi_scale(4);
  d.ex.web_test_heavy();
  d.tap(B.PLAY);
  d.render(8000);
  const pieces = d.ex.web_hi_stat(1), words = d.ex.web_hi_stat(2), r2 = compare(d.frame(), d.picture(), 4);
  check(`8 s of a song playing at x4: ${pieces} pieces kept, ${words} words; still the frame (mean ${r2.mean.toFixed(2)})`,
        pieces > 0 && pieces < 300 && words < 200000 && r2.mean < 5);
}
console.log(fails ? `hires: ${fails} FAILED` : "hires: all ok");
process.exit(fails ? 1 : 0);
