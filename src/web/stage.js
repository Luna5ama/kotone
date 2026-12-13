import * as T from "three";
import { RoundedBoxGeometry } from "three/addons/geometries/RoundedBoxGeometry.js";
import { EffectComposer } from "three/addons/postprocessing/EffectComposer.js";
import { RenderPass } from "three/addons/postprocessing/RenderPass.js";
import { OutputPass } from "three/addons/postprocessing/OutputPass.js";
import { UnrealBloomPass } from "three/addons/postprocessing/UnrealBloomPass.js";
import { ShaderPass } from "three/addons/postprocessing/ShaderPass.js";
import { sky, glass, beams, lights, focusShader } from "./materials.js";
import { clamp, isBlack } from "./midi.js";

const keys = Array.from({ length: 88 }, (_, i) => i + 21);
const X = [];
let white = 0;
for (const m of keys) X[m] = isBlack(m) ? white - 26 : white++ - 25.5;
const noise = (i) => {
  const v = Math.sin(i * 12.9898 + 78.233) * 43758.54;
  return v - Math.floor(v);
};
const rate = 11;
const pos = new T.Vector3(),
  rot = new T.Quaternion(),
  scale = new T.Vector3(1, 1, 1);
const matrix = new T.Matrix4(),
  xAxis = new T.Vector3(1, 0, 0);
const quality = ["low", "medium", "high", "ultra"];

// Keep a dense top face for shallow, faceted relief. The bevel and the glass grain
// stay in object coordinates when a key pivots or the camera moves.
function keyGeometry(dark) {
  const width = dark ? 0.6 : 0.914,
    height = dark ? 0.68 : 0.86,
    length = dark ? 4.1 : 6.56;
  const r = dark ? 0.107 : 0.136;
  const geo = new T.BoxGeometry(width, height, length, 12, 8, 32);
  const p = geo.attributes.position,
    n = geo.attributes.normal;
  const half = new T.Vector3(width, height, length).multiplyScalar(0.5);
  const inner = half.clone().subScalar(r);
  const center = new T.Vector3(),
    point = new T.Vector3(),
    normal = new T.Vector3();
  for (let i = 0; i < p.count; ++i) {
    point.fromBufferAttribute(p, i);
    // Concentrate the outer three rings of vertices around each quarter-circle.
    for (const [axis, count] of [
      ["x", 12],
      ["y", 8],
      ["z", 32],
    ]) {
      const j = (Math.abs(point[axis]) / half[axis]) * count * 0.5;
      const d = count * 0.5 - 3;
      point[axis] = Math.sign(point[axis]) * (j <= d ? (j / d) * inner[axis] : inner[axis] + ((j - d) * r) / 3);
    }
    center.copy(point);
    for (const a of ["x", "y", "z"]) center[a] = clamp(center[a], -inner[a], inner[a]);
    normal.subVectors(point, center).normalize();
    const bump = 0.013 * (noise(Math.round(point.x * 100) * 71 + Math.round(point.z * 100)) - 0.5);
    point.copy(center).addScaledVector(normal, r + bump);
    p.setXYZ(i, point.x, point.y, point.z);
    n.setXYZ(i, normal.x, normal.y, normal.z);
  }
  return geo;
}

function batch(scene, geometry, material, count, attribute) {
  const mesh = new T.InstancedMesh(geometry, material, count);
  geometry.setAttribute(attribute, new T.InstancedBufferAttribute(new Float32Array(count), 1));
  mesh.frustumCulled = false;
  mesh.instanceMatrix.setUsage(T.DynamicDrawUsage);
  scene.add(mesh);
  return mesh;
}

function commit(mesh, name) {
  mesh.instanceMatrix.needsUpdate = true;
  mesh.boundingSphere = null; // Raycasts follow the moving keyboard, including after seeks.
  mesh.geometry.attributes[name].needsUpdate = true;
}

