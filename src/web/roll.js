import { clamp, isBlack, at, controller, controlPoint } from "./midi.js";
import { $, active, click, all, prefs } from "./ui.js";

const left = 51,
  top = 29;
const names = ["C", "C♯", "D", "D♯", "E", "F", "F♯", "G", "G♯", "A", "A♯", "B"];
const pitch = (key) => names[key % 12] + (Math.floor(key / 12) - 1);

export class Roll {
  selected = new Set();
  tool = "pencil";
  origin = 0;
  px = 67;
  row = 13;
  highest = 86;
  dirty = true;
  following = true;

  constructor(app) {
    this.app = app;
    const canvas = (this.canvas = $("roll"));
    this.g = canvas.getContext("2d");
    new ResizeObserver(() => this.resize()).observe(canvas);
    canvas.oncontextmenu = (e) => e.preventDefault();
    canvas.onpointerdown = (e) => this.down(e);
    canvas.onpointermove = (e) => this.move(e);
    canvas.onpointerup = canvas.onpointercancel = () => this.up();
    canvas.addEventListener(
      "wheel",
      (e) => {
        e.preventDefault();
        if (e.ctrlKey || e.metaKey) this.zoom(e.deltaY < 0 ? 1.2 : 1 / 1.2, e.offsetX);
        else if (e.altKey) {
          const key = this.key(e.offsetY);
          this.row = clamp(this.row - Math.sign(e.deltaY), 6, 32);
          this.highest = key + Math.floor((e.offsetY - top) / this.row);
        } else {
          this.origin += (e.deltaX + (e.shiftKey ? e.deltaY : 0)) / this.unit;
          if (!e.shiftKey) this.highest -= Math.sign(e.deltaY) * 3;
          this.following = false;
        }
        this.limit();
        this.refresh();
      },
      { passive: false },
    );
    for (const el of all("[data-tool]"))
      el.onclick = () => {
        this.tool = el.dataset.tool;
        for (const b of all("[data-tool]")) active(b, b === el);
      };
    click("zoomIn", () => this.zoom(1.25));
    click("zoomOut", () => this.zoom(0.8));
    click("erase", () => this.erase());
    $("lane").onchange = $("snap").onchange = () => this.refresh();
  }

  get song() {
    return this.app.song;
  }
  get unit() {
    return this.px / this.song.ppq;
  }
  get lane() {
    return $("lane").value;
  }
  get step() {
    return Math.max(1, Math.round((4 * this.song.ppq) / (+$("snap").value || 4 * this.song.ppq)));
  }
  get span() {
    return (this.w - left) / this.unit;
  }
  get rows() {
    return Math.max(1, Math.floor((this.cut - top) / this.row));
  }
  snap(t) {
    return Math.max(0, Math.round(t / this.step) * this.step);
  }
  tick(x) {
    return Math.max(0, Math.round(this.origin + (x - left) / this.unit));
  }
  x(tick) {
    return left + (tick - this.origin) * this.unit;
  }
  key(y) {
    return clamp(this.highest - Math.floor((y - top) / this.row), 0, 127);
  }
  y(key) {
    return top + (this.highest - key) * this.row;
  }
  refresh() {
    this.dirty = true;
  }
  clear() {
    this.selected.clear();
    this.refresh();
  }
  all() {
    this.selected = new Set(this.song.notes);
    this.refresh();
  }

  reset() {
    this.clear();
    this.origin = 0;
    this.following = true;
    this.px = 67;
    this.fit = true;
    this.resize(true);
  }

  resize(track = false) {
    if (!this.app.editing || !this.song) return;
    const c = this.canvas,
      dpr = Math.min(devicePixelRatio, 2);
    this.w = c.clientWidth;
    this.h = c.clientHeight;
    this.cut = this.h - clamp(Math.round(this.h * 0.22), 54, 182);
    c.width = Math.round(this.w * dpr);
    c.height = Math.round(this.h * dpr);
    this.g.setTransform(dpr, 0, 0, dpr, 0, 0);
    if (this.fit && this.h > 0) {
      const notes = this.song.notes.slice(0, 128);
      const hi = Math.max(70, ...notes.map((n) => n.key)),
        lo = Math.min(57, ...notes.map((n) => n.key));
      this.row = clamp(Math.floor((this.cut - top) / (hi - lo + 6)), 7, 18);
      this.highest = hi + 3;
      this.px = clamp((this.w - left) / 19, 31, 90);
      this.fit = false;
    }
    if (track) this.follow();
    this.limit();
    this.refresh();
  }

