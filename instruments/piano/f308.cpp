// F308: reduced-order stiff strings, bridge modes and two-channel radiation.
// The generated constants are pole and excitation parameters. No audio buffers
// are read from disk, and the complete state lives in Kotone's zeroed arena.
#include <cmath>

// Each build contains just one set of strings. The unvoiced measurement
// probe has 16 controls. Every performance preset uses the same close fit.
#ifdef F308_DIRECT
#include "F308Direct.h"
constexpr bool Direct = true;
#else
#include "F308Modes.h"
constexpr bool Direct = false;
#endif

namespace {
constexpr float Tau = 6.28318530718f;
constexpr int Voices = 96, Lanes = 8, Groups = 216 / Lanes, Block = 64,
              MaxContact = 384;
using Vec = float __attribute__((ext_vector_type(4)));
// LLVM lowers this group to the available vector width on the target.
using Modes = float __attribute__((ext_vector_type(Lanes)));
struct Group {
  Modes x, y, c, s, l, ql, r, qr, drive, prompt, contact;
  int expires;
};
static inline float sum(Vec v) { return (v[0] + v[1]) + (v[2] + v[3]); }
// Early flex of the rim and plate. Contact and the outgoing string share
// these modes. Their radiation never returns to the string or to another key.
struct Rim {
  struct Row {
    Modes x, y, c, s, impact, load, side;
  } row[4];
  int left, fade;
  float contact, step, follow, fall;

  void start(int key, float sr, float velocity, float pressure, float depth) {
    left = 0;
    if (depth <= 0)
      return;
    float position = (key - 21) / 87.f;
    float body = fminf(1.f, fmaxf(.30f, (key - 24.f) / 23.f)) *
                 fminf(1.f, fmaxf(.23f, (104.f - key) / 14.f));
    float treble = fminf(1.f, fmaxf(0.f, (key - 66) / 23.f));
    left = int(.142f * sr);
    fade = int(.029f * sr);
    contact = 0;
    step = 1 - expf(-1 / (sr * (.000255f - .000104f * velocity)));
    follow = 1;
    fall = expf(-1 / (sr * .029f));
    // The local bending front has a shorter lifetime than the whole rim.
    // Its modes overlap the highest plate modes and take their initial
    // momentum directly from the hammer, before the slow rim deflection.
    constexpr float modes[4][8] = {
        {94, 126, 149, 194, 236, 284, 352, 402},
        {453, 521, 597, 667, 755, 828, 941, 1011},
        {1137, 1231, 1396, 1532, 1790, 1983, 2198, 2480},
        {1864, 2127, 2385, 2672, 3017, 3376, 3811, 4280}};
    float compression = velocity * (.68f + .32f * velocity);
    float weight[] = {.29f * (1 - .26f * treble),
                      .37f * (.82f + .35f * velocity),
                      .17f * (.34f + .96f * velocity + .76f * treble),
                      (.055f + .205f * compression) * (1 - .24f * treble)};
    for (int r = 0; r < 4; ++r) {
      auto &a = row[r];
      a.x = a.y = Modes(0);
      for (int i = 0; i < 8; ++i) {
        int n = i + 8 * r;
        float phase = 1.713f * n + .37f;
        float shape =
            cosf(Tau * position * (.5f + .5f * ((n * 7) % 17)) + phase);
        float hz = modes[r][i] * (1 + .011f * shape);
        float angle = Tau * hz / sr;
        float loss = (39 + .020f * hz) * (1 + .13f * cosf(phase));
        if (r == 3)
          loss *= 1.52f;
        float radius = expf(-loss / sr);
        a.c[i] = radius * cosf(angle);
        a.s[i] = radius * sinf(angle);
        a.impact[i] = shape * weight[r] * pressure * depth * body;
        a.load[i] = (1 - radius) * depth * body * (.16f + .70f * shape * shape);
        a.side[i] = .30f * sinf(phase) + .26f * (position - .5f);
      }
    }
  }
  void ring(float force, float motion, float &l, float &r) {
    if (left <= 0)
      return;
    if (force > 0 || contact > 1.e-17f)
      contact += step * (force - contact);
    else
      contact = 0;
    float drive = follow * motion;
    follow *= fall;
    Modes mid = 0, side = 0;
    for (int r = 0; r < 4; ++r) {
      auto &a = row[r];
      // Continue to excite the same modes from the outgoing string
      // after the felt separates. There is no second onset trigger.
      float pressure = r == 3 ? .69f * force + .31f * contact : contact;
      Modes x = a.x + pressure * a.impact + drive * a.load;
      a.x = a.c * x - a.s * a.y;
      a.y = a.c * a.y + a.s * x;
      mid += a.y;
      side += a.x * a.side;
    }
    float envelope = left < fade ? float(left) / fade : 1.f;
    float m = envelope * sum(mid.lo + mid.hi);
    float s = envelope * sum(side.lo + side.hi);
    l += m - s;
    r += m + s;
    --left;
  }
};

#ifdef F308_DIRECT
// A small set of measured combination tones in wound strings. The product
// of two transverse coordinates excites axial motion at the sum frequency.
// During contact the parents see the actual pressure. After escapement the
// product propagates with their combined rotation and loss.
struct Extension {
  static_assert(sizeof(::pairs[0]) / sizeof(::pairs[0][0]) == Lanes);
  Modes x, y, u, v, a, b, c, d, left, qLeft, right, qRight;
  int lifetime;

  void start(const Key &k, int key, float rate, float tensionRatio,
             float stiffness, float unison, float decay, float reference,
             int hi, float fraction, float sigma, float dTime) {
    lifetime = 0;
    if (reference <= 0 || key > ::LastWound)
      return;
    x = y = u = v = Modes(0);
    const auto &pairs = ::pairs[key - 21];
    float rigid = k.b * stiffness;
    auto partial = [&](float n) {
      return k.f0 * n * sqrtf((1 + rigid * n * n) / (1 + rigid));
    };
    for (int j = 0; j < Lanes; ++j) {
      const auto &m = pairs[j];
      int i = m.order / 2;
      float delta = .5f * unison * m.split;
      float one = tensionRatio * (partial(i) + delta);
      float two = tensionRatio * (partial(m.order - i) + delta);
      if (!i || one + two >= .42f * rate) {
        a[j] = b[j] = c[j] = d[j] = 0;
        left[j] = qLeft[j] = right[j] = qRight[j] = 0;
        continue;
      }
      float radius = expf(-.5f * m.loss / (rate * decay));
      a[j] = radius * cosf(Tau * one / rate);
      b[j] = radius * sinf(Tau * one / rate);
      c[j] = radius * cosf(Tau * two / rate);
      d[j] = radius * sinf(Tau * two / rate);
      float gain = m.level[hi - 1] + fraction * (m.level[hi] - m.level[hi - 1]);
      float phase = m.phase + Tau * (one + two) * dTime;
      float w = .5f * Tau * (one + two) * sigma;
      float pressure = .52f + .48f * expf(-.5f * w * w);
      float strength =
          reference * expf(.115129255f * gain) / (pressure * pressure);
      float pan = expf(.057564627f * m.pan);
      float l = strength / pan, r = strength * pan;
      left[j] = l * cosf(phase + m.angle);
      qLeft[j] = -l * sinf(phase + m.angle);
      right[j] = r * cosf(phase - m.angle);
      qRight[j] = -r * sinf(phase - m.angle);
      int end = int(rate * decay * fminf(12, 13 / m.loss));
      lifetime = end > lifetime ? end : lifetime;
    }
  }

