#!/usr/bin/env node
/* SPDX-License-Identifier: MPL-2.0 */
/* Makes tests/packs: packs of every kind with what a reader must find in them. They are written, and their .txt said,
 * by chpk.js, the module choppah.app and the pack builder use (fm1-break-choppah app/site/chpk.js), so a reader that
 * agrees with the .txt files agrees with them.
 *
 *   node tools/make_test_packs.mjs path/to/chpk.js           writes them
 *   node tools/make_test_packs.mjs path/to/chpk.js --check   says whether that chpk.js still makes the same
 *
 * both/     chpk.js reads it too, and its .txt is what chpk.js finds
 * refused/  no pack: chpk.js refuses it as well. The .txt is the C reader's reason
 * wider/    a pack by the format, but not one for an FM-1 or for today's chpk.js: longer chunks, higher rates.
 *           The .txt was looked over by hand
 * The sounds are made here: sines and noise, nobody's recordings. */
import { mkdirSync, readFileSync, writeFileSync, existsSync } from "node:fs";
import { dirname, join, resolve } from "node:path";
import { fileURLToPath, pathToFileURL } from "node:url";

const [path, mode] = process.argv.slice(2);
if (!path) { console.error("usage: make_test_packs.mjs path/to/chpk.js [--check]"); process.exit(2); }
const C = await import(pathToFileURL(resolve(path)));
const OUT = join(dirname(fileURLToPath(import.meta.url)), "..", "tests", "packs");
let stale = 0, count = 0;
function put(kind, name, bytes, txt) {
  for (const [file, data] of [[name, Buffer.from(bytes)], ...(txt === null ? [] : [[name + ".txt", Buffer.from(txt)]])]) {
    const at = join(OUT, kind, file);
    if (mode === "--check") { if (!existsSync(at) || !readFileSync(at).equals(data)) { console.log("differs:", kind + "/" + file); stale++; } }
    else { mkdirSync(dirname(at), { recursive: true }); writeFileSync(at, data); }
  }
  count++;
}

/* ---- what chpk.js finds, said as tests/packs/dump.c says it ---- */
const crc = (b) => C.crc32(b).toString(16).padStart(8, "0");
function sound(data, len) {
  const x = C.adpcmDecode(data, len), b = new Uint8Array(2 * len), v = new DataView(b.buffer);
  x.forEach((s, i) => v.setInt16(2 * i, Math.round(s * 32768), true));
  return crc(b);
}
const rgb = (hex) => hex.slice(1);
const rgb565 = (hex) => { const v = parseInt(hex.slice(1), 16), r = v >> 19 & 31, g = v >> 10 & 63, b = v >> 3 & 31;
  return ((r << 3 | r >> 2) << 16 | (g << 2 | g >> 4) << 8 | (b << 3 | b >> 2)).toString(16).padStart(6, "0"); };
