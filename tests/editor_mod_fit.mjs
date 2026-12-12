// SPDX-License-Identifier: GPL-3.0-only
// The Sound tab's MOD slots in a browser (headless Chrome over its DevTools protocol; web/ served on 127.0.0.1): with
// the editor's mock (an FM-1: this line's mock has no MPC), for every engine, at the page's normal width, at its narrowest group
// columns (250 px: two and three of them) and on a phone, each slot's SRC and DST set to their widest names (DST's E1..E8
// are the engine's labels: FEEDBACK) and each chosen name checked against its select: a copy of the select with that
// name alone, sized to it, must be no wider. AMT's slider stays at least 60 px and its value whole. A mutation (the old
// grid template, one line of five) must fail.
//   node tests/editor_mod_fit.mjs [OUT_DIR]   (CHROME: the browser; OUT_DIR: shots of the MOD group, EN and JA)
import { spawn } from "node:child_process";
import { createServer } from "node:http";
import { mkdirSync, readFileSync, writeFileSync } from "node:fs";
import { extname, join, normalize } from "node:path";
import { tmpdir } from "node:os";
import { fileURLToPath } from "node:url";

const WEB = fileURLToPath(new URL("../web/", import.meta.url));
const OUT = process.argv[2];
const CHROME = process.env.CHROME || "C:/Program Files/Google/Chrome/Application/chrome.exe";
const PORT = 8796, DBG = 9338;
const TYPE = { ".html": "text/html", ".js": "text/javascript", ".ttf": "font/ttf", ".wasm": "application/wasm" };
const srv = createServer((q, r) => {
  const p = normalize(decodeURIComponent(new URL(q.url, "http://x").pathname)).replace(/^([\\/]\.\.)+/, "");
  let b;
  try { b = readFileSync(join(WEB, p)); } catch (_) { r.writeHead(404), r.end(); return; }
  /* (mutation, ?mutdst: modDst back to the DST1..4 it was written for, before the device said DEST1..4) */
  if (/[?&]mutdst/.test(q.url)) b = String(b).replace("/^DE?ST\\d$/.test(d.label)", "/^DST\\d$/.test(d.label)");
  r.writeHead(200, { "content-type": TYPE[extname(p)] || "application/octet-stream" }), r.end(b);
}).listen(PORT, "127.0.0.1");
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
const chrome = spawn(CHROME, ["--headless=new", `--remote-debugging-port=${DBG}`, `--user-data-dir=${join(tmpdir(), "skiff-modfit")}`,
  "--hide-scrollbars", "--force-color-profile=srgb", "about:blank"], { stdio: "ignore" });
let page;
for (let i = 0; i < 50 && !page; i++) {
  await sleep(200);
  try { page = (await (await fetch(`http://127.0.0.1:${DBG}/json/list`)).json()).find((t) => t.type === "page"); } catch (_) {}
}
const ws = new WebSocket(page.webSocketDebuggerUrl);
await new Promise((r) => ws.addEventListener("open", r));
let id = 0;
const wait = new Map();
ws.addEventListener("message", (e) => { const m = JSON.parse(e.data); if (m.id && wait.has(m.id)) { wait.get(m.id)(m); wait.delete(m.id); } });
const cdp = (method, params = {}) => new Promise((r) => { const i = ++id; wait.set(i, r); ws.send(JSON.stringify({ id: i, method, params })); });
const js = async (expr) => (await cdp("Runtime.evaluate", { expression: expr, awaitPromise: true, returnByValue: true })).result?.result?.value;
const until = async (expr, ms = 60000) => { for (let t = 0; t < ms; t += 200) { if (await js(expr)) return true; await sleep(200); } return false; };
let failed = 0;
const ok = (cond, what) => { console.log(`${what.padEnd(64)} ${cond ? "ok" : "FAIL"}`); if (!cond) failed++; };
await cdp("Page.enable");
const width = async (w) => {
  await cdp("Emulation.setDeviceMetricsOverride", { width: w, height: 1000, deviceScaleFactor: 1, mobile: false });
  await sleep(400);
};
/* every MOD slot: SRC and DST at their widest names (measured in the select's font), then each checked; returns the
   misfits and the group column's width */
