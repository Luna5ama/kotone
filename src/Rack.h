#pragma once
#include "Effects.h"
namespace rack {

struct Env {
  float value = 0, start = 0, age = 0;
  bool held = false;
  void gate(bool down) {
    start = value;
    age = 0;
    held = down;
  }
  void advance(float ms, const float *p) {
    age += ms;
    if (!held)
      value = start * std::max(0.f, 1 - age / p[3]);
    else if (age < p[0])
      value = std::lerp(start, 1.f, age / p[0]);
    else
      value = std::lerp(1.f, p[2] * .01f, std::min(1.f, (age - p[0]) / p[1]));
  }
};
inline float wave(int shape, float phase) {
  phase -= std::floor(phase);
  switch (shape) {
  case 1:
    return 1 - std::abs(2 * phase - 1);
  case 2:
    return phase;
  case 3:
    return 1 - phase;
  case 4:
    return phase < .5f ? 1.f : 0.f;
  default:
    return .5f + .5f * std::sin(2 * pi * phase);
  }
}

constexpr int Quantum = 32;
struct PitchStream {
  // The ABI owns all oscillators. Vary source time for continuous pitch,
  // keeping the host clock (arp, envelopes and effects) in output samples.
  float pitch = 0, origin = 0, target = 0, progress = 1, anchor = 0;
  bool seen = false;
  double fraction = 0;
  float history[2][2]{};
  void aim(int key, bool retrigger, bool slide) {
    if (retrigger)
      anchor = float(key);
    origin = pitch;
    target = float(key);
    progress = slide && seen ? 0.f : 1.f;
    if (progress == 1)
      pitch = target;
    seen = true;
  }
  template <class Render>
  void run(float *l, float *r, int n, float sr, const float *p,
           Render &render) {
    if (progress >= 1 && pitch == anchor && p[Pitch] == 0) {
      render(l, r, n, -1, 0);
      fraction = 0;
      history[0][1] = l[n - 1];
      history[1][1] = r[n - 1];
      return;
    }
    constexpr int ratio = 16;
    float x[2][Quantum * ratio + 2], at[Quantum];
    for (int c : {0, 1}) {
      x[c][0] = history[c][0];
      x[c][1] = history[c][1];
    }
    double pos = fraction;
    float speed = 1 / std::max(1.f, p[Glide] * sr * .001f),
          power = std::exp2(3 * p[Curve]);
    for (int i = 0; i < n; i++) {
      if (progress < 1) {
        progress = std::min(1.f, progress + speed);
        pitch = std::lerp(origin, target, std::pow(progress, power));
      }
      pos += std::exp2(std::clamp((pitch - anchor + p[Pitch]) / 12, -4.f, 4.f));
      at[i] = float(pos);
    }
    int need = int(pos);
    fraction = pos - need;
    if (need)
      render(x[0] + 2, x[1] + 2, need, -1, 0);
    for (int c : {0, 1}) {
      history[c][0] = x[c][need];
      history[c][1] = x[c][need + 1];
      for (int i = 0; i < n; i++) {
        int j = std::min(need, int(at[i]));
        (c ? r : l)[i] = std::lerp(x[c][j], x[c][j + 1], at[i] - j);
      }
    }
  }
};

struct Player {
  Arp arp{};
  PitchStream tune;
  float bpm = 120, wheel = 0, velocity = 0, note = 0, side = 0;
  float phase[2]{}, lane[4]{};
  Env env[2];
  int voice = 0, pattern = 0, anchorKey = -1, step = -1;
  // Input keys survive changes of play mode. Output keys have independent
  // lifetimes so long gates, note priority and pedal releases can overlap.
  struct Key {
    float velocity = 0;
    unsigned stamp = 0;
    int left = 0;
    bool sustained = false;
  };
  Key input[128]{}, output[128]{};
  unsigned serial = 0;
  bool pedal = false, tempoSent = false;
  Values v{}, baseParams{};
  uint64_t paramRevision = 0;
  bool dry = true;
  float knobs[Num]{};
  double base[Num]{};
  int embedded = -1;
  int remaining = 0, elapsed = 0;
  uint64_t revision = 0;
  float waveParams[2][2]{};
  static int newest(Key *keys) {
    int best = -1;
    for (int i = 0; i < 128; i++)
      if (keys[i].stamp && (best < 0 || keys[i].stamp > keys[best].stamp))
        best = i;
    return best;
  }
  template <class Controls>
  void values(const Config &cfg, const Controls &controls) {
    v = baseParams;
    float src[] = {
        env[0].value,
        env[1].value,
        wave(int(waveParams[0][0]), phase[0] + waveParams[0][1] / 360),
        wave(int(waveParams[1][0]), phase[1] + waveParams[1][1] / 360),
        lane[0],
        lane[1],
        lane[2],
        lane[3],
        velocity,
        note / 127,
        wheel};
    float mod[Count + Num]{};
    for (auto &link : cfg.routes) {
      int a = link.from;
      float x = a < 0       ? src[-a - 1]
                : a < Count ? defs[a].norm(baseParams[a])
                            : base[a - Count];
      float amount = link.direction == 2   ? 2 * x - 1
                     : link.direction == 1 ? -x
                                           : x;
      mod[link.to] += link.offset + amount * link.depth;
    }
    for (int i = 0; i < Count; ++i)
      if (mod[i] != 0) {
        auto &d = defs[i];
        v[i] = d.real(std::clamp(d.norm(v[i]) + mod[i], 0.f, 1.f));
      }
    for (int i = 0; i < int(controls.size()); i++)
      knobs[controls[i].dspIndex] =
          float(controls[i].real(std::clamp(base[i] + mod[Count + i], 0., 1.)));
    if (v[Pattern] && embedded >= 0)
      knobs[embedded] = 0;
  }
  template <class Send> void on(int k, float vel, int hold, Send &send) {
    bool legato = voice == 2 && anchorKey >= 0;
    output[k] = {vel, ++serial, hold};
    velocity = vel;
    note = float(k);
    if (voice) {
      if (!legato && anchorKey >= 0)
        send(anchorKey, 0);
      tune.aim(k, !legato, legato || voice == 1);
      if (!legato)
        anchorKey = k;
    }
    if (!legato) {
      for (auto &e : env)
        e.gate(true);
      send(k, vel);
    }
  }
  template <class Send> void off(int k, Send &send) {
    if (k < 0) {
      for (int j = 0; j < 128; j++) {
        if (!voice && output[j].stamp)
          send(j, 0);
        output[j] = {};
      }
    } else {
      if (!output[k].stamp)
        return;
      bool top = voice && newest(output) == k;
      output[k] = {};
      if (!voice)
        send(k, 0);
      if (voice && !top)
        return;
    }
    int next = newest(output);
    if (next < 0) {
      if (anchorKey >= 0)
        send(anchorKey, 0);
      anchorKey = -1;
      for (auto &e : env)
        if (e.held)
          e.gate(false);
    } else if (voice)
      on(next, output[next].velocity, output[next].left, send);
  }
  template <class Send> void change(Send &send) {
    if (voice == int(v[Voice]) && pattern == int(v[Pattern]))
      return;
    off(-1, send);
    send(-5, 0);
    voice = int(v[Voice]);
    pattern = int(v[Pattern]);
    tune = {};
    arp = {};
    arp.tempo(bpm);
    arp.pedal(pedal);
    step = -1;
    side = 0;
    for (float &x : lane)
      x = 0;
    if (!voice && !pattern && pedal)
      send(-5, 1);
    unsigned last = 0;
    for (;;) {
      int key = -1;
      for (int j = 0; j < 128; j++)
        if (input[j].stamp > last &&
            (key < 0 || input[j].stamp < input[key].stamp))
          key = j;
      if (key < 0)
        break;
      last = input[key].stamp;
      if (pattern) {
        arp.note(key, 1, input[key].velocity);
        if (input[key].sustained)
          arp.note(key, 1, 0);
      } else {
        on(key, input[key].velocity, -1, send);
        if (input[key].sustained && !voice)
          off(key, send);
      }
    }
  }
  template <class Send> void event(int key, float vel, Send &send) {
    if (key == -1)
      return;
    if (key == -4 && std::isfinite(vel) && vel > 0) {
      tempoSent = true;
      bpm = std::clamp(vel, 1.f, 1000.f);
      arp.tempo(bpm);
    }
    if (key == -2)
      wheel = vel;
    if (key == -5) {
      pedal = vel >= .5f;
      if (pattern)
        arp.pedal(vel);
      if (!pedal)
        for (int k = 0; k < 128; k++)
          if (input[k].sustained) {
            input[k] = {};
            if (!pattern && voice)
              off(k, send);
          }
      if (voice || pattern)
        return;
    }
    if (key < 0) {
      send(key, vel);
      return;
    }
    if (key > 127)
      return;
    if (vel > 0)
      input[key] = {vel, ++serial};
    else if (pedal)
      input[key].sustained = true;
    else
      input[key] = {};
    if (pattern)
      arp.note(key, 1, vel);
    else if (vel > 0)
      on(key, vel, -1, send);
    else if (!voice || !pedal)
      off(key, send);
  }
  template <class Send>
  int schedule(const Config &cfg, int n, float sr, Send &send) {
    for (int k = 0; k < 128; k++)
      if (output[k].stamp && output[k].left == 0)
        off(k, send);
    if (!pattern)
      return n;
    n = arp.until(
        n, sr, v.data(),
        [&](int k, float, float vel, float pan, float hold) {
          step = int(arp.step % unsigned(std::round(v[Length])));
          auto &s = cfg.steps[step];
          std::copy_n(s.lane, 4, lane);
          side = pan;
          k += s.pitch;
          if (!s.on || s.velocity <= 0 || k < 0 || k > 127)
            return;
          if (output[k].stamp)
            off(k, send);
          on(k, vel * s.velocity, std::max(1, int(std::round(hold * s.gate))),
             send);
        },
        [&](int k) { off(k, send); });
    if (!arp.running)
      step = -1;
    for (auto &k : output)
      if (k.left > 0)
        n = std::min(n, k.left);
    return n;
  }
  void advance(int n, float sr) {
    if (pattern) {
      arp.advance(n);
      for (auto &k : output)
        if (k.left > 0)
          k.left -= n;
    }
    for (int i : {0, 1}) {
      env[i].advance(n * 1000.f / sr, v.data() + Attack + 4 * i);
      auto p = v.data() + Speed + 4 * i;
      waveParams[i][0] = p[1];
      waveParams[i][1] = p[2];
      float hz = p[3] ? bpm / (60 * beats[int(p[3])]) : p[0];
      phase[i] += n * hz / sr;
      phase[i] -= std::floor(phase[i]);
    }
  }
};

struct Rack {
  Settings settings;
  EffectsRack fx;
  Player play;
  std::atomic<int> cursor{-1};
  std::atomic<float> tempo{120};
  std::atomic<float> live[Count + Num]{};
  float sampleRate = 0;
  void prepare(float sr) {
    if (sr == sampleRate)
      return;
    fx.prepare(sr);
    sampleRate = sr;
  }
  void reset() {
    int embedded = play.embedded;
    play = {};
    play.embedded = embedded;
    cursor = -1;
    for (int i = 0; i < Effects; i++)
      fx.clear(i);
  }
  template <class Controls, class Slots, class Render>
  void run(float *l, float *r, unsigned frames, float sr, int key, float vel,
           const Controls &controls, const Slots &slots, Render render) {
    Settings::Read read(settings);
    auto &cfg = *read.ptr;
    auto &s = play;
    // Finish a control interval at a real event or edit, never merely
    // because the host divided the render into smaller buffers.
    auto paramRevision = cfg.params->revision.load(std::memory_order_acquire);
    bool rackChanged = cfg.revision != s.revision || paramRevision != s.paramRevision;
    bool changed = rackChanged;
    bool event = key != -1 && !(key == -4 && s.tempoSent && vel == s.bpm);
    for (int i = 0; i < int(controls.size()); i++) {
      double value = slots[controls[i].slot].load();
      changed |= s.base[i] != value;
      s.base[i] = value;
    }
    auto finish = [&] {
      if (s.elapsed)
        s.advance(s.elapsed, sr);
      s.remaining = s.elapsed = 0;
    };
    if (changed || event)
      finish();
    if (rackChanged) {
      s.revision = cfg.revision;
      s.paramRevision = paramRevision;
      for (int i = 0; i < Count; ++i)
        s.baseParams[i] = cfg.params->get(i);
      s.dry = cfg.data.empty() && s.baseParams == cfg.base;
      for (int i : {0, 1}) {
        s.waveParams[i][0] = s.baseParams[Wave + 4 * i];
        s.waveParams[i][1] = s.baseParams[Phase + 4 * i];
      }
    }
    auto send = [&](int k, float a) {
      if (a > 0 && k >= 0)
        s.values(cfg, controls);
      render(l, r, 0, k, a);
    };
    if (event || changed) {
      s.values(cfg, controls);
      s.change(send);
      if (event)
        s.event(key, vel, send);
      if (key == -4)
        tempo.store(s.bpm, std::memory_order_relaxed);
    }
    if (changed && s.dry) {
      for (int fxId = 0; fxId < Effects; fxId++)
        if (fx.active[fxId])
          fx.clear(fxId);
    }
    if (frames && s.dry && !s.pattern && !s.voice) {
      if (fx.decimateSlot >= 0)
        s.knobs[fx.decimateSlot] = -1.f;
      render(l, r, frames, -1, 0);
      s.advance(int(frames), sr);
      cursor.store(-1, std::memory_order_relaxed);
      return;
    }
    while (frames) {
      if (!s.remaining) {
        s.values(cfg, controls);
        s.change(send);
        s.remaining = s.schedule(cfg, Quantum, sr, send);
        if (s.pattern)
          s.values(cfg, controls);
      }
      int n = int(std::min<unsigned>(s.remaining, frames));
      if (fx.decimateSlot >= 0) {
        // Negative Hz bypasses the inline insert, including when reordered
        // after another active effect. Zero is reserved for older hosts.
        s.knobs[fx.decimateSlot] = cfg.decimateFirst ? s.v[DecimateHz] : -1.f;
        s.knobs[fx.decimateSlot + 1] = s.v[DecimateMix] * .01f;
      }
      s.tune.run(l, r, n, sr, s.v.data(), render);
      float pan =
          std::clamp((s.v[Pan] + s.side * s.v[Spread]) * .01f, -1.f, 1.f);
      float gain = db(s.v[Gain]);
      if (pan != 0 || gain != 1)
        for (int i = 0; i < n; i++) {
          l[i] *= gain * (1 - std::max(0.f, pan));
          r[i] *= gain * (1 + std::min(0.f, pan));
        }
      fx.run(l, r, n, sr, cfg, s.v.data(), s.bpm);
      s.elapsed += n;
      s.remaining -= n;
      if (!s.remaining)
        finish();
      frames -= n;
      l += n;
      r += n;
    }
    cursor.store(s.step, std::memory_order_relaxed);
    for (auto &route : cfg.routes) {
      int i = route.to;
      float x = i < Count ? defs[i].norm(s.v[i])
                          : float(controls[i - Count].normalize(
                                s.knobs[controls[i - Count].dspIndex]));
      live[i].store(std::clamp(x, 0.f, 1.f), std::memory_order_relaxed);
    }
  }
};
} // namespace rack