  void move(int start, int frames, int age, int contacts, const float *force,
            const float *work, Modes *l, Modes *r) {
    if (age >= lifetime)
      return;
    int i = start;
    for (; i < frames && age < contacts; ++i, ++age) {
      x += force[age];
      u += force[age];
      Modes real = x * u - y * v, imag = x * v + y * u;
      l[i] += real * left + imag * qLeft;
      r[i] += real * right + imag * qRight;
      if (age + 1 == contacts) {
        Modes na = a * c - b * d;
        b = a * d + b * c;
        a = na;
        x = real;
        y = imag;
      } else {
        Modes next = u * c - v * d;
        v = u * d + v * c;
        u = next;
      }
      Modes nx = x * a - y * b;
      y = x * b + y * a;
      x = nx;
    }
    // The extra absorption is necessary because both parent motions stop
    // under the same damper. The first factor is already in the voice gain.
    for (; i < frames && age < lifetime; ++i, ++age) {
      l[i] += x * left + y * qLeft;
      r[i] += x * right + y * qRight;
      Modes nx = x * a - y * b;
      y = (x * b + y * a) * (1 - work[i]);
      x = nx * (1 - work[i]);
    }
    auto live = __builtin_elementwise_abs(x) + __builtin_elementwise_abs(y) >
                Modes(1.e-18f);
    x = live ? x : Modes(0);
    y = live ? y : Modes(0);
  }
};
#endif

#ifdef F308_DIRECT
#include "UpperStrings.h"
#include "BassBridge.h"
#endif
struct Voice {
#ifdef F308_DIRECT
  UpperStrings upper;
  BassBridge bassBridge;
  Extension extension;
#endif
  Rim rim;
  Group groups[Groups];
  float force[MaxContact];
  Vec bodyDrive[Bands / 4];
  int travel;
  int contacts, closing, rebound;
  float reduction, level, levelFall, tailFall;
  int tail;
  int count, key, lag, age;
  float gain, rise, growth, damper, lastL, lastR;
  float decayA, decayB, decayC, contactTone, contactDecay;
  float damping[3];
  float contactAge, coating, frontStep, seatedLoad, transferred, travelWork;
  int relief;
  int first, second;
  bool played, seated, engaged;
};
struct Body {
  float line[8][16384], lp[8];
  int pos[8], len[8];
};
using UInt4 = unsigned __attribute__((ext_vector_type(4)));
using Int4 = int __attribute__((ext_vector_type(4)));
struct Section {
  Vec last, older, one, two, y1, y2;
};
struct Filter {
  Vec a1, a2, b0, slow, fast, closed, treble;
  Section left, right;
};
struct Action {
  Filter filters[Bands / 4];
  UInt4 rng;
  float slow, fast, closed, treble;
  int remaining, delay, pos;
  Vec transfer[Block][Bands / 4], upper[Block][Bands / 4];
  bool pending[Block];
  float lineL[2048], lineR[2048];
};
// Each open key contributes the first three stretched string partials.
// The drive excludes the pressure generated by that key's own strings.
struct StringGroup {
  Vec x, y, c, s, step, pan;
  Modes hx, hy, hc, hs, hstep;
  Vec self[Block];
  bool ringing;
};
struct Bridge {
  StringGroup strings[22];
  float closed;
  bool initialized;
};
static_assert(sizeof(keys) / sizeof(*keys) == 88);
struct Piano {
  Bridge bridge;
  Action action;
  Voice voices[Voices];
  Body board;
  int presses[88];
  float pedal, soft, fadeL, fadeR, fadeFall;
  Vec mix;
  float smoothing, resonance;
  int high, held, tailFrames;
};
static_assert(sizeof(Piano) < 4194304);
static inline float clamp(float x, float lo, float hi) {
  return fminf(hi, fmaxf(lo, x));
}
static float lift(float cc, const float *p) {
  float opening = p[15] > 0 ? clamp(.5f + (cc - .5f) / p[15], 0, 1)
                            : (cc >= .5f ? 1.f : 0.f);
  return fmaxf(opening, p[5]);
}

// Solve the short felt collision once per note. Area scales with the change
// of momentum. The pressure pulse then drives every string coordinate.
// A narrower component models the fast surface layer of the felt.
static float hammer(Voice &voice, float speed, float hardness, float hz,
                    float sr, float returning, float crown) {
  float incident = .43f + 1.2f * speed;
  float v = incident - returning, x = 0, impulse = 0;
  float timeScale = (.00014f + .00112f / (1 + hz / 165)) / 3.22f;
  float samples = sr * timeScale;
  int sub = int(1 + 9 / samples);
  float step = 1 / (sub * samples);
  int n = 0;
  bool contact = true;
  while (contact && n < MaxContact) {
    float force = 0;
    for (int i = 0; i < sub; i++) {
      x += step * v;
      if (x <= 0) {
        contact = false;
        break;
      }
      float load = hardness * x * sqrtf(x);
      v -= step * load;
      force += load * step;
    }
    if (force > 0) {
      voice.force[n++] = force;
      impulse += force;
    }
  }
  if (!n) {
    n = 1;
    voice.force[0] = impulse = 1;
  }
  float scale = clamp(impulse / (2 * incident), .84f, 1.16f);
  for (int i = 0; i < n; i++)
    voice.force[i] *= .48f * scale / impulse;
  if (crown > 0) {
    float sigma =
        fmaxf(.001f, (.000017f + .000007f * (1 - speed)) * sr * crown);
    float weight = 0, surface[MaxContact];
    for (int i = 0; i < n; ++i) {
      float dx = (i - n / 2) / sigma;
      surface[i] = expf(-.5f * dx * dx);
      weight += surface[i];
    }
    for (int i = 0; i < n; ++i)
      voice.force[i] += .52f * scale * surface[i] / weight;
  } else {
    voice.force[n / 2] += .52f * scale;
  }
  voice.contacts = n;
  // Reference pressure width for the calibrated felt. It prevents the
  // nominal spectral roll-off being applied twice when exciting the modes.
  return timeScale * .626f * powf(incident, -.2f);
}
static Vec noise(UInt4 &seed) {
  seed = seed * 1664525u + 1013904223u;
  UInt4 z = (seed ^ (seed >> 16)) * 2246822519u;
  return __builtin_convertvector((Int4)(z ^ (z >> 13)), Vec) * 8.06549e-10f;
}
static void excite(Action &a, Voice &v, int key, int hi, float t, float vol,
                   float rate, float edge) {
  if (!a.delay) {
    a.rng = UInt4{98123, 2288101, 15944867, 437133};
    a.slow = expf(-7.4f / rate);
    a.treble = expf(-9.7f / rate);
    a.closed = expf(-14.2f / rate);
    a.fast = expf(-48.f / rate);
    a.delay = int(fminf(.0045f * rate, 2048));
    for (int i = 0; i < Bands; i++) {
      auto &f = a.filters[i / 4];
      int j = i % 4;
      float w = Tau * fminf(.45f, boardHz[i] / rate);
      float alpha = sinf(w) / (2 * boardQ[i]);
      f.a1[j] = 2 * cosf(w) / (1 + alpha);
      f.a2[j] = (alpha - 1) / (alpha + 1);
      f.b0[j] = alpha / (1 + alpha);
    }
  }
  // The highest strings lose their broad residual motion noticeably
  // faster. Blend two energy decays so an upper note does not change the
  // losses of other strings sharing the same bridge.
  float upper = clamp((key - 99) / 7.f, 0, 1);
  a.remaining = int(rate * 2.52f);
  auto &impact = actions[key - 21];
  auto &low = impact[hi - 1];
  auto &high = impact[hi];
  vol *= sqrtf(rate / 48000);
  for (int i = 0; i < Bands; i++) {
    auto &f = a.filters[i / 4];
    int j = i % 4;
    float slow = vol * (low.slow[i] + t * (high.slow[i] - low.slow[i]));
    float fast = vol * (low.fast[i] + t * (high.fast[i] - low.fast[i]));
    if (edge != 0) {
      // Keep the broad, fast bridge excitation in proportion to the
      // resolved upper partials. The slow reservoir is unaffected.
      float high = clamp((boardHz[i] - 2050.f) / 3150.f, 0, 1);
      fast *= expf(.46f * edge * high *
                   (.67f + .34f * clamp((boardHz[i] - 5200.f) / 3500.f, 0, 1)));
    }
    v.bodyDrive[i / 4][j] = .66f * slow * slow;
    f.slow[j] += v.bodyDrive[i / 4][j] * (1 - upper);
    f.treble[j] += v.bodyDrive[i / 4][j] * upper * 1.33f;
    f.fast[j] += fast * fast * (boardHz[i] < 400 ? .65f : 1.f);
  }
}
static Vec filter(Section &s, const Filter &f, Vec x) {
  Vec u = f.a1 * s.one + f.a2 * s.two + f.b0 * (x - s.older);
  Vec y = f.a1 * s.y1 + f.a2 * s.y2 + f.b0 * (u - s.two);
  s.older = s.last;
  s.last = x;
  s.two = s.one;
  s.one = u;
  s.y2 = s.y1;
  s.y1 = y;
  return y;
}
// Transfer just this key's remaining bridge energy into the damped
// reservoir. A detached upper note must not damp a held bass underneath.
static void settle(Action &a, const Voice &v, int i, float sr, float share,
                   int advance) {
  int age = v.age + v.travel + advance;
  if (age >= 2.52f * sr || i >= a.remaining)
    return;
  float upper = clamp((v.key - 99) / 7.f, 0, 1);
  float fraction = share * powf(a.slow, float(age)) * (1 - upper);
  float high = share * upper * 1.33f * powf(a.treble, float(age));
  for (int b = 0; b < Bands / 4; b++) {
    Vec energy = v.bodyDrive[b] * fraction;
    Vec treble = v.bodyDrive[b] * high;
    if (a.pending[i]) {
      a.transfer[i][b] += energy;
      a.upper[i][b] += treble;
    } else {
      a.transfer[i][b] = energy;
      a.upper[i][b] = treble;
    }
  }
  a.pending[i] = true;
}
static void caseSound(Action &a, int i, float &l, float &r, float level) {
  if (!a.remaining)
    return;
  --a.remaining;
  if (a.pending[i]) {
    for (int b = 0; b < Bands / 4; b++) {
      auto &f = a.filters[b];
      Vec transfer = __builtin_elementwise_min(a.transfer[i][b], f.slow);
      f.slow -= transfer;
      Vec high = __builtin_elementwise_min(a.upper[i][b], f.treble);
      f.treble -= high;
      f.closed += transfer + high;
    }
    a.pending[i] = false;
  }
  Vec x = 0, y = 0;
  for (auto &f : a.filters) {
    Vec drive =
        __builtin_elementwise_sqrt(f.slow + f.fast + f.closed + f.treble);
    f.treble = (f.treble > Vec(1.e-23f)) ? f.treble * a.treble : Vec(0);
    f.closed = (f.closed > Vec(1.e-23f)) ? f.closed * a.closed : Vec(0);
    f.slow = (f.slow > Vec(1.e-23f)) ? f.slow * a.slow : Vec(0);
    f.fast = (f.fast > Vec(1.e-23f)) ? f.fast * a.fast : Vec(0);
    Vec u = noise(a.rng) * drive, w = noise(a.rng) * drive;
    x += filter(f.left, f, u);
    y += filter(f.right, f, w);
  }
  int pos = a.pos;
  l += a.lineL[pos] * level;
  r += a.lineR[pos] * level;
  a.lineL[pos] = sum(x);
  a.lineR[pos] = sum(y);
  if (++a.pos >= a.delay)
    a.pos = 0;
}
static int choose(Piano &p, float sr) {
  int slot = 0;
  float best = 1e8f;
  for (int i = 0; i < Voices; i++) {
    auto &v = p.voices[i];
    if (!v.count)
      return i;
    // A treble voice may already be inaudible while a much earlier bass
    // still carries the harmony. Protect new attacks, then use output level.
    float level =
        v.level * (v.played ? 1.85f : 1.f) + (v.age < .035f * sr ? 1.f : 0.f);
    if (level < best) {
      best = level;
      slot = i;
    }
  }
  // Carry the outgoing pressure continuously through a short fade.
  p.fadeL += p.voices[slot].lastL;
  p.fadeR += p.voices[slot].lastR;
  return slot;
}
static void strike(Piano &s, int key, float hz, float vel, float rate,
                   const float *p) {
  const auto &k = keys[key - 21];
  if (!s.presses[key - 21])
    ++s.held;
  s.presses[key - 21] = 1;
  float returning = 0;
  float openness = lift(s.pedal, p);
  for (int i = 0; i < s.high; i++) {
    auto &a = s.voices[i];
    if (a.count && a.key == key) {
      // A returning string changes the relative impact speed on a restrike.
      returning += .34f * a.lastL + .22f * a.lastR;
      float retained =
          (a.played ? .61f : .65f) + openness * (a.played ? .35f : .31f);
      a.rebound = int(.032f * rate);
      a.reduction = powf(retained, 1.f / a.rebound);
      // A key has one damper, shared by every strike on that key.
    }
  }
  int slot = choose(s, rate);
  if (slot >= s.high)
    s.high = slot + 1;
  Voice &v = s.voices[slot];
  v.key = key;
  v.played = true;
  v.count = v.age = 0;
  v.lastL = v.lastR = 0;
  v.level = 0;
  v.levelFall = expf(-28 / rate);
  v.tail = int(14 * rate * p[2]);
  v.tailFall = expf(-1.85f / (rate * p[2]));
  // The shift pedal moves the felt sideways. It reduces the effective
  // strike, softens the contact and changes the balance of the unisons.
  float soft = fmaxf(p[14], s.soft);
  float hardness = p[0] * (1 - .32f * soft);
  vel = powf(clamp(vel, .0001f, 1), p[8]) * (1 - .145f * soft);
  float speed = 127 * vel;
  int hi = 1;
  while (hi < Levels - 1 && layers[hi] < speed)
    ++hi;
  float t =
      clamp((speed - layers[hi - 1]) / (layers[hi] - layers[hi - 1]), 0, 1);
  auto coeff = [&](int j) {
    auto &c = calibration[key - 21];
    return c[hi - 1][j] + t * (c[hi][j] - c[hi - 1][j]);
  };
  float sigma = hammer(v, vel, hardness, hz, rate,
                       clamp(returning, -.075f, .075f), Direct ? p[18] : 0);
  float relative = powf(hardness, -.4f);
  // The softest velocities share the threshold at which the hammer
  // escapes. A lighter adjusted touch below one can still tend to zero.
  float volume = layers[0] <= 4
                     ? fminf(1, speed) * fminf(1, .979f + .00525f * speed)
                     : fminf(1, speed / layers[0]);
  auto &trim = touchTrim[key - 21];
  float coordinate = clamp(speed - 1, 0, 126);
  int lower = coordinate < 125 ? int(coordinate) : 125;
  volume *= expf(trim[lower] +
                 (coordinate - lower) * (trim[lower + 1] - trim[lower]));
  float travel = .0045f + .0012f * (1 - vel) + .00030f * relative;
  travel += .0032f * clamp((48 - key) * .044f, 0, 1);
  // Fourth pedal. At comparable action force, the available work scales
  // with the remaining stroke. Its square root changes the impulse without
  // substituting a different felt contact or shifting the unisons sideways.
  // Only part of the key-to-string latency is free hammer travel.
  float stroke = Direct ? sqrtf(1.f - .70f * p[23]) : 1.f;
  volume *= stroke;
  float bass = Direct ? clamp((54.f - key) / 18.f, 0, 1) : 0;
  float flight = rate * (travel + coeff(6) - .0016f * bass) * p[12];
  v.lag =
      int(fmaxf(0, flight * (1.f - .50f * (1.f - stroke)) - v.contacts / 2));
  v.travel = v.lag;
  v.closing = 0;
  v.contactAge = v.seatedLoad = v.transferred = v.travelWork = 0;
  float cushion = 0, clarity = 0, rapid = 1;
  v.relief = v.rim.left = 0;
  v.coating = 0;
  float loud = 0;
  if (Direct) {
    float u = clamp((speed - 68) / 59, 0, 1);
    cushion = p[19] * u * u * (3 - 2 * u) *
              (.16f + .84f * clamp((key - 38) / 24.f, 0, 1));
    // The short, brilliant front and the slower speaking string need
    // different weights. Short treble strings already expose their upper bands.
    float keyboard = 1.f - .32f * clamp((key - 52) / 37.f, 0, 1);
    float playing = .75f + .25f * clamp((speed - 18) / 32.f, 0, 1);
    clarity = p[22] * keyboard * playing * (1 - .46f * soft);
    v.relief = int(rate * .055f);
    // Give the long, heavy wound courses more time to load the bridge.
    // Keep their initial low thump behind the resolved contact partials.
    float plain = clamp((key - 33) / 24.f, 0, 1);
    float surface = clamp(.16f + .36f * clarity, 0, 1);
    rapid = .82f + plain * (.27f + .68f * surface) + .32f * bass;
    v.coating = .83f - .14f * plain - .16f * plain * surface - .15f * bass;
    v.frontStep = expf(-1 / (rate * (.00321f + .00128f * (1 - vel)) *
                             (1 - .35f * plain * surface)));
#ifdef F308_DIRECT
    const auto &radiated = pressureAtKey[key - 21];
    loud = expf(radiated[hi - 1] + t * (radiated[hi] - radiated[hi - 1]));
    v.rim.start(key, rate, vel, loud * volume * (1 - .25f * soft), p[17]);
#endif
  }
  excite(s.action, v, key, hi, t, volume * (1 - .19f * soft), rate, clarity);
  v.rebound = 0;
  v.rise = 0;
  v.growth =
      1 - expf(-(.0001f + rapid / (.0031f + .005f / (1 + hz / 110))) / rate);
  v.gain = expf(coeff(0));
  v.damper = 0;
  v.seated = v.engaged = false;
  v.first = int(1.05f * rate * p[2]);
  v.second = int(2.95f * rate * p[2]);
  v.decayA = expf(-coeff(3) / (rate * p[2]));
  v.decayB = expf(-coeff(4) / (rate * p[2]));
  v.decayC = expf(-tailLoss[key - 21] / (rate * p[2]));
  v.contactTone = expf(coeff(5) * 1.35f) - 1;
  v.contactDecay = expf(-42 / rate);
  float pan = coeff(1);
  float mid = expf(-.5f * coeff(2)) * .5f, side = .25f / mid;
  float ll = (mid + side) * (1 - pan), lr = (mid - side) * (1 - pan);
  float rr = (mid + side) * (1 + pan), rl = (mid - side) * (1 + pan);
  float delta = (hardness - 1) * 1.10f + (.4f - .4f * relative);
  auto &tuning = tension[key - 21];
  float tensionRatio =
      exp2f((tuning[hi - 1] + t * (tuning[hi] - tuning[hi - 1])) / 1200);
  // The radiation coefficients use the analytic string coordinates at
  // six milliseconds. Move that phase origin to the centre of pressure.
  float impulse = 0, moment = 0;
  for (int sample = 0; sample < v.contacts; sample++) {
    impulse += v.force[sample];
    moment += sample * v.force[sample];
  }
  int natural = int(rate * (travel + coeff(6)) - v.contacts / 2);
  float dTime = (natural + moment / impulse) / rate - .006f;
#ifdef F308_DIRECT
  float shading = (.31f + .69f * clamp((key - 36.f) / 20.f, 0, 1)) *
                  clamp((101.f - key) / 18.f, 0, 1);
  v.bassBridge.strike(k.f0 * tensionRatio, rate, p[2],
                      .76f * loud * volume / v.gain * (1 - .3f * soft));
  v.upper.strike(k, tensionRatio, p[1], rate, vel, moment / impulse,
                 loud * volume / v.gain * impulse * shading *
                     (1.39f + .30f * clarity) * (1 - .43f * cushion) *
                     (1 - .5f * soft));
  v.extension.lifetime = 0;
  v.extension.start(k, key, rate, tensionRatio, p[1], p[3], p[2],
                    1.41421356f * loud * volume * p[21] * (1 - .42f * soft), hi,
                    t, sigma, dTime);
#endif
  float spread = p[3];
  if (Direct)
    spread += 2.f * spread * fmaxf(0.f, 1.f - spread) / (1.f + 2.f * spread) *
              clamp((key - 32.f) / 14.f, 0, 1) *
              clamp((86.f - key) / 17.f, 0, 1);
  int count = 0;
  for (int j = 0; j < k.count; j++) {
    const auto &m = poles[k.first + j];
    float f = tensionRatio *
              (m.hz * sqrtf(1 + (p[1] - 1) * m.stiff) + (spread - 1) * m.split);
    if (f >= .46f * rate)
      continue;
    float angle = Tau * f / rate;
    float loss = expf(-m.loss / (rate * p[2]));
    float a = m.drive[hi - 1], b = m.drive[hi];
    // Interpolate amplitudes in log space to keep pianissimo controllable.
    float amp = volume * a * powf(b / a, t) * expf(delta * f / (f + 1800));
    if (Direct && m.order > 1) {
      float weight = fminf(1.f, (m.order - 1) * .78f) *
                     fminf(1.f, 6.f / m.order) * 2100 / (1200 + f);
      amp *= expf(.115129255f * p[16] * weight);
    }
    amp *= 1 - soft * (.10f + .10f * m.split / (.12f + fabsf(m.split)));
    auto &g = v.groups[count / Lanes];
    int lane = count % Lanes;
    if (!lane)
      g.expires = int(fminf(26, 15 / m.loss) * rate * p[2]);
    g.c[lane] = cosf(angle) * loss;
    g.s[lane] = sinf(angle) * loss;
    g.prompt[lane] = g.contact[lane] = 0;
    if (Direct) {
      // A broader pressure footprint opposes short waves on a strong
      // blow. Its effect is largest while the bridge is still accelerating.
      float bend = fmaxf(0, (f * f - hz * hz) / (2130.f * 2130.f));
      float patch = m.order > 1 ? bend / (1 + .73f * bend) : 0;
      float cover =
          cushion * patch * (1 - .44f * clamp((key - 84) / 18.f, 0, 1));
      float fast = m.loss / (m.loss + 16.f);
      // Separate a short contact edge from the sustained pressure.
      // The footprint excludes the fundamental and saturates above 5 kHz.
      float lift = clamp((f - 1300.f) / 2400.f, 0, 1);
      float sharp = clamp((f - 3200.f) / 3200.f, 0, 1);
      float edge = m.order > 1 ? clarity * (.76f * lift + .24f * sharp) : 0;
      float late = .054f + .061f * fast - .073f * sharp;
      // Moving away from the lid axis attenuates short waves gradually.
      // Direction changes radiation only, never pitch, loss or contact.
      float offAxis = 1 - p[20];
      float directivity = f * f / (f * f + 2400.f * 2400.f);
      amp *= expf(-cover * (.115f + .078f * fast) + edge * late -
                  .62f * offAxis * directivity);
      g.prompt[lane] = 1 - expf(-cover * (.435f + .25f * fast) +
                                edge * (.615f + .10f * fast));
      // Give the bottom courses more fundamental and carry the first
      // partial into the middle register, without raising the whole note.
      float root = clamp((545.f - f) / 230.f, 0, 1);
      float body = m.order == 1 ? .29f + .12f * bass : .19f * bass;
      amp *= expf(root * body);
      // Cap the prompt contribution of prominent upper modes relative
      // to this key's calibrated pressure. The slower string remains.
      if (m.order > 1 && f > 1450.f) {
        float power = m.l * m.l + m.r * m.r + m.ql * m.ql + m.qr * m.qr;
        float relative = amp * v.gain / fmaxf(1.e-9f, volume * loud);
        float ratio = relative * relative * power *
                      (5.f + 116.f * lift * lift + 2750.f * sharp);
        float edgeLoss = (.12f + .62f * ratio / (1.f + ratio)) *
                         clamp((f - 1450.f) / 1250.f, 0, 1);
        g.prompt[lane] += (1 - g.prompt[lane]) * edgeLoss;
        amp *= 1 - .20f * edgeLoss;
      }
      // Bring the pitched strike forward with the rim. Scale the remaining
      // prompt response so the upper-mode restraint still applies. The
      // existing 55 ms envelope leaves the sustained string unchanged.
      float presence = clamp((f - 490.f) / 1190.f, 0, 1);
      float taper = clamp((4900.f - f) / 2050.f, 0, 1);
      float tap = (.055f + .32f * presence) * taper *
                  (.61f + .55f * vel) * (1 - .38f * soft);
      g.prompt[lane] -= (1 - g.prompt[lane]) * tap;
      // Let the fundamental and low orders bloom behind the hammer.
      // Compensate the prompt path to preserve the initial contact.
      float fill = .30f * clamp((690.f - f) / 295.f, 0, 1) +
                   .35f * clamp((246.f - f) / 106.f, 0, 1);
      if (m.order > 1) {
        float q = f / 840.f - 840.f / f;
        fill += .19f * clamp((82.f - key) / 12.f, 0, 1) / (1 + q * q);
        fill += .48f * clamp((key - 68.f) / 13.f, 0, 1) *
                clamp((101.f - key) / 8.f, 0, 1) *
                clamp((6500.f - f) / 1800.f, 0, 1);
      }
      amp *= expf(fill);
      g.prompt[lane] = 1 - (1 - g.prompt[lane]) * expf(-.84f * fill);
      // Finite damper width preferentially absorbs higher derivatives of
      // string displacement. Use the order as well as the acoustic frequency.
      float n = float(m.order - 1);
      g.contact[lane] = (.19f * n / (2.f + n) + .18f * patch);
    }
    float w = Tau * f * sigma;
    g.drive[lane] = amp / (.52f + .48f * expf(-.5f * w * w));
    g.x[lane] = g.y[lane] = 0;
    float phase = Tau * f * dTime;
    if (m.order <= PhaseOrders) {
      auto &a = angleOffset[key - 21][m.order - 1];
      phase += a[hi - 1] + t * (a[hi] - a[hi - 1]);
    }
    float c = cosf(phase), sine = sinf(phase);
    float lx = m.l * c + m.ql * sine, ly = m.ql * c - m.l * sine;
    float rx = m.r * c + m.qr * sine, ry = m.qr * c - m.r * sine;
    g.l[lane] = lx * ll + rx * lr;
    g.ql[lane] = ly * ll + ry * lr;
    g.r[lane] = rx * rr + lx * rl;
    g.qr[lane] = ry * rr + ly * rl;
    ++count;
  }
  while (count % Lanes) {
    auto &g = v.groups[count / Lanes];
    int j = count % Lanes;
    g.prompt[j] = g.contact[j] = 0;
    g.drive[j] = g.x[j] = g.y[j] = g.c[j] = g.s[j] = g.l[j] = g.r[j] = g.ql[j] =
        g.qr[j] = 0;
    ++count;
  }
  v.count = count / Lanes;
}

static void couple(Piano &p, float *l, float *r, int frames, float sr,
                   float pedal, float amount) {
  auto &bridge = p.bridge;
  if (!bridge.initialized) {
    const auto *key = keys;
    bridge.closed = expf(-43 / sr);
    for (int k = 0; k < 88; k++) {
      auto &g = bridge.strings[k / 4];
      int j = k % 4;
      float f = key[k].f0;
      float loss = .87f + .00155f * f;
      float step = expf(-loss / sr);
      float theta = Tau * f / sr;
      g.c[j] = cosf(theta) * step;
      g.s[j] = sinf(theta) * step;
      g.step[j] = (1 - step) * clamp(3.8f / loss, .65f, 2.6f);
      g.pan[j] = (k - 42) * .0085f;
      for (int order = 2; order <= 3; order++) {
        float b = key[k].b;
        float partial = f * order * sqrtf((1 + b * order * order) / (1 + b));
        float damping = 1.28f + .37f * (order - 2) + .00173f * partial;
        float decay = expf(-damping / sr);
        int lane = j + (order - 2) * 4;
        float angle = Tau * partial / sr;
        g.hc[lane] = cosf(angle) * decay;
        g.hs[lane] = sinf(angle) * decay;
        float coupling = order == 2 ? .47f : .29f;
        g.hstep[lane] =
            partial < .45f * sr
                ? coupling * (1 - decay) * clamp(3.8f / damping, .65f, 2.6f)
                : 0;
      }
    }
    bridge.initialized = true;
  }
  Vec left[Block] = {}, right[Block] = {};
  float open = pedal;
  for (int group = 0; group < 22; group++) {
    auto &g = bridge.strings[group];
    auto held = p.presses + group * 4;
    if (!open && !g.ringing && !(held[0] | held[1] | held[2] | held[3]))
      continue;
    Vec gates;
    for (int j = 0; j < 4; j++)
      gates[j] = p.presses[group * 4 + j] ? 1.f : open;
    Vec damp = bridge.closed + (1 - bridge.closed) * gates;
    Vec c = g.c * damp, s = g.s * damp;
    Vec drive = g.step * gates;
    Vec x = g.x, y = g.y;
    Modes hdamp = __builtin_shufflevector(damp, damp, 0, 1, 2, 3, 0, 1, 2, 3);
    Modes hc = g.hc * hdamp, hs = g.hs * hdamp;
    Modes hdrive =
        g.hstep * __builtin_shufflevector(gates, gates, 0, 1, 2, 3, 0, 1, 2, 3);
    Modes hx = g.hx, hy = g.hy;
    for (int i = 0; i < frames; i++) {
      // Project the bridge motion onto the undamped string's
      // velocity. The secondary bank never feeds itself through the mix.
      Vec pressure = .5f * (l[i] + r[i]) - g.self[i];
      x += drive * pressure;
      hx += hdrive *
            __builtin_shufflevector(pressure, pressure, 0, 1, 2, 3, 0, 1, 2, 3);
      g.self[i] = 0;
      Vec nx = x * c - y * s;
      y = x * s + y * c;
      x = nx;
      // A held lower string can sing in response to a higher note, too.
      Modes next = hx * hc - hy * hs;
      hy = hx * hs + hy * hc;
      hx = next;
      Vec motion = x + hx.lo + hx.hi;
      Vec side = g.pan * motion + .41f * (y + hy.lo + hy.hi);
      left[i] += motion - side;
      right[i] += motion + side;
    }
    auto active = (__builtin_elementwise_abs(x) +
                   __builtin_elementwise_abs(y)) > Vec(1.e-18f);
    g.x = active ? x : Vec(0);
    g.y = active ? y : Vec(0);
    auto harmonics = (__builtin_elementwise_abs(hx) +
                      __builtin_elementwise_abs(hy)) > Modes(1.e-18f);
    g.hx = harmonics ? hx : Modes(0);
    g.hy = harmonics ? hy : Modes(0);
    active |= harmonics.lo | harmonics.hi;
    g.ringing = (active[0] | active[1] | active[2] | active[3]) != 0;
  }
  for (int i = 0; i < frames; i++) {
    p.resonance += p.smoothing * (amount - p.resonance);
    if (fabsf(p.resonance - amount) < 1.e-7f)
      p.resonance = amount;
    l[i] += p.resonance * sum(left[i]);
    r[i] += p.resonance * sum(right[i]);
  }
}
static void soundboard(Body &b, float &l, float &r, float sr, float wet) {
  constexpr float ms[] = {.0137f, .0173f, .0231f, .0299f,
                          .0373f, .0431f, .0539f, .0673f};
  float total = 0;
  for (int j = 0; j < 8; ++j) {
    if (!b.len[j])
      b.len[j] = int(fminf(ms[j] * sr, 16382.f)) | 1;
    b.lp[j] += .58f * (b.line[j][b.pos[j]] - b.lp[j]);
    if (fabsf(b.lp[j]) < 1.e-22f)
      b.lp[j] = 0;
    total += b.lp[j];
  }
  for (int j = 0; j < 8; ++j) {
    float drive = (j & 1) ? l : r;
    float next = drive * .19f + .78f * (b.lp[j] - total * .25f);
    b.line[j][b.pos[j]] = fabsf(next) > 1.e-20f ? next : 0;
    if (++b.pos[j] == b.len[j])
      b.pos[j] = 0;
  }
  l += wet * (b.lp[0] - b.lp[2] + b.lp[4] - b.lp[6]);
  r += wet * (b.lp[1] - b.lp[3] + b.lp[5] - b.lp[7]);
}

static bool closeDamper(Voice &v, Action &action, int start, int frames,
                        float sr, float pedal, const float *p, float *work) {
  // Cross-fade to the free top strings over the break in the dampers.
  float lift = Direct ? clamp((v.key - 83) / 7.f, 0, 1) : 0;
  float pressure = v.played ? 0 : (1 - pedal);
  float damped = 1 - lift * lift * (3 - 2 * lift);
  if (!damped)
    pressure = 0;
  float rate = 1.f / (sr * p[7]);
  float contact = 1.f / (.009f * sr);
  if (!v.seated && !v.engaged && pressure > 0) {
    // The same falling damper closes differently on a fresh strike
    // and on strings that have had time to lose their initial energy.
    float time = v.age / sr;
    int j = time < .56f ? 0 : 1;
    float t = clamp(j ? (time - .56f) / .7f : (time - .12f) / .44f, 0, 1);
    auto &d = felt[v.key - 21];
    for (int h = 0; h < 3; h++)
      v.damping[h] = d[j][h] + t * (d[j + 1][h] - d[j][h]);
  }
  v.engaged = v.seated || pressure > 0;
  if (!v.engaged && !v.damper && !v.seatedLoad)
    return false;
  for (int i = start; i < frames; ++i) {
    float elapsed = 0;
    if (!Direct) {
      // Keep the original reference probe for fitting each microphone.
      v.damper += contact * ((v.seated ? 1 : pressure) - v.damper);
      v.closing = (v.seated || pressure >= .999f) ? v.closing + 1 : 0;
      if (!v.seated && v.closing > int(.001f * sr * p[11])) {
        v.seated = true;
        settle(action, v, i, sr, 1, i - start);
      }
      elapsed = v.closing / sr;
    } else {
      // Integrate the actual closure. A shallow brush leaves a small
      // fraction of the energy irreversibly absorbed, even under a rapid
      // repedal. At full lift an unseated damper returns to rest.
      float gap = 1 - pressure;
      v.travelWork = pressure > 0 ? v.travelWork + (1 - gap * gap * gap) : 0;
      float progress =
          clamp((v.travelWork - .001f * sr * p[11]) / (.0075f * sr), 0, 1);
      float seal =
          pressure * pressure * progress * progress * (3 - 2 * progress);
      v.seatedLoad = fmaxf(v.seatedLoad, seal);
      if (v.seatedLoad > v.transferred + .03125f ||
          (v.seatedLoad == 1 && v.transferred < 1)) {
        settle(action, v, i, sr, v.seatedLoad - v.transferred, i - start);
        v.transferred = v.seatedLoad;
      }
      v.damper += contact * (fmaxf(pressure, v.seatedLoad) - v.damper);
      v.contactAge += v.damper / sr;
      elapsed = v.contactAge;
    }
    if (v.damper < 1.e-15f)
      v.damper = 0;
    float a = v.damping[0], b = v.damping[1], c = v.damping[2];
    float absorb = a + (b - a) * clamp((elapsed - .080f) / .168f, 0, 1) +
                   (c - b) * clamp((elapsed - .37f) / .31f, 0, 1) +
                   .325f * clamp(elapsed * 9, 0, 1);
    float seating = .91f + .41f * clamp((v.key - 28) / 28.f, 0, 1);
    work[i] = rate * absorb * v.damper;
    if (Direct) {
      float bass = clamp((55.f - v.key) / 14.f, 0, 1);
      // A soft first touch gives way to firm seating. Let the wound
      // courses carry longer, but clear the tenor before the room tail.
      float closure = 1 - (.56f + .13f * bass) *
                              clamp((.26f - elapsed) / .16f, 0, 1);
      closure += .13f * (1 - bass) * clamp((elapsed - .20f) / .08f, 0, 1) *
                 clamp((.49f - elapsed) / .09f, 0, 1);
      work[i] *= seating * damped * closure;
    }
  }
  return true;
}

static void render(Voice &v, StringGroup *strings, Action &action, float *left,
                   float *right, int frames, float sr, float pedal,
                   const float *p) {
  int start = 0;
  if (v.lag > 0) {
    start = v.lag < frames ? v.lag : frames;
    v.lag -= start;
    if (start == frames)
      return;
  }
  while (v.count && v.age >= v.groups[v.count - 1].expires)
    --v.count;
  if (!v.count)
    return;
  float work[Block] = {}, front[Block] = {};
  bool damp = closeDamper(v, action, start, frames, sr, pedal, p, work);
  bool selective = damp && Direct;
  int endFront = start + v.relief - v.age;
  if (endFront > frames)
    endFront = frames;
  for (int i = start; i < endFront; ++i) {
    float t = 1 - float(v.age + i - start) / v.relief;
    front[i] = t * t * t;
  }
  Modes L[Block] = {}, R[Block] = {};
#ifdef F308_DIRECT
  if (v.extension.lifetime > v.age)
    v.extension.move(start, frames, v.age, v.contacts, v.force, work, L, R);
#endif
  int j = 0;
  // Interleave two independent unison groups during free decay.
  // Each still uses the original recurrence and accumulation order.
  if (Direct && !selective && v.age >= v.contacts && endFront <= start) {
    for (; j + 1 < v.count && v.groups[j + 1].expires >= v.age + frames - start;
         j += 2) {
      auto &one = v.groups[j];
      auto &two = v.groups[j + 1];
      Modes x = one.x, y = one.y, u = two.x, w = two.y;
      for (int i = start; i < frames; ++i) {
        L[i] += x * one.l + y * one.ql;
        R[i] += x * one.r + y * one.qr;
        L[i] += u * two.l + w * two.ql;
        R[i] += u * two.r + w * two.qr;
        Modes nx = x * one.c - y * one.s;
        Modes nu = u * two.c - w * two.s;
        y = y * one.c + x * one.s;
        w = w * two.c + u * two.s;
        x = nx;
        u = nu;
      }
      auto live = (__builtin_elementwise_abs(x) +
                   __builtin_elementwise_abs(y)) > Modes(1.e-18f);
      one.x = live ? x : Modes(0);
      one.y = live ? y : Modes(0);
      live = (__builtin_elementwise_abs(u) + __builtin_elementwise_abs(w)) >
             Modes(1.e-18f);
      two.x = live ? u : Modes(0);
      two.y = live ? w : Modes(0);
    }
  }
  for (; j < v.count; j++) {
    auto &m = v.groups[j];
    Modes x = m.x, y = m.y;
    int end = m.expires - v.age + start;
    if (end > frames)
      end = frames;
    int i = start;
    int shaped = start + v.contacts - v.age;
    if (endFront > shaped)
      shaped = endFront;
    for (; i < end && i < shaped; i++) {
      int age = v.age + i - start;
      if (age < v.contacts)
        x += m.drive * v.force[age];
      Modes weight = 1 - m.prompt * front[i];
      L[i] += (x * m.l + y * m.ql) * weight;
      R[i] += (x * m.r + y * m.qr) * weight;
      Modes nx = x * m.c - y * m.s;
      y = y * m.c + x * m.s;
      x = nx;
      if (selective) {
        Modes loss = 1 - work[i] * m.contact;
        x *= loss;
        y *= loss;
      }
    }
    if (selective) {
      for (; i < end; ++i) {
        L[i] += x * m.l + y * m.ql;
        R[i] += x * m.r + y * m.qr;
        Modes loss = 1 - work[i] * m.contact;
        Modes nx = x * m.c - y * m.s;
        y = (y * m.c + x * m.s) * loss;
        x = nx * loss;
      }
    }
    for (; i < end; i++) {
      L[i] += x * m.l + y * m.ql;
      R[i] += x * m.r + y * m.qr;
      Modes nx = x * m.c - y * m.s;
      y = y * m.c + x * m.s;
      x = nx;
    }
    // Fast and slow poles can share a group. Stop tiny coordinates before
    // products on the audio thread enter the subnormal range.
    auto alive = (__builtin_elementwise_abs(x) + __builtin_elementwise_abs(y)) >
                 Modes(1.e-18f);
    m.x = alive ? x : Modes(0);
    m.y = alive ? y : Modes(0);
  }
  for (int i = start; i < frames; i++) {
    if (v.gain < .000008f || v.age >= v.groups[0].expires) {
      v.count = 0;
      break;
    }
    v.rise += v.growth * (1 - v.rise);
    if (damp)
      v.gain *= 1 - work[i];
    if (v.rebound > 0) {
      --v.rebound;
      v.gain *= v.reduction;
    }
    v.gain *=
        v.age < v.first ? v.decayA : (v.age < v.second ? v.decayB : v.decayC);
    if (v.age > v.tail)
      v.gain *= v.tailFall;
    float gain = v.rise * v.gain * (1 + v.contactTone);
    if (v.contactTone != 0)
      v.contactTone =
          fabsf(v.contactTone) > 1.e-15f ? v.contactTone * v.contactDecay : 0;
    ++v.age;
    float toneL = sum(L[i].lo + L[i].hi);
    float toneR = sum(R[i].lo + R[i].hi);
#ifdef F308_DIRECT
    if (v.bassBridge.drive > 0.f)
      v.bassBridge.add(v.age <= v.contacts ? v.force[v.age - 1] : 0.f,
                       toneL, toneR);
    if (v.upper.left)
      v.upper.add(toneL, toneR);
#endif
    v.lastL = gain * toneL;
    v.lastR = gain * toneR;
    if (v.rim.left > 0)
      v.rim.ring(v.age <= v.contacts ? v.force[v.age - 1] : 0,
                 .5f * (v.lastL + v.lastR), v.lastL, v.lastR);
    if (v.coating > 1.e-6f) {
      v.lastL *= 1 - v.coating;
      v.lastR *= 1 - v.coating;
      v.coating *= v.frontStep;
    }
    v.level =
        fmaxf(v.level * v.levelFall, fmaxf(fabsf(v.lastL), fabsf(v.lastR)));
    if (strings)
      strings->self[i][(v.key - 21) % 4] += .5f * (v.lastL + v.lastR);
    left[i] += v.lastL;
    right[i] += v.lastR;
  }
}
} // namespace

