// Holler — a small group of pitched calls. No audio data or event sequence.
// Each throat has its own pressure, glottal phase and moving vocal tract.
#include <math.h>

namespace {
constexpr float tau = 6.28318530718f;
constexpr int poly = 12, singers = 4, harmonics = 7, grain = 32;
enum Control {
  Scoop,
  Length,
  Vowel,
  Push,
  Air,
  Crowd,
  Drift,
  Release,
  Space,
  Tail,
  Width,
  Level,
  Echo,
  Count
};

float sat(float a) { return a < 0 ? 0 : a > 1 ? 1 : a; }
float square(float a) { return a * a; }
float clean(float a) { return fabsf(a) < 1.e-18f ? 0.f : a; }
float smooth(float a) {
  a = sat(a);
  return a * a * (3 - 2 * a);
}
float randf(unsigned &seed) {
  seed ^= seed << 13;
  seed ^= seed >> 17;
  seed ^= seed << 5;
  return float(seed >> 8) * (1.f / 8388608.f) - 1.f;
}
float peak(float f, float centre, float halfwidth) {
  return 1.f / (1.f + square((f - centre) / halfwidth));
}
float limit(float a) {
  const float x = fabsf(a) - .68f;
  return x > 0 ? copysignf(.68f + x / (1 + 4 * x), a) : a;
}

// A damped tract mode for turbulent flow, matched to the voiced formants.
struct Mode {
  float lo, band, k, d;
  void tune(float f, float sr) {
    k = tanf(3.14159265f * fminf(.38f, f / sr));
    d = 1.f / (1.f + k * (k + .36f));
  }
  float tick(float x) {
    float b = (band + k * (x - lo)) * d;
    float y = lo + k * b;
    band = 2 * b - band;
    lo = 2 * y - lo;
    return b;
  }
};

struct Singer {
  float re, im, cs, sn, gain[harmonics], step[harmonics];
  float offset, wiggle, wander, onset;

  void start(unsigned &seed, int n) {
    float a = randf(seed) * 3.14159265f;
    re = cosf(a);
    im = sinf(a);
    offset = randf(seed);
    wiggle = randf(seed) * 2.f;
    wander = 0;
    onset = (n == 0   ? 0.f
             : n == 1 ? .003f
             : n == 2 ? .021f
                      : .042f) +
            .002f * (1 + offset);
    for (float &g : gain)
      g = 0;
  }

