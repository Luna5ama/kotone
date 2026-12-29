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

// Keep the browser SDK standalone. Read the ZIP32 directory once, then
// inflate only the manifest and the Wasm selected by the caller.
const archives = new WeakMap();
const crcTable = Uint32Array.from({ length: 256 }, (_, n) => {
  for (let i = 0; i < 8; i++) n = (n >>> 1) ^ ((n & 1) ? 0xedb88320 : 0);
  return n;
});

export async function readInstrument(source) {
  if (typeof source === "string") return JSON.parse(source);
  if (!(source instanceof ArrayBuffer || source instanceof Uint8Array)) return source;
  const bytes = source instanceof Uint8Array ? source : new Uint8Array(source);
  const text = new TextDecoder("utf-8", { fatal: true });
  if (bytes[0] !== 80 || bytes[1] !== 75) return JSON.parse(text.decode(bytes));
  const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.length);
  const u16 = i => view.getUint16(i, true);
  const u32 = i => view.getUint32(i, true);
  const valid = ok => check(ok, "Invalid Kotone ZIP");
  const limit = 64 * 1024 * 1024;
  valid(bytes.length <= limit);
  let end = bytes.length - 22;
  const first = Math.max(0, end - 65535);
  while (end >= first && (u32(end) !== 0x06054b50 || end + 22 + u16(end + 20) !== bytes.length)) end--;
  valid(end >= first && u32(end + 4) === 0);
  const count = u16(end + 10);
  let pos = u32(end + 16), total = 0;
  valid(count <= 4096 && pos + u32(end + 12) === end);
  const entries = new Map();
  for (let i = 0; i < count; i++) {
    valid(pos + 46 <= end && u32(pos) === 0x02014b50 && !(u16(pos + 8) & 1));
    const method = u16(pos + 10), crc = u32(pos + 16);
    const length = u32(pos + 20), size = u32(pos + 24), offset = u32(pos + 42);
    const name = text.decode(bytes.subarray(pos + 46, pos + 46 + u16(pos + 28)));
    pos += 46 + u16(pos + 28) + u16(pos + 30) + u16(pos + 32);
    total += size;
    valid(total <= limit && !entries.has(name) && (method === 0 || method === 8));
    entries.set(name, async () => {
      valid(u32(offset) === 0x04034b50 && u16(offset + 8) === method);
      const start = offset + 30 + u16(offset + 26) + u16(offset + 28);
      valid(start + length <= u32(end + 16));
      const compressed = bytes.subarray(start, start + length);
      let out = compressed;
      if (method === 8) {
        out = new Uint8Array(size);
        const stream = new Blob([compressed]).stream().pipeThrough(new DecompressionStream("deflate-raw"));
        const reader = stream.getReader();
        let used = 0;
        for (;;) {
          const { value, done } = await reader.read();
          if (done) break;
          if (used + value.length > size) {
            await reader.cancel();
            throw new Error("Oversized Kotone entry");
          }
          out.set(value, used);
          used += value.length;
        }
        valid(used === size);
      }
      valid(out.length === size);
      let sum = -1;
      for (const b of out) sum = crcTable[(sum ^ b) & 255] ^ (sum >>> 8);
      valid((~sum >>> 0) === crc);
      return out;
    });
  }
  valid(pos === end && entries.has("manifest.json"));
  const pack = JSON.parse(text.decode(await entries.get("manifest.json")()));
  valid(pack.containerVersion === 1);
  archives.set(pack, entries);
  return pack;
}

export async function wasmBytes(pack, id) {
  const ref = pack.modules[id].wasm;
  const entries = archives.get(pack);
  if (!entries) return decode(ref);
  check(ref.startsWith("modules/") && entries.has(ref), "Missing Wasm for " + id);
  return entries.get(ref)();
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
  const pack = await readInstrument(source);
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
    return controls[i].retired ? 0 : preset.values[id];
  });

  const module = await WebAssembly.compile(await wasmBytes(pack, preset.structure));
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
    node, name: pack.name, controls: controls.filter(c => !c.retired), presets, preset,
    note(key, velocity, when, live = false) {
      check(Number.isInteger(key) && inRange(key, 0, 127) && inRange(velocity, 0, 1),
        "Invalid note");
      send(when, key, velocity, -1, live);
    },
    control(id, value, when) {
      const index = indices.get(id);
      check(index !== undefined && !controls[index].retired &&
        inRange(value, controls[index].min, controls[index].max),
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
