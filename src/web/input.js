import { blank, clamp, controlPoint } from "./midi.js";
import { $, click, prefs, put, range, tr, active, error, toast, options, button } from "./ui.js";

const letters = "AWSEDFTGYHUJKOLP";
const solids = [1, 3, 6, 8, 10, 13, 15];

export class Input {
  sources = new Map();
  octave = 4;
  pointers = new Map();
  take = null;
  midi = null;

  constructor(app) {
    this.app = app;
    app.input = this;
    this.buttons = Array.from(letters, (letter, i) => {
      const b = button($("typing"), letter, () => {});
      if (solids.includes(i)) b.className = "black";
      b.onpointerdown = (e) => {
        b.setPointerCapture(e.pointerId);
        this.press("type" + i, this.base + i);
      };
      b.onlostpointercapture = () => this.release("type" + i);
      return b;
    });
    click("octDown", () => this.transpose(-1));
    click("octUp", () => this.transpose(1));
    $("velocity").oninput = () => {
      $("vel").textContent = $("velocity").value;
      range($("velocity"));
    };
    $("velocity").oninput();
    click("connect", () => this.connect().catch(error));
    click("panic", () => {
      this.silence();
      app.audio.pause();
      if (this.take) this.stop();
      app.sync();
    });
    click("recordNew", () => this.record(true).catch(error));
    click("overdub", () => this.record(false).catch(error));
    $("devices").onchange = () => this.listen();
    window.addEventListener("keyup", (e) => {
      this.release(e.code);
      if (e.key === "Shift" && !e.shiftKey && app.audio.expression.sustain) this.control("sustain", 0);
    });
    window.addEventListener("blur", () => this.silence());
    if (app.stage) this.bindCanvas(app.stage);
  }

  get base() {
    return 12 * (this.octave + 1);
  }

  transpose(delta) {
    this.octave = clamp(this.octave + delta, 0, 8);
    $("octave").textContent = this.octave;
  }

  key(e) {
    if (e.altKey) return;
    if (e.code === "KeyZ") return this.transpose(-1);
    if (e.code === "KeyX") return this.transpose(1);
    if (e.key === "Shift" && !this.app.editing) return this.control("sustain", 127);
    const index = letters.indexOf(e.code.replace(/^Key/, ""));
    if (index < 0) return;
    e.preventDefault();
    this.press(e.code, this.base + index);
  }

  press(source, key, velocity = +$("velocity").value, channel = 0) {
    if (key < 0 || key > 127 || this.sources.get(source)?.key === key) return;
    this.release(source);
    const { audio, rack, stage } = this.app;
    const voice = { key, velocity, channel };
    this.sources.set(source, voice);
    activeKey(this, key, true);
    if (stage && !audio.playing && !source.startsWith("ptr") && source !== "roll") stage.liveView = true;
    stage?.note(key, velocity / 127);
    if (this.take) {
      voice.note = { tick: audio.score.ticks(audio.time), key, velocity, track: this.take.track, channel };
    }
    if (audio.synth && audio.context.state === "running") audio.input(key, velocity / 127);
    else
      rack
        .ready()
        .then(() => {
          // Retain an audible attack even when the key was released during Wasm compilation.
          if (this.sources.get(source) === voice) audio.input(key, velocity / 127);
          else if (!audio.held.has(key)) {
            audio.synth?.note(key, velocity / 127);
            audio.synth?.note(key, 0, audio.context.currentTime + 0.09);
          }
        })
        .catch(error);
  }

  release(source) {
    const voice = this.sources.get(source);
    if (!voice) return;
    const { audio, stage } = this.app;
    const { key, note } = voice;
    this.sources.delete(source);
    if (note && this.take) {
      note.end = Math.max(note.tick + 1, audio.score.ticks(audio.time));
      this.app.song.notes.push(note);
    }
    if (![...this.sources.values()].some((v) => v.key === key)) {
      stage?.note(key, 0);
      audio.input(key, 0);
      activeKey(this, key, false);
    }
  }

  control(type, value, channel = 0) {
    const { audio, song } = this.app;
    audio.modulation(type, value / (type === "bend" ? 8192 : 127));
    if (this.take)
      song.events.push(controlPoint(type, audio.score.ticks(audio.time), value, channel, this.take.track));
  }

  silence() {
    for (const source of this.sources.keys()) this.release(source);
    for (const [type, value] of Object.entries(this.app.audio.expression)) if (value) this.control(type, 0);
    this.pointers.clear();
  }

  async connect() {
    if (!navigator.requestMIDIAccess) return toast(tr("Web MIDI unavailable"));
    await this.app.rack.ready();
    this.midi = await navigator.requestMIDIAccess({ sysex: false });
    this.midi.onstatechange = () => this.devices();
    this.devices();
  }