function say(pk, { proto = 0, unknown = [] } = {}) {   /* proto: as the install images of that INFO version have it */
  const m = pk.meta, out = [], v2 = !proto || proto >= 3, ly = !proto || proto >= 5, sn = !proto || proto >= 10, md = !proto || proto >= 11;
  const plain = proto && !v2;
  out.push(`id ${plain ? "0".repeat(32) : m.id.replace(/-/g, "")}`, `name [${plain ? "" : m.name}]`,
    `author [${plain ? "" : m.author}] [${proto ? "" : m.author_full}]`, `time ${plain ? "0 0" : `${m.created} ${m.updated}`}`);
  const themes = plain ? [C.THEME_AMBER] : m.themes || [m.theme];
  themes.forEach((t, i) => out.push(`theme ${i + 1} [${proto ? "" : t.name || ""}] ` + C.THEME_KEYS.map((k) => (proto && !plain ? rgb565 : rgb)(t[k])).join(" ")));
  pk.slots.forEach((b, i) => {
    const s = plain ? C.checkSlot(null) : C.checkSlot(m.slots[i]);
    out.push(`break ${i + 1} [${b.name}] bpm ${Math.round(b.bpm * 100)} rate ${b.rate} len ${b.len} bars ${b.bars} sound ${sound(b.data, b.len)}`,
      `  slices ${b.slices.join(" ")}`,
      `  loop ${s.loop_steps} from ${s.loop_start} pitch ${s.pitch} gain ${s.gain_db} bpm ${s.bpm ? Math.round(s.bpm * 100) : 0} swing ${s.swing || 0} roles ` +
        Array.from({ length: 32 }, (_, k) => (s.roles && k < s.roles.length ? { K: "1", S: "2", H: "4", P: "8", "-": "0" }[s.roles[k]] : ".")).join(""));
  });
  let loops = ly ? pk.loops : [];
  if (v2 && pk.overlay && !(ly && pk.loopChunk))
    loops = [{ name: "OVERLAY", ...pk.overlay, level: 100, filter: 0, quant: "bar", wstart: 0, wbars: 0, auto: true, group: 0 }];
  loops.forEach((l, i) => out.push(`loop ${i + 1} [${l.name}] bpm ${Math.round(l.bpm * 100)} rate ${l.rate} len ${l.len} bars ${l.bars} sound ${sound(l.data, l.len)} ` +
    `level ${l.level} filter ${l.filter} quant ${C.LOOP_QUANT.indexOf(l.quant)} window ${l.wstart} ${l.wbars} auto ${!i || l.auto ? 1 : 0} group ${l.group ?? i}`));
  (ly ? pk.shots : []).forEach((h, i) => out.push(`shot ${i + 1} [${h.name}] bpm ${Math.round((h.bpm || 0) * 100)} rate ${h.rate} len ${h.len} sound ${sound(h.data, h.len)} ` +
    `level ${h.level} mode ${C.SHOT_MODES.indexOf(h.mode)} choke ${h.choke} quant ${C.SHOT_QUANT.indexOf(h.quant)} pitch ${h.pitch} decay ${h.decay} cut ${h.cut ? 1 : 0} ` +
    `notes ${h.chromatic ? 1 : 0} ${h.root} env ${h.attack} ${h.decayEnv} ${h.sustain} ${h.release}`));
  const view = (n, b, on) => { if (b && on) out.push(`${n} ${b.length} ${crc(b)}`); };
  view("pads", pk.padsChunk, ly);
  view("keys", proto ? C.installKeys(pk) : pk.keysChunk, ly);
  view("fx", proto && proto < 13 && pk.fxchChunk ? pk.fxchChunk.subarray(0, 852) : pk.fxchChunk, sn);
  view("slicefx", pk.slceChunk, sn);
  view("patterns", pk.patnChunk, sn);
  view("midi", pk.midiChunk, md);
  view("picture", pk.thumb, !proto);
  if (!proto && unknown.length) out.push(`unknown ${unknown.length}: ${unknown.slice(0, 8).join(" ")}`);
  return out.join("\n") + "\n";
}

/* ---- parts to make packs of ---- */
const RATE = 22050;
const hits = (n, f, seed = 1) => { let r = seed; return Float32Array.from({ length: n }, (_, i) => { r = (r * 1103515245 + 12345) & 0x7fffffff;
  const t = i % (n / 8); return (0.55 * Math.sin(2 * Math.PI * f * i / RATE) + 0.25 * (r / 0x3fffffff - 1)) * Math.exp(-t / (n / 30)); }); };
const grid = (len, n) => Array.from({ length: n + 1 }, (_, i) => Math.round(len * i / n));
const brk = (name, bpm, len, n, f, rate = RATE) => ({ name, bpm, rate, pcm: hits(len, f, len), slices: grid(len, n) });
const ID = (n) => `${String(n).padStart(8, "0")}-1111-4222-8333-444444444444`;
const meta = (n, o = {}) => ({ id: ID(n), name: "TEST " + n, author: "CHOPPAH", created: 1700000000 + n, updated: 1750000000 + n, ...o });
const BREAKS = [brk("JUNGLIST", 168.25, 3001, 16, 180), brk("HALF", 85, 2400, 8, 90), brk("BUSY", 175, 3200, 32, 240)];
const bank = C.buildBank(BREAKS), one = C.buildBank([BREAKS[0]]);
const adpcm = (n, f) => C.adpcmEncode(hits(n, f, f));
const overlay = { rate: RATE, len: 4000, bpm: 172, bars: 4, data: adpcm(4000, 60) };
const loops = [{ name: "BASS", rate: RATE, len: 4000, bpm: 172, bars: 4, level: 80, filter: -12, quant: "bar" },
  { name: "PAD", rate: 16000, len: 2001, bpm: 170.5, bars: 2, level: 100, filter: 50, quant: "loop", wstart: 1, wbars: 1, auto: true, group: 2, data: adpcm(2001, 110) },
  { name: "TOP", rate: 11025, len: 64, bpm: 172, bars: 32, level: 0, filter: 0, quant: "now", group: 2, data: adpcm(64, 900) }];
