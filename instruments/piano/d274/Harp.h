// Higher transverse modes of released bass and tenor strings. Loaded by
// both the travelling strike pulse and subsequent bridge motion. Each
// group holds two successive orders of the same four neighbouring keys.
// The first three orders already live in StringGroup. Extra modes use
// the same tuning curve, a separate loss law and no recirculating bus.
struct OpenModes {
  Modes x, y, c, s, step, hit, tilt, side, aperture;
};

static inline Modes pairs(Vec a) {
  return __builtin_shufflevector(a, a, 0, 1, 2, 3, 0, 1, 2, 3);
}

struct OpenStrings {
  // MIDI 21..32 through partial 15, 33..40 through 11, 41..60 through 7.
  OpenModes modes[36];
  Vec own[10][Block];
  float impulse[Block], rocking[Block], origin[40];
  bool active[10], ready, striking;
  float mix;

  static int begin(int g) {
    return g < 3 ? g * 6 : (g < 5 ? 18 + (g - 3) * 4 : 26 + (g - 5) * 2);
  }

  // Two signs of the bridge load. A second, rocking component changes
  // the distribution of force when the contact moves along the scale.
  static float location(int key) {
    return .87f * cosf(.151f * (key - 21) + (key > 40 ? 1.81f : 0.f));
  }

  void init(float sr) {
    for (int k = 0; k < 40; ++k)
      origin[k] = location(k + 21);
    for (int g = 0; g < 10; ++g) {
      for (int index = begin(g); index < begin(g + 1); ++index) {
        auto &m = modes[index];
        for (int lane = 0; lane < Lanes; ++lane) {
          int k = g * 4 + lane % 4;
          int n = 4 + (index - begin(g)) * 2 + lane / 4;
          const auto &d = keys[k];
          float f = d.f0 * n * sqrtf((1 + d.b * n * n) / (1 + d.b));
          float angle = Tau * f / sr;
          // Bass modes live longer. Short-wave bridge loading increases
          // losses and reduces the coupling of the highest orders.
          float sigma = .33f + .00091f * f + .022f * (n - 4);
          float loss = expf(-sigma / sr);
          float dispersion = .5f + .5f * cosf(.618f * n + .27f * k);
          float coupling = (.67f + .48f * dispersion) * sqrtf(5.f / n);
          m.s[lane] = sinf(angle) * loss;
          m.c[lane] = cosf(angle) * loss;
          m.step[lane] = 1.82f * coupling / sr;
          // Finite mobility across the bridge attenuates the spatially
          // common short-wave impulse more than the narrow resonant load.
          // Preserve the incident string's pressure after hammer separation.
          float ratio = f / 351.f;
          float square = ratio * ratio;
          m.aperture[lane] = .917f / (1.f + square * square) - .675f;
          // Opposite signs on adjacent nodal regions keep a single
          // common impulse from launching all partials in phase.
          float polarity = sinf(2.75f * k + 1.421f * n + .113f * k * n);
          m.hit[lane] = .027f * coupling * polarity;
          m.tilt[lane] = .024f * coupling * cosf(.391f * k + .902f * n);
          m.side[lane] = .36f * cosf(.467f * k + 1.06f * n) - .09f;
        }
      }
    }
    ready = true;
  }

  void accumulate(int g, int frames, Vec gates, Vec damp, const Vec *self,
                  const float *l, const float *r, Vec *mid, Vec *side,
                  float bloom) {
    Modes gate = pairs(gates), d = pairs(damp);
    Modes pulse[Block], torque[Block], pressure[Block];
    Vec position = {origin[4 * g], origin[4 * g + 1], origin[4 * g + 2],
                    origin[4 * g + 3]};
    for (int i = 0; i < frames; ++i) {
      pressure[i] = pairs(.5f * (l[i] + r[i]) - self[i]);
      if (striking) {
        pulse[i] = pairs(impulse[i] - own[g][i]);
        torque[i] = pairs(rocking[i] - position * own[g][i]);
        own[g][i] = Vec(0);
      }
    }
    Modes level = 0;
    for (int j = begin(g); j < begin(g + 1); ++j) {
      auto &m = modes[j];
      Modes x = m.x, y = m.y;
      Modes c = d * m.c, s = d * m.s;
      float depth = fminf(bloom, 1.2f);
      Modes step = gate * m.step * (1.f + .37f * depth);
      Modes pickup = gate * (1.f + depth * m.aperture);
      Modes hit = pickup * m.hit, tilt = pickup * m.tilt;
      auto ring = [&](int i, Modes input) {
        x += input;
        Modes nx = x * c - y * s;
        y = x * s + y * c;
        x = nx;
        Modes lateral = m.side * x + .31f * y;
        mid[i] += x.lo + x.hi;
        side[i] += lateral.lo + lateral.hi;
      };
      if (striking) {
        for (int i = 0; i < frames; ++i)
          ring(i, hit * pulse[i] + tilt * torque[i] + step * pressure[i]);
      } else {
        for (int i = 0; i < frames; ++i)
          ring(i, step * pressure[i]);
      }
      Modes energy =
          __builtin_elementwise_abs(x) + __builtin_elementwise_abs(y);
      auto live = energy > Modes(1.e-18f);
      m.x = live ? x : Modes(0);
      m.y = live ? y : Modes(0);
      level += live ? energy : Modes(0);
    }
    active[g] = sum(level.lo + level.hi) > 0;
  }
};