export class Stage {
  scene = new T.Scene();
  camera = new T.PerspectiveCamera(40, 1, 0.18, 460);
  ray = new T.Raycaster();
  level = 2;
  samples = [];
  activity = new Float32Array(128);
  trails = [];
  live = new Map();
  settings = {};
  yaw = 0;
  pitch = 0.72;
  zoom = 1;
  last = 0;

  constructor(canvas) {
    this.canvas = canvas;
    const renderer = (this.renderer = new T.WebGLRenderer({ canvas, antialias: true, alpha: false }));
    renderer.toneMapping = T.ACESFilmicToneMapping;
    renderer.toneMappingExposure = 1.02;
    const scene = this.scene;
    const u = (this.u = {
      tint: { value: new T.Color("#486dff") },
      clock: { value: 0 },
      head: { value: 0 },
      bass: { value: 0 },
      energy: { value: 0 },
      pixels: { value: 1 },
      drift: { value: 0 },
    });
    scene.add(sky(u));
    this.rows = [false, true].map((dark) => {
      const notes = keys.filter((k) => isBlack(k) === dark);
      const geo = keyGeometry(dark);
      const mesh = batch(scene, geo, glass(u, dark), notes.length, "strike");
      mesh.userData.keys = notes;
      mesh.renderOrder = dark ? 3 : 2;
      return mesh;
    });
    const barGeometry = new RoundedBoxGeometry(0.83, 0.4, 1, 2, 0.13);
    this.bars = batch(scene, barGeometry, beams(u), 2048, "strengthIn");
    this.glow = lights(u, 15000);
    scene.add(this.glow.mesh);
    this.hdr = renderer.extensions.has("EXT_color_buffer_float");
    if (this.hdr) {
      this.composer = new EffectComposer(renderer);
      this.composer.addPass(new RenderPass(scene, this.camera));
      this.bloom = new UnrealBloomPass(new T.Vector2(1, 1), 0.48, 0.52, 0.72);
      this.composer.addPass(this.bloom);
      for (const target of [this.composer.renderTarget1, this.composer.renderTarget2])
        target.depthTexture = new T.DepthTexture(target.width, target.height);
      this.lens = new ShaderPass(focusShader(this.camera));
      this.composer.addPass(this.lens);
      this.composer.addPass(new OutputPass());
    }
    new ResizeObserver(() => this.resize()).observe(canvas);
    this.resize();
  }

  configure(settings) {
    this.settings = settings;
    this.u.tint.value.set(settings.color);
    this.level =
      settings.quality === "auto" ? (this.canvas.clientWidth < 700 ? 1 : 2) : quality.indexOf(settings.quality);
    this.samples.length = 0;
    this.resize();
  }

  resize() {
    const w = this.canvas.clientWidth,
      h = this.canvas.clientHeight;
    if (!w || !h) return;
    const ratio = Math.min(
      devicePixelRatio * (this.level === 0 ? 0.72 : 1),
      [1, 1.25, 1.65, 2.25][this.level],
      Math.sqrt(([1, 2.2, 4, 8][this.level] * 1e6) / (w * h)),
    );
    this.renderer.setPixelRatio(ratio);
    this.renderer.setSize(w, h, false);
    if (this.composer && this.level >= 2) {
      this.composer.setSize(Math.floor(w * ratio), Math.floor(h * ratio));
      this.bloom.strength = this.level === 3 ? 0.58 : 0.39;
    }
    this.canvas.dataset.quality = quality[this.level];
    this.width = w;
    this.height = h;
    this.camera.aspect = w / h;
    this.camera.fov = T.MathUtils.radToDeg(2 * Math.atan(0.58 / Math.max(0.86, w / h)));
    this.camera.setViewOffset(w, h, 0, -h * (w / h < 1 ? 0.066 : 0.102), w, h);
    this.u.pixels.value = (h * ratio * 0.5) / Math.tan(T.MathUtils.degToRad(this.camera.fov / 2));
  }