const shots = [{ name: "BIG UP", rate: RATE, len: 1500, level: 90, mode: "one", choke: 1, quant: "1/16", pitch: -5, decay: 9, cut: true, data: adpcm(1500, 300) },
  { name: "HORN", rate: 8000, len: 701, bpm: 140, level: 100, mode: "gate", choke: 4, quant: "beat", pitch: 24, decay: 31, data: adpcm(701, 440),
    chromatic: true, root: 48, attack: 3, decayEnv: 100, sustain: 127, release: 60 }, { name: "S", rate: RATE, len: 2, mode: "loop", quant: "off", data: adpcm(2, 50) }];
const dub = (o) => ({ preset: 3, division: 26, filterMode: 1, freeze: 0, safe: 1, feedback: .5, tone: .4, mix: .3, drive: .1, width: 1, input: .5,
  output: .5, modRate: .2, modDepth: .3, feedbackPan: .5, cutoff: .6, duck: .1, ...o });
const fx = C.fxChainChunk({ slots: [{ type: 9, on: 1 }, { type: 1, on: 1, p: [.2, .3, .4], mix: .5 }, { type: 12, on: 1 }, {}, { type: 8, on: 1 }, {}],
  dubInstances: Array.from({ length: 7 }, (_, i) => dub({ division: i })) });
const slce = C.slicesChunk({ keys: Array.from({ length: 16 }, (_, i) => ({ len: i % 10, pitch: i - 8, start: i, mode: i & 3 })),
  slicefx: Array.from({ length: 16 }, (_, i) => ({ type: i % 8, amount: 5 * i, tone: 100 - i, level: 100 })), pads: { roll_div: [0, 1, 2], half_speed: .5 } });
const patn = (() => { const b = new Uint8Array(272 + 12), v = new DataView(b.buffer); v.setUint32(0, C.PATN_MAGIC, true); v.setUint32(4, 3, true);
  for (let i = 0; i < 16; i++) b[16 + 16 * i + 5] = 0xFF;
  v.setUint16(18, 3, true); b[20] = 2; v.setUint16(24, 0x1111, true); for (let i = 272; i < 284; i++) b[i] = i & 255; return b; })();
const midi = C.makeMidiChunk([{ timeMs: 0, status: 0x90, data1: 60, data2: 100 }, { timeMs: 10, status: 0xC1, data1: 5 },
  { timeMs: 400, status: 0x80, data1: 60, data2: 0, track: 2 }], { durationMs: 1000, loop: true });
const png = Uint8Array.from([0x89, 0x50, 0x4E, 0x47, 13, 10, 26, 10, 0, 0, 0, 13]);
const THEMES = [{ bg: "#000000", panel: "#141a10", text: "#c8c8b4", dim: "#4e5446", hi: "#ffcc1a", mid: "#e8382c", wave: "#2fbf4a", warn: "#ff5a3c", name: "RAGGA" },
  { bg: "#0a0510", panel: "#1e1028", text: "#b49cbe", dim: "#5a4664", hi: "#ff64d2", mid: "#a03cc8", wave: "#ffd166", warn: "#ff5a5a", name: "KATJA" }, { name: "AMBER AGAIN" }];
const layer = { overlay, loopChunk: C.loopChunk(loops, true), shotChunk: C.shotChunk(shots), shotExtChunk: C.shotExtChunk(shots),
  padsChunk: C.padsChunk(C.factoryPads()), keysChunk: C.keysChunk(C.defaultKeys(3, 3)) };
