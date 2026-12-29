import { loadInstrument } from "./kotone.js";
import { at, clamp } from "./midi.js";
import levels from "../../tools/web_levels.json" with { type: "json" };

const lookahead = 0.003;

export class Transport {
  playing = false;
  recording = false;
  offset = 0;
  speed = 1;
  loop = null;
  repeat = "off";
  held = new Map();
  expression = { sustain: 0, modulation: 0, bend: 0 };
  levels = { peak: 0, bass: 0, high: 0 };
  volume = 1;
  muted = false;
  request = 0;

  constructor(onEnd, onError) {
    this.onEnd = onEnd;
    this.onError = onError;
    this.timer = setInterval(() => this.pump(), 32);
  }

  get cycle() {
    if (this.recording) return null;
    if (this.loop) return this.loop;
    return this.repeat === "one" && this.score?.duration >= 0.08 ? [0, this.score.duration] : null;
  }

  position(latency) {
    if (!this.playing) return this.offset;
    const pos = this.offset + Math.max(0, this.context.currentTime - this.start - latency) * this.speed;
    const cycle = this.cycle;
    return cycle && pos >= cycle[1] ? cycle[0] + ((pos - cycle[1]) % (cycle[1] - cycle[0])) : pos;
  }

  get time() {
    return this.position(0);
  }
  get visualTime() {
    return this.position(lookahead + (this.context?.outputLatency || this.context?.baseLatency || 0));
  }

  // Reuse the startup context when the browser requires a user gesture to resume.
  async unlock() {
    if (!this.context) {
      const context = (this.context = new AudioContext({ latencyHint: "interactive" }));
      this.trim = context.createGain();
      this.master = context.createGain();
      this.trim.connect(this.master);
      this.analyser = context.createAnalyser();
      this.analyser.fftSize = 1024;
      this.wave = new Float32Array(this.analyser.fftSize);
      this.bins = new Uint8Array(this.analyser.frequencyBinCount);
      this.analyser.connect(context.destination);
      this.master.gain.value = this.muted ? 0 : this.volume;
    }
    if (this.context.state !== "running") await this.context.resume();
  }

  async install(pack, presetId, values) {
    const token = ++this.request;
    await this.unlock();
    const next = await loadInstrument(this.context, pack, presetId);
    if (token !== this.request) {
      next.dispose();
      return false;
    }
    try {
      for (const c of next.controls) {
        if (Number.isFinite(values?.[c.id])) next.control(c.id, clamp(values[c.id], c.min, c.max));
      }
      // loadInstrument has already registered the processors in this context.
      if (!this.limiter) {
        this.limiter = new AudioWorkletNode(this.context, "kotone-player-limiter", {
          channelCount: 2, channelCountMode: "explicit", outputChannelCount: [2],
          processorOptions: { lookahead },
        });
        this.limiter.onprocessorerror = () => this.onError(Error("Limiter stopped"));
        this.master.connect(this.limiter).connect(this.analyser);
      }
      // Wasm runs without the desktop rack. Its measured trim already includes
      // the channel reference. The user's volume remains independent.
      const db = levels[pack.instrumentId]?.[next.preset.id];
      this.trim.gain.value = Number.isFinite(db) ? 10 ** (db / 20) : 1;
      next.node.connect(this.trim);
    } catch (error) {
      next.dispose();
      throw error;
    }
    const previous = this.synth;
    this.synth = next;
    previous?.dispose();
    next.node.addEventListener("processorerror", () => {
      if (next !== this.synth) return;
      this.offset = this.time;
      this.playing = false;
      this.synth = null;
      this.onError(Error("Audio processor stopped"));
    });
    this.seek(this.time);
    return true;
  }

  setVolume(volume, muted) {
    this.volume = volume;
    this.muted = muted;
    this.master?.gain.setTargetAtTime(muted ? 0 : volume, this.context.currentTime, 0.009);
  }