  adapt(elapsed) {
    if (this.settings.quality !== "auto" || document.hidden || elapsed > 0.35 || elapsed <= 0) return;
    this.samples.push(elapsed);
    if (this.samples.length < 100) return;
    const frame = this.samples.sort((a, b) => a - b)[74];
    this.samples.length = 0;
    const next = clamp(this.level + (frame > 0.029 ? -1 : frame < 0.0175 ? 1 : 0), 0, 3);
    if (this.level !== next) {
      this.level = next;
      this.resize();
    }
  }

  moveCamera(time, live, density, duration) {
    const s = this.settings,
      c = this.camera;
    const mode = live || s.stable || s.reduce ? "classic" : s.camera;
    let yaw = 0,
      pitch = 1.39,
      dist = 54,
      x = 0,
      forward = 0;
    if (mode === "cinema") {
      // Independent paths in score time. Scrubbing returns to the same composition.
      const orbit = (0.5 - 0.5 * Math.cos(time * 0.115)) ** 3;
      const lead = (0.5 - 0.5 * Math.cos(time * 0.055)) ** 6;
      const follow = Math.sin(time * 0.135) ** 2 * (1 - orbit) * (1 - lead);
      const ending = 1 - T.MathUtils.smoothstep(duration - time, 0, 6);
      yaw = -0.087 * Math.cos(time * 0.25) + 0.19 * Math.sin(time * 0.14) + orbit * 1.34 - lead * 2.62;
      pitch = 0.64 + 0.17 * Math.sin(time * 0.226) - orbit * 0.18 + 0.08 * lead;
      dist =
        56 + 2.9 * Math.sin(time * 0.23) + orbit * 10 + lead * 6 + ending * 7 - (1 - density) * follow * 13;
      x = 0.16 + Math.sin(time * 0.165) * 1.95 + (this.focus || 0) * follow * 0.42;
      forward = orbit * 7 + 1.8 * Math.sin(time * 0.42) + lead * 6;
    } else if (mode === "orbit") {
      yaw = time * 0.12;
      pitch = 0.56;
      dist = 58;
    } else if (mode === "low") {
      pitch = 0.28;
      dist = 53;
    } else if (mode === "close") {
      x = this.focus || 0;
      pitch = 0.72;
      dist = 31;
      yaw = -0.22;
    } else if (mode === "free") {
      yaw = this.yaw;
      pitch = this.pitch;
      dist = this.zoom * 51;
      x = this.aim || 0;
    }
    dist *= Math.max(1, 0.84 / c.aspect);
    // Frame the full width on portrait displays without stretching the keys.
    const sideView = Math.abs(Math.sin(yaw));
    if (mode === "cinema" || mode === "orbit") {
      const wide = clamp(c.aspect / 1.75, 1, 2);
      dist += sideView * sideView * (6 + 22 * (wide - 1));
      const offset = this.height * ((c.aspect < 1 ? 0.066 : 0.102) - 0.135 * sideView * sideView);
      c.setViewOffset(this.width, this.height, 0, -offset, this.width, this.height);
    }
    const z = -time * rate - forward;
    const target = new T.Vector3(x, 0, z);
    const eye = new T.Vector3(Math.sin(yaw) * Math.cos(pitch), Math.sin(pitch), Math.cos(yaw) * Math.cos(pitch))
      .multiplyScalar(dist)
      .add(target);
    if (mode !== "free") {
      this.yaw = yaw;
      this.pitch = pitch;
      this.zoom = dist / (51 * Math.max(1, 0.84 / c.aspect));
      this.aim = x;
    }
    c.position.copy(eye);
    c.lookAt(target);
    c.updateMatrixWorld();
  }

