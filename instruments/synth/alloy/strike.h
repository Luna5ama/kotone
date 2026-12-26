// Alloy's acoustic register. The hammer excites a stiff bass string, then
// an octave course picks up a little of that energy through the bridge.
// Both sets of damped modes bypass the waveshaper and the beat envelope.
struct KeyBed {
  static constexpr int fundamental = 40, sympathetic = 16;
  static constexpr int rows = (fundamental + sympathetic) / 4;
  struct Bank {
    Rotor z;
    V ratio, weight, cutoff, pan, envelope, decay, delay, rise, gain, step;
  };
  Bank bank[rows];
  float damper, peak, hardness;

  void strike(float hz, float velocity, float sr, const float *p,
              unsigned seed) {
    damper = 1;
    const float touch = velocity * (.52f + .85f * p[Strike]);
    const float variance = vary(seed);
    const float point = .119f + .0018f * variance - .004f * touch;
    hardness = (890 + 2230 * touch) * (1 + .032f * variance);
    const float stiffness = .000035f + .000048f / (1 + sq(hz / 81));
    for (int i = 0; i < 4 * rows; ++i) {
      auto &b = bank[i / 4];
      const int k = i % 4;
      const bool octave = i >= fundamental;
      const float n = 1.f + (octave ? i - fundamental : i);
      const float B = stiffness * (octave ? 1.64f : 1.f);
      const float r =
          n * sqrtf((1 + B * n * n) / (1 + B)) * (octave ? 2.0015f : 1.f);
      const float f = r * hz;
      const float force = sinf(.5f * tau * n * point);
      const float phase =
          (force < 0 ? .25f : -.25f) * tau +
          (octave ? 1.09f - .61f * sinf(1.61f * n) : .72f * sinf(2.27f * n)) +
          .06f * vary(seed);
      b.z.phase(k, phase);
      b.ratio[k] = r;
      b.envelope[k] = (.21f + .84f * fabsf(force)) *
                      (octave ? .71f : ((k & 1) ? 1.12f : .90f));
      b.delay[k] = 1;
      const float onset =
          (octave ? .025f : .0078f - .0034f * velocity) / (1 + .00052f * f);
      const float length =
          (octave ? .44f + .59f * p[Hold] : .39f + .64f * p[Hold]) /
          ((octave ? .57f : .76f) + .00076f * f);
      b.rise[k] = expf(-tick / (sr * onset));
      b.decay[k] = expf(-tick / (sr * length));
      b.gain[k] = 0;
    }
  }

  // The lowest coincident modes must not cancel the locked carrier on
  // some roots. A quarter-cycle offset leaves room for the bridge bloom.
  void align(int harmonic, float hz, float phase) {
    if (harmonic * hz > 548 || harmonic > fundamental)
      return;
    const int index = harmonic - 1;
    bank[index / 4].z.phase(index % 4, phase - 1.66f);
    if (harmonic % 2 == 0 && harmonic <= 2 * sympathetic) {
      const int sibling = fundamental + harmonic / 2 - 1;
      bank[sibling / 4].z.phase(sibling % 4, phase + 1.02f);
    }
  }
  void tune(float hz, float sr) {
    const float scale = sqrtf(fminf(hz, 650) / 80);
    float power = 0;
    for (int i = 0; i < 4 * rows; ++i) {
      auto &b = bank[i / 4];
      const int k = i % 4;
      const float f = hz * b.ratio[k];
      const float angle = tau * fminf(.46f, f / sr);
      b.z.c[k] = cosf(angle);
      b.z.s[k] = sinf(angle);
      // A broad soundboard response keeps the octave course audible after
      // the first impact. Its low edge gives the original Body knob room.
      auto mode = [f](float centre) {
        const float d = 4.6f * (f - centre) / centre;
        return 1 / (1 + d * d);
      };
      const float board = .44f + .44f * mode(421) + .84f * mode(656) +
                          .97f * mode(944) + .69f * mode(1460);
      const float w = scale * board * sqrtf(690 / f) * smooth((f - 284) / 254) *
                      unit((.435f * sr - f) / (.06f * sr)) /
                      (1 + sq(f / hardness));
      b.weight[k] = w;
      b.cutoff[k] = smooth((f - 515) / 780);
      b.pan[k] = smooth((f - 405) / 218) * (i >= fundamental
                                                ? 1.97f * cosf(2.33f * i)
                                                : 1.78f * sinf(1.79f * i));
      power += sq(w) * (i >= fundamental ? .33f : .62f);
    }
    peak = 1.085f / sqrtf(fmaxf(2.4f, power));
  }

  void prepare(float sr, const float *p, float velocity, bool released,
               bool cut) {
    if (released || cut) {
      const float seconds = cut ? .0025f : .037f * exp2f(2.35f * p[Release]);
      // The felt takes time to seat. Let the bridge respond after key-up,
      // then increase damping so adjacent stabs don't run together.
      const float contact = cut ? 1.f : 1.94f - 1.25f * damper;
      damper = tiny(damper * expf(-tick * contact / (sr * seconds)));
    }
    const float level = peak * p[Piano] * velocity * damper;
    const float body = exp2f(1.45f * (p[Body] - .52f)) - 1;
    for (auto &b : bank) {
      b.z.normalize();
      b.delay *= b.rise;
      const V target = level * b.weight * b.envelope * (1 - b.delay) *
                       (1 + body * (1 - b.cutoff));
      b.step = (target - b.gain) * (1.f / tick);
      b.envelope *= b.decay;
    }
  }

  Pair next(float width) {
    V mid = 0.f, side = 0.f;
    for (auto &b : bank) {
      b.gain += b.step;
      mid += b.z.x * b.gain;
      side += b.z.y * b.gain * b.pan;
      b.z.turn();
    }
    return {sum(mid), width * sum(side)};
  }
};

// A single phase accumulator per attack. Tempo changes advance the existing
// cycle. A repeated note restarts it, including after a pedal catch.
struct Pulse {
  double phase;
  float single;
  struct Sweep {
    float shut, resonance, inverseHz2;
  };
  Sweep next(float sr, const float *p, float bpm) {
    constexpr double cycles[] = {1., 1., 4. / 3., 2., 3., 4., 6., 8.};
    const int rate = int(fminf(7, fmaxf(0, p[Rate] + .5f)));
    const float t = rate ? float(phase) : single;
    phase += (bpm / 60.) * cycles[rate] * tick / sr;
    if (phase >= 1.)
      phase -= 1.;
    single = unit(single + tick / (.218f * sr));
    const float shape = p[Shape];
    const float open = smooth(t / (.39f - .30f * shape)) *
                       smooth((1 - t) / (.57f - .38f * shape)) *
                       smooth((1 - .30f * shape - t) / (.47f - .30f * shape));
    const float depth = p[Wobble] * (.75f + .25f * p[Wobble]);
    const float cutoff = 565 * exp2f(2.13f * open);
    return {depth * (1 - open), .56f * depth, 1 / sq(cutoff)};
  }
};
