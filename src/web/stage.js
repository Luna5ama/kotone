import * as T from "three";
import { RoundedBoxGeometry } from "three/addons/geometries/RoundedBoxGeometry.js";
import { EffectComposer } from "three/addons/postprocessing/EffectComposer.js";
import { RenderPass } from "three/addons/postprocessing/RenderPass.js";
import { FXAAPass } from "three/addons/postprocessing/FXAAPass.js";
import { OutputPass } from "three/addons/postprocessing/OutputPass.js";
import { UnrealBloomPass } from "three/addons/postprocessing/UnrealBloomPass.js";
import { ShaderPass } from "three/addons/postprocessing/ShaderPass.js";
import { emitSparks, noise, sparkLifetime } from "./particles.js";
import { sky, stars, glass, beams, lights, focusShader } from "./materials.js";
import { clamp, isBlack } from "./midi.js";

const keys = Array.from({ length: 88 }, (_, i) => i + 21);
const X = [];
let white = 0;
for (const m of keys) X[m] = isBlack(m) ? white - 26 : white++ - 25.5;
const rate = 11;
const pos = new T.Vector3(),
  rot = new T.Quaternion(),
  scale = new T.Vector3(1, 1, 1);
const matrix = new T.Matrix4(),
  xAxis = new T.Vector3(1, 0, 0);
const quality = ["low", "medium", "high", "ultra"];

function batch(scene, geometry, material, count, attribute, colorAttribute) {
  const mesh = new T.InstancedMesh(geometry, material, count);
  geometry.setAttribute(attribute, new T.InstancedBufferAttribute(new Float32Array(count), 1));
  if (colorAttribute)
    geometry.setAttribute(colorAttribute, new T.InstancedBufferAttribute(new Float32Array(count * 3), 3));
  mesh.frustumCulled = false;
  mesh.instanceMatrix.setUsage(T.DynamicDrawUsage);
  scene.add(mesh);
  return mesh;
}

function commit(mesh, ...names) {
  mesh.instanceMatrix.needsUpdate = true;
  mesh.boundingSphere = null; // Raycasts follow the moving keyboard, including after seeks.
  for (const name of names) mesh.geometry.attributes[name].needsUpdate = true;
}

export class Stage {
  scene = new T.Scene();
  camera = new T.PerspectiveCamera(40, 1, 0.18, 460);
  ray = new T.Raycaster();
  level = 2;
  samples = [];
  activity = new Float32Array(128);
  depression = new Float32Array(128);
  keyColors = Array.from({ length: 128 }, () => new T.Color());
  trackColorCache = new Map();
  scoredRef = null;
  trails = [];
  live = new Map();
  settings = {};
  yaw = 0;
  pitch = 0.72;
  zoom = 1;
  last = 0;

