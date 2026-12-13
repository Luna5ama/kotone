const stateBytes = 4 * 1024 * 1024;
const block = 128;

class KotoneProcessor extends AudioWorkletProcessor {
  constructor({ processorOptions: { module, values } }) {
    super();
    const { memory, __heap_base, kotone_v1 } = new WebAssembly.Instance(module).exports;
    this.render = kotone_v1;
    this.state = Math.ceil(__heap_base.value / 64) * 64;
    this.left = this.state + stateBytes;
    this.right = this.left + block * 4;
    this.params = this.right + block * 4;
    const end = this.params + 128 * 4;
    if (end > memory.buffer.byteLength) {
      memory.grow(Math.ceil((end - memory.buffer.byteLength) / 65536));
    }
    this.dsp = new Uint8Array(memory.buffer, this.state, stateBytes);
    this.dsp.fill(0);
    this.knobs = new Float32Array(memory.buffer, this.params, 128);
    this.knobs.set(values);
    this.l = new Float32Array(memory.buffer, this.left, block);
    this.r = new Float32Array(memory.buffer, this.right, block);
    this.events = [];
    this.live = new Float32Array(128);
    this.sequence = new Float32Array(128);
    this.port.onmessage = ({ data }) => {
      if (data === null) {
        this.closed = true;
        this.port.close();
        return;
      }
      if (data === "reset") {
        // Seeking must discard both lookahead events and ringing voices, but keep the knobs.
        for (const queued of this.events) {
          if (queued.index >= 0 && queued.frame <= currentFrame + block) this.knobs[queued.index] = queued.value;
        }
        this.events.length = 0;
        this.dsp.fill(0);
        this.live.fill(0);
        this.sequence.fill(0);
        return;
      }
      if (data === "flush") {
        this.port.postMessage(true);
        return;
      }
      // Keep arrival order for events at the same sample.
      let index = this.events.length;
      while (index && this.events[index - 1].frame > data.frame) --index;
      this.events.splice(index, 0, data);
    };
  }

  process(inputs, outputs) {
    if (this.closed) return false;
    const left = outputs[0][0], right = outputs[0][1];
    let offset = 0;
    while (offset < left.length) {
      const next = this.events[0];
      if (next && next.frame <= currentFrame + offset) {
        this.events.shift();
        if (next.key === -6) {
          // An in-flight loop repeats on an exact sample. Keep subsequent scheduled events.
          this.dsp.fill(0);
          this.sequence.fill(0);
          for (let key = 0; key < 128; ++key) {
            if (this.live[key]) this.render(this.state, this.left, this.right, 0, sampleRate, this.params,
              key, 440 * 2 ** ((key - 69) / 12), this.live[key]);
          }
        } else if (next.index >= 0) {
          this.knobs[next.index] = next.value;
        } else {
          const hz = next.key < 0 ? 0 : 440 * 2 ** ((next.key - 69) / 12);
          if (next.key >= 0) {
            // A key can be held by both a physical input and the sequencer.
            const own = next.live ? this.live : this.sequence;
            const other = next.live ? this.sequence : this.live;
            // The transport coalesces releases for overlapping notes. Pair each
            // retrigger with a release so FIFO voice allocators cannot get stuck.
            if (next.value && (own[next.key] || other[next.key])) {
              this.render(this.state, this.left, this.right, 0, sampleRate, this.params,
                next.key, hz, 0);
            }
            own[next.key] = next.value;
            if (!next.value && other[next.key]) continue;
          }
          this.render(this.state, this.left, this.right, 0, sampleRate, this.params,
            next.key, hz, next.value);
        }
        continue;
      }
      let n = Math.min(block, left.length - offset);
      if (next) n = Math.min(n, next.frame - currentFrame - offset);
      this.render(this.state, this.left, this.right, n, sampleRate, this.params, -1, 0, 0);
      for (let i = 0; i < n; ++i) {
        left[offset + i] = this.l[i];
        right[offset + i] = this.r[i];
      }
      offset += n;
    }
    return true;
  }
}

registerProcessor("kotone-v1", KotoneProcessor);