  pick(x, y) {
    const r = this.canvas.getBoundingClientRect();
    this.ray.setFromCamera(
      { x: ((x - r.left) / r.width) * 2 - 1, y: 1 - ((y - r.top) / r.height) * 2 },
      this.camera,
    );
    const hit = this.ray.intersectObjects(this.rows, false)[0];
    return hit && hit.object.userData.keys[hit.instanceId];
  }

  note(key, velocity) {
    if (X[key] === undefined) return;
    const now = performance.now() / 1000;
    if (velocity) {
      const item = { key, velocity, on: now, off: Infinity };
      this.live.set(key, item);
      this.trails.push(item);
    } else {
      const note = this.live.get(key);
      if (note) note.off = now;
      this.live.delete(key);
    }
  }

  bar(x, y, z, length, dark, strength) {
    const bars = this.bars;
    if (bars.count === bars.instanceMatrix.count) return;
    pos.set(x, y, z - length * 0.5);
    scale.set(dark ? 0.72 : 1, 1, length);
    bars.setMatrixAt(bars.count, matrix.compose(pos, rot.identity(), scale));
    bars.geometry.attributes.strengthIn.setX(bars.count++, strength);
    const haze = 1 - T.MathUtils.smoothstep(Math.abs(z - this.u.head.value), 13, 81);
    this.glow.put(x, y + 0.36, z - length * 0.5, 3.3 + Math.min(length, 6), (0.115 + strength * 0.15) * haze);
    const influence = Math.max(0, 1 - Math.abs(this.u.head.value - z) / 10);
    if (influence > 0) this.glow.put(x, y + 0.72, this.u.head.value + 0.5, 8, 0.19 * influence);
  }

  impact(key, age, since, v, seed, pedal, high) {
    const x = X[key],
      y = isBlack(key) ? 0.8 : 0.23,
      z = this.u.head.value;
    const tail = Math.exp(-Math.max(0, since) * (pedal > 0.4 ? 3 : 8));
    const power = (0.5 + v) * tail;
    this.activity[key] = Math.max(this.activity[key], since < 0 ? 0.51 + v : tail * 0.46);
    if (power < 0.012) return;
    this.glow.put(x, y + 0.2, z + 0.3, 6.8, power * 0.94);
    this.glow.put(x, y + 0.1, z + 2.9, 5, power * 0.77);
    this.glow.put(x, y + 0.1, z + 6.8, 13, power * 0.26);
    this.glow.put(x, y + 0.14, z + 0.18, 1.8, power * 2.6, 0.66);
    this.glow.put(x, y + 0.34, z - 0.6, 13, power * 0.12);
    if (this.settings.reduce) return;
    const count = [7, 24, 60, 112][this.level] * (0.74 + high * 0.54);
    for (let i = 0; i < count; ++i) {
      const s = i * 7 + seed * 19;
      const a = Math.min(age * 2 + 0.08, 0.95) * noise(s + 1) + Math.max(0, since) * 0.96;
      const r = 0.38 + a * 1.8;
      const dx = (noise(s) - 0.5) * r + 0.24 * Math.sin(a * 7 + key) * a;
      const dy = a * (1 + noise(s + 2) * 6) - a * a * 2.2;
      const dz = a * (0.45 + noise(s + 3) * 2.8);
      this.glow.put(
        x + dx,
        y + dy,
        z + dz,
        0.09 + noise(s + 4) * 0.23,
        power * (1 - 0.62 * a) * 2.5,
        noise(s + 5) * 0.74,
      );
    }
  }