  limit() {
    this.origin = clamp(this.origin, 0, 0xfffffff - this.span);
    this.highest = Math.min(127, Math.max(this.rows - 1, this.highest));
  }

  zoom(ratio, anchor = this.w / 2) {
    const at = this.tick(anchor);
    this.px = clamp(this.px * ratio, 5, 600);
    this.origin = Math.max(0, at - (anchor - left) / this.unit);
    this.refresh();
  }

  follow() {
    this.following = true;
    if (!this.w) return;
    const tick = this.app.audio.score.ticks(this.app.audio.time);
    this.origin = Math.max(0, tick - this.span * 0.18);
    this.refresh();
  }

  frame(time) {
    if (!this.w || !this.h) return;
    const audio = this.app.audio,
      tick = audio.score.ticks(time);
    if (audio.playing && !this.wasPlaying) this.following = true;
    if (
      audio.playing &&
      this.following &&
      !this.drag &&
      (tick >= this.origin + this.span * 0.95 || tick < this.origin)
    )
      this.origin = Math.max(0, tick - this.span * 0.12);
    if (
      this.dirty ||
      this.lastTick !== tick ||
      audio.playing ||
      this.wasPlaying ||
      audio.held.size ||
      this.held
    )
      this.paint(tick);
    this.dirty = false;
    this.held = audio.held.size;
    this.lastTick = tick;
    this.wasPlaying = audio.playing;
  }

  paint(tick) {
    const g = this.g,
      { w, h, cut, row, origin, span } = this,
      end = origin + span;
    const rect = (x, y, width, height, color) => {
      g.fillStyle = color;
      g.fillRect(x, y, width, height);
    };
    const text = (s, x, y, color) => {
      g.fillStyle = color;
      g.fillText(s, x, y);
    };
    g.font = '11px "Segoe UI",sans-serif';
    rect(0, 0, w, h, "#121828");
    const pressed = new Set(this.app.audio.held.keys());
    if (this.app.audio.playing)
      for (const n of this.song.notes) if (n.tick <= tick && n.end > tick) pressed.add(n.key);
    for (let m = this.highest; m >= 0 && this.y(m) < cut; --m) {
      const y = this.y(m),
        dark = isBlack(m);
      rect(left, y, w - left, row - 1, dark ? "#171e2e" : "#1d2738");
      if (dark) {
        rect(0, y, left - 1, row, "#bac5d7");
        rect(0, y, 30, row - 1, pressed.has(m) ? "#82aaff" : "#29334a");
        rect(30, y + Math.floor(row / 2), left - 31, 1, "#6d778b");
      } else {
        rect(0, y, left - 1, row, pressed.has(m) ? "#82aaff" : "#bac5d7");
        if (!isBlack(m + 1)) rect(0, y, left - 1, 1, "#6d778b");
        if (m % 12 === 0 || row >= 17) text(pitch(m), 32, y + row * 0.5 + 3.5, "#1d263b");
      }
      if (m % 12 === 0) rect(left, y + row - 1, w - left, 1, "#394861");
    }
    rect(0, cut, w, h - cut, "#131b2a");
    rect(0, 0, w, top, "#131a28");
    const meters = this.app.audio.score.meters;
    const sig = at(meters, origin);
    text(sig.numerator + "/" + sig.denominator, 13, 19, "#abbad2");
    for (let i = 0; i < meters.length; ++i) {
      const m = meters[i],
        bound = Math.min(end, meters[i + 1]?.tick ?? Infinity);
      if (bound <= origin) continue;
      const size = m.length;
      let bar = Math.max(0, Math.floor((origin - m.tick) / size));
      for (let a = m.tick + size * bar; a < bound; a += size, ++bar) {
        const x = this.x(a);
        if (x >= left) {
          rect(Math.round(x), 0, 1, h, "#485975");
          if (size * this.unit >= 25 || bar % 4 === 0) text(m.bar + bar, x + 7, 19, "#a8b5cf");
        }
        let step = Math.min(this.step, (4 * this.song.ppq) / m.denominator);
        while (step * this.unit < 8) step *= 2;
        for (let j = a + step; j < Math.min(a + size, bound); j += step) {
          const sx = Math.round(this.x(j));
          if (sx >= left)
            rect(
              sx,
              top,
              1,
              h - top,
              (j - a) % ((this.song.ppq * 4) / m.denominator) === 0 ? "#334059" : "#263043",
            );
        }
      }
    }
    g.save();
    g.beginPath();
    g.rect(left, top, w - left, cut - top);
    g.clip();
    const trackColors = this.app.audio.score?.trackColors;
    for (const n of this.song.notes) {
      if (n.end < origin || n.tick > end) continue;
      const x = this.x(n.tick),
        y = this.y(n.key),
        width = Math.max(2, (n.end - n.tick) * this.unit - 1);
      if (y < top || y > cut) continue;
      const color = this.selected.has(n)
        ? "#ffd499"
        : n.tick <= tick && n.end > tick
          ? "#f1f8ff"
          : (trackColors?.get(n.track) ?? prefs.color);
      g.fillStyle = color;
      g.beginPath();
      g.roundRect(x, y + 0.5, width, row - 1.5, Math.min(2, width / 2));
      g.fill();
      if (width > 31 && row >= 12) text(pitch(n.key), x + 4, y + row * 0.5 + 3, "#172743");
    }
    const d = this.drag;
    if (d?.type === "box") {
      rect(d.x, d.y, d.toX - d.x, d.toY - d.y, "#b5d5ff25");
      g.strokeStyle = "#c5d6ff";
      g.strokeRect(d.x, d.y, d.toX - d.x, d.toY - d.y);
    }
    g.restore();
    rect(0, cut, w, 1, "#52617b");
    const lane = this.lane;
    text(
      lane === "bend" ? "Bend" : lane === "velocity" ? "Vel" : lane === "sustain" ? "CC64" : "CC1",
      7,
      cut + 17,
      "#93aaca",
    );
    const pts = lane === "velocity" ? this.song.notes : this.song.events.filter((e) => controller(e) === lane);
    const mid = lane === "bend" ? (h + cut) / 2 : h;
    if (lane === "bend") rect(left, mid, w - left, 1, "#627797");
    for (const pt of pts) {
      if (pt.tick < origin || pt.tick > end) continue;
      const x = this.x(pt.tick),
        y = this.laneY(pt);
      const col = this.selected.has(pt) ? "#ffd499" : "#88c4ff";
      rect(x - 1, mid, 1.6, y - mid, col);
      g.fillStyle = col;
      g.beginPath();
      g.arc(x, y, 2.6, 0, Math.PI * 2);
      g.fill();
    }
    const cursor = this.x(tick);
    if (cursor >= left && cursor <= w) {
      rect(cursor, top - 6, 1.5, h, "#f3f6ff");
      g.beginPath();
      g.moveTo(cursor - 5, top - 8);
      g.lineTo(cursor + 5, top - 8);
      g.lineTo(cursor, top);
      g.fill();
    }
  }

