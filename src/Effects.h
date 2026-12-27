#pragma once
#include "RackConfig.h"
#include "../instruments/decimate.h"

namespace rack {
constexpr float pi = 3.14159265f;
inline float db(float x) { return std::exp2(x / 6.0206f); }
inline float pole(float hz, float sr) {
  return 1 - std::exp(-2 * pi * hz / sr);
}
// At the stops, remove the filter altogether. Ease the last bit of travel
// out of the audible band instead of summing two phase-shifted responses.
inline float edgeWeight(float hz, bool lowCut) {
  float t = std::clamp(lowCut ? (hz - 20) / 10 : (20000 - hz) / 4000, 0.f, 1.f);
  return t * t * (3 - 2 * t);
}
inline float highCutPole(float hz, float sr) {
  return std::lerp(1.f, pole(hz, sr), edgeWeight(hz, false));
}
struct Filter {
  float z = 0;
  float low(float x, float k) {
    if (k == 1)
      return z = x;
    return z += k * (x - z);
  }
  float high(float x, float k) { return x - low(x, k); }
  float lowCut(float x, float k, float weight) { return x - weight * low(x, k); }
};

// Fractional, causal read taps. Reset invalidates history in constant time.
struct Line {
  std::vector<float> samples;
  int head = 0, valid = 0;
  void prepare(float size) {
    samples.resize(size_t(std::ceil(size)) + 3);
    reset();
  }
  void reset() { head = valid = 0; }
  void push(float x) {
    samples[head] = x;
    if (++head == int(samples.size()))
      head = 0;
    if (valid < int(samples.size()))
      ++valid;
  }
  float tap(float delay) const {
    int size = int(samples.size());
    delay = std::clamp(delay, 1.f, float(size - 2));
    int i = int(delay);
    if (i > valid)
      return 0;
    int at = head - i;
    if (at < 0)
      at += size;
    return std::lerp(samples[at],
                     i == valid ? 0.f : samples[at ? at - 1 : size - 1],
                     delay - i);
  }
};
struct ChorusUnit {
  Line line[2];
  float phase = 0;
  void reset() {
    phase = 0;
    for (auto &x : line)
      x.reset();
  }
  void run(float *out[], int n, float sr, const float *v) {
    int taps = int(std::round(v[ChVoices]));
    float delta = v[ChSpeed] / sr;
    float offset[2][6];
    for (int c : {0, 1})
      for (int j = 0; j < taps; j++)
        offset[c][j] = float(j) / taps + c * v[ChWidth] / 360;
    for (int i = 0; i < n; i++) {
      for (int c : {0, 1}) {
        float wet = 0;
        for (int j = 0; j < taps; j++) {
          float wobble = 1 + std::sin(2 * pi * (phase + offset[c][j]));
          wet += line[c].tap(sr * .001f * (v[ChDelay] + v[ChDepth] * wobble));
        }
        wet /= taps;
        float &x = out[c][i];
        line[c].push(x + wet * v[ChFeedback] * .01f);
        x = std::lerp(x, wet, v[ChMix] * .01f);
      }
      phase += delta;
      if (phase >= 1)
        phase -= 1;
    }
  }
};
struct EchoUnit {
  Line line[2];
  Filter hp[2], lp[2];
  float delay = 0, phase = 0;
  void reset() {
    delay = phase = 0;
    for (int i : {0, 1}) {
      line[i].reset();
      hp[i] = lp[i] = {};
    }
  }
  void run(float *out[], int n, float sr, const float *v, float bpm) {
    int div = int(v[Division]);
    float target =
        sr * std::min(4.f, div ? beats[div] * 60 / bpm : v[Time] * .001f);
    if (!delay)
      delay = target;
    float a = pole(v[EchoLow], sr), b = highCutPole(v[EchoHigh], sr),
          lowMix = edgeWeight(v[EchoLow], true),
          slew = pole(12, sr);
    float cross = v[Ping] * .01f;
    for (int i = 0; i < n; i++) {
      delay += slew * (target - delay);
      float lag = delay + v[Wow] * .001f * sr * std::sin(2 * pi * phase);
      phase += .37f / sr;
      if (phase >= 1)
        --phase;
      float tap[2];
      for (int c : {0, 1})
        tap[c] = lp[c].low(hp[c].lowCut(line[c].tap(lag), a, lowMix), b);
      float mid = .5f * (out[0][i] + out[1][i]);
      for (int c : {0, 1}) {
        float &x = out[c][i];
        float feed = std::lerp(tap[c], tap[1 - c], cross);
        line[c].push(std::lerp(x, c ? 0.f : mid, cross) +
                     v[Feedback] * .01f * feed);
        x = std::lerp(x, tap[c], v[EchoMix] * .01f);
      }
    }
  }
};

// Four mutually coupled delay lines. A normalized Hadamard mix preserves
// energy, with a separate decay factor for each path length.
struct Space {
  Line pre[2], path[4], scatter[4];
  Filter hp[2], damp[4];
  float size = 0;
  void reset() {
    size = 0;
    for (int i = 0; i < 4; i++) {
      if (i < 2) {
        pre[i].reset();
        hp[i] = {};
      }
      path[i].reset();
      scatter[i].reset();
      damp[i] = {};
    }
  }
  void run(float *out[], int n, float sr, const float *v) {
    constexpr float times[] = {.0297f, .0371f, .0411f, .0437f};
    float k = pole(v[Damp], sr), bass = pole(v[VerbLow], sr),
          lowMix = edgeWeight(v[VerbLow], true),
          dif = v[Diffuse] * .007f;
    float decay[4], predelay = v[Pre] * sr * .001f;
    float goal = sr * v[Room] * .01f;
    if (!size)
      size = goal;
    float glide = pole(4, sr);
    for (int j = 0; j < 4; j++)
      decay[j] = std::pow(.001f, goal * times[j] / (sr * v[Tail]));
    for (int i = 0; i < n; i++) {
      size += glide * (goal - size);
      float in[2], y[4];
      for (int c : {0, 1}) {
        float dry = hp[c].lowCut(out[c][i], bass, lowMix);
        in[c] = predelay >= 1 ? pre[c].tap(predelay) : dry;
        pre[c].push(dry);
      }
      for (int j = 0; j < 4; j++) {
        float delayed = scatter[j].tap(sr * (.0031f + j * .00134f));
        float u = in[j % 2] + dif * delayed;
        scatter[j].push(u);
        in[j % 2] = delayed - dif * u;
        y[j] = damp[j].low(path[j].tap(size * times[j]), k);
      }
      float a = y[0] + y[1], b = y[0] - y[1], c = y[2] + y[3], d = y[2] - y[3];
      float feedback[] = {a + c, b + d, a - c, b - d};
      for (int j = 0; j < 4; j++)
        path[j].push(.5f * (in[j % 2] + feedback[j] * decay[j]));
      float mid = .5f * (a + c), side = .5f * (b + d) * v[VerbWidth] * .01f;
      for (int ch : {0, 1})
        out[ch][i] =
            std::lerp(out[ch][i], mid + (ch ? -side : side), v[VerbMix] * .01f);
    }
  }
};
struct Shaper {
  Filter hp[2], lp[2], dc[2], tone[2];
  float last[2]{}, previous[2]{};
  static float transfer(float x, int mode) {
    switch (mode) {
    case 1:
      return std::clamp(x, -1.f, 1.f);
    case 2:
      return std::tanh(x * (x > 0 ? 1.45f : .65f));
    case 3:
      return 1 - std::abs(std::remainder(x - 1, 4.f));
    case 4:
      return std::round(12 * std::clamp(x, -1.f, 1.f)) / 12;
    case 5:
      return x / std::sqrt(1 + x * x);
    default:
      return std::tanh(x);
    }
  }
  void run(float *out[], int n, float sr, const float *v) {
    float lo = pole(v[LowCut], sr), hi = highCutPole(v[HighCut], sr),
          lowMix = edgeWeight(v[LowCut], true),
          cut = highCutPole(v[Tone], sr), block = pole(12, sr);
    int mode = int(v[Shape]);
    float gain = db(v[Drive]), trim = db(v[Trim]), bias = v[Bias],
          zero = transfer(bias, mode);
    for (int c : {0, 1})
      for (int i = 0; i < n; i++) {
        float &x = out[c][i];
        float pre = lp[c].low(hp[c].lowCut(x, lo, lowMix), hi) * gain;
        // Evaluate the curve at 2x and decimate with a triangular kernel.
        float half = transfer((pre + last[c]) * .5f + bias, mode) - zero;
        float now = transfer(pre + bias, mode) - zero;
        float wet = .25f * (previous[c] + 2 * half + now);
        previous[c] = now;
        last[c] = pre;
        wet = tone[c].low(dc[c].high(wet, block), cut);
        x = std::lerp(x, wet * trim, v[DirtMix] * .01f);
      }
  }
};

// Topology-preserving state variable filters tolerate moving frequency/Q.
// A cut is a cascade of Butterworth sections, low-Q first. Only the final
// section carries the user's resonance, so it isn't multiplied at each pole.
struct Section {
  float s1[2]{}, s2[2]{};
  void run(float *out[], int n, float g, float k, float m0, float m1, float m2) {
    float a = 1 / (1 + g * (g + k)), b = g * a, d = g * b;
    for (int c : {0, 1})
      for (int i = 0; i < n; i++) {
        float &x = out[c][i], u = x - s2[c], bp = a * s1[c] + b * u,
              lp = s2[c] + b * s1[c] + d * u;
        s1[c] = 2 * bp - s1[c];
        s2[c] = 2 * lp - s2[c];
        x = m0 * x + m1 * bp + m2 * lp;
      }
  }
};
constexpr int orders[] = {1, 2, 3, 4, 5, 6, 8, 12, 16};
inline const auto damping = [] {
  std::array<std::array<float, 8>, std::size(orders)> table{};
  for (int i = 0; i < int(std::size(orders)); ++i)
    for (int j = 0; j < orders[i] / 2; ++j)
      table[i][j] = 2 * std::sin(pi * (2 * j + 1) / (2 * orders[i]));
  return table;
}();
struct BandFilter {
  Section stages[8];
  float single[2]{};
  int shape = -1, order = 0;
  void run(float *out[], int n, float sr, const float *v, int slope = 1) {
    int type = int(v[0]);
    bool cut = type == 3 || type == 4;
    float mix = cut ? edgeWeight(v[1], type == 3) : 1;
    int poles = cut ? orders[slope] : 0;
    if (type == 5 || mix == 0) {
      if (shape != -1)
        *this = {};
      return;
    }
    if (type != shape || poles != order) {
      *this = {};
      shape = type;
      order = poles;
    }
    float g = std::tan(pi * std::min(.48f, v[1] / sr));
    if (cut) {
      bool hp = type == 3;
      g = std::clamp(hp ? g * mix : g / mix, 1.e-6f, 1.e4f);
      if (poles % 2) {
        float a = g / (1 + g);
        for (int c : {0, 1})
          for (int i = 0; i < n; ++i) {
            float &x = out[c][i], u = a * (x - single[c]);
            float lp = single[c] + u;
            single[c] += 2 * u;
            x = hp ? x - lp : lp;
          }
      }
      for (int j = poles / 2 - 1; j >= 0; --j) {
        float k = damping[slope][j];
        if (j == 0)
          k = poles == 2 ? 1 / v[3] : k * (.70710678f / v[3]);
        stages[j].run(out, n, g, k, hp ? 1.f : 0.f, hp ? -k : 0.f,
                      hp ? -1.f : 1.f);
      }
      return;
    }
    float k = 1 / v[3], A = db(.5f * v[2]);
    float m0 = 1, m1 = 0, m2 = 0;
    switch (type) {
    case 0:
      k /= A;
      m1 = k * (A * A - 1);
      break;
    case 1:
      g /= std::sqrt(A);
      m1 = k * (A - 1);
      m2 = A * A - 1;
      break;
    case 2:
      g *= std::sqrt(A);
      m0 = A * A;
      m1 = k * (1 - A) * A;
      m2 = 1 - A * A;
      break;
    }
    stages[0].run(out, n, g, k, m0, m1, m2);
  }
};
struct EffectsRack {
  // Opt-in voices can run the first insert before their own post-processing.
  int decimateSlot = -1;
  Decimator decimator{};
  float outputGain = 1;
  ChorusUnit chorus;
  EchoUnit echo;
  Space space;
  Shaper shaper;
  BandFilter bands[6];
  bool active[Effects]{};
  void prepare(float rate) {
    for (int j = 0; j < 4; j++) {
      if (j < 2) {
        chorus.line[j].prepare(rate * .075f);
        echo.line[j].prepare(rate * 4.02f);
        space.pre[j].prepare(rate * .26f);
      }
      space.path[j].prepare(rate * .05f);
      space.scatter[j].prepare(rate * .01f);
    }
  }
  void clear(int fx) {
    active[fx] = false;
    switch (fx) {
    case Decimate:
      decimator = {};
      break;
    case Chorus:
      chorus.reset();
      break;
    case Delay:
      echo.reset();
      break;
    case Reverb:
      space.reset();
      break;
    case Dirt:
      shaper = {};
      break;
    case EQ:
      for (auto &b : bands)
        b = {};
      break;
    }
  }
  void run(float *l, float *r, int n, float sr, const Config &cfg,
           const float *v, float bpm) {
    float *out[] = {l, r};
    for (int fx : cfg.order) {
      if (!cfg.enabled[fx] ||
          (fx == Decimate && decimateSlot >= 0 && cfg.decimateFirst)) {
        if (active[fx])
          clear(fx);
        continue;
      }
      active[fx] = true;
      switch (fx) {
      case Decimate:
        decimator.set(v[DecimateHz] / sr, sr, v[DecimateMix] * .01f);
        for (int i = 0; i < n; i++)
          decimator.tick(l[i], r[i]);
        break;
      case Chorus:
        chorus.run(out, n, sr, v);
        break;
      case Delay:
        echo.run(out, n, sr, v, bpm);
        break;
      case Reverb:
        space.run(out, n, sr, v);
        break;
      case Dirt:
        shaper.run(out, n, sr, v);
        break;
      case EQ:
        for (int i = 0; i < 6; i++)
          bands[i].run(out, n, sr, v + Band + 4 * i, int(v[Slope + i]));
        break;
      }
    }
    // Calibrate after nonlinear effects so that drive and wet/dry stay intact.
    if (outputGain != 1)
      for (auto *channel : out)
        for (int i = 0; i < n; i++)
          channel[i] *= outputGain;
    // The factory safety curve must also catch peaks from the stereo returns.
    if (cfg.protect)
      for (auto *channel : out)
        for (int i = 0; i < n; i++) {
          float &x = channel[i];
          float over = std::abs(x) - .72f;
          if (over > 0)
            x = std::copysign(.72f + over / (1 + 4.5f * over), x);
        }
  }
};
} // namespace rack
