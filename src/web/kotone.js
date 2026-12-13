const processors = new WeakMap();

function install(context) {
  if (!context.audioWorklet) throw new Error("AudioWorklet requires HTTPS or localhost");
  if (!processors.has(context)) {
    const url = new URL("./processor.js", import.meta.url);
    processors.set(context, context.audioWorklet.addModule(url).catch(error => {
      processors.delete(context);
      throw error;
    }));
  }
  return processors.get(context);
}

function check(condition, message) {
  if (!condition) throw new TypeError(message);
}

function inRange(value, min, max) {
  return Number.isFinite(value) && value >= min && value <= max;
}

function decode(hex) {
  check(typeof hex === "string" && hex.startsWith("0061736d01000000") &&
    hex.length % 2 === 0 && !/[^0-9a-f]/i.test(hex), "Invalid Kotone Wasm payload");
  const bytes = new Uint8Array(hex.length / 2);
  for (let i = 0; i < bytes.length; ++i) {
    bytes[i] = parseInt(hex.slice(2 * i, 2 * i + 2), 16);
  }
  return bytes;
}

// A loaded preset owns one Wasm instance. The caller owns the audio graph.
export async function loadInstrument(context, source, presetId) {
  const pack = typeof source === "string" ? JSON.parse(source) : source;
  check(pack?.formatVersion === 2 && pack.dsp?.abiVersion === 1, "Unsupported Kotone package");
  const { controls, presets, structures, modules } = pack;
  check(Array.isArray(controls) && controls.length <= 128 && Array.isArray(presets) &&
    Array.isArray(structures) && structures.length > 0, "Invalid Kotone manifest");
  for (const { id } of structures) {
    check(typeof modules?.[id]?.wasm === "string" && modules[id].wasm.length > 0,
      "Missing Wasm for " + id);
  }
  const preset = presets.find(p => p.id === (presetId ?? pack.defaultPreset));
  check(preset && structures.some(s => s.id === preset.structure), "Unknown Kotone preset or structure");
  const indices = new Map();
  const values = controls.map(({ id, min, max, curve }, i) => {
    check(typeof id === "string" && !indices.has(id) && Number.isFinite(min) &&
      Number.isFinite(max) && min < max && (curve !== "log" || min > 0) &&
      inRange(preset.values?.[id], min, max), "Invalid control " + id);
    indices.set(id, i);
    return preset.values[id];
  });

  const module = await WebAssembly.compile(decode(modules[preset.structure].wasm));
  const exports = WebAssembly.Module.exports(module);
  check(WebAssembly.Module.imports(module).length === 0 &&
    exports.some(e => e.kind === "function" && e.name === "kotone_v1") &&
    exports.some(e => e.kind === "memory" && e.name === "memory") &&
    exports.some(e => e.kind === "global" && e.name === "__heap_base"), "Invalid Kotone Wasm ABI");
  await install(context);
  const node = new AudioWorkletNode(context, "kotone-v1", {
    numberOfInputs: 0, numberOfOutputs: 1, outputChannelCount: [2],
    processorOptions: { module, values }
  });

  let closed = false;
  const pending = [];
  function dispose() {
    if (closed) return;
    closed = true;
    node.disconnect();
    node.port.postMessage(null);
    node.port.close();
    for (const { reject } of pending) reject(new Error("Kotone processor stopped"));
    pending.length = 0;
  }
  // Offline rendering may finish before the worklet receives queued events.
  function flush() {
    check(!closed, "Kotone instrument has been disposed");
    return new Promise((resolve, reject) => {
      pending.push({ resolve, reject });
      node.port.postMessage("flush");
    });
  }
  node.port.onmessage = () => pending.shift()?.resolve();
  node.addEventListener("processorerror", dispose);
  await flush();

  function send(when, key, value, index = -1, live = false) {
    check(!closed, "Kotone instrument has been disposed");
    const frame = Math.round((when ?? context.currentTime) * context.sampleRate);
    check(Number.isSafeInteger(frame) && frame >= 0, "Invalid event time");
    node.port.postMessage({ frame, key, value, index, live });
  }

  return {
    node, name: pack.name, controls, presets, preset,
    note(key, velocity, when, live = false) {
      check(Number.isInteger(key) && inRange(key, 0, 127) && inRange(velocity, 0, 1),
        "Invalid note");
      send(when, key, velocity, -1, live);
    },
    control(id, value, when) {
      const index = indices.get(id);
      check(index !== undefined && inRange(value, controls[index].min, controls[index].max),
        "Invalid control " + id);
      send(when, -1, value, index);
    },
    sustain(value, when) {
      check(inRange(value, 0, 1), "Invalid sustain");
      send(when, -5, value);
    },
    modulation(value, when) {
      check(inRange(value, 0, 1), "Invalid modulation");
      send(when, -2, value);
    },
    bend(value, when) {
      check(inRange(value, -1, 1), "Invalid bend");
      send(when, -3, value);
    },
    tempo(bpm, when) {
      check(Number.isFinite(bpm) && bpm > 0, "Invalid tempo");
      send(when, -4, bpm);
    },
    reset(when) {
      check(!closed, "Kotone instrument has been disposed");
      if (when == null) node.port.postMessage("reset");
      else send(when, -6, 0);
    },
    flush,
    dispose
  };
}