  measure() {
    const out = this.levels;
    if (!this.analyser) return out;
    this.analyser.getFloatTimeDomainData(this.wave);
    this.analyser.getByteFrequencyData(this.bins);
    let peak = 0,
      bass = 0,
      high = 0;
    for (const x of this.wave) peak = Math.max(peak, Math.abs(x));
    for (let i = 1; i < 6; i++) bass = Math.max(bass, this.bins[i]);
    for (let i = 64; i < 240; i++) high = Math.max(high, this.bins[i]);
    out.peak = Math.max(peak, out.peak * 0.84);
    out.bass = bass / 255;
    out.high = high / 255;
    return out;
  }

  setSpeed(speed) {
    const pos = this.time;
    this.speed = speed;
    if (this.playing) this.seek(pos);
  }

  play() {
    if (this.playing || !this.synth) return;
    this.playing = true;
    const from = this.loop?.[0] ?? 0,
      to = this.loop?.[1] ?? this.score.duration;
    this.seek(!this.recording && (this.offset >= to || this.offset < from) ? from : this.offset);
  }

  pause() {
    this.offset = this.time;
    this.playing = false;
    this.seek(this.offset);
  }

  seek(pos) {
    const cycle = this.cycle;
    if (this.playing && cycle && (pos >= cycle[1] || pos < cycle[0])) pos = cycle[0];
    this.offset = Math.max(0, pos);
    if (!this.synth) return;
    this.synth.reset();
    this.limiter.port.postMessage("reset");
    this.start = this.context.currentTime + 0.025;
    if (this.playing) {
      this.segment(this.offset, this.start);
      this.schedule();
    }
    for (const [key, velocity] of this.held) this.synth.note(key, velocity, undefined, true);
    for (const [type, value] of Object.entries(this.expression)) if (value) this.synth[type](value);
  }

  // Restore the controls, held keys and timing at the start of a new playback segment.
  segment(pos, when) {
    this.base = when - pos / this.speed;
    const { events, notes } = this.score;
    const state = { tempo: 120, sustain: 0, modulation: 0, bend: 0 };
    this.cursor = 0;
    while (this.cursor < events.length && events[this.cursor].sec < pos) {
      const e = events[this.cursor++];
      if (e.type in state) state[e.type] = e.value;
    }
    for (const [type, value] of Object.entries(state))
      this.synth[type](type === "tempo" ? value * this.speed : value, when);
    this.counts = new Uint32Array(128);
    for (const n of notes) {
      if (n.on >= pos) break;
      if (n.off > pos) {
        this.counts[n.key]++;
        this.synth.note(n.key, n.velocity / 127, when);
      }
    }
  }

  // Pre-schedule both sides of a loop boundary. Timer jitter must not lengthen each repeat.
  schedule() {
    const horizon = this.context.currentTime + (document.hidden ? 3 : 0.3);
    const { events } = this.score;
    const cycle = this.cycle;
    for (;;) {
      const end = cycle ? this.base + cycle[1] / this.speed : Infinity;
      while (this.cursor < events.length) {
        const { sec, type, key, value } = events[this.cursor];
        const when = this.base + sec / this.speed;
        if (when >= Math.min(end, horizon)) break;
        this.cursor++;
        if (type === "on") {
          this.counts[key]++;
          this.synth.note(key, value, when);
        } else if (type === "off") {
          if (this.counts[key] && !--this.counts[key]) this.synth.note(key, 0, when);
        } else this.synth[type](type === "tempo" ? value * this.speed : value, when);
      }
      if (end >= horizon) break;
      this.synth.reset(end);
      this.segment(cycle[0], end);
    }
  }

  pump() {
    if (!this.playing) return;
    if (!this.recording && !this.cycle && this.time >= this.score.duration) {
      this.playing = false;
      this.offset = this.score.duration;
      this.synth.sustain(0);
      this.onEnd();
    } else this.schedule();
  }

  input(key, velocity) {
    if (velocity) this.held.set(key, velocity);
    else this.held.delete(key);
    this.synth?.note(key, velocity, undefined, true);
  }

  modulation(type, value) {
    this.expression[type] = value;
    this.synth?.[type](value);
  }

  get pedal() {
    const e = this.playing && at(this.score.pedals, this.visualTime, "sec");
    return Math.max(this.expression.sustain, e?.value || 0);
  }
}