  laneY(p) {
    const f = this.lane === "bend" ? (p.value + 8192) / 16383 : (p.velocity ?? p.value) / 127;
    return this.h - 4 - (this.h - this.cut - 10) * f;
  }

  changeLane(d, x, y, remove) {
    const f = clamp((this.h - y - 4) / (this.h - this.cut - 10), 0, 1);
    const lane = this.lane;
    if (lane === "velocity") {
      if (!d.notes) {
        const hits = this.song.notes.filter((n) => Math.abs(this.x(n.tick) - x) < 8);
        if (!hits.length)
          hits.push(...this.song.notes.filter((n) => this.x(n.tick) <= x && this.x(n.end) >= x));
        hits.sort((a, b) => Math.abs(this.laneY(a) - y) - Math.abs(this.laneY(b) - y));
        if (hits.length) d.notes = this.selected.has(hits[0]) ? [...this.selected] : [hits[0]];
      }
      for (const n of d.notes || []) n.velocity = Math.max(1, Math.round(f * 127));
    } else {
      const tick = this.snap(this.tick(x));
      const value = lane === "bend" ? Math.round(f * 16383) - 8192 : Math.round(f * 127);
      const points = this.song.events.filter((e) => controller(e) === lane);
      const found = points.find((e) => e.tick === tick || Math.abs(this.x(e.tick) - x) < 4);
      if (found && remove) this.song.events.splice(this.song.events.indexOf(found), 1);
      else if (found) found.value = value;
      else if (!remove)
        this.song.events.push(controlPoint(lane, tick, value, points[0]?.channel, points[0]?.track));
    }
    this.refresh();
  }

  erase() {
    if (!this.selected.size || this.app.audio.recording) return;
    this.app.checkpoint();
    this.song.notes = this.song.notes.filter((n) => !this.selected.has(n));
    this.clear();
    this.app.changed();
  }

  hit(x, y) {
    const key = this.key(y);
    return this.song.notes.findLast(
      (n) => n.key === key && x >= this.x(n.tick) - 1 && x <= Math.max(this.x(n.end), this.x(n.tick) + 3) + 1,
    );
  }