const CHECK = `(() => {
  const rows = [...document.querySelectorAll('#groups .row.modrow')], bad = [];
  let wd = 0, wname = '';
  const cv = document.createElement('canvas').getContext('2d');
  const widest = (s) => { cv.font = getComputedStyle(s).font; let b = s.options[0];
    for (const o of s.options) if (cv.measureText(o.text).width > cv.measureText(b.text).width) b = o; return b; };
  const fits = (s) => { const c = document.createElement('select'), st = getComputedStyle(s);
    for (const k of ['font', 'letterSpacing', 'padding', 'border', 'boxSizing', 'appearance']) c.style[k] = st[k];
    c.style.width = 'auto'; c.style.position = 'absolute'; c.style.visibility = 'hidden';
    c.append(new Option(s.options[s.selectedIndex].text)); document.body.append(c);
    const need = c.offsetWidth; c.remove(); return [need <= s.offsetWidth, need, s.offsetWidth]; };
  rows.forEach((row, k) => {
    const sel = row.querySelectorAll(':scope > select');
    sel.forEach((s, j) => { s.value = widest(s).value;
      if (j && cv.measureText(s.options[s.selectedIndex].text).width > wd)
        wd = cv.measureText(s.options[s.selectedIndex].text).width, wname = s.options[s.selectedIndex].text;
      const [f, need, have] = fits(s);
      if (!f) bad.push((k + 1) + (j ? ' DST ' : ' SRC ') + s.options[s.selectedIndex].text + ' ' + need + '>' + have); });
    const amt = row.querySelector('input[type=range]'), v = row.querySelector('.modamt .v') || row.querySelector('.v');
    if (!amt || amt.offsetWidth < 60) bad.push((k + 1) + ' AMT slider ' + (amt ? amt.offsetWidth : 0) + ' px');
    if (v && v.scrollWidth > v.clientWidth + 1) bad.push((k + 1) + ' AMT value cut');
  });
  /* DEST's E1..E8 by the engine's labels (as the device's DEST column): every row of the EDIT group's first two pages
     (the engine's parameters) is offered by name */
  const eg = [...document.querySelectorAll('#groups > .group')].find((x) => /EDIT/.test(x.querySelector('h2').textContent));   /* (the h2 starts with its icon) */
  const names = [], dst = rows[0] ? [...rows[0].querySelectorAll(':scope > select')[1].options].map((o) => o.text) : [];
  let h3 = 0;
  for (const c of eg ? eg.children : []) { if (c.tagName === 'H3') h3++; else if (c.classList.contains('row') && h3 <= 2) names.push(c.firstChild.textContent); }
  for (const nm of names) if (!dst.includes(nm)) bad.push('DEST lacks the engine label ' + nm);
  const g = rows[0] && rows[0].closest('.group');
  return { n: rows.length, bad, wd, wname, names: names.length, col: g ? Math.round(g.getBoundingClientRect().width) : 0,
           eng: (document.getElementById('engine').selectedOptions[0] || {}).text };
})()`;
const MUTATE = `(() => { const s = document.createElement('style'); s.id = 'mut';
  s.textContent = '.row.modrow { grid-template-columns: 16px 1fr 1fr 1fr 52px !important; } .row.modrow .modamt { display: contents !important; }';
  document.head.append(s); })()`;

