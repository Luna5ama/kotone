// Six instruments, ten separately voiced strips. The host handles note
// priority, slides, step transposition and gate timing before this entry.
#include "../../decimate.h"
#include "fattener.h"

#include <math.h>

namespace {
constexpr float pi = 3.141592654f, tau = 2 * pi;
constexpr int poly = 24;
enum Layer { Glow, Sweep, Core, Cloud, Spark, High, Low, Vowel, Reed, Sub };
constexpr Layer first[] = {Glow, Cloud, Spark, High, Vowel, Sub};
constexpr int counts[] = {3, 1, 1, 2, 2, 1};
constexpr int count = counts[PATCH], output = PATCH == 5  ? 1
                                              : count > 1 ? count
                                                          : 0;
constexpr int octaveMix = 2;
constexpr int controls = PATCH == 5 ? octaveMix + 1 : output + 1;
using Stereo = float __attribute__((ext_vector_type(2)));
using Four = float __attribute__((ext_vector_type(4)));
using Phase = unsigned __attribute__((ext_vector_type(4)));
using Signed = int __attribute__((ext_vector_type(4)));
float peak(Stereo x) { return fmaxf(fabsf(x[0]), fabsf(x[1])); }
float db(float gain) { return exp2f(gain / 6.0206f); }
float sat(float x) { return x / sqrtf(1 + x * x); }
Stereo saturate(Stereo x) { return {sat(x[0]), sat(x[1])}; }
unsigned random(unsigned &s) {
  s ^= s << 13;
  s ^= s >> 17;
  s ^= s << 5;
  return s;
}

// Eight-voice groups use two SIMD lanes of four. Fixed-phase unisons
// collapse to one oscillator with coherent gain.
struct Group {
  float ratio, detune, level, width;
  float duty = 0, phase = -1;
  int voices = 8;
};
struct Patch {
  int groups;
  float sustain, decay, release;
  Group osc[4];
};
constexpr Patch patches[] = {
    {4,
     1,
     0,
     .005f,
     {{2, 1.143f, 1.12f, 1},
      {2, 2.238f, .824f, .705f},
      {2, 3.619f, .451f, 1, .25f},
      {2, 3.438f, .327f, 1, .5f}}},
    {4,
     .287f,
     .503f,
     .128f,
     {{1, 0, 1, 1, 0, 0},
      {2, 0, 1, .438f},
      {2, 2.857f, 1, 1},
      {1, 4.571f, 1, 1}}},
    {4,
     1,
     0,
     .005f,
     {{1, 0, 1, 1, 0, 0},
      {2, 0, 1, 1, 0, -1, 4},
      {.5f, 0, 1.509f, 1, 0, .267f},
      {1, 0, 1.509f, 1, 0, -1, 4}}},
    {3,
     1,
     0,
     1.813f,
     {{2, 3.01f, 1, 1}, {2, 3.848f, 1, 1}, {2, 4.895f, 1, .781f}}},
    {2,
     .053f,
     .346f,
     .086f,
     {{2, 0, 1, 0, 0, 0, 1}, {2, 0, .288f, 0, 0, .243f, 1}}},
    {2, .0583f, .463f, .134f, {{2, 3.333f, 1.1f, 1}, {2, 5.048f, 1, 1}}},
    {4,
     1,
     0,
     .144f,
     {{1, 0, 1, 1}, {1, 2.133f, 1, 1}, {1, 2.8f, 1, 1}, {1, 3.067f, 1, 1}}},
    {2, 1, 0, .071f, {{.5f, 0, 1, .291f}, {.5f, 0, .919f, .46f, .5f}}},
    {4,
     1,
     0,
     .037f,
     {{.5f, .524f, 0.76f, 1},
      {.25f, 1.762f, 0.87f, 1, .5f},
      {.5f, 0, 0.72f, 1, .5f, 0},
      {1, 2.952f, 0.3f, 1, .25f}}},
    {2,
     1,
     0,
     .028f,
     {{.5f, 0, 1, 0, 0, 48.f / 360}, {1, 0, .377f, 0, 0, 218.4f / 360}}}};

Four saw(Phase phase, Four width) {
  Four x = __builtin_convertvector((Signed)phase, Four) * 0x1p-31f;
  Four a = __builtin_elementwise_max(1 - (x + 1) * width, Four(0.f));
  Four b = __builtin_elementwise_max(1 - (1 - x) * width, Four(0.f));
  return x + a * a - b * b;
}
struct Bank {
  Phase phase, shift;
  Four ratio, left, right;
  bool pulse;
  void init(const Group &g, int offset, unsigned &seed) {
    pulse = g.duty > 0;
    shift = Phase(unsigned(g.duty * 0x1p32f));
    for (int j = 0; j < 4; j++) {
      int i = j + offset;
      float cents = (i - 3.5f) * (.115f * g.detune * g.detune * g.detune);
      ratio[j] = g.ratio * exp2f(cents / 1200);
      phase[j] = g.phase < 0 ? random(seed) : unsigned(g.phase * 0x1p32f);
      float side = ((0x69 >> i) & 1 ? 1 : -1) * g.width;
      float amp = g.level * .125f;
      if (g.phase >= 0) {
        amp = j ? 0 : g.level;
        side = 0;
      }
      left[j] = amp * (1 + side);
      right[j] = amp * (1 - side);
    }
  }
  Stereo run(float step) {
    Four f = __builtin_elementwise_min(ratio * step, Four(.48f));
    Four width = .5f / f;
    Four x = saw(phase, width);
    if (pulse)
      x = saw(phase + Phase(0x80000000u), width) -
          saw(phase + Phase(0x80000000u) - shift, width);
    phase += __builtin_convertvector(f * 0x1p32f, Phase);
    Four l = x * left, r = x * right;
    return {l[0] + l[1] + l[2] + l[3], r[0] + r[1] + r[2] + r[3]};
  }
};

// TPT state variables for the moving voice filters and the insert banks.
// Compute coefficients only when the corner changes.
struct Filter {
  Stereo s1, s2;
  float a, b, c, k, m0, m1, m2;
  void set(float sr, float hz, float q, int type = 0, float gain = 0) {
    float g = tanf(pi * fminf(.46f, hz / sr));
    k = 1 / q;
    m0 = m1 = m2 = 0;
    if (type == 0)
      m2 = 1;
    if (type == 1) {
      m0 = 1;
      m1 = -k;
      m2 = -1;
    }
    if (type == 2) {
      float A = db(.5f * gain);
      k /= A;
      m0 = 1;
      m1 = k * (A * A - 1);
    }
    if (type == 3)
      m1 = k;
    a = 1 / (1 + g * (g + k));
    b = g * a;
    c = g * b;
  }
  void flush() {
    if (peak(s1) + peak(s2) < 1e-18f)
      s1 = s2 = 0;
  }
  Stereo run(Stereo x) {
    Stereo u = x - s2, band = a * s1 + b * u, low = s2 + b * s1 + c * u;
    s1 = 2 * band - s1;
    s2 = 2 * low - s2;
    return m0 * x + m1 * band + m2 * low;
  }
};

constexpr float envelopeEnd = .127454f; // exp(-2.06)
struct Voice {
  Bank bank[8];
  Filter lp[2];
  Stereo last;
  float lowRelease, lowPos, hz, env, tail, age, step, release, decay, attack,
      phaseDrop, decayPos, releasePos;
  int key, banks;
  unsigned tick;
  bool active, up, held;