  frame(now, audio) {
    const elapsed = now - this.last;
    this.last = now;
    if (audio.playing) {
      this.liveView = false;
      this.adapt(elapsed);
    }
    const time = audio.visualTime,
      notes = audio.score.notes,
      head = -time * rate;
    const { bass, high, peak } = audio.levels;
    const reduced = this.settings.reduce;
    this.u.head.value = head;
    this.u.clock.value = reduced ? 0 : now;
    this.u.drift.value = reduced ? 0 : time;
    this.u.bass.value = bass;
    this.u.energy.value = peak;
    this.activity.fill(0);
    this.bars.count = 0;
    let focus = 0,
      weight = 0,
      upcoming = 0;
    const pedal = audio.pedal;
    for (let i = 0; i < notes.length; ++i) {
      const { on, off, key, velocity } = notes[i];
      if (this.liveView || on > time + 9.65) break;
      if (off < time - 1.35 || X[key] === undefined) continue;
      const v = velocity / 127,
        x = X[key],
        dark = isBlack(key);
      if (off > time) {
        const z = Math.min(head, -on * rate);
        this.bar(x, dark ? 0.77 : 0.23, z, Math.max(0.21, z + off * rate), dark, v);
        if (on < time + 2.6) {
          upcoming += 1 - Math.max(0, on - time) / 2.6;
          const factor = Math.exp(-Math.abs(on - time));
          focus += x * factor;
          weight += factor;
        }
      }
      if (time >= on) this.impact(key, time - on, time - off, v, i, pedal, high);
    }
    if (weight) this.focus = T.MathUtils.damp(this.focus || 0, focus / weight, 0.9, Math.min(elapsed, 0.1));
    this.trails = this.trails.filter((n) => n.off > now - 7);
    for (const { key, on, off, velocity } of this.trails) {
      const age = now - on,
        since = now - off,
        dark = isBlack(key);
      if (since < 1) this.impact(key, age, since, velocity, key, pedal, high);
      this.bar(
        X[key],
        dark ? 0.8 : 0.24,
        head - rate * Math.max(since, 0),
        Math.min(90, rate * (Math.min(now, off) - on) + 0.22),
        dark,
        velocity,
      );
    }
    commit(this.bars, "strengthIn");
    scale.set(1, 1, 1);
    for (const mesh of this.rows) {
      mesh.userData.keys.forEach((m, i) => {
        const dark = isBlack(m),
          length = dark ? 4.1 : 6.56;
        const press = Math.min(1, this.activity[m] * 1.4);
        pos.set(X[m], (dark ? 0.3 : -0.43) - press * 0.16, head + length / 2);
        rot.setFromAxisAngle(xAxis, (press * 0.31) / length);
        mesh.setMatrixAt(i, matrix.compose(pos, rot, scale));
        const neighbor = Math.max(this.activity[m - 1], this.activity[m + 1]);
        mesh.geometry.attributes.strike.setX(i, this.activity[m] + neighbor * 0.081);
      });
      commit(mesh, "strike");
    }
    this.density = T.MathUtils.damp(
      this.density || 0,
      clamp(upcoming / 21, 0, 1),
      0.92,
      Math.min(elapsed, 0.1),
    );
    this.moveCamera(time, audio.recording || this.liveView, this.density, audio.score.duration);
    const dustCount = [230, 570, 920, 1420][this.level];
    for (let i = 0; i < dustCount; i++) {
      const z = ((noise(i + 17) * 130 - head) % 130) - 95;
      const x = (noise(i * 4) - 0.5) * 105;
      const y = (noise(i * 4 + 1) - 0.5) * 32;
      const life = Math.sin(((z + 95) / 130) * Math.PI);
      const shine = reduced ? 1 : 0.79 + 0.21 * Math.sin(i + now * 0.68);
      this.glow.put(
        x,
        y,
        z + head,
        0.07 + 0.21 * noise(i * 4 + 2),
        life * shine * (0.21 + noise(i * 4 + 3) * 0.42),
        0.49,
      );
    }
    this.glow.finish();
    if (this.level >= 2 && this.composer) {
      this.lens.enabled = this.level === 3 && !reduced;
      this.lens.uniforms.depth.value = this.composer.readBuffer.depthTexture;
      this.lens.uniforms.focalDistance.value = this.camera.position.distanceTo(pos.set(0, 0, head));
      this.composer.render();
    } else this.renderer.render(this.scene, this.camera);
  }
}