  down(e) {
    if (this.drag || !this.song) return;
    const { offsetX: x, offsetY: y } = e,
      { audio } = this.app;
    this.canvas.setPointerCapture(e.pointerId);
    const d = (this.drag = { x, y, key: this.key(y), tick: this.tick(x), remove: e.button === 2 });
    if (e.button === 1 || this.tool === "pan") {
      Object.assign(d, { type: "pan", origin: this.origin, highest: this.highest });
      this.following = false;
      return;
    }
    if (x < left && y >= top && y < this.cut) {
      d.type = "audition";
      this.app.input.press("roll", d.key);
      return;
    }
    if (audio.recording || x < left) return;
    if (y < top) {
      d.type = "seek";
      audio.seek(audio.score.seconds(d.tick));
      this.following = true;
    } else if (y >= this.cut) {
      this.app.checkpoint();
      d.type = "lane";
      this.changeLane(d, x, y, d.remove);
    } else if (e.ctrlKey || e.metaKey || this.tool === "select") {
      d.type = "box";
      this.clear();
    } else {
      let n = this.hit(x, y);
      this.app.checkpoint();
      if (d.remove) {
        d.type = "erase";
        if (n) this.song.notes.splice(this.song.notes.indexOf(n), 1);
        this.clear();
        return;
      }
      if (!n) {
        const tick = this.snap(d.tick);
        n = {
          tick,
          end: tick + Math.max(this.step, Math.floor(this.song.ppq / 4)),
          key: d.key,
          velocity: +$("velocity").value,
          channel: 0,
          track: this.song.notes[0]?.track ?? 0,
        };
        this.song.notes.push(n);
        d.type = "draw";
      } else {
        const nearEnd = this.x(n.end) - x <= Math.min(7, Math.max(2, (n.end - n.tick) * this.unit * 0.3));
        d.type = nearEnd && !e.shiftKey ? "resize" : "move";
      }
      if (!this.selected.has(n)) this.selected = new Set([n]);
      if (e.shiftKey && d.type === "move") {
        const copies = [...this.selected].map((old) => ({ ...old }));
        this.song.notes.push(...copies);
        this.selected = new Set(copies);
      }
      d.notes = [...this.selected].map((target) => ({ target, original: { ...target } }));
      if (!audio.playing) this.app.input.press("roll", n.key, n.velocity);
    }
    this.refresh();
  }

  move(e) {
    const { offsetX: x, offsetY: y } = e,
      d = this.drag;
    if (!d) {
      const n = this.hit(x, y);
      this.canvas.style.cursor =
        this.tool === "pan" ? "grab" : n ? (this.x(n.end) - x < 6 ? "ew-resize" : "move") : "crosshair";
      return;
    }
    const tick = this.tick(x),
      key = this.key(y);
    if (d.type === "pan") {
      this.origin = d.origin + (d.x - x) / this.unit;
      this.highest = d.highest + Math.round((y - d.y) / this.row);
      this.limit();
    } else if (d.type === "seek") this.app.audio.seek(this.app.audio.score.seconds(tick));
    else if (d.type === "lane") this.changeLane(d, x, y, d.remove);
    else if (d.type === "box") {
      d.toX = x;
      d.toY = y;
      this.selected = new Set(
        this.song.notes.filter(
          (n) =>
            n.tick <= Math.max(tick, d.tick) &&
            n.end >= Math.min(tick, d.tick) &&
            n.key >= Math.min(key, d.key) &&
            n.key <= Math.max(key, d.key),
        ),
      );
    } else if (d.type === "erase") {
      const hit = this.hit(x, y);
      if (hit) this.song.notes.splice(this.song.notes.indexOf(hit), 1);
    } else if (d.type === "audition") {
      if (key !== d.key) {
        this.app.input.release("roll");
        this.app.input.press("roll", key);
        d.key = key;
      }
    } else if (d.notes) {
      const delta = Math.round((tick - d.tick) / this.step) * this.step;
      for (const { target, original } of d.notes) {
        if (d.type === "move") {
          target.tick = Math.max(0, original.tick + delta);
          target.end = target.tick + original.end - original.tick;
          target.key = clamp(original.key + key - d.key, 0, 127);
        } else if (d.type === "draw") {
          if (Math.abs(x - d.x) > 3) target.end = Math.max(target.tick + this.step, this.snap(tick));
        } else target.end = Math.max(original.tick + 1, original.end + delta);
      }
    }
    this.refresh();
  }

  up() {
    const d = this.drag;
    this.drag = null;
    if (!d) return;
    this.app.input.release("roll");
    if (["move", "draw", "resize", "erase", "lane"].includes(d.type)) this.app.changed();
    this.refresh();
  }
}
