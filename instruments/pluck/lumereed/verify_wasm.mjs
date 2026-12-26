import { readInstrument, wasmBytes } from "../../../src/web/kotone.js";
// Standalone ABI test. The only input is the shipped .kotone file.
import { readFileSync } from "node:fs";
import assert from "node:assert/strict";

const pack = await readInstrument(readFileSync(process.argv[2]));
const preset = pack.presets.find((p) => p.id === pack.defaultPreset);
const bytes = await wasmBytes(pack, preset.structure);
const module = new WebAssembly.Module(bytes);
assert.deepEqual(WebAssembly.Module.imports(module), []);
const { kotone_v1: call, memory, __heap_base: base } = new WebAssembly.Instance(module).exports;
const state = (Number(base) + 63) & -64;
const left = state + 4194304, right = left + 4096 * 4, params = right + 4096 * 4;
memory.grow(Math.max(0, Math.ceil((params + 512 - memory.buffer.byteLength) / 65536)));
const arena = new Uint8Array(memory.buffer, state, 4194304);
const controls = new Float32Array(memory.buffer, params, pack.controls.length);
const l = new Float32Array(memory.buffer, left, 4096);
const r = new Float32Array(memory.buffer, right, 4096);
let rate = 48000;
const hz = (k) => 440 * 2 ** ((k - 69) / 12);
function reset(knobs = {}, bank = preset) {
  arena.fill(0);
  pack.controls.forEach((c, j) => { controls[j] = knobs[c.id] ?? bank.values[c.id]; });
}
function send(k, v) { call(state, left, right, 0, rate, params, k, k < 0 ? 0 : hz(k), v); }
function audio(n) {
  let result = new Float32Array(n);
  for (let i = 0; i < n; i += l.length) {
    let block = Math.min(n - i, l.length);
    call(state, left, right, block, rate, params, -1, 0, 0);
    for (let j = 0; j < block; j++) {
      if (!(Math.abs(l[j]) < 1 && Math.abs(r[j]) < 1)) throw new Error("Invalid output");
      result[i + j] = (l[j] + r[j]) * 0.5;
    }
  }
  return result;
}
function db(x) {
  let sum = 0;
  for (const v of x) sum += v * v;
  return 10 * Math.log10(sum / x.length + 1e-24);
}
function frequency(x) {
  const crossings = [];
  for (let j = 1; j < x.length; j++) {
    if (x[j-1] <= 0 && x[j] > 0) crossings.push(j - x[j] / (x[j] - x[j-1]));
  }
  return (crossings.length - 1) * rate / (crossings.at(-1) - crossings[0]);
}
const report = {bytes:bytes.length,imports:0};
reset();
assert.equal(db(audio(rate / 10)), -240);
const tuning = [];
for (rate of [44100,48000,96000,192000]) {
  reset({ glow:0, wood:0, room:0, ring:89 });
  send(69,0.62);
  audio(rate);
  for (const bend of [0,1,-1,0]) {
    send(-3, bend);
    audio(Math.round(rate*.085));
    const f = frequency(audio(Math.round(rate*.35)));
    const cents = 1200 * Math.log2(f/440) - bend * 200;
    assert(Math.abs(cents) < 0.45, "Bend tuning " + cents);
    tuning.push({rate, bend, hz:+f.toFixed(4), cents:+cents.toFixed(4)});
  }
}
report.tuning = tuning;
rate = 48000;
const velocity = [];
for (let k=21;k<=108;++k) {
  const levels = [];
  for (let v=1; v<=127; ++v) {
    reset();
    send(k,v/127);
    levels.push(db(audio(6144)));
  }
  let worst = 0, from = 0;
  for (let i=1; i<levels.length; ++i) {
    const delta = levels[i]-levels[i-1];
    if (delta < worst) { worst = delta; from = i; }
  }
  assert(levels[0]>-110 && levels[126]>levels[0]+25);
  velocity.push({key:k,soft:+levels[0].toFixed(3),maxTouch:+levels[126].toFixed(3),
                 worstDip:+worst.toFixed(4),from});
}
report.velocity = velocity;
assert(velocity.length === 88 && velocity.every(row => row.worstDip >= -0.10));
reset({ring:100,glow:100,room:100,drift:100,lift:100});
send(-2,1);send(-5,1);
for(let j=0;j<18;++j) send(24+4*j,1);
audio(rate);
for(let j=0;j<18;++j) send(24+4*j,0);
let sustain=[];
for(let s=0;s<48;s+=4) sustain.push(+db(audio(rate*4)).toFixed(2));
report.sustain4s = sustain;
assert(sustain.at(-1)<-85);
send(-5,0);
audio(rate*5);
assert(db(audio(rate)) < -145);
console.log(JSON.stringify(report,null,2));