  // Spectral source-filter model. Closed-phase discontinuity excites a
  // tilted harmonic series. A widening lower resonance and a moving upper
  // resonance radiate it. The first pair part company as the vowel opens.
  void update(int n, float t, float keyHz, float sr, float effort, float crowd,
              float scoop, float drift, float mouth, float tract,
              unsigned &seed) {
    t = fmaxf(0.f, t - onset);
    const float a = smooth(t / .040f);
    const float leap = smooth((t - .100f) / .040f);
    const float relax = smooth((t - .224f) / .095f);
    const float end = smooth((t - .295f) / .21f);
    const float tension = smooth((t - .016f) / .075f);
    const float open = tension * (1 - .57f * end);
    // A single irregular settling gesture, with no repeated vibrato cycle.
    const float flit = sinf(2.6f * t + wiggle) * end;
    const float dt = grain / sr;
    wander += (1 - expf(-dt * 142)) * (randf(seed) - wander);
    float motion, amp, lip, colour;
    switch (n) {
    case 0: // Forward, bright call. A second opening lifts the pitch.
      motion = -.84f + 1.51f * a - .23f * smooth((t - .053f) / .037f) +
               1.32f * leap - 1.34f * relax - .35f * end;
      amp =
          .77f * smooth(t / .027f) * (.74f + .39f * leap) * (1 - .69f * relax);
      lip = .93f - .16f * leap;
      colour = (1.07f + .73f * leap + .19f * smooth((t - .147f) / .052f)) *
               (1 - .39f * relax);
      break;
    case 1: // Round, almost level lower edge of the vowel.
      motion = -.44f + .42f * a - .30f * tension + .27f * end;
      amp = crowd * 1.03f * smooth(t / .011f) *
            (1 - .65f * smooth((t - .164f) / .107f));
      lip = 1.13f - .12f * leap;
      colour = .22f;
      break;
    case 2: // Late, slightly tighter second throat.
      motion = -1.09f + 1.78f * a - .39f * tension - .23f * end;
      amp = crowd * .48f * smooth(t / .059f) * (.67f + .36f * open);
      lip = .82f - .27f * leap;
      colour = 1.06f + .15f * leap;
      // The quieter singer recedes as the leading vowel closes.
      amp *= 1 - .46f * relax;
      break;
    default:
      motion = -1.07f + 1.35f * a + .50f * leap - 1.01f * relax - .19f * end;
      amp = crowd * .32f * smooth(t / .033f);
      lip = .74f;
      colour = .70f;
      break;
    }
    const float shake = drift * (.085f * offset + .074f * flit + .28f * wander);
    const float hz = keyHz * exp2f((scoop * motion + shake) / 12.f);
    amp *= 1.f + .075f * drift * wander;
    const float decay = expf(-fmaxf(0.f, t - (n == 0 ? .215f : .225f)) *
                             (n == 0 ? 15.3f : 11.4f));
    amp *= decay;
    const float angle = tau * fminf(.49f, hz / sr);
    float scale = 1.5f - .5f * (re * re + im * im);
    re *= scale;
    im *= scale;
    sn = sinf(angle);
    cs = cosf(angle);
    const float f1 = tract * (542 + 221 * mouth + 48 * open + 13 * offset);
    const float f2 = tract * (1180 + 389 * mouth + 103 * open + 35 * (n - 1) +
                              (n == 0 ? 54 * leap : 0));
    const float f3 = tract * (2340 + 375 * mouth);
    const float pressure = .62f + .62f * effort + .16f * open;
    // Slope models the finite closing speed of the folds. Increasing the
    // pressure shortens closure, bringing up the high partials.
    float slope = 1.f;
    for (int j = 0; j < harmonics; ++j) {
      const float f = (j + 1) * hz;
      float tractGain =
          .030f + lip * peak(f, f1, tract * (145 + 57 * mouth)) +
          colour * (1.02f + 1.35f * mouth) *
              peak(f, f2, tract * (124 + 59 * mouth)) +
          (.065f + .26f * mouth * mouth) * peak(f, f3, tract * 260);
      // The front cavity strongly attenuates the higher formants of a
      // rounded call; opening the lips lifts that attenuation.
      if (j >= 3)
        tractGain *= .21f + .65f * mouth;
      float radiated = amp * slope * tractGain * sat((.482f - f / sr) * 19.f);
      step[j] = (radiated - gain[j]) / grain;
      slope *= fminf(.89f, (.39f + .27f * mouth + .21f * effort) * pressure);
    }
  }
  float tick() {
    // Chebyshev recurrence for the harmonic components of one glottal cycle.
    float prev = 0, y = im, out = 0;
    for (int h = 0; h < harmonics; ++h) {
      gain[h] += step[h];
      out += gain[h] * y;
      float next = 2 * re * y - prev;
      prev = y;
      y = next;
    }
    const float x = cs * re - sn * im;
    im = sn * re + cs * im;
    re = x;
    return out;
  }
};

struct Voice {
  Singer layer[singers];
  Mode throat, mouth, exhale;
  unsigned seed, echoFrames;
  int key, age;
  bool active, held, choke;
  float hz, speed, velo, gate, gateRate, hiss, hissStep, lastM, lastS, rank;
  void start(int note, float freq, float v, float len, unsigned serial) {
    key = note;
    hz = freq;
    velo = v;
    seed = 0x6d2b79f5u ^ (serial * 0x9e3779b9u) ^ unsigned(note * 9257);
    if (!seed)
      seed = 1;
    active = held = true;
    choke = false;
    age = 0;
    gate = gateRate = 1;
    soft = softStep = 0;
    hiss = hissStep = lastM = lastS = 0;
    speed = exp2f((.5f - len) * 2.8f);
    throat = {};
    mouth = {};
    exhale = {};
    for (int n = 0; n < singers; ++n)
      layer[n].start(seed, n);
    rank = 1;
  }

