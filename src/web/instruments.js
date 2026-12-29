import { readInstrument } from "./kotone.js";
import { clamp } from "./midi.js";
import { $, tr, button, active, element, click, prefs, options, error, toast } from "./ui.js";

export const instruments = KOTONE_INSTRUMENTS;

// Some packages supply paired Chinese and English names in the same field.
function labelFor(name) {
  const pair = /^([\u3400-\u9fff]+)\s{2,}(?:·\s+)?(.+)$/.exec(name);
  return pair ? pair[prefs.language === "zh" ? 1 : 2] : tr(name);
}

const packages = new Map();
function load(index) {
  if (!packages.has(index)) {
    const name = instruments[index][0];
    packages.set(
      index,
      fetch("./" + name + ".kotone")
        .then((response) => {
          if (!response.ok) throw Error(name + " · " + response.status);
          return response.arrayBuffer().then(readInstrument);
        })
        .catch((e) => {
          packages.delete(index);
          throw e;
        }),
    );
  }
  return packages.get(index);
}

export class Rack {
  values = {};
  bank = 0;
  nonce = 0;
  index = 0;

  constructor(audio) {
    this.audio = audio;
    click("compare", () => {
      const old = this.values;
      this.bank = 1 - this.bank;
      this.apply(this.other);
      this.other = old;
    });
    click("reset", () => this.apply(this.preset.values));
    $("preset").onchange = (e) => this.change(this.index, e.target.value, this.pack).catch(error);
  }

  async prepare(index = 0, preset, values) {
    const id = ++this.nonce;
    const pack = await load(index);
    if (this.nonce !== id) return;
    this.populate(pack, index, preset, values);
  }

  async change(index, preset, source) {
    const id = ++this.nonce;
    try {
      await this.audio.unlock();
      const pack = source || (await load(index));
      if (id !== this.nonce) return;
      if (!(await this.audio.install(pack, preset))) return;
      this.populate(pack, index, preset);
      const name = labelFor(this.pack.name);
      const label = labelFor(this.preset.name);
      toast(name === label ? name : name + " · " + label, 1350);
    } finally {
      if (this.preset) $("preset").value = this.preset.id;
    }
  }

  populate(pack, index, id, values = {}) {
    this.index = index;
    this.pack = pack;
    this.preset =
      pack.presets.find((p) => p.id === id) || pack.presets.find((p) => p.id === pack.defaultPreset);
    this.values = { ...this.preset.values };
    for (const c of pack.controls) {
      if (Number.isFinite(values[c.id])) this.values[c.id] = clamp(values[c.id], c.min, c.max);
    }
    this.bank = 0;
    this.other = { ...this.preset.values };
    this.draw();
    this.onChange?.();
  }

  async ready() {
    await this.audio.unlock();
    if (this.audio.synth) return;
    if (!this.pack) throw Error(tr("Loading…"));
    if (!this.pending) {
      this.pending = this.audio
        .install(this.pack, this.preset.id, this.values)
        .finally(() => (this.pending = undefined));
    }
    await this.pending;
  }

  apply(values) {
    this.values = { ...values };
    for (const c of this.pack.controls) if (!c.retired) this.audio.synth?.control(c.id, this.values[c.id]);
    this.draw();
  }

  draw() {
    if (!this.pack) return;
    $("instrumentName").textContent = instruments[this.index]?.[1] ?? labelFor(this.pack.name);
    $("presetName").textContent = labelFor(this.preset.name);
    $("presetName").hidden = $("instrumentName").textContent === $("presetName").textContent;
    options(
      $("preset"),
      this.pack.presets.map((p) => [p.id, labelFor(p.name)]),
      this.preset.id,
    );
    $("instruments").replaceChildren();
    instruments.forEach((item, i) => {
      if (!item) return;
      const [, name, en, zh] = item;
      const b = button(
        $("instruments"),
        name,
        () => this.change(i).catch(error),
        prefs.language === "zh" ? zh : en,
      );
      active(b, i === this.index);
    });
    $("compare").textContent = this.bank ? "A  /  [ B ]" : "[ A ]  /  B";
    $("knobs").replaceChildren();
    for (const c of this.pack.controls) if (!c.retired) this.dial(c);
  }

  dial(c) {
    const el = element("div", null, $("knobs"));
    el.className = "knob";
    const dial = element("div", null, el);
    dial.className = "dial";
    dial.tabIndex = 0;
    const label = prefs.language === "zh" && c.id === "decay" && c.name === "Sustain" ? "延音" : labelFor(c.name);
    dial.setAttribute("role", "slider");
    dial.setAttribute("aria-label", label);
    dial.setAttribute("aria-valuemin", c.min);
    dial.setAttribute("aria-valuemax", c.max);
    dial.title = c.description || label;
    element("span", label + (c.unit ? " · " + c.unit : ""), el);
    const input = element(c.steps ? "select" : "input", null, el);
    input.setAttribute("aria-label", label);
    if (c.steps) options(input, c.steps.map((name, i) => [c.min + i, name]));
    else Object.assign(input, { type: "number", min: c.min, max: c.max, step: "any" });
    const fraction = (value) =>
      c.curve === "log" ? Math.log(value / c.min) / Math.log(c.max / c.min) : (value - c.min) / (c.max - c.min);
    const update = (value, send = true) => {
      if (!Number.isFinite(value)) value = this.values[c.id];
      value = clamp(value, c.min, c.max);
      if (c.steps) value = Math.round(value);
      this.values[c.id] = value;
      dial.style.setProperty("--angle", fraction(value) * 270 + "deg");
      input.value = Number(value.toPrecision(6));
      dial.setAttribute("aria-valuenow", input.value);
      if (c.steps) dial.setAttribute("aria-valuetext", c.steps[value - c.min]);
      if (send) this.audio.synth?.control(c.id, value);
    };
    const slide = (f) => update(c.curve === "log" ? c.min * (c.max / c.min) ** f : c.min + f * (c.max - c.min));
    dial.onpointerdown = (e) => {
      dial.setPointerCapture(e.pointerId);
      const start = fraction(this.values[c.id]);
      dial.onpointermove = (p) =>
        slide(clamp(start + (e.clientY - p.clientY) / (p.shiftKey ? 1100 : 155), 0, 1));
    };
    dial.onlostpointercapture = () => (dial.onpointermove = null);
    dial.ondblclick = () => update(this.preset.values[c.id]);
    dial.onkeydown = (e) => {
      if (!e.key.startsWith("Arrow")) return;
      e.preventDefault();
      const step = c.steps ? 1 / (c.max - c.min) : e.shiftKey ? 0.001 : 0.01;
      slide(fraction(this.values[c.id]) + (["ArrowUp", "ArrowRight"].includes(e.key) ? step : -step));
    };
    input.onchange = () => update(Number(input.value || NaN));
    input.onkeydown = (e) => {
      if (e.key === "Enter") input.blur();
    };
    update(this.values[c.id], false);
  }
}
