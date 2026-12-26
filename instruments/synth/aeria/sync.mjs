import { readInstrument, wasmBytes } from "../../../src/web/kotone.js";
// Exercise the actual portable module, including tempo events and note offsets.
import assert from "node:assert/strict";
import { readFileSync } from "node:fs";

const data = await readInstrument(readFileSync(process.argv[2]));
const mod = new WebAssembly.Module(await wasmBytes(data, "aeria"));
assert.deepEqual(WebAssembly.Module.imports(mod), []);
const { memory, __heap_base, kotone_v1: render } = new WebAssembly.Instance(mod).exports;
const base = (+__heap_base + 63) & -64;
const size = 4194304;
const params = base + size, l = params + 512, r = l + 4096;
memory.grow(Math.ceil((r + 4096) / 65536));
const state = new Uint8Array(memory.buffer, base, size);
const knobs = new Float32Array(memory.buffer, params, data.controls.length);
const left = new Float32Array(memory.buffer, l, 1024);
const right = new Float32Array(memory.buffer, r, 1024);

function init(patch) {
  state.fill(0);
  const controls = { ...data.presets[0].values, ...patch };
  data.controls.forEach((c, j) => (knobs[j] = controls[c.id]));
}
function event(key, value, rate) {
  render(base, l, r, 0, rate, params, key, key < 0 ? 0 : 440 * 2 ** ((key - 69) / 12), value);
}
function read(rate, n, block = 127) {
  const y = new Float32Array(n);
  for (let pos = 0; pos < n; pos += block) {
    const k = Math.min(n - pos, block);
    render(base, l, r, k, rate, params, -1, 0, 0);
    for (let i = 0; i < k; ++i) {
      if (!(Math.abs(left[i]) < 0.944 && Math.abs(right[i]) < 0.944)) throw Error("Invalid output");
      y[pos+i] = left[i] ** 2 + right[i] ** 2;
    }
  }
  return y;
}
function note(rate, tempo, sync, stop, beats, dynamic, block) {
  init({ stop, space: 0, sync, rise: 785 });
  if (tempo) event(-4, tempo, rate);
  event(71, 0.74, rate);
  if (dynamic) {
    read(rate, rate / 2, block);
    event(-4, 150, rate);
  }
  return read(rate, Math.ceil((beats + 0.16) * rate), block);
}
const cases = [];
for (const rate of [44100, 48000, 96000, 192000]) {
  for (const [tempo, sync, seconds, dynamic] of [
    [0, 4, 180 / 128, false], [93, 4, 180 / 93, false], [160, 1, 30 / 160, false],
    [130, 0, 0.785, false], [120, 4, 0.8, true],
  ]) {
    // During the last case the first beat takes 0.5 s; two more at 150 BPM.
    const natural = note(rate, tempo, sync, 0, seconds, dynamic, 31);
    const cut = note(rate, tempo, sync, 1, seconds, dynamic, 256);
    const index = cut.findIndex((v, i) => v !== natural[i]);
    assert.ok(Math.abs(index - rate * seconds) < 1.5, JSON.stringify({rate, tempo, index, seconds}));
    assert.ok(cut.subarray(-Math.floor(rate * 0.05)).every(v => v === 0));
    assert.ok(natural.at(-1) > 0);
    cases.push({rate, tempo, sync, dynamic, releaseFrame: index});
  }
}
init({ stop: 0, release: 400, space: 0, sync: 0, rise: 58 });
event(61, 0.85, 48000);
event(-5, 1, 48000);
read(48000, 3000);
event(61, 0, 48000);
assert(read(48000, 48000).at(-1) > 0);
event(-5, 0, 48000);
assert.equal(read(48000, 48000).at(-1), 0);
init({ sync: 0, rise: 90, space: 0 });
event(69, 0.8, 48000);
for (const bend of [0, 1, -1]) {
  event(-3, bend, 48000);
  read(48000, 4800);
  const n = 1024;
  read(48000, n, n);
  let top = 0, hz = 0;
  for (let f = 350; f < 540; f++) {
    let a = 0, b = 0;
    for (let j = 0; j < n; ++j) {
      const p = 2 * Math.PI * j * f / 48000;
      a += Math.cos(p) * left[j]; b += Math.sin(p) * left[j];
    }
    if (a*a + b*b > top) { top = a*a + b*b; hz = f; }
  }
  assert(Math.abs(hz - 440 * 2 ** (bend / 6)) < 18, "Pitch wheel " + hz);
}
console.log(JSON.stringify({ tempo: cases, pedal: true, bend: true }, null, 2));