  void update(float sr, const float *p, float bend, float wheel, bool pedal) {
    const float t = (age + grain) * speed / sr;
    const float voiceHz = hz * exp2f(bend / 6);
    const float tract = powf(voiceHz / 659.2551f, .77f);
    const float push = sat(p[Push] + .37f * (velo - .78f) + .37f * wheel);
    const float vowel = sat(p[Vowel] + .065f * (velo - .78f) + .13f * wheel);
    const float group = p[Crowd] * 1.12f;
    const float amount = 1.f / sqrtf(.63f + 1.05f * group * group);
    const float effort = velo * (.85f + .15f * velo) * amount;
    for (int n = 0; n < singers; ++n)
      layer[n].update(n, t, voiceHz, sr, push, group, p[Scoop] / .68f, p[Drift],
                      vowel, tract, seed);
    const float wind =
        smooth(t / .012f) * (.86f * expf(-t * 24) + .31f * expf(-t * 4.4f) +
                             .24f * expf(-square((t - .118f) * 24)));
    hissStep = (wind * p[Air] * 2.58f - hiss) / grain;
    // Air outlasts periodic closure. Its lower resonance follows the jaw
    // back down instead of sustaining the bright top of the vowel.
    const float flow =
        smooth((t - .085f) / .17f) * expf(-fmaxf(0.f, t - .25f) * 10.f);
    softStep = (flow * p[Air] * 1.29f - soft) / grain;
    exhale.tune(tract *
                    (653.f + 116.f * vowel - 75.f * smooth((t - .155f) / .25f)),
                sr);
    throat.tune(tract * (560 + 282 * vowel), sr);
    mouth.tune(tract * (1220 + 533 * vowel), sr);
    if (choke || (!held && !pedal))
      gateRate = expf(
          -1.f / (sr * (choke ? .009f : .006f + .181f * square(p[Release]))));
    rank = gate * velo * expf(-t * 4);
    strength = effort;
    spread = .14f + .86f * smooth(t / .058f);
    fan = smooth((t - .045f) / .128f);
    if (t > 1.63f || gate < .00001f)
      active = false;
  }
  float strength, spread, fan, soft, softStep;
  void mix(float &mid, float &side) {
    float a = layer[0].tick(), b = layer[1].tick(), c = layer[2].tick(),
          d = layer[3].tick();
    hiss += hissStep;
    soft += softStep;
    const float air = randf(seed) * (.79f + .21f * layer[0].re);
    const float breath =
        hiss * (.68f * throat.tick(air) + .72f * mouth.tick(air)) +
        soft * exhale.tick(air);
    const float g = gate * strength;
    lastM =
        g * ((1.f - .08f * fan) * a + .84f * b + .8f * c + .75f * d + breath);
    lastS = g * spread * (.32f * b - .36f * c + .24f * d);
    mid += lastM;
    side += lastS;
    gate *= gateRate;
    ++age;
  }
};

// Start the room with a dense scatter of short paths. Fixed read heads
// keep the background stationary even on a sustained pitched vowel.
void scatter(float *x) {
  for (int stride = 1; stride < 8; stride *= 2)
    for (int j = 0; j < 8; j += 2 * stride)
      for (int i = j; i < j + stride; ++i) {
        const float a = x[i], b = x[i + stride];
        x[i] = a + b;
        x[i + stride] = a - b;
      }
  for (int j = 0; j < 8; ++j)
    x[j] *= .35355339f;
}

struct Diffuser {
  float line[8][4096];
  unsigned at[8], len[8];
  void init(float sr, const float *ms) {
    for (int i = 0; i < 8; ++i)
      len[i] = unsigned(fminf(4095.f, .001f * sr * ms[i])) | 1;
  }
  void process(float *x) {
    for (int i = 0; i < 8; ++i) {
      const float v = line[i][at[i]];
      line[i][at[i]] = x[i];
      x[i] = v;
      if (++at[i] >= len[i])
        at[i] = 0;
    }
    scatter(x);
  }
};

struct Room {
  Diffuser early[4];
  float delay[8][16384], low[8], loss[8], feedback[8];
  float tone, highcut, body, input;
  unsigned at[8], len[8];
  void init(float sr) {
    constexpr float ms[4][8] = {
        {1.11f, 3.02f, 4.33f, 5.89f, 7.27f, 8.13f, 10.59f, 11.96f},
        {8.83f, 2.62f, 12.41f, 6.47f, 1.62f, 14.27f, 4.98f, 10.24f},
        {4.06f, 12.86f, 6.61f, 18.62f, 15.17f, 9.21f, 2.34f, 11.19f},
        {13.74f, 18.08f, 2.38f, 8.06f, 5.84f, 16.23f, 20.35f, 10.53f}};
    for (int j = 0; j < 4; ++j)
      early[j].init(sr, ms[j]);
    constexpr float sec[8] = {.03023f, .03551f, .04318f, .04891f,
                              .05329f, .06137f, .07123f, .08083f};
    for (int j = 0; j < 8; ++j) {
      len[j] = unsigned(fminf(16383.f, sec[j] * sr)) | 1;
      loss[j] = -6.907755f * len[j] / sr;
    }
    tone = 1 - expf(-tau * 2220.f / sr);
    highcut = 1 - expf(-tau * 1630.f / sr);
    body = 1 - expf(-tau * 165.f / sr);
  }
  void tune(float tail) {
    const float time = .52f + 4.01f * tail;
    for (int i = 0; i < 8; ++i)
      feedback[i] = expf(loss[i] / time);
  }
  float bass;
  void tick(float mid, float side, float &m, float &s) {
    input = clean(input + highcut * (mid - input));
    bass = clean(bass + body * (input - bass));
    const float v = input - bass;
    float x[8] = {v, -v, v, v, -v, -v, v, -v};
    for (int i = 0; i < 8; ++i)
      x[i] += (i & 1 ? .24f : -.24f) * side;
    for (auto &stage : early)
      stage.process(x);
    float a[8];
    for (int i = 0; i < 8; ++i) {
      low[i] = clean(low[i] + tone * (delay[i][at[i]] - low[i]));
      a[i] = low[i];
    }
    m = .154f * (x[0] - x[1] + x[3] + x[6]) +
        .263f * (a[0] - a[1] + a[2] + a[3] - a[4] - a[5] + a[6] - a[7]);
    s = .116f * (x[2] + x[4] - x[5] + x[7]) +
        .162f * (a[0] + a[1] - a[2] + a[3] + a[4] - a[5] - a[6] - a[7]);
    scatter(a);
    for (int i = 0; i < 8; ++i) {
      delay[i][at[i]] = clean(x[i] + feedback[i] * a[(i + 3) & 7]);
      if (++at[i] >= len[i])
        at[i] = 0;
    }
  }
};

// One centered, band-limited repeat. Schedule the dry voice into a future
// slot so that a later tempo change cannot pitch-bend a call in flight.
// The return goes into the same room, never back into the delay.
struct Reply {
  static constexpr unsigned mask = (1u << 19) - 1;
  float line[mask + 1];
  unsigned at, frames;
  float bass, top, soft, bassStep, topStep, sampleRate;