const every = { ...layer, fxchChunk: fx, slceChunk: slce, patnChunk: patn, midiChunk: midi, thumb: png };
const SLOTS = [{ loop_steps: 8, loop_start: 30, bpm: 170, gain_db: -6, pitch: 3, swing: 58, roles: "KSHP-KSHK" }, { loop_steps: 4, gain_db: 12, pitch: -24 }, {}];

/* ---- a .chpk put together by hand, right or wrong ---- */
const enc = new TextEncoder(), u8 = (...p) => Uint8Array.from(p.flatMap((x) => [...x]));
function raw(chunks, { version = 1, n = chunks.length, crc: sum, len, magic = C.CHPK_MAGIC } = {}) {
  const body = u8(...chunks.map(([tag, d, l = d.length]) => { const h = new Uint8Array(8); h.set(enc.encode(tag)); new DataView(h.buffer).setUint32(4, l, true);
    return u8(h, d, new Uint8Array(-d.length & 3)); }));
  const h = new Uint8Array(16), v = new DataView(h.buffer);
  v.setUint32(0, magic, true); v.setUint16(4, version, true); v.setUint16(6, n, true); v.setUint32(8, len ?? body.length, true); v.setUint32(12, sum ?? C.crc32(body), true);
  return u8(h, body);
}
const json = (o) => enc.encode(typeof o === "string" ? o : JSON.stringify(o));
const M = (o) => ["META", json(meta(90, o))];
function rebank(f, img = one) { const b = Uint8Array.from(img), v = new DataView(b.buffer); f(v, b); v.setUint32(12, C.crc32(b.subarray(16, 16 + v.getUint32(8, true))), true); return b; }
const poke = (b, f) => { const c = Uint8Array.from(b); f(new DataView(c.buffer), c); return c; };

/* ---- both: chpk.js reads them too ---- */
const both = (name, bytes, unknown) => { const pk = C.parsePack(bytes); put("both", name + ".chpk", bytes, say(pk, { unknown })); return pk; };
both("one-break", C.buildPack({ meta: meta(1), bank: one }));
both("settings", C.buildPack({ meta: meta(2, { slots: SLOTS }), bank }));
both("themes", C.buildPack({ meta: meta(3, { themes: THEMES }), bank: one }));
both("theme-of-its-own", C.buildPack({ meta: meta(4, { theme: THEMES[1] }), bank: one }));
both("overlay-alone", C.buildPack({ meta: meta(5), bank, overlay }));
both("loops-and-shots", C.buildPack({ meta: meta(6), bank, ...layer }));
const full = both("everything", C.buildPack({ meta: meta(7, { themes: THEMES, slots: SLOTS, author: "Łaurens & Co", author_full: "Łaurens Ünal 🥁 \"& Co\"" }), bank, ...every }));
both("sound-of-1.11", C.buildPack({ meta: meta(8), bank: one, fxchChunk: fx.slice(0, 852), slceChunk: slce }));
both("sixteen-breaks", C.buildPack({ meta: meta(9), bank: C.buildBank(Array.from({ length: 16 }, (_, i) => brk("B" + (i + 1), 90 + 5 * i, 400 + i, 16, 100 + 20 * i))) }));
both("parts-long-gone", raw([M({ name: "OLD ONE" }), ["SCNE", new Uint8Array(8)], ["BANK", one], ["FILL", new Uint8Array(5)], ["GRUV", new Uint8Array(0)]]));
both("from-the-future", raw([["META", json({ requires: { a: [1, 2, { b: null }], c: "}\"]" }, ...meta(91, { name: "Tomorrow", slots: [{ loop_steps: 16, shine: true }] }), zz: -1.5e-3 })],
  ["BANK", one], ["SESS", new Uint8Array(12).fill(7)], ["NEWS", new Uint8Array(3)], ["SESS", new Uint8Array(1)]]), ["SESS", "NEWS", "SESS"]);