  void start(Layer id, int note, float f, float sr, unsigned &seed,
             float latency) {
    const auto &p = patches[id];
    *this = {};
    key = note;
    // FL root 48 transposes these three channels up an octave before
    // the oscillator octave switches. Other strips use root 60.
    hz = (id == Sweep || id == Core || id == Spark) ? f * 2 : f;
    // The two saws drift together by about three cents per trigger.
    if (id == Spark)
      hz *= exp2f((float(random(seed)) * 0x1p-31f - 1) * (2.85f / 1200));
    tail = 1;
    active = held = true;
    // Squared finite envelopes. The last part of a release falls
    // faster than the initial exponential, leaving space before the next gate.
    releasePos = decayPos = lowPos = 1;
    if (id == Low)
      lowRelease = expf(-2.06f / (sr * .052f));
    release = expf(-2.06f / (sr * p.release));
    decay = p.decay ? expf(-2.06f / (sr * p.decay)) : 0;
    attack = 1 - expf(-1 / (sr * (PATCH == 4 ? .00042f : .00075f)));
    for (int j = 0; j < p.groups; j++) {
      const auto &g = p.osc[j];
      bank[banks++].init(g, 0, seed);
      if (id == Sub) {
        // Compensate the fixed phase lag of the sub strip, including
        // the half-band delay when running at double rate.
        float cycles = hz * g.ratio * (.000328f + latency);
        bank[banks - 1].phase +=
            Phase(unsigned((cycles - floorf(cycles)) * 0x1p32f));
      }
      if (g.voices == 8 && g.phase < 0)
        bank[banks++].init(g, 4, seed);
    }
  }
  // Pitch envelope depths are in semitones. Cut them off at their
  // measured end times so a pluck settles onto the unison promptly.
  float drop(float length) const {
    return age >= length ? 0
                         : (expf(-1.85f * age / length) - .157237f) / .842763f;
  }
  void tune(Layer id, float sr, float bend, float beat, float wheel) {
    float semis = 0;
    if (id == Glow) {
      semis = -24 * drop(.00745f) + .325f * sinf(tau * 96.215f * age);
      // Rapid phase offset of the saw bank during the first envelope.
      float next = -.2414f * drop(.075f);
      auto delta = Phase(unsigned(int((next - phaseDrop) * 0x1p32f)));
      for (int j = 0; j < 4; j++)
        bank[j].phase += delta;
      phaseDrop = next;
    }
    if (id == Sweep)
      semis = 120 * drop(.0043f) + .228f * sinf(tau * 35.53f * age);
    if (id == Cloud)
      semis = .38f * sinf(tau * 71.762f * age);
    if (id == Spark)
      semis = 33.144f * drop(.0043f);
    step = hz * bend * exp2f(semis / 12) / sr;
    float cut = 20700, q = .71f;
    switch (id) {
    case Sweep:
      cut = 2200 + 17200 * expf(-age / .084f);
      break;
    case Spark:
      cut = (16800 + 5400 * expf(-age / .1f)) * exp2f(-5 * wheel);
      break;
    case High:
      cut = 3000 + 21600 * expf(-age / .145f);
      q = .95f;
      break;
    case Low:
      cut = 19700 - 11000 * expf(-age / .029f);
      break;
    case Vowel:
      // The fast sweep leaves a second, slower descent to the held cutoff.
      cut = 44 + 16200 * expf(-age / .04f) + 495 * fmaxf(.475f - age, 0.f);
      break;
    case Reed:
      cut = 705 * exp2f(4.65f * (1 - (beat * 4 - floorf(beat * 4))));
      break;
    default:
      break;
    }
    if (id != Sub) {
      lp[0].set(sr, cut, q);
      if (id == High || id == Spark || id == Low || id == Vowel)
        lp[1].set(sr, cut, .73f);
    }
  }
  Stereo run(Layer id, float sr, float bend, float beat, float wheel,
             float balance) {
    if (!(tick++ & (age < .008f ? 3u : 15u)))
      tune(id, sr, bend, beat, wheel);
    Stereo x = 0, y = 0;
    for (int i = 0; i < banks; i++) {
      auto a = bank[i].run(step);
      if (((id == Glow || id == Low) && i >= 4) || (id == Core && i >= 2) ||
          (id == Sub && i == 1))
        y += a;
      else
        x += a;
    }
    switch (id) {
    case Glow:
      x = .61f * (saturate(2.5f * x) + saturate(3 * y));
      break;
    case Core:
      x = .56f * saturate(1.7f * x) + .265f * y;
      break;
    case Cloud:
      x = 1.28f * saturate(1.35f * x);
      break;
    case Spark:
      // Saturation here weakens the fourth partial that folds to 1.2 kHz
      // on middle C. Keep the saw pair linear until the insert.
      x *= .58f;
      break;
    case Sweep:
      x *= .34f;
      break;
    case High:
      x *= .31f;
      break;
    case Low:
      // The lower chord part has separate release times on A and B.
      if (!held) {
        lowPos = fmaxf(envelopeEnd, lowPos * lowRelease);
        float ratio = (lowPos - envelopeEnd) / (releasePos - envelopeEnd);
        x *= ratio * ratio;
      }
      x = (x + y) * .32f;
      break;
    case Vowel:
      x *= .5f;
      break;
    case Reed:
      x *= .455f;
      break;
    case Sub: {
      // Bank two already carries the upper oscillator's original level.
      // Normalize the oscillator gains before the shared nonlinear strip.
      constexpr float upper = patches[Sub].osc[1].level;
      float low = 1 - balance, high = upper * balance;
      float norm = sqrtf((1 + upper * upper) / (low * low + high * high));
      x = (low * x + balance * y) * norm * .33f;
      break;
    }
    }
    if (id != Sub)
      x = lp[0].run(x);
    if (id == High || id == Spark || id == Low || id == Vowel)
      x = lp[1].run(x);
    const auto &p = patches[id];
    env += attack * (1 - env);
    constexpr float end = envelopeEnd;
    if (held && p.decay) {
      decayPos = fmaxf(end, decayPos * decay);
      float t = (decayPos - end) / (1 - end);
      float value = sqrtf(p.sustain);
      value += (1 - value) * t;
      tail = value * value;
    }
    float level = tail;
    if (!held) {
      releasePos *= release;
      if (releasePos <= end) {
        active = false;
        return last = 0;
      }
      float t = (releasePos - end) / (1 - end);
      level *= t * t;
    }
    age += 1 / sr;
    return last = x * (env * level);
  }
};
struct Chain {
  Filter band[12];
  int n;
  void highpass(float sr, float hz, float q) { band[n++].set(sr, hz, q, 1); }
  void cut(float sr, float hz, bool high, int order, float resonance = 1.f) {
    for (int j = 0; j < order / 2; j++) {
      float q = .5f / cosf(pi * (2 * j + 1) / (2 * order));
      if (order > 2 && j + 1 == order / 2)
        q *= 1.06f;
      band[n++].set(sr, hz, q * resonance, high ? 1 : 0);
    }
  }
  void bell(float sr, float hz, float gain, float q) {
    band[n++].set(sr, hz, q, 2, gain);
  }
  void flush() {
    for (int j = 0; j < n; j++)
      band[j].flush();
  }
  Stereo run(Stereo x) {
    for (int j = 0; j < n; j++)
      x = band[j].run(x);
    return x;
  }
};

// Beat-synchronous volume curve, including the steep pickup near 1/2.
float pump(float t) {
  constexpr float knots[] = {
      0,      0,      0,      0,      0,      .0001f, .0005f, .0015f, .0033f,
      .0059f, .0095f, .0143f, .0203f, .0278f, .0371f, .0484f, .0621f, .0788f,
      .0993f, .1247f, .1572f, .2007f, .2607f, .3473f, .4889f, 1,      1,
      1,      1,      1,      1,      1,      1,      1,      1,      1,
      1,      1,      1,      1,      1,      1,      1,      1,      1,
      .9989f, .9494f, .6849f, .1392f, .0097f, 0};
  static_assert(sizeof(knots) / sizeof(float) == 51);
  float s = t * 50;
  int j = int(s);
  return j >= 50 ? 0 : knots[j] + (s - j) * (knots[j + 1] - knots[j]);
}

// Six moving EQ sections model the measured two-beat vowel sweep. The
// two middle cuts cross as the upper resonances approach one another.
struct Formants {
  struct Peak {
    float hz, q, gain;
  };
  Filter band[6];
  void tune(float sr, float phase, float follower) {
    constexpr Peak shapes[][6] = {{{252, 1.87f, 24.02f},
                                   {407, 1.46f, -24.84f},
                                   {677, 2.29f, -29.30f},
                                   {1019, 1.92f, 24.03f},
                                   {1753, 5.38f, 8.99f},
                                   {2841, 4.14f, 10.44f}},
                                  {{307, 1.95f, 23.07f},
                                   {472, 1.84f, -29.27f},
                                   {865, 3.04f, -24.70f},
                                   {1228, 3.17f, 19.21f},
                                   {1522, 5.50f, 9.02f},
                                   {2515, 3.46f, 11.45f}},
                                  {{360, 2.02f, 23.02f},
                                   {542, 1.78f, -26.66f},
                                   {1320, 1.02f, -14.00f},
                                   {1325, 4.82f, 12.59f},
                                   {1442, 7.70f, 11.89f},
                                   {2144, 2.07f, 18.34f}},
                                  {{410, 1.96f, 22.71f},
                                   {592, 2.60f, -19.38f},
                                   {875, 0.48f, -12.11f},
                                   {1174, 3.22f, 13.06f},
                                   {1711, 1.60f, 21.25f},
                                   {2078, 3.88f, 0.39f}},
                                  {{459, 2.39f, 19.78f},
                                   {626, 2.12f, -22.44f},
                                   {939, 1.58f, -7.64f},
                                   {968, 2.77f, 18.70f},
                                   {1504, 1.13f, 9.44f},
                                   {1968, 6.21f, 5.81f}}};
    float pos =
        fminf(3.9999f, fmaxf(0, 1.46f + 2.38f * cosf(pi * (phase - .055f)) +
                                    .15f * follower));
    int k = int(pos);
    for (int i = 0; i < 6; i++) {
      auto a = shapes[k][i], b = shapes[k + 1][i];
      float t = pos - k;
      band[i].set(sr, a.hz + t * (b.hz - a.hz), a.q + t * (b.q - a.q), 2,
                  a.gain + t * (b.gain - a.gain));
    }
  }
  Stereo run(Stereo x) {
    for (auto &f : band)
      x = f.run(x);
    return x;
  }
};

// The per-layer chorus has to run before that layer's insert chain.
struct Chorus {
  Stereo line[4096];
  unsigned at;
  float rate, phase, ms, depth, feedback;
  void init(Layer id, float sr) {
    rate = (id == Sweep ? .147f : id == Spark ? .199f : .608f) / sr;
    ms = (id == Sweep ? 3.971f : id == Spark ? 4.9f : 8.8f) * .001f * sr;
    depth = ms * (id == Sweep ? .65f : id == Spark ? .32f : .23f);
    feedback = id == Spark ? .18f : 0;
  }
  float read(int ch, float d) {
    unsigned n = unsigned(d);
    float a = line[(at - n) & 4095][ch];
    return a + (d - n) * (line[(at - n - 1) & 4095][ch] - a);
  }
  void add(float &l, float &r, float mix) {
    Stereo x = {l, r}, wet;
    for (int i = 0; i < 2; i++) {
      float shift = depth * sinf(tau * (phase + i * .25f));
      wet[i] = .5f * (read(i, ms + shift) + read(i, ms - shift));
    }
    Stereo next = x + feedback * wet;
    line[at++ & 4095] = peak(next) < 1e-18f ? Stereo(0.f) : next;
    phase += rate;
    if (phase >= 1)
      phase -= 1;
    x += mix * (wet - x);
    l = x[0];
    r = x[1];
  }
};

struct Strip {
  Layer id;
  Voice voices[poly];
  Chain pre, post;
  Formants vowel;
  Filter tone, bass;
  Chorus ensemble;
  Stereo old, stolen;
  unsigned seed, clock;
  Decimator decimator;
  float clockScale;
  float fat, panWidth, gain, env, attack, relax, fade, follow, compression;