  void tempo(float bpm) {
    if (bpm >= 10.f && bpm <= 999.f)
      frames = unsigned(fminf(float(mask), 45.f * sampleRate / bpm + .5f));
  }
  void init(float sr) {
    sampleRate = sr;
    tempo(128.f);
    bassStep = 1 - expf(-tau * 210.f / sr);
    topStep = 1 - expf(-tau * 1880.f / sr);
  }
  void send(const Voice &v) { line[(at + v.echoFrames) & mask] += v.lastM; }
  float read() {
    const float x = line[at];
    line[at] = 0;
    at = (at + 1) & mask;
    bass = clean(bass + bassStep * (x - bass));
    top = clean(top + topStep * (x - bass - top));
    soft = clean(soft + topStep * (top - soft));
    return soft;
  }
};

struct State {
  Voice voices[poly];
  Room room;
  Reply reply;

  bool ready, pedal;
  float bend, wheel, bendNow, wheelNow, p[Count], slew, fade, stealM, stealS;
  unsigned serial, tick;
  void init(float sr, const float *controls) {
    for (int j = 0; j < Count; ++j)
      p[j] = sat(controls[j] * .01f);
    room.init(sr);
    reply.init(sr);
    room.tune(p[Tail]);
    slew = 1 - expf(-102.f / sr);
    fade = expf(-650.f / sr);
    ready = true;
  }
  void event(int key, float hz, float value) {
    if (key == -2)
      wheel = sat(value);
    if (key == -3)
      bend = fmaxf(-1.f, fminf(1.f, value));
    if (key == -4)
      reply.tempo(value);
    if (key == -5)
      pedal = value >= .5f;
    if (key < 0 || key > 127)
      return;
    if (value <= 0) {
      for (auto &v : voices)
        if (v.active && v.key == key)
          v.held = false;
      return;
    }
    Voice *pick = voices;
    for (auto &v : voices) {
      if (v.active && v.key == key)
        v.choke = true;
      if (!v.active || (pick->active && v.rank < pick->rank))
        pick = &v;
    }
    if (pick->active) {
      stealM += pick->lastM;
      stealS += pick->lastS;
    }
    pick->start(key, hz, sat(value), p[Length], ++serial);
    pick->echoFrames = reply.frames;
  }
};
static_assert(sizeof(State) <= 4 * 1024 * 1024);
} // namespace