both("details-out-of-range", raw([["META", json({ ...meta(92), name: "  hé!! what_a-name. ok ok", author: " ", author_full: "x".repeat(79) + "é" + "y", created: 12.9, theme: { bg: "#FFFFFF", hi: "red", warn: 3, wave: "#abcdeg" },
  slots: [{ loop_steps: 5, loop_start: 99, bpm: 1000, gain_db: -99, pitch: 2.5, swing: 10, roles: "KX" }, null, { bpm: 12.345, swing: 62.5, pitch: -2.5, gain_db: 0.4, roles: "K".repeat(33) }, {}, {}] })], ["BANK", bank]]));
both("details-spelled-out", raw([["META", json(`\t{ "id" : "${ID(93).toUpperCase()}" ,\r\n "name":"\\u0041\\/b\\n\\"c\\"", "author":"a","author_full":"\\ud83e\\udd41 \\u00e9", "created":1e3,"updated":2.5E+2, "slots":[ ] , "theme":{} }\n`)], ["BANK", one]]));

/* ---- both: what an FM-1 is sent for them ---- */
for (const [name, proto] of [["everything", 13], ["everything", 11], ["everything", 10], ["everything", 5], ["everything", 3], ["everything", 2]])
  put("both", `${name}-info${proto}.chim`, C.packImages(C.installImages(full, proto)), say(full, { proto }));
{ const pk = C.parsePack(C.buildPack({ meta: meta(10), bank, shotChunk: C.shotChunk(shots.slice(0, 1)) }));   /* (it gets a map for its black keys) */
  put("both", "shots-no-keys.chim", C.packImages(C.installImages(pk, 13)), say(pk, { proto: 13 })); }
{ const b = C.parsePack(C.buildPack({ meta: meta(11), bank }));
  put("both", "bank-of-1.6.chb", bank, say(b, { proto: 2 }));
  put("both", "breaks-over-two-banks.chim", C.packImages([C.buildBank(b.slots.slice(0, 1)), C.buildBank(b.slots.slice(1))]), say(b, { proto: 2 })); }