  constructor(canvas) {
    this.canvas = canvas;
    const renderer = (this.renderer = new T.WebGLRenderer({ canvas }));
    renderer.toneMapping = T.ACESFilmicToneMapping;
    renderer.toneMappingExposure = 1.02;
    const scene = this.scene;
    const u = (this.u = {
      tint: { value: new T.Color("#486dff") },
      head: { value: 0 },
      pixels: { value: 1 },
      pixelRatio: { value: 1 },
      skyScale: { value: 1 },
      resonance: { value: 0 },
      inverseProjection: { value: this.camera.projectionMatrixInverse },
    });
    scene.add(sky(u), stars(u));
    this.rows = [false, true].map((dark) => {
      const notes = keys.filter((k) => isBlack(k) === dark);
      const length = dark ? 3.13 : 5.04;
      const geo = new RoundedBoxGeometry(
        dark ? 0.6 : 0.914,
        dark ? 0.68 : 0.86,
        length,
        4,
        dark ? 0.107 : 0.136,
      );
      const mesh = batch(scene, geo, glass(u, dark, length), notes.length, "strike", "strikeColor");
      mesh.userData.length = length;
      mesh.userData.keys = notes;
      mesh.renderOrder = dark ? 3 : 2;
      return mesh;
    });
    const barGeometry = new RoundedBoxGeometry(0.83, 0.4, 1, 2, 0.13);
    this.bars = batch(scene, barGeometry, beams(u), 2048, "strengthIn", "colorIn");
    this.glow = lights(u, 24576);
    scene.add(this.glow.mesh);
    const hdr = renderer.extensions.has("EXT_color_buffer_float");
    const target = new T.WebGLRenderTarget(1, 1, {
      type: hdr ? T.HalfFloatType : T.UnsignedByteType,
      // Keep enough precision for dark gradients on devices limited to 8-bit targets.
      colorSpace: hdr ? T.NoColorSpace : T.SRGBColorSpace,
    });
    this.composer = new EffectComposer(renderer, target);
    this.composer.addPass(new RenderPass(scene, this.camera));
    if (hdr) {
      this.bloom = new UnrealBloomPass(new T.Vector2(1, 1), 0.22, 0.44, 0.83);
      this.composer.addPass(this.bloom);
      for (const buffer of [this.composer.renderTarget1, this.composer.renderTarget2])
        buffer.depthTexture = new T.DepthTexture(buffer.width, buffer.height);
      this.lens = new ShaderPass(focusShader(this.camera));
      this.composer.addPass(this.lens);
    }
    // FXAA uses the contrast of the final, tone-mapped sRGB image.
    this.composer.addPass(new OutputPass());
    const fxaa = new FXAAPass();
    // This target has no mipmaps. Explicit LOD avoids undefined derivatives
    // in FXAA's variable-length edge search on ANGLE/D3D. A single return
    // also sidesteps its spurious uninitialized-result warning. Keep fine
    // subpixel highlights in the glass and sparks while smoothing outlines.
    fxaa.material.fragmentShader = fxaa.material.fragmentShader
      .replace("texture( tex2D, uv )", "textureLod( tex2D, uv, 0.0 )")
      .replace("_SubpixelBlending = 1.0", "_SubpixelBlending = 0.56")
      .replace(
        /if \( ShouldSkipPixel\( luminance \) \) \{\s*return Sample\( tex2D, uv \);\s*\}([\s\S]*?)return Sample/,
        "if ( !ShouldSkipPixel( luminance ) ) {$1} return Sample",
      );
    this.composer.addPass(fxaa);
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
    this.u.pixelRatio.value = ratio;
    this.u.skyScale.value = clamp(w / 1200, 0.48, 1.2);
    this.composer.setSize(this.canvas.width, this.canvas.height);
    if (this.bloom) this.bloom.enabled = this.level >= 2;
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

  moveCamera(time, live, density, duration, now) {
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
      // Drift around the stationary keyboard, then ease into the score's camera path.
      yaw += this.intro * 0.22 * Math.sin(now * 0.22);
      pitch += this.intro * 0.06 * Math.cos(now * 0.17);
      dist += this.intro * 2.6 * Math.cos(now * 0.24);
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
    const previous = this.live.get(key);
    if (previous) previous.off = now;
    if (velocity) {
      const item = { key, velocity, on: now, off: Infinity };
      this.live.set(key, item);
      this.trails.push(item);
    } else {
      this.live.delete(key);
    }
  }

  bar(x, y, z, length, dark, strength, color = this.u.tint.value) {
    const bars = this.bars;
    if (bars.count === bars.instanceMatrix.count) return;
    pos.set(x, y, z - length * 0.5);
    scale.set(dark ? 0.72 : 1, 1, length);
    bars.setMatrixAt(bars.count, matrix.compose(pos, rot.identity(), scale));
    bars.geometry.attributes.colorIn.setXYZ(bars.count, color.r, color.g, color.b);
    bars.geometry.attributes.strengthIn.setX(bars.count++, strength);
    const haze = 1 - T.MathUtils.smoothstep(Math.abs(z - this.u.head.value), 13, 81);
    this.glow.put(
      x,
      y + 0.36,
      z - Math.min(2.4, length * 0.5),
      3.3 + Math.min(length, 6),
      (0.046 + strength * 0.083) * haze,
      0,
      false,
      color,
    );
    const influence = Math.max(0, 1 - Math.abs(this.u.head.value - z) / 10);
    if (influence > 0) this.glow.put(x, y + 0.72, this.u.head.value + 0.5, 8, 0.07 * influence, 0, false, color);
  }

  impact(key, age, since, v, seed, pedal, color = this.u.tint.value) {
    const release = Math.max(0, since);
    const attack = T.MathUtils.smoothstep(age, 0, 0.085);
    const power = (0.33 + 0.62 * v) * attack * Math.exp(-release * (pedal > 0.4 ? 4.2 : 6.3));
    if (power >= this.activity[key]) {
      this.activity[key] = power;
      this.keyColors[key].copy(color);
    }
    this.depression[key] = Math.max(
      this.depression[key],
      T.MathUtils.smoothstep(age, 0, 0.032) * Math.exp(-release * 21),
    );
    if (!this.settings.reduce && since < sparkLifetime) {
      emitSparks(
        this.glow,
        this.level,
        X[key],
        isBlack(key) ? 0.87 : 0.32,
        this.u.head.value,
        age,
        since,
        v,
        seed,
        color,
      );
    }
  }

  // Merge overlapping releases per key so rapid repetitions don't stack flares.
  keyLight(key, dark, length) {
    const power = this.activity[key] * (1 + 0.16 * this.u.resonance.value);
    if (power < 0.012) return;
    const x = X[key],
      y = dark ? 0.8 : 0.23,
      z = this.u.head.value,
      color = this.keyColors[key];
    this.glow.put(x, y + 0.2, z + 0.3, 5.8, power * 0.49, 0, false, color);
    this.glow.put(x, y + 0.1, z + length * 0.48, 4, power * 0.35, 0, false, color);
    this.glow.put(x, y + 0.1, z + length, 9, power * 0.11, 0, false, color);
    this.glow.put(x, y + 0.14, z + 0.18, 1.64, power * 0.91, 0.34, false, color);
    this.glow.put(x, y + 0.34, z - 0.6, 12, power * 0.069, 0, false, color);
  }

  intro = 0;

  frame(now, audio, waiting = false) {
    const elapsed = now - this.last;
    this.last = now;
    if (audio.playing) {
      this.liveView = false;
      this.adapt(elapsed);
    }
    const time = audio.visualTime,
      notes = audio.score.notes,
      head = -time * rate;
    // Some files end exactly at note-off. Keep the final release running
    // after transport stops, while a pause mid-piece still freezes the score.
    if (audio.playing || time < audio.score.duration) this.finishedAt = null;
    else this.finishedAt ??= now;
    const effectTime = time + (now - (this.finishedAt ?? now));
    const reduced = this.settings.reduce;
    this.u.head.value = head;
    const response = 0.5 * audio.levels.bass + 0.3 * audio.levels.high + 0.2 * audio.levels.peak;
    this.u.resonance.value = reduced
      ? 0
      : T.MathUtils.damp(this.u.resonance.value, response, 4.2, Math.max(0, elapsed));
    if (this.scoredRef !== audio.score) {
      this.scoredRef = audio.score;
      this.trackColorCache.clear();
      if (audio.score.trackColors) {
        for (const [track, hex] of audio.score.trackColors) this.trackColorCache.set(track, new T.Color(hex));
      }
    }
    this.depression.fill(0);
    this.activity.fill(0);
    for (let k = 0; k < 128; k++) this.keyColors[k].copy(this.u.tint.value);
    this.bars.count = 0;
    let focus = 0,
      weight = 0,
      upcoming = 0;
    const pedal = audio.pedal;
    for (let i = 0; i < notes.length; ++i) {
      const { on, off, key, velocity, track } = notes[i];
      if (this.liveView || on > time + 9.65) break;
      if (off < effectTime - 1.35 || X[key] === undefined) continue;
      const v = velocity / 127,
        x = X[key],
        dark = isBlack(key),
        color = this.trackColorCache.get(track) ?? this.u.tint.value;
      if (off > time) {
        const z = Math.min(head, -on * rate);
        this.bar(x, dark ? 0.77 : 0.23, z, Math.max(0.21, z + off * rate), dark, v, color);
        if (on < time + 2.6) {
          upcoming += 1 - Math.max(0, on - time) / 2.6;
          const factor = Math.exp(-Math.abs(on - time));
          focus += x * factor;
          weight += factor;
        }
      }
      if (time >= on) this.impact(key, effectTime - on, effectTime - off, v, i, pedal, color);
    }
    if (weight) this.focus = T.MathUtils.damp(this.focus || 0, focus / weight, 0.9, Math.min(elapsed, 0.1));
    this.trails = this.trails.filter((n) => n.off > now - 7);
    for (const { key, on, off, velocity } of this.trails) {
      const age = Math.max(0, now - on),
        since = now - off,
        dark = isBlack(key);
      if (since < 1.35) this.impact(key, age, since, velocity, Math.floor(on * 1000) + key, pedal);
      this.bar(
        X[key],
        dark ? 0.8 : 0.24,
        head - rate * Math.max(since, 0),
        Math.min(90, rate * Math.min(age, off - on) + 0.22),
        dark,
        velocity,
      );
    }
    commit(this.bars, "strengthIn", "colorIn");
    scale.set(1, 1, 1);
    for (const mesh of this.rows) {
      const colors = mesh.geometry.attributes.strikeColor;
      mesh.userData.keys.forEach((m, i) => {
        const dark = isBlack(m),
          length = mesh.userData.length;
        this.keyLight(m, dark, length);
        const press = this.depression[m];
        pos.set(X[m], (dark ? 0.3 : -0.43) - press * 0.16, head + length / 2);
        rot.setFromAxisAngle(xAxis, (press * 0.31) / length);
        mesh.setMatrixAt(i, matrix.compose(pos, rot, scale));
        const neighbor = Math.max(this.activity[m - 1], this.activity[m + 1]);
        mesh.geometry.attributes.strike.setX(i, this.activity[m] + neighbor * 0.055);
        const kc = this.keyColors[m];
        colors.setXYZ(i, kc.r, kc.g, kc.b);
      });
      commit(mesh, "strike", "strikeColor");
    }
    this.density = T.MathUtils.damp(
      this.density || 0,
      clamp(upcoming / 21, 0, 1),
      0.92,
      Math.min(elapsed, 0.1),
    );
    this.intro = T.MathUtils.damp(this.intro, waiting ? 1 : 0, 1.8, Math.min(elapsed, 0.1));
    this.moveCamera(time, audio.recording || this.liveView, this.density, audio.score.duration, now);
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
        0.05 + 0.15 * noise(i * 4 + 2),
        life * shine * (0.1 + noise(i * 4 + 3) * 0.21),
        0.49,
      );
    }
    this.glow.finish();
    if (this.lens) {
      this.lens.enabled = this.level === 3 && !reduced;
      this.lens.uniforms.depth.value = this.composer.readBuffer.depthTexture;
      this.lens.uniforms.focalDistance.value = this.camera.position.distanceTo(pos.set(0, 0, head));
    }
    this.composer.render();
  }
}
