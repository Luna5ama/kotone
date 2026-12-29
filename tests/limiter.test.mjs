import assert from "node:assert/strict";
import test from "node:test";

globalThis.AudioWorkletProcessor = class { port = {}; };
let Limiter;
globalThis.registerProcessor = (name, ctor) => {
  if (name === "kotone-player-limiter") Limiter = ctor;
};
await import("../src/web/processor.js");

const lookahead = 0.003;
const ceiling = 1;
function create(rate) {
  globalThis.sampleRate = rate;
  return new Limiter({ processorOptions: { lookahead } });
}

function process(limiter, left, right, block = 128) {
  const output = [new Float32Array(left.length), new Float32Array(left.length)];
  for (let start = 0; start < left.length; start += block) {
    const slice = channel => channel.subarray(start, start + block);
    limiter.process([[left, right].map(slice)], [output.map(slice)]);
  }
  return output;
}

for (const rate of [44100, 48000, 96000]) {
  const delay = Math.round(rate * lookahead);
  test(rate + " Hz: signal up to full scale passes exactly, reset clears delayed samples", () => {
    const limiter = create(rate);
    const signal = Float32Array.from({ length: 4096 }, (_, i) => Math.sin(i / 16));
    signal[127] = 1;
    signal[128] = -1;
    const [left] = process(limiter, signal, signal);
    assert.deepEqual(left.slice(delay), signal.slice(0, -delay));
    signal.fill(4);
    process(limiter, signal, signal);
    limiter.port.onmessage({ data: "reset" });
    signal.fill(0);
    assert.deepEqual(process(limiter, signal, signal)[0], signal);
  });

  test(rate + " Hz: linked peaks, independent of block boundaries, smooth recovery", () => {
    const l = new Float32Array(Math.round(rate * 0.4)).fill(0.25);
    const r = new Float32Array(l.length).fill(-0.125);
    r[127] = -3;
    l[128] = 2;
    const [a, b] = process(create(rate), l, r);
    assert.deepEqual(process(create(rate), l, r, 73), [a, b]);
    assert.equal(b[127 + delay], -ceiling);
    assert.ok(Math.abs(a[127 + delay] * 12 + b[127 + delay]) < 1e-6);
    assert.ok(Math.abs(a[128 + delay] - ceiling * 2 / 3) < 1e-6);
    for (let i = 130 + delay; i < a.length; i++) {
      assert.ok(a[i] >= a[i - 1] && a[i] - a[i - 1] < 0.0001);
      assert.equal(a[i], -2 * b[i]);
    }
    assert.ok(a.at(-1) > 0.249);
  });

  test(rate + " Hz: repeated peaks and descending overload never exceed ceiling", () => {
    const l = Float32Array.from({ length: rate }, (_, i) => 7 - i / rate * 6);
    const r = Float32Array.from(l, (_, i) => Math.sin(i * 0.031) * (i % 907 < 24 ? 12 : 1));
    for (const channel of process(create(rate), l, r))
      assert.ok(channel.every(x => Math.abs(x) <= ceiling));
  });
}