/* ---- refused: by both ---- */
const refused = (name, bytes) => {
  try { name.endsWith(".chim") ? C.unpackImages(bytes).forEach((b) => b && C.readBank(b)) : C.parsePack(bytes); } catch (e) { put("refused", name, bytes, null); return; }
  throw new Error(`chpk.js takes ${name}`);
};
const good = C.buildPack({ meta: meta(80), bank: one }), B = ["BANK", one], L = C.loopChunk(loops.slice(1)), S = C.shotChunk(shots);
refused("empty.chpk", new Uint8Array(0));
refused("text.chpk", json("this is no pack, it is a letter"));
refused("header-alone.chpk", good.subarray(0, 12));
refused("cut-short.chpk", good.subarray(0, good.length - 100));
refused("one-bit-wrong.chpk", poke(good, (_, b) => { b[b.length - 50] ^= 4; }));
refused("version-2.chpk", raw([M(), B], { version: 2 }));
refused("no-breaks.chpk", raw([M()]));
refused("no-details.chpk", raw([B]));
refused("two-banks.chpk", raw([M(), B, B]));
refused("more-chunks-than-there-are.chpk", raw([M(), B], { n: 3 }));
refused("chunk-past-the-end.chpk", raw([M(), B, ["NEWS", new Uint8Array(4), 5000]]));
refused("chunk-of-4-gb.chpk", raw([M(), B, ["NEWS", new Uint8Array(4), 0xFFFFFFF8]]));
refused("details-not-json.chpk", raw([["META", json('{"id":"' + ID(1) + '","name":"X",}')], B]));
refused("details-cut.chpk", raw([["META", json(meta(1)).subarray(0, 60)], B]));
refused("details-a-list.chpk", raw([["META", json("[1,2]")], B]));
refused("details-no-id.chpk", raw([["META", json({ name: "X" })], B]));
refused("details-bad-id.chpk", raw([["META", json({ ...meta(1), id: "12345678-1234-1234-1234-12345678901g" })], B]));
refused("details-no-name.chpk", raw([["META", json({ ...meta(1), name: "!?" })], B]));
refused("bank-one-bit-wrong.chpk", raw([M(), ["BANK", poke(one, (_, b) => { b[300] ^= 1; })]]));
refused("bank-no-breaks.chpk", raw([M(), ["BANK", rebank((v) => v.setUint16(6, 0, true))]]));
refused("bank-17-breaks.chpk", raw([M(), ["BANK", rebank((v) => v.setUint16(6, 17, true))]]));
refused("break-past-the-end.chpk", raw([M(), ["BANK", rebank((v) => v.setUint32(16 + 24, 0xFFFFFFF0, true))]]));
refused("break-longer-than-its-data.chpk", raw([M(), ["BANK", rebank((v) => v.setUint32(16 + 20, 90000, true))]]));
refused("break-slices-backwards.chpk", raw([M(), ["BANK", rebank((v) => v.setUint32(16 + 36 + 4 * 5, 10, true))]]));
refused("break-no-slices.chpk", raw([M(), ["BANK", rebank((_, b) => { b[16 + 33] = 0; })]]));
refused("break-rate-0.chpk", raw([M(), ["BANK", rebank((v) => v.setUint32(16 + 16, 0, true))]]));
refused("overlay-cut.chpk", raw([M(), B, ["OVLY", new Uint8Array(15)]]));
refused("loops-5.chpk", raw([M(), B, ["LOOP", poke(L, (v) => v.setUint32(0, 5, true))]]));
refused("loop-past-the-end.chpk", raw([M(), B, ["LOOP", poke(L, (v) => v.setUint32(4 + 32 + 20, L.length - 4, true))]]));
refused("loop-of-an-overlay-not-there.chpk", raw([M(), B, ["LOOP", layer.loopChunk]]));
refused("shot-past-the-end.chpk", raw([M(), B, ["SHOT", poke(S, (v) => v.setUint32(4 + 32 + 20, 0xFFFFFF00, true))]]));
refused("shots-and-their-notes-differ.chpk", raw([M(), B, ["SHOT", C.shotChunk(shots.slice(0, 2))], ["SHEX", layer.shotExtChunk]]));
refused("pads-short.chpk", raw([M(), B, ["PADS", new Uint8Array(600)]]));
refused("fx-short.chpk", raw([M(), B, ["FXCH", new Uint8Array(851)]]));
refused("patterns-no-magic.chpk", raw([M(), B, ["PATN", new Uint8Array(272)]]));
refused("patterns-past-the-end.chpk", raw([M(), B, ["PATN", poke(patn, (v) => v.setUint16(18, 4, true))]]));
refused("midi-backwards.chpk", raw([M(), B, ["MIDI", poke(midi, (v) => v.setUint32(16, 500, true))]]));
refused("picture-no-picture.chpk", raw([M(), B, ["THMB", new Uint8Array(20)]]));
refused("install-cut-short.chim", C.packImages(C.installImages(full, 13)).subarray(0, 4000));
refused("install-version-2.chim", poke(C.packImages([one]), (v) => v.setUint16(4, 2, true)));

/* ---- wider: the format, not the FM-1 ---- */
put("wider", "44100-hz.chpk", raw([M(), ["BANK", C.buildBank([brk("HIGH", 170, 6000, 16, 200, 44100)])]]), null);
put("wider", "twelve-slices.chpk", raw([M(), ["BANK", C.buildBank([brk("TRIPLETS", 170, 3000, 12, 200)])]]), null);
put("wider", "last-slice-short.chpk", raw([M(), ["BANK", rebank((v) => { for (let i = 16; i <= 32; i++) v.setUint32(16 + 36 + 4 * i, 2999, true); })]]), null);
put("wider", "longer-chunks.chpk", raw([M(), B, ["PADS", u8(layer.padsChunk, new Uint8Array(40).fill(9))], ["KMAP", u8(layer.keysChunk, new Uint8Array(4))],
  ["FXCH", u8(fx, new Uint8Array(100).fill(1))], ["SLCE", u8(slce, new Uint8Array(8))]]), null);
console.log(mode === "--check" ? (stale ? `${stale} files differ` : `${count} packs: the same`) : `${count} packs in ${OUT}`);
process.exit(stale ? 1 : 0);