extern "C" void kotone_v1(Piano *s, float *l, float *r, unsigned frames,
                          float sr, const float *p, int key, float hz,
                          float vel) {
  if (key == -5)
    s->pedal = vel;
  if (key == -2)
    s->soft = vel;
  if (key >= 21 && key <= 108) {
    if (vel > 0)
      strike(*s, key, hz, vel, sr, p);
    else {
      if (s->presses[key - 21])
        --s->held;
      s->presses[key - 21] = 0;
      for (int j = 0; j < s->high; j++)
        if (s->voices[j].key == key)
          s->voices[j].played = false;
    }
  }
  if (!frames)
    return;
  float pedal = lift(s->pedal, p);
  Vec target = {expf(.115129255f * p[9]), p[6] / .9f, p[4], p[10]};
  if (!s->smoothing) {
    s->smoothing = 1 - expf(-210 / sr);
    s->fadeFall = expf(-1200 / sr);
    s->mix = target;
    s->resonance = p[13];
  }
  // An unused instance should be free of resonator work. Allow the FDN
  // and any sympathetic strings to finish even after the last voice ends.
  if (!s->high && s->tailFrames <= 0) {
    s->mix = target;
    s->resonance = p[13];
    for (unsigned i = 0; i < frames; i++)
      l[i] = r[i] = 0;
    return;
  }
  const unsigned batch = Direct ? Block : 32;
  for (unsigned off = 0; off < frames; off += batch) {
    int n = int(frames - off < batch ? frames - off : batch);
    float left[Block] = {}, right[Block] = {};
    for (int j = 0; j < s->high; j++) {
      auto &v = s->voices[j];
      if (!v.count)
        continue;
      int k = v.key - 21;
      StringGroup *strings =
          pedal || s->presses[k] ? &s->bridge.strings[k / 4] : nullptr;
      render(v, strings, s->action, left, right, n, sr, pedal, p);
    }
    if (s->high)
      s->tailFrames = int(((pedal || s->held) ? 24.f : 7.f) * sr);
    else
      s->tailFrames -= n;
    while (s->high && !s->voices[s->high - 1].count)
      --s->high;
    couple(*s, left, right, n, sr, pedal, p[13]);
    for (int i = 0; i < n; i++) {
      float a = left[i] + s->fadeL, b = right[i] + s->fadeR;
      s->fadeL = fabsf(s->fadeL) > 1.e-18f ? s->fadeL * s->fadeFall : 0;
      s->fadeR = fabsf(s->fadeR) > 1.e-18f ? s->fadeR * s->fadeFall : 0;
      auto &mix = s->mix;
      mix += s->smoothing * (target - mix);
      mix =
          __builtin_elementwise_abs(mix - target) < Vec(1.e-7f) ? target : mix;
      caseSound(s->action, i, a, b, mix[3]);
      soundboard(s->board, a, b, sr, mix[2]);
      float mid = .5f * (a + b), side = .5f * (a - b) * mix[1];
      a = mix[0] * (mid + side);
      b = mix[0] * (mid - side);
      l[off + i] = a / sqrtf(1 + a * a);
      r[off + i] = b / sqrtf(1 + b * b);
    }
  }
}