  devices() {
    const ports = [...this.midi.inputs.values()].filter((p) => p.state !== "disconnected");
    const id =
      ports.find((p) => p.id === $("devices").value)?.id ??
      (ports.length === 1 && !this.port ? ports[0].id : "");
    $("devices").hidden = !ports.length;
    if (!ports.length) toast(tr("No MIDI inputs"));
    options(
      $("devices"),
      [["", tr("MIDI device")], ...ports.map((p) => [p.id, p.name || p.manufacturer || p.id])],
      id,
    );
    this.listen();
  }

  listen() {
    const next = this.midi.inputs.get($("devices").value);
    if (next === this.port) return;
    if (this.port) {
      this.port.onmidimessage = null;
      this.port.close?.().catch(error);
      this.silence();
    }
    this.port = next;
    if (this.port && this.app.stage && !this.app.audio.playing) this.app.stage.liveView = true;
    if (this.port)
      this.port.onmidimessage = ({ data: [status, a, b] }) => {
        const channel = status & 15,
          kind = status >> 4,
          source = "midi" + channel + "-" + a;
        if (kind === 9 && b) this.press(source, a, b, channel);
        else if (kind === 8 || kind === 9) this.release(source);
        else if (kind === 11 && a === 64) this.control("sustain", b, channel);
        else if (kind === 11 && a === 1) this.control("modulation", b, channel);
        else if (kind === 14) this.control("bend", a + (b << 7) - 8192, channel);
        else if (kind === 11 && (a === 120 || a === 123)) this.silence();
      };
  }

  async record(fresh) {
    const { audio, rack } = this.app;
    await rack.ready();
    this.silence();
    audio.pause();
    if (fresh) this.app.setSong(blank(tr("Recording")));
    this.app.clearLoop();
    this.app.checkpoint();
    const song = this.app.song;
    const track = song.format === 0 && !song.notes.length ? 0 : song.ends.length;
    if (track) {
      song.format = 1;
      song.ends.push(0);
    }
    this.take = { track, start: audio.time };
    audio.recording = true;
    audio.play();
    this.app.show();
    this.app.sync();
  }

  stop() {
    if (!this.take) return;
    const { audio, song } = this.app;
    this.silence();
    audio.pause();
    const start = this.take.start;
    song.ends[this.take.track] = audio.score.ticks(audio.time);
    audio.recording = false;
    this.take = null;
    this.app.changed();
    audio.seek(start);
    this.app.saveDraft();
  }

  bindCanvas(stage) {
    const c = stage.canvas;
    const remember = () => {
      if (prefs.camera !== "free") return;
      prefs.pose = { yaw: stage.yaw, pitch: stage.pitch, zoom: stage.zoom, aim: stage.aim || 0 };
      put("settings", prefs);
    };
    const free = () => {
      if (prefs.camera === "free" && !prefs.stable && !prefs.reduce && !stage.liveView) return;
      stage.liveView = false;
      prefs.camera = "free";
      prefs.stable = prefs.reduce = false;
      this.app.settings();
    };
    c.onpointerdown = (e) => {
      if (e.button !== 0) return;
      c.setPointerCapture(e.pointerId);
      const key = stage.pick(e.clientX, e.clientY);
      this.pointers.set(e.pointerId, { x: e.clientX, y: e.clientY, piano: key !== undefined });
      if (key !== undefined) this.press("ptr" + e.pointerId, key);
    };
    c.onpointermove = (e) => {
      const p = this.pointers.get(e.pointerId);
      if (!p) return;
      if (p.piano) {
        const key = stage.pick(e.clientX, e.clientY);
        if (key === undefined) this.release("ptr" + e.pointerId);
        else this.press("ptr" + e.pointerId, key);
      } else if (!this.app.audio.recording) {
        if (!p.dragging && Math.hypot(e.clientX - p.x, e.clientY - p.y) < 6) return;
        p.dragging = true;
        free();
        stage.yaw -= (e.clientX - p.x) * 0.006;
        stage.pitch = clamp(stage.pitch + (e.clientY - p.y) * 0.005, 0.08, 1.565);
      }
      p.x = e.clientX;
      p.y = e.clientY;
    };
    c.onpointerup = (e) => {
      const p = this.pointers.get(e.pointerId);
      if (e.isPrimary && p && !p.piano && !p.dragging && Math.hypot(e.clientX - p.x, e.clientY - p.y) < 6)
        this.app.startFromBackground();
    };
    c.onlostpointercapture = (e) => {
      this.pointers.delete(e.pointerId);
      this.release("ptr" + e.pointerId);
      remember();
    };
    c.onwheel = (e) => {
      e.preventDefault();
      if (this.app.audio.recording) return;
      free();
      stage.zoom = clamp(stage.zoom * Math.exp(clamp(e.deltaY, -150, 150) * 0.0016), 0.3, 2);
      remember();
    };
  }
}

function activeKey(input, key, on) {
  const keyButton = input.buttons[key - input.base];
  if (keyButton) active(keyButton, on);
}