async function connect(url) {
  await width(1360);
  await cdp("Page.navigate", { url });
  await sleep(2500);
  if ((await js(`document.documentElement.lang || ''`)) !== "en") { await js(`document.getElementById('lang').click()`); await sleep(500); }
  await js(`document.getElementById('connect').click()`);
  await until(`/Disconnect|切断/.test(document.getElementById('connect').textContent) && /REC/.test(document.body.innerText)`, 90000);
  await js(`document.querySelector('#tabs button[data-tab=sound]').click()`);
  await sleep(1500);
}
const WIDTHS = [[1360, "the normal width"], [822, "three 250 px columns"], [552, "two 250 px columns"], [375, "a phone"]];
for (const [tag, url] of [["FM-1", `http://127.0.0.1:${PORT}/editor.html?mock=1`]]) {
  await connect(url);
  const engs = await js(`[...document.getElementById('engine').options].map((o) => [o.value, o.text]).filter(([, t]) => t && t !== '-')`);
  const all = [];
  let slots = 0, labels = 0, cols = new Set(), wide = [0, null];   /* (the engine with the widest DST name: the shots') */
  for (const [v, name] of engs) {
    await js(`(() => { const s = document.getElementById('engine'); s.value = ${JSON.stringify(v)}; s.dispatchEvent(new Event('change')); })()`);
    await until(`(document.getElementById('engine').selectedOptions[0] || {}).text === ${JSON.stringify(name)} && document.querySelectorAll('#groups .row.modrow').length === 4`, 15000);
    await sleep(700);
    for (const [w] of WIDTHS) {
      await width(w);
      const r = await js(CHECK);
      slots += r.n, cols.add(r.col);
      if (w === 1360) labels += r.names;
      if (r.wd > wide[0]) wide = [r.wd, [v, name], r.wname];
      all.push(...r.bad.map((b) => `${name} @${w}: ${b}`));
    }
    await width(1360);
  }
  all.slice(0, 8).forEach((b) => console.log("  " + b));
  ok(!all.length && slots === engs.length * WIDTHS.length * 4 && labels > engs.length,
     `MOD (${tag}): ${engs.length} engines x ${WIDTHS.length} widths x 4 slots, SRC and DST's widest names fit, AMT usable`);
  console.log(`  (DEST offered all ${labels} engine labels by name; the widest DEST name: ${wide[2]} (${wide[1][1]}); ` +
              `the MOD group's column at those widths: ${[...cols].sort((a, b) => a - b).join(", ")} px)`);
  if (tag === "FM-1") {                                /* (mutation: the old template, one line of five) */
    await width(552);
    await js(MUTATE);
    const m = (await js(CHECK)).bad.filter((b) => !/DEST lacks/.test(b));
    ok(m.length > 0, `MOD mutation: the old grid template fails it (${m.length} misfits, e.g. ${m[0] || "none"})`);
    await js(`document.getElementById('mut').remove()`);
    if (OUT) {                                       /* shots: the MOD group, its widest names, normal and narrowest */
      mkdirSync(OUT, { recursive: true });
      const [v, name] = wide[1];
      await width(1360);
      await js(`(() => { const s = document.getElementById('engine'); s.value = ${JSON.stringify(v)}; s.dispatchEvent(new Event('change')); })()`);
      await until(`(document.getElementById('engine').selectedOptions[0] || {}).text === ${JSON.stringify(name)} && document.querySelectorAll('#groups .row.modrow').length === 4`, 15000);
      await sleep(900);
      console.log(`  (shots: ${name}, the engine with the widest DEST name)`);
      for (const l of ["en", "ja"]) {
        if ((await js(`document.documentElement.lang || ''`)) !== l) { await js(`document.getElementById('lang').click()`); await sleep(600); }
        for (const [w, nm] of [[1360, "normal"], [552, "narrowest"]]) {
          await width(w);
          await js(CHECK);
          const b = await js(`(() => { const g = document.querySelector('#groups .row.modrow').closest('.group'); g.scrollIntoView({ block: 'center' });
            const r = g.getBoundingClientRect(); return { x: r.x + scrollX, y: r.y + scrollY, w: r.width, h: r.height }; })()`);
          const s = await cdp("Page.captureScreenshot", { format: "png", captureBeyondViewport: true,
            clip: { x: b.x - 6, y: b.y - 6, width: b.w + 12, height: b.h + 12, scale: 2 } });
          writeFileSync(join(OUT, `mod_${l}_${nm}.png`), Buffer.from(s.result.data, "base64"));
        }
      }
    }
    await connect(`${url}&mutdst=1`);                /* (mutation: modDst's old DST1..4 test) */
    const md = (await js(CHECK)).bad.filter((b) => /DEST lacks/.test(b));
    ok(md.length > 0, `MOD mutation: modDst's old DST1..4 test fails it (${md[0] || "none"})`);
  }
}
console.log(failed ? `mod_fit: ${failed} FAILED` : "mod_fit: all ok");
ws.close();
chrome.kill();
srv.close();
process.exit(failed ? 1 : 0);