extern "C" void kotone_v1(void *memory, float *left, float *right,
                          unsigned frames, float sr, const float *controls,
                          int key, float hz, float value) {
  auto &s = *static_cast<State *>(memory);
  if (!s.ready)
    s.init(sr, controls);
  if (!frames) {
    s.event(key, hz, value);
    return;
  }
  for (unsigned i = 0; i < frames; ++i) {
    for (int j = 0; j < Count; ++j)
      s.p[j] += s.slew * (sat(.01f * controls[j]) - s.p[j]);
    s.bendNow += s.slew * (s.bend - s.bendNow);
    s.wheelNow += s.slew * (s.wheel - s.wheelNow);
    float mid = s.stealM, side = s.stealS;
    s.stealM = clean(s.stealM * s.fade);
    s.stealS = clean(s.stealS * s.fade);
    for (auto &v : s.voices)
      if (v.active) {
        if (v.age % grain == 0)
          v.update(sr, s.p, s.bendNow, s.wheelNow, s.pedal);
        if (v.active) {
          v.mix(mid, side);
          s.reply.send(v);
        }
      }
    mid += .82f * s.p[Echo] * s.reply.read();
    if ((s.tick++ & 127u) == 0)
      s.room.tune(s.p[Tail]);
    float wet, wide;
    s.room.tick(mid, side, wet, wide);
    const float space = s.p[Space], dry = 1.f - .36f * space;
    mid = dry * mid + space * 1.10f * wet;
    side = s.p[Width] * (dry * side + space * 1.11f * wide);
    const float gain = .050f * square(s.p[Level] * 2);
    left[i] = limit(gain * (mid + side));
    right[i] = limit(gain * (mid - side));
  }
}
