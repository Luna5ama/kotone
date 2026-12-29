import { readFileSync, writeFileSync } from "node:fs";
import { readInstrument, wasmBytes } from "../src/web/kotone.js";

// Feed the shipped worklet the same event frames as the desktop loudness check.
globalThis.sampleRate = 48000;
globalThis.AudioWorkletProcessor = class { port = {}; };
const processors = {};
globalThis.registerProcessor = (name, ctor) => processors[name] = ctor;
await import("../src/web/processor.js");

for (const {path, key, output, levels} of JSON.parse(readFileSync(0, "utf8"))) {
  const pack = await readInstrument(readFileSync(path));
  const stereo = new Float32Array(3 * sampleRate * 2);
  const channels = [new Float32Array(128), new Float32Array(128)];
  for (const [index, preset] of pack.presets.entries()) {
    const module = await WebAssembly.compile(await wasmBytes(pack, preset.structure));
    const values = pack.controls.map(c => c.retired ? 0 : preset.values[c.id]);
    const synth = new processors["kotone-v1"]({ processorOptions: { module, values } });
    const limiter = levels && new processors["kotone-player-limiter"]({ processorOptions: { lookahead: 0.003 } });
    const gain = levels ? 10 ** (levels[preset.id] / 20) : 1;
    synth.port.onmessage({ data: { frame: 0, key, value: 100 / 127 } });
    synth.port.onmessage({ data: { frame: 2 * sampleRate, key, value: 0 } });
    for (globalThis.currentFrame = 0; currentFrame < 3 * sampleRate; globalThis.currentFrame += 128) {
      synth.process([], [channels]);
      if (limiter) {
        for (const channel of channels)
          for (let i = 0; i < 128; ++i) channel[i] *= gain;
        limiter.process([channels], [channels]);
      }
      for (let i = 0; i < 128; ++i) {
        stereo[2 * (currentFrame + i)] = channels[0][i];
        stereo[2 * (currentFrame + i) + 1] = channels[1][i];
      }
    }
    writeFileSync(output + index, stereo);
  }
}