  void init(Layer layer, float sr) {
    id = layer;
    seed = 0xfa51311u + unsigned(id) * 101;
    constexpr float amounts[] = {.25f, .47f, .43f, 0,    .22f,
                                 .65f, .16f, .53f, .27f, .54f};
    constexpr float separation[] = {.03125f,   .125f, .796875f, -1,       -1,
                                    -.453125f, -1,    .390625f, -.34375f, 1};
    constexpr float fader[] = {-6.84f, -5.99f,  -8.13f,  -12.53f, -14.02f,
                               -8.78f, -13.81f, -13.01f, -13.66f, -3.83f};
    fat = amounts[id];
    panWidth = 1 - separation[id];
    if (id == Spark)
      panWidth *= 1.85f;
    if (id == Cloud)
      panWidth *= 1.68f;
    if (id == Sweep)
      panWidth *= 1.27f;
    if (id == Core)
      panWidth *= 2.48f;
    if (id == Glow)
      panWidth *= 1.06f;
    if (id == Vowel)
      panWidth *= 1.26f;
    if (id == Reed)
      panWidth *= 1.445f;
    // Match the relative insert levels after the nonlinear stages.
    constexpr float match[] = {-1.1f, .97f, .71f, 0, 0, 0, 1.8f, 0, 3.49f, 0};
    gain = db(fader[id] + match[id]);
    attack = 1 - expf(-1 / (.01f * sr));
    relax = db(-28.9f / sr);
    fade = expf(-1400 / sr);
    ensemble.init(id, sr);
    if (id == Glow) {
      pre.cut(sr, 513, true, 2);
      pre.cut(sr, 20000, false, 2);

      post.cut(sr, 339, true, 2);
      post.bell(sr, 444, -1.3f, 0.79f);
      post.bell(sr, 1216, .8f, 0.86f);
      post.bell(sr, 3184, -2.5f, 0.71f);
      post.bell(sr, 2900, 2.6f, .53f);
      post.bell(sr, 12700, 2.1f, .87f);
      post.bell(sr, 18900, 2.4f, 2.6f);
      post.bell(sr, 11143, 0.2f, 1.12f);
    }
    if (id == Sweep) {
      pre.cut(sr, 244, true, 2);

      post.cut(sr, 488, true, 4);
      post.bell(sr, 417, -5.8f, 1.52f);
      post.bell(sr, 1287, .2f, 0.89f);
      post.bell(sr, 3920, -3.2f, 0.84f);
      post.bell(sr, 17366, 1.4f, 0.88f);
    }
    if (id == Core) {
      pre.cut(sr, 465, true, 2);
      pre.bell(sr, 295, -3.1f, 1.45f);
      pre.cut(sr, 7865, false, 2);

      post.cut(sr, 216, true, 4);
      post.bell(sr, 344, -4.2f, 0.69f);
      post.bell(sr, 800, -0.9f, 0.95f);
      post.bell(sr, 2683, -4.4f, 0.69f);
      post.bell(sr, 9533, -.95f, 0.97f);
      post.cut(sr, 9300, false, 2);
    }
    if (id == Spark) {
      pre.cut(sr, 281, true, 2);

      post.cut(sr, 162, true, 2);
      post.bell(sr, 381, 4.6f, 0.75f);
      post.bell(sr, 285, 6.6f, .82f);
      post.bell(sr, 13200, 3.8f, .58f);
      post.bell(sr, 2400, .35f, 1.1f);
      post.bell(sr, 858, 1.1f, 0.83f);
      post.bell(sr, 2599, -3.6f, 0.81f);
      post.bell(sr, 12372, 3.5f, 0.65f);
    }
    if (id == High) {
      pre.bell(sr, 13900, 3.8f, 1.44f);
      pre.cut(sr, 133, true, 2);
      post.bell(sr, 185, 3.7f, .94f);

      post.cut(sr, 138, true, 2);
      post.bell(sr, 362, -7.35f, 0.69f);
      post.bell(sr, 1216, 0.9f, 0.95f);
      post.bell(sr, 3183, -.65f, 1.16f);
      post.bell(sr, 9167, -1.9f, 0.86f);
      post.cut(sr, 18200, false, 2);
    }
    if (id == Low) {
      pre.cut(sr, 210, true, 2);
      pre.cut(sr, 20000, false, 2);

      post.cut(sr, 189, true, 2);
      post.bell(sr, 276, -4.5f, 0.69f);
      post.bell(sr, 1063, -0.6f, 0.97f);
      post.bell(sr, 2816, 2.6f, 0.74f);
      post.bell(sr, 11112, -1.f, 1.12f);
      post.cut(sr, 17000, false, 2, .735f);
    }
    if (id == Vowel) {
      pre.cut(sr, 240, true, 4);
      pre.bell(sr, 347, -6.8f, 0.68f);
      post.bell(sr, 650, 1.5f, 1.35f);
      post.bell(sr, 2800, -.9f, 1.3f);
      pre.bell(sr, 914, 1.6f, 0.80f);
      pre.bell(sr, 2835, -4.4f, 0.69f);
      pre.bell(sr, 10066, 5.6f, 0.60f);
      pre.cut(sr, 15167, false, 2);
      // Two narrow cuts follow the wider insert EQ.
      pre.bell(sr, 244.58f, -23.17f, 16.501f);
      pre.bell(sr, 415.73f, -24.52f, 20.665f);
    }
    if (id == Reed) {
      pre.cut(sr, 238, true, 2);
      pre.bell(sr, 420, 1.45f, .85f);
      pre.cut(sr, 20000, false, 2);

      post.cut(sr, 161, true, 4);
      post.bell(sr, 117, 0.5f, 1.13f);
      post.bell(sr, 353, -6.1f, 0.67f);
      post.bell(sr, 926, 1.1f, 0.85f);
      post.bell(sr, 2534, -5.5f, 0.68f);
      post.bell(sr, 10756, 6.3f, 0.60f);
      post.cut(sr, 17650, false, 2);
    }
    if (id == Sub) {
      // The six cut stages run after legato in the common EQ.
      post.bell(sr, 56.77f, 1.57f, 1.37f);
      post.bell(sr, 142, -.85f, 1.265f);
    }

    // The saturator input rolls off below the musical bass range.
    // Its passband phase matters when combining the sub with the bass.
    if (fat) {
      pre.highpass(sr, 31.84f, .735f);
      pre.highpass(sr, 21.43f, .785f);
    }
    if (id == Spark || id == High)
      bass.set(sr, id == Spark ? 92.04f : 110.f, .71f);
    if (id == Spark)
      tone.set(sr, 2145, .71f);
    if (id == High)
      tone.set(sr, 3520, .71f);
  }
  void note(int key, float hz, float velocity, float sr, bool pedal,
            float latency) {
    Voice *choice = voices;
    for (auto &v : voices) {
      if (v.active && v.key == key) {
        v.up = true;
        if (!pedal || velocity > 0)
          v.held = false;
      }
      if (!v.active ||
          (choice->active &&
           v.tail * v.releasePos < choice->tail * choice->releasePos))
        choice = &v;
    }
    if (velocity > 0) {
      if (choice->active)
        stolen += choice->last;
      choice->start(id, key, hz, sr, seed, latency);
      if (id == Spark) {
        // The rack subtracts (Key - 24) semitones from the clock control.
        // Undo only the anchor key, which stays fixed throughout a slide.
        clockScale = exp2f((key - 24) / 12.f) / sr;
        decimator.rate = 0;
      }
    }
  }
  Stereo synthFX(Stereo x, float sr, float beat) {
    if (id == Spark && decimator.target > 0) {
      float l = x[0], r = x[1];
      decimator.tick(l, r);
      x = Stereo{l, r};
    }
    if (id == Spark || id == Sweep || id == Reed) {
      float wet = id == Spark ? .19f : id == Sweep ? .343f : .329f;
      float l = x[0], r = x[1];
      ensemble.add(l, r, wet);
      x = Stereo{l, r};
    }
    if (id == Spark || id == High) {
      x += (id == High ? .8f : 1.37f) * (x - tone.run(x)) +
           (id == Spark ? 2.7f : 1.37f) * bass.run(x);
      if (id == High) {
        float a = peak(x);
        compression += (a - compression) *
                       (a > compression ? attack * .66f : attack * .067f);
        if (compression > .094f)
          x *= powf(.094f / compression, .742f);
      }
    }
    if (id == Vowel) {
      float a = peak(x);
      follow += (a - follow) * (a > follow ? attack * 1.8f : attack * .27f);
      if (!(clock & 63))
        vowel.tune(sr, beat, fminf(1, follow * 3));
      x = saturate(vowel.run(x) * 1.08f);
    }
    return x;
  }
  static Stereo clip(Stereo x) {
    return {x[0] * fattener::trim(x[0]), x[1] * fattener::trim(x[1])};
  }
  Stereo run(float sr, float beat, float bend, float wheel, const float *knob) {
    // Keep long filter tails out of the subnormal range, even in hosts
    // that don't enable flush-to-zero on the processing thread.
    if (!(++clock & 31)) {
      pre.flush();
      post.flush();
      if (id == Vowel) {
        for (auto &b : vowel.band)
          b.flush();
        if (follow < 1e-18f)
          follow = 0;
      }
      if (id == High || id == Spark) {
        bass.flush();
        tone.flush();
        if (compression < 1e-18f)
          compression = 0;
      }
    }
    Stereo x = stolen;
    stolen = peak(stolen) < 1e-18f ? Stereo(0.f) : stolen * fade;
    for (auto &v : voices)
      if (v.active)
        x += v.run(id, sr, bend, beat, wheel, PATCH == 5 ? knob[octaveMix] : 0);
    x = synthFX(x, sr, beat);
    x = pre.run(x * (id == Spark ? 1.f : .551f));
    if (fat) {
      if (id == Vowel) {
        Stereo y = x + .05f * (x - old);
        old = x;
        x = y;
      }
      float push = fattener::gain(peak(x), fat, attack, relax, env);
      Stereo now = x * push;
      x = clip(now);
    }
    x = post.run(x);
    if (id == Sub)
      x *= 1 + knob[0] * (pump(beat - floorf(beat)) - 1);
    float mid = .5f * (x[0] + x[1]), side = .5f * panWidth * (x[0] - x[1]);
    return gain * Stereo{mid + side, mid - side};
  }
};

// 47-tap half-band FIR. Run the oscillator, moving filters, distortion and
// insert filters at double rate, then decimate the stereo sum only once.
struct Halfband {
  Stereo ring[64];
  unsigned head;
  void push(Stereo x) { ring[head++ & 63] = x; }
  Stereo read() const {
    constexpr float taps[] = {-0.0000682012f, 0.0003463832f,  -0.0009806462f,
                              0.0021981502f,  -0.0042989486f, 0.0076778742f,
                              -0.0128856945f, 0.0208014622f,  -0.0331445397f,
                              0.0542714368f,  -0.1002196049f, 0.3163038482f};
    unsigned mid = head - 24;
    Stereo sum = .5f * ring[mid & 63];
    for (unsigned i = 0; i < 12; i++) {
      unsigned d = 23 - 2 * i;
      sum += taps[i] * (ring[(mid - d) & 63] + ring[(mid + d) & 63]);
    }
    return sum;
  }
};
struct Instrument {
  Halfband down;
  int over;
  Strip layers[count];
  double beat, elapsed, correction;
  unsigned regular;
  float bpm, bend, wheel, knob[4], slew;
  bool ready, pedal, started;
  unsigned idle;
  void init(float sr, const float *p) {
    ready = true;
    over = sr < 70000 ? 2 : 1;
    sr *= over;
    bpm = 120;
    bend = 1;
    slew = 1 - expf(-200 / sr);
    for (int j = 0; j < count; j++)
      layers[j].init(Layer(first[PATCH] + j), sr);
    for (int j = 0; j < controls; j++)
      knob[j] = p[j] * .01f;
  }
  void event(int key, float hz, float v, float sr) {
    if (key == -4 && v > 0)
      bpm = v;
    if (key == -3)
      bend = exp2f(v * .25f);
    if (key == -2)
      wheel = v;
    if (key == -5) {
      pedal = v >= .5f;
      if (!pedal)
        for (auto &s : layers)
          for (auto &a : s.voices)
            if (a.up)
              a.held = false;
    }
    if (key < 0)
      return;
    if (v > 0) {
      if (!started || (PATCH != 4 && idle > .25f * sr)) {
        beat = correction = 0;
        regular = 0;
      } else if (PATCH >= 4) {
        // Legato pitch changes vary the source sample count in the common
        // player. Follow an established 1/16 pulse, slewing to avoid a
        // jump in gain on the new note. Leave free playing unsnapped.
        if (fabsf(float(elapsed) - .25f) < .001f) {
          if (regular < 2)
            ++regular;
        } else if (regular >= 2 && fabsf(float(elapsed) - .25f) < .09f) {
          correction += .25 - elapsed;
          regular = 0;
        } else
          regular = 0;
      }
      elapsed = 0;
      started = true;
      idle = 0;
    }
    for (auto &s : layers)
      s.note(key, hz, v, sr * over, pedal, over == 2 ? 11.5f / sr : 0);
  }
  void render(float *l, float *r, unsigned n, float sr, const float *p) {
    bool playing = false;
    for (auto &s : layers)
      for (auto &a : s.voices)
        playing |= a.active;
    if (!playing && idle > .25f * sr) {
      // WOW alternates between two vowel shapes on successive beats.
      // Keep its phase through rests even when all voices are asleep.
      if constexpr (PATCH == 4) {
        double dt = double(n) * bpm / (60. * sr);
        beat += dt;
        beat -= 4 * floor(beat / 4);
        elapsed += dt;
      }
      for (unsigned i = 0; i < n; i++)
        l[i] = r[i] = 0;
      for (int j = 0; j < controls; j++)
        knob[j] = p[j] * .01f;
      return;
    }
    idle = playing ? 0 : idle + n;
    sr *= over;
    if constexpr (PATCH == 2) {
      // Legato resamples the source. Counter the key change here so the
      // sample-and-hold images stay referenced to the fixed insert clock.
      auto &s = layers[0];
      // The rack owns the insert. Preserve the old Clock automation as a
      // scale around 5383 Hz. A zero extension means a pre-rack host.
      if (p[2] < 0)
        s.decimator = {};
      else {
        float scale = p[2] > 0 ? p[2] / 5383.f : 1.f;
        s.decimator.set(p[1] * s.clockScale * scale, sr, p[2] > 0 ? p[3] : 1.f);
      }
    }
    for (unsigned i = 0; i < n; i++) {
      Stereo mix = 0;
      for (int k = 0; k < over; k++) {
        for (int j = 0; j < controls; j++)
          knob[j] += slew * (p[j] * .01f - knob[j]);
        mix = 0;
        for (int j = 0; j < count; j++) {
          Stereo layer = layers[j].run(sr, float(beat), bend, wheel, knob);
          mix += layer * (count > 1 ? knob[j] : 1.f);
        }
        if (over == 2)
          down.push(mix);
        double dt = bpm / (60. * sr);
        if constexpr (PATCH >= 4) {
          elapsed += dt;
          double offset = correction * double(slew);
          correction -= offset;
          dt += offset;
        }
        beat += dt;
        if (beat < 0)
          beat += 4;
        if (beat >= 4)
          beat -= 4;
      }
      if (over == 2)
        mix = down.read();
      mix *= TRIM * knob[output] * knob[output];
      l[i] = mix[0];
      r[i] = mix[1];
    }
  }
};
static_assert(sizeof(Instrument) <= 4 * 1024 * 1024);
} // namespace

extern "C" void kotone_v1(void *state, float *l, float *r, unsigned n, float sr,
                          const float *p, int key, float hz, float value) {
  auto &s = *static_cast<Instrument *>(state);
  if (!s.ready)
    s.init(sr, p);
  if (n)
    s.render(l, r, n, sr, p);
  else
    s.event(key, hz, value, sr);
}
