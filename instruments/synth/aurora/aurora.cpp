// Aurora. Each note starts from a harmonic envelope, never an audio sample.
// Pitch anchor, unison, two octaves, attack, filtered air and pluck are
// separately playable layers.
#include <cmath>

namespace {
enum Param {
  Core,
  Unison,
  Upper,
  Lower,
  Strike,
  Breath,
  Width,
  Detune,
  Rise,
  Fade,
  Kick,
  Air,
  Motion,
  Space, // drives the two send amounts and trim via the shared rack
  Level,
  Wave,
  Pluck,
  PluckDecay,
  PluckTone,
  PluckWidth,
  PluckBend,
  PluckRise,
#ifdef AURORA_PART
  Damping,
#endif
  Count
};
#ifdef AURORA_PART
// Each stand-alone instrument has its own control order and oscillator set.
// These constants also prune unused tables and per-sample oscillators.
#include "Part.h"
#else
constexpr bool hasMain = true, hasUpper = true, hasLower = true, hasPick = true;
constexpr unsigned seedOffset = 0;
#endif
constexpr int length = 512;
constexpr float pi = 3.14159265358979f;
constexpr float tau = 2 * pi;
constexpr float scale = 0x1p32f;

struct Tone {
  float key, db[20], low[5], focus[3], upper[3], distance[6];
  float colour[4], envelope[4], transient[4], motion[4], detail[5];
  float
      track[4]; // register correction for lower, second, mid and high partials
  float scoopMs, vowel, cluster, keyGain, diffusion;
  float attackTone[4]; // early core, octave, strike colour and slow opening
};
struct Pick {
  float partial[6], edge, node, spread, settle;
};
struct Complex {
  float x, y;
};
#include "Voicing.h"
constexpr int toneCount = int(sizeof(tones) / sizeof(Tone));

float bounded(float x, float a, float b) { return x < a ? a : x > b ? b : x; }
float unit(float x) { return bounded(x, 0, 1); }
float smooth(float x) {
  x = unit(x);
  return x * x * (3 - 2 * x);
}
float db(float x) { return exp2f(x * .16609640474f); }
float fall(float ms, float sr) { return expf(-1000 / (sr * ms)); }
float noise(unsigned &seed) {
  seed ^= seed << 13;
  seed ^= seed >> 17;
  seed ^= seed << 5;
  return float(int(seed)) * 0x1p-31f;
}

// Unscaled inverse transform. Pack a complete wave and its upper harmonics
// into the real and imaginary channels so the air control can move smoothly.
void inverse(Complex *x) {
  for (int a = 1, b = 0; a < length; ++a) {
    int bit = length / 2;
    while (b & bit) {
      b ^= bit;
      bit >>= 1;
    }
    b |= bit;
    if (a < b) {
      Complex tmp = x[a];
      x[a] = x[b];
      x[b] = tmp;
    }
  }
  for (int h = 1; h < length; h *= 2) {
    for (int a = 0; a < length; a += 2 * h) {
      for (int j = 0; j < h; ++j) {
        Complex w = roots[j * (length / 2 / h)];
        Complex u = x[a + j], v = x[a + j + h];
        float r = w.x * v.x - w.y * v.y, i = w.x * v.y + w.y * v.x;
        x[a + j] = {u.x + r, u.y + i};
        x[a + j + h] = {u.x - r, u.y - i};
      }
    }
  }
}

float amplitude(const Tone &t, int h, float hz, float key, bool lower) {
  // Keep the spectral formants in the same neighbourhood across registers.
  int n = lower ? (h + 1) / 2 : h;
  int count = lower ? 5 : 20;
  float a = (lower ? t.low : t.db)[n > count ? count - 1 : n - 1];
  if (n > count)
    a -= (lower ? 9.8f : 7.6f) * log2f(float(n) / count);
  float delta = (key - t.key) / 12;
  float guard = t.colour[0], pos = hz / guard, base = pos * exp2f(-delta);
  float pole = t.colour[1];
  float shift =
      10 * log10f((1 + powf(base, 2 * pole)) / (1 + powf(pos, 2 * pole)));
  float tilt =
      t.colour[2] * bounded(delta, -1.7f, 1.25f) * smooth((h - 1) * .19f);
  // Keep the slope local to the lead register. Continuing the same tilt
  // several octaves down would give an unrelated, over-bright bass.
  float correction = 0;
  if (lower && h == 1)
    correction = t.track[0];
  if (!lower && h > 1) {
    float mix = smooth((h - 3.f) * .18f);
    correction =
        h == 2 ? t.track[1] : t.track[2] + (t.track[3] - t.track[2]) * mix;
  }
  tilt += correction * delta / sqrtf(1 + 3.2f * delta * delta);
  float level = db(a);
  if (t.vowel > 0 && !lower && n <= count) {
    // A voiced pulse with an interpolated formant envelope. The formants
    // follow pitch more slowly than the oscillator, as in a pitched vowel.
    float index = bounded(h * exp2f(.21f * delta) - 1, 0.f, count - 1.0001f);
    int bin = int(index);
    float left = db(t.db[bin]), right = db(t.db[bin + 1]);
    level = left + (right - left) * (index - bin);
  }
  return level * db(bounded(shift, -17.f, 8.f) + tilt);
}

// The bass octave and its stereo component need different fundamental
// weights. They are always controlled by the same Lower dial.
constexpr int lowWings = Strike + 1, inner = lowWings + 1;
constexpr int stringBody = inner + 1, stringEdge = stringBody + 1;
static_assert(sizeof(picks) / sizeof(Pick) == toneCount);
struct Table {
  Complex v[length + 3];
  void build(const Tone &t, int group, float key, float f, float sr) {
    Complex spectrum[length]{};
    bool lower = group == Lower || group == lowWings;
    float rate = lower ? .5f : group == Upper ? 2.f : 1.f;
    float limit = sr * .465f;
    for (int n = 1; n < length / 2; ++n) {
      float hz = n * f * rate;
      if (hz >= limit)
        break;
      if (lower && !(n & 1))
        continue;
      int h = group == Upper ? 2 * n : n;
      float a = amplitude(t, h, hz, key, lower);
      float phase = t.colour[3] * sinf(1.77f * h) + .049f * h * sqrtf(float(h));
      if (lower) {
        phase = .17f * (h - 1) + .38f * sinf(.68f * h);
        float central = t.detail[h == 1 ? 0 : 1];
        a *= sqrtf(group == Lower ? central : 1 - central);
      } else if (group == Strike) {
        // Short, brighter reed-like attack. A little energy remains at h1.
        a *= t.transient[2] * (.35f + .94f * smooth((hz - 560) / 1600.f));
        a *= 1.f + t.attackTone[2] * smooth((hz - 2470.f) / 2910.f);
        phase = 1.13f * sinf(.37f * h) + .09f * float(h);
      } else {
        float focus = t.focus[h == 1 ? 0 : (h & 1) ? 2 : 1];
        float octave = (h & 1) ? 0 : t.upper[h == 2 ? 0 : h == 4 ? 1 : 2];
        // The higher harmonics disperse more than the pitch anchor.
        focus *= 1 - t.detail[3] * smooth((h - 2.f) * .31f);
        if (h & 1)
          focus += (1.f - focus) * t.cluster * .76f * smooth((h - 2.f) * .42f);
        float innerShare =
            t.cluster * (.11f + .78f * smooth((h - 1.f) * .299f));
        float fraction =
            group == Core ? focus * (1.f - innerShare)
            : group == inner
                ? focus * innerShare
                : (1 - focus) * (group == Upper ? octave : 1 - octave);
        a *= sqrtf(fraction);
        if (group == Upper)
          phase = -.48f * phase + .26f * sinf(.4f * h);
      }
      a *= 1 - smooth((hz - limit * .86f) / (limit * .14f));
      // Even with a positive transient and a full upward bend, keep the
      // source below the 2x Nyquist limit. Decimation removes the overshoot.
      float shelf =
          .36f * smooth((hz - 980) / 2900) + .64f * smooth((hz - 3000) / 6100);
      // In the centre of the vowel voice, the second table moves the
      // formant from a narrow third harmonic to a rounder first pair.
      if (t.vowel > 0 && group == Core) {
        shelf = h == 1 ? -.21f : h == 2 ? -.53f : h == 3 ? .51f : .18f * shelf;
      }
      float r = .5f * a * sinf(phase), im = -.5f * a * cosf(phase);
      spectrum[n] = {r - im * shelf, im + r * shelf};
      spectrum[length - n] = {r + im * shelf, -im + r * shelf};
    }
    finish(spectrum);
  }
  // Four bands share two complex wavetables. A swept spectral envelope
  // exposes the fundamental after the upper modes have died away. The
  // contact point leaves a comb in the top octave of this short string.
  void string(const Pick &p, bool top, float f, float sr) {
    Complex spectrum[length]{};
    float limit = .423f * sr;
    for (int n = 1; n <= 42 && n * f < limit; ++n) {
      float hz = n * f;
      float amp = n <= 6 ? p.partial[n - 1]
                         : p.edge * powf(6.f / n, 1.32f) *
                               (.14f + .86f * fabsf(sinf(pi * p.node * n)));
      float cutoff = hz / 9800.f;
      amp *= (1.f - smooth((hz / limit - .81f) / .19f)) /
             sqrtf(1.f + cutoff * cutoff * cutoff * cutoff);
      float band = smooth((n - 2.f) / 5.f);
      amp *= top ? band : 1.f - band;
      float fast = top      ? smooth((n - 6.f) / 8.f)
                   : n == 1 ? 0.f
                   : n == 2 ? .68f
                   : n == 3 ? .86f
                            : 1.f;
      float a = amp * (1 - fast), b = amp * fast;
      float phase = .45f * sinf(n * p.node * tau) + .024f * n * sqrtf(float(n));
#ifdef AURORA_PART
      // Distribute the contact energy through the first cycle instead of
      // aligning the higher partials at one very narrow peak.
      phase += dispersion * n * (n - 1) + scatter * sinf(1.827f * (n - 1));
#endif
      float r = .5f * sinf(phase), i = -.5f * cosf(phase);
      spectrum[n] = {r * a - i * b, i * a + r * b};
      spectrum[length - n] = {r * a + i * b, -i * a + r * b};
    }
    finish(spectrum);
  }
  void finish(Complex *spectrum) {
    inverse(spectrum);
    for (int n = 0; n < length + 3; ++n)
      v[n] = spectrum[(n + length - 1) & (length - 1)];
  }
  float read(unsigned phase, float bright) const {
    const Complex *x = v + (phase >> 23);
    float u = (phase & 0x7fffff) * 0x1p-23f;
    float a = x[0].x + bright * x[0].y, b = x[1].x + bright * x[1].y;
    float c = x[2].x + bright * x[2].y, d = x[3].x + bright * x[3].y;
    // Four taps prevent audible images on the smaller keys.
    return b +
           .5f * u *
               (c - a +
                u * (2 * a - 5 * b + 4 * c - d + u * (3 * (b - c) + d - a)));
  }
};

struct Pair {
  unsigned phase[2];
  float detune[2];
  float pan, amp;
  void set(unsigned &seed, int n, float cents, float g, float randomStart) {
    pan = (n & 1) ? -1 : 1;
    amp = g;
    for (int j = 0; j < 2; ++j) {
      float bias = (j ? 1.f : -1.f) * cents * (1 + .024f * noise(seed));
      detune[j] = bias * (.69314718f / 1200);
      phase[j] =
          unsigned(0x9e3779b9u * (n * 2 + j + 1)) +
          unsigned(int((.31f + .11f * randomStart) * noise(seed) * scale));
    }
  }
  void run(const Table &table, float step, float amount, float bright,
           float &mid, float &side, unsigned stride) {
    float a = table.read(phase[0], bright), b = table.read(phase[1], bright);
    for (int j = 0; j < 2; ++j) {
      float z = detune[j] * amount;
      phase[j] += stride * unsigned(step * (1 + z * (1 + .5f * z)));
    }
    mid += amp * (a + b);
    side += amp * pan * (a - b);
  }
};

// Key-dependent cycles are immutable. Repeated notes can share them while
// their phases, envelopes and pedal releases continue independently.
struct Cycles {
  Table wave[stringEdge + 1];
  int key, tone;
  float hz, sr;
};

// A broad noise band with tracking centre frequency. Each voice keeps
// independent energy and phase in the mid and side filters.
struct BreathFilter {
  float s1, s2;
  float run(float x, float g, float norm) {
    float band = (s1 + g * (x - s2)) * norm;
    float low = s2 + g * band;
    s1 = 2 * band - s1;
    s2 = 2 * low - s2;
    return 1.46f * band;
  }
};

// Independent short pitch ramps give adjacent groups of oscillators
// slightly different instantaneous pitches. They share neither a noise
// sequence with the attack nor a phase with the player's vibrato.
struct Drift {
  unsigned seed, remain, span;
  float x[2], goal[2], delta[2];
  void reset(unsigned id, float sr) {
    seed = id ^ 0x8dc50741u;
    remain = 0;
    span = unsigned(sr * .00639f + 1);
    for (float &a : goal)
      a = noise(seed);
  }
  void move() {
    if (!remain) {
      remain = span;
      for (int k = 0; k < 2; ++k) {
        x[k] = goal[k];
        goal[k] = noise(seed);
        delta[k] = (goal[k] - x[k]) / span;
      }
    }
    --remain;
    x[0] += delta[0];
    x[1] += delta[1];
  }
};
// The string rings independently of the main attack, even if Strike and
// Noise are muted. Its own phase seed must not advance the other layers.
struct StringVoice {
  unsigned phase[3], brightPhase[3];
  float body, pitch, settle, colour;
  void reset(const Pick &pick, unsigned seed, float sr) {
    body = pitch = colour = 1;
    settle = fall(pick.settle, sr);
    phase[0] = 0x32000000u + unsigned(int(.032f * scale * noise(seed)));
    unsigned offset = unsigned(pick.spread * scale);
    phase[1] = phase[0] + offset;
    phase[2] = phase[0] - offset;
    for (unsigned n = 0; n < 3; ++n)
      brightPhase[n] = phase[n];
  }
  void add(const Table *waves, float step, unsigned stride, float spread,
           float gain, float middle, float top, float tip, float &mid,
           float &side) {
    float part[3];
    for (int n = 0; n < 3; ++n) {
      unsigned pos = phase[n];
      part[n] = waves[stringBody].read(pos, middle);
      if (top > 1.e-6f)
        part[n] += top * waves[stringEdge].read(brightPhase[n], tip);
    }
    // The brighter partials spread out faster than the pitched tail.
    brightPhase[0] += stride * unsigned(step * 1.0021f);
    brightPhase[1] += stride * unsigned(step * 1.0127f);
    brightPhase[2] += stride * unsigned(step * .9903f);
    phase[0] += stride * unsigned(step);
    phase[1] += stride * unsigned(step * 1.0047f);
    phase[2] += stride * unsigned(step * .9953f);
    mid += gain * (.79f * part[0] + .24f * (part[1] + part[2]));
    side += gain * spread * .55f * (part[1] - part[2]);
  }
};

struct Voice {
  StringVoice string;
  Drift drift;
  BreathFilter wind[2];
  float windG, windNorm, windLevel;
  unsigned slot;
  Pair bed[6], high[3], low[2], centre;
  unsigned core, hit, base, seed, windSeed, age;
  int key, tone;
  bool active, up, waiting;
  float velocity, force, freq, release, edge, attack, pitch, vibrato, body;
  float attackFall, pitchFall, bodyFall, edgeFall, relDamp, damp, oversample;
  float hiss[2], air[2], noteGain, last[2];
  void start(int note, float hz, float v, float sr, int index,
             unsigned serial) {
    key = note;
    tone = index;
    const Tone &t = tones[tone];
    age = 0;
    up = waiting = false;
    active = true;
    seed = 0xb50945d9u ^ (serial * 0x74bc1865u) ^
           (unsigned(index + 1 + seedOffset) * 0x71942ebdu);
    string.reset(picks[tone], seed ^ 0xa84151d7u, sr);
    freq = hz * scale / (sr * 2);
    velocity = powf(v / .78740157f, .82f);
    force = unit((v - .47f) * 2.1f);
    noteGain = .076f * velocity *
               db(t.keyGain * bounded((note - 60.f) / 12.f, -.55f, 1.6f));
    release = attack = pitch = edge = body = damp = oversample = 1;
    vibrato = t.vowel > 0 ? .75f : 0;
    windSeed = seed ^ 0xf9a16b7u;
    drift.reset(seed, sr);
    for (auto &filter : wind)
      filter = {};
    const float fc =
        bounded(3480.f * exp2f((note - 71.f) * .017f), 2210.f, 5460.f);
    windG = tanf(pi * fc / (sr * 2));
    windNorm = 1.f / (1.f + windG * (windG + 1.46f));
    windLevel = 2.16f * sqrtf((sr / 48000.f) * (3480.f / fc));
    core = unsigned(int(noise(seed) * .066f * scale));
    hit = 0x0b610000u;
    base = 0x58000000u + unsigned(int(noise(seed) * .245f * scale));
    attackFall = fall(t.transient[0], sr);
    pitchFall = fall(t.transient[1], sr);
    bodyFall = fall(t.envelope[0], sr);
    edgeFall = fall(t.envelope[3] + 37, sr);
    relDamp = fall(69, sr);
    for (int ch = 0; ch < 2; ch++)
      hiss[ch] = air[ch] = last[ch] = 0;

    // Sum of the squared gains in each group is approximately one.
    constexpr float levels[] = {.370f, .347f, .307f, .269f, .206f, .145f};
    for (int n = 0; n < 6; ++n)
      bed[n].set(seed, n, t.distance[n], levels[n], 1);
    for (int n = 0; n < 3; ++n)
      high[n].set(seed, n + 7, t.distance[n * 2 + 1] * .83f, .46f - .056f * n,
                  .66f);
    low[0].set(seed, 3, t.distance[1] * .66f, .565f, .43f);
    low[1].set(seed, 5, t.distance[3] * .89f, .419f, .63f);
    unsigned coreSeed = seed ^ 0x87c18093u;
    centre.set(coreSeed, 13, t.distance[3] * 1.085f, .70710678f, .58f);
  }
};

// A small shared half-band decimator and a feed-forward stereo tap. The tap
// never feeds back and fades with Width, so 0 gives an exactly mono dry signal.
struct Decimator {
  float line[128];
  float run(unsigned pos, float first, float second) {
    line[(pos - 1) & 127] = first;
    line[pos] = second;
    float out = line[(pos - 39) & 127] * halfBand[20];
    for (unsigned j = 0; j < 20; ++j)
      out += halfBand[j] *
             (line[(pos - 2 * j) & 127] + line[(pos - 78 + 2 * j) & 127]);
    return out;
  }
};

struct Synth {
  static constexpr unsigned capacity = 16;
  Voice voice[capacity];
  static constexpr unsigned slots = 48;
  static_assert(slots > capacity);
  Cycles cache[slots];
  unsigned next;
  float recovery[2];
  unsigned tables(int key, int tone, float hz, float sr) {
    for (unsigned i = 0; i < slots; ++i) {
      const auto &c = cache[i];
      if (c.key == key && c.tone == tone && c.hz == hz && c.sr == sr)
        return i;
    }
    bool occupied[slots]{};
    for (const auto &a : voice)
      if (a.active)
        occupied[a.slot] = true;
    // At most capacity entries are pinned, including the voice being stolen.
    while (occupied[next])
      next = (next + 1) % slots;
    const unsigned index = next;
    next = (next + 1) % slots;
    auto &c = cache[index];
    c.key = key;
    c.tone = tone;
    c.hz = hz;
    c.sr = sr;
    auto build = [&](int g) {
      c.wave[g].build(tones[tone], g, float(key), hz, sr);
    };
    if constexpr (hasMain) {
      build(Core);
      build(Unison);
      build(Strike);
      if (tones[tone].cluster > 0)
        build(inner);
    }
    if constexpr (hasUpper)
      build(Upper);
    if constexpr (hasLower) {
      build(Lower);
      build(lowWings);
    }
    if constexpr (hasPick) {
      c.wave[stringBody].string(picks[tone], false, hz, sr);
      c.wave[stringEdge].string(picks[tone], true, hz, sr);
    }
    return index;
  }
  Decimator filter[2];
  float tap[2][2048], rot, rotTarget;
  unsigned serial, pos;
  float param[Count], bend, bendGoal, wheel, wheelGoal;
  bool seen, pedal;
  void event(int key, float hz, float v, float sr, const float *p) {
    if (key == -2)
      wheelGoal = unit(v);
    if (key == -3)
      bendGoal = bounded(v, -1, 1) * 2;
    if (key == -5) {
      pedal = v >= .5f;
      if (!pedal)
        for (auto &a : voice)
          if (a.waiting)
            a.up = true;
    }
    if (key < 0)
      return;
    if (v <= 0) {
      for (auto &a : voice)
        if (a.active && a.key == key) {
          if (pedal)
            a.waiting = true;
          else
            a.up = true;
        }
      return;
    }
    int index = int(bounded(p[Wave] - .5f, 0.f, float(toneCount - 1)));
    rotTarget = tones[index].motion[3];
    if (!seen) {
      for (int i = 0; i < Count; ++i)
        param[i] = p[i];
      rot = rotTarget;
      seen = true;
    }
    Voice *choice = &voice[0];
    float best = 1e8f;
    for (auto &a : voice) {
      if (!a.active) {
        choice = &a;
        break;
      }
      float priority = a.up ? a.release * a.velocity
                            : (a.waiting ? 2.f : 4.f) + 1 / (1 + a.age * .001f);
      if (priority < best) {
        best = priority;
        choice = &a;
      }
    }
    if (choice->active) {
      // Preserve continuity on voice stealing, including simultaneous events.
      for (int c = 0; c < 2; ++c)
        recovery[c] += choice->last[c];
    }
    choice->slot = tables(key, index, hz, sr);
    choice->start(key, hz, v, sr, index, ++serial);
  }
  void play(float *left, float *right, unsigned frames, float sr,
            const float *p) {
    const float slew = 1 - fall(3.6f, sr), quick = 1 - fall(1.2f, sr);
    const float inv = 1 / sr;
    const float stolen = fall(.48f, sr);
    const unsigned delay = unsigned(bounded(sr * .006077f + .5f, 1, 2047));
    for (unsigned i = 0; i < frames; ++i) {
      for (int paramId = 0; paramId < Wave; ++paramId)
        param[paramId] += slew * (p[paramId] - param[paramId]);
      for (int id = Pluck; id < Count; ++id)
        param[id] += slew * (p[id] - param[id]);
      float ring = fall(bounded(param[PluckDecay], 24, 360), sr);
#ifdef AURORA_PART
      // Let the high modes of a pluck close independently of the string.
      float colourFall = fall(bounded(param[PluckDecay], 24, 360) *
                                  bounded(param[Damping], 30, 220) * .01f,
                              sr);
#endif
      float pickRise = 1000 * inv / bounded(param[PluckRise], .3f, 16);
      float pickGain = param[Pluck] * .01f;
      float colour = db(param[PluckTone]);
      rot += slew * (rotTarget - rot);
      wheel += slew * (wheelGoal - wheel);
      bend += quick * (bendGoal - bend);
      float width = param[Width] * .01f, det = param[Detune] * .01f;
      float wideScale = 1 / sqrtf(1 + width * width);
      float lowWidth = width * .91f,
            lowScale = 1 / sqrtf(1 + lowWidth * lowWidth);
      float direct = param[Core] * .01f,
            uGain = param[Unison] * wideScale * .01f;
      float oGain = param[Upper] * wideScale * .01f,
            lGain = param[Lower] * .01f;
      float sGain = param[Strike] * .01f, shelf = db(param[Air]);
      float nGain = param[Breath] * .01f * wideScale * sqrtf(shelf);
      float release = expf(-6907.7553f * inv / bounded(param[Fade], 25, 1400));
      float rise = 1000.f * inv / bounded(param[Rise], .4f, 110);
      float l[2]{recovery[0], recovery[0]}, r[2]{recovery[1], recovery[1]};
      for (auto &x : recovery)
        x = fabsf(x) < 1.e-12f ? 0 : x * stolen;
      for (auto &a : voice) {
        if (!a.active)
          continue;
        const auto &t = tones[a.tone];
        const Table *waves = cache[a.slot].wave;
        if (a.up) {
          a.release *= release;
          a.damp *= a.relDamp;
          if (a.release < .00003f) {
            a.active = false;
            continue;
          }
        }
        float age = float(a.age) * inv;
        float motion = t.motion[1] * param[Motion] * .01f + wheel * 31;
        float depth = t.vowel > 0 ? .37f + .63f * smooth(age * 11.f)
                                  : .18f + .82f * smooth(age * 5.f);
        float vib = sinf(tau * a.vibrato) * motion * depth;
        if (t.vowel > 0)
          vib += 2.25f * sinf(tau * age * 11.36f) * param[Motion] * .01f;
        float contour =
            t.scoopMs > 0 ? 1.f - smooth(age * 1000.f / t.scoopMs) : a.pitch;
        float snap = param[Kick] * (.63f + .53f * a.force) * contour;
        float course = t.motion[2] * (.65f + .35f * a.force) * a.edge;
        float pitch = bend + .01f * vib + course * unit(fabsf(param[Kick]) * 2);
        float commonStep = a.freq * exp2f(pitch / 12);
        float headStep = commonStep * exp2f(snap / 12);
        float sharpStep = commonStep + (headStep - commonStep) * t.detail[2];
        float wingStep = commonStep + (sharpStep - commonStep) *
                                          (t.scoopMs > 0 ? .91f : .29f);
        a.drift.move();
        float diffuse = t.diffusion * det * (.69314718f / 1200);
        float drift0 = a.drift.x[0] * diffuse;
        float drift1 = a.drift.x[1] * diffuse;
        float anchorStep = sharpStep * (1.f + .49f * drift0);
        float octaveStep = sharpStep * 2.f * (1.f + drift1);
        float lowStep = commonStep * .5f * (1.f - .82f * drift0);
        float opening = unit((a.age + 1) * rise);
        opening *= 2 - opening;
        float env = a.release * a.noteGain;
        float sustain = t.envelope[1] + (1 - t.envelope[1]) * a.body;
        float tone = opening * sustain;
        float bright = shelf * (.66f + .49f * a.force) *
                           (1 + t.envelope[2] * a.edge) *
                           (.48f + .52f * a.damp) -
                       1;
        float transient =
            a.attack * (.48f + .72f * a.force) * unit((a.age + 1) * inv * 4800);
        // Independent attacks. The octave can speak first on a bowed
        // lead, or fade in behind a narrow centre on a brass-like one.
        float early = 1.f - smooth(age * 1000 / t.envelope[3]);
        float bloom = 1.f - t.detail[4] * early;
        float centreGain = direct * (1.f + t.attackTone[0] * early);
        float highGain = oGain * (1.f + t.attackTone[1] * early);
        float shape = 1.f - t.attackTone[3] * (1.f - opening);
        tone *= shape;
        transient *= shape;
        // The table ceiling is .465*sr. Reserve a margin for a wheel
        // gesture and include the entire vibrato excursion in the decision,
        // so even a deep LFO won't change paths twice on every cycle.
        float highStep = sharpStep > commonStep ? sharpStep : commonStep;
        float worst =
            highStep * (1 + t.distance[5] * .000631f * det + diffuse * 1.08f);
        float ceiling = (worst > headStep ? worst : headStep) / a.freq;
        float excursion =
            (t.distance[5] + t.diffusion) * det + motion + 100.f * fabsf(bend);
        bool high = ceiling > 1.052f || excursion > 80 || bendGoal > 0 ||
                    a.freq < scale / 820.f || a.pitch > .07f;
        float previous = smooth(a.oversample);
        a.oversample =
            ceiling > 1.073f
                ? 1.f
                : unit(a.oversample + inv * (high ? 2810.f : -650.f));
        float second = smooth(a.oversample);
        float first = .5f * (previous + second);
        // The first phase of the half-band filter has exactly one nonzero
        // tap. Sending a compensated first sample and a zero second sample
        // gives the same 19-frame delay as the oversampled path. Crossfade
        // at the filter input without skipping oscillator phase increments.
        unsigned stride = second > 0 ? 1 : 2;
        float attackLevel = transient * sGain;
        auto &string = a.string;
        float decay = string.body, square = decay * decay;
        bool ringing = hasPick && decay > 1.e-6f && pickGain > 1.e-7f;
        if constexpr (hasPick && !hasMain && !hasLower && !hasUpper) {
          if (decay <= 1.e-6f) {
            a.active = false;
            continue;
          }
        }
        float pickStep = commonStep;
        if (ringing && string.pitch > 0)
          pickStep *= exp2f(param[PluckBend] * string.pitch *
                            (.67f + .5f * a.force) / 12);
        float spread = width * param[PluckWidth] * .01f;
        float strength = pickGain * smooth((a.age + 1) * pickRise) * decay *
                         (.61f + .58f * a.force) /
                         sqrtf(1 + .38f * spread * spread);
        float tint = (.58f + .63f * a.force) * colour;
        float middle = sqrtf(tint) * decay;
        float top = tint * square * a.damp;
        float tip = square * decay;
#ifdef AURORA_PART
        if constexpr (hasPick) {
          // The soundboard builds up while the short contact modes fade.
          strength *= 1.f + bloomGain * (1.f - square * square);
          middle = sqrtf(tint) * string.colour;
          top = tint * string.colour * string.colour * a.damp;
          tip = string.colour * string.colour * string.colour;
          string.colour = string.colour < 1.e-7f ? 0 : string.colour * colourFall;
        }
#endif
        for (unsigned j = 0; j < 2; j += stride) {
          float mid = 0, side = 0, up = 0, upSide = 0, down = 0, downSide = 0;
          if constexpr (hasMain)
            for (auto &osc : a.bed)
              osc.run(waves[Unison], wingStep * (1.f + osc.pan * drift0), det,
                      bright, mid, side, stride);
          // If the upper oscillator has no partial below the table limit,
          // skip it entirely. Its pitch increment at 22.05 kHz could also
          // exceed one full phase turn at the highest MIDI key.
          if (hasUpper && a.freq < .11625f * scale)
            for (auto &osc : a.high)
              osc.run(waves[Upper], octaveStep, det, bright, up, upSide,
                      stride);
          float low = 0;
          if (hasLower && lGain > 0) {
            for (auto &osc : a.low)
              osc.run(waves[lowWings], lowStep, det, bright, down, downSide,
                      stride);
            low = waves[Lower].read(a.base, bright);
          }
          float formant = t.vowel > 0 ? (.73f + .3f * a.force) * a.body +
                                            .14f * (shelf - 1.f)
                                      : bright;
          float core = hasMain ? waves[Core].read(a.core, formant) : 0;
          // A narrow image can still contain a moving harmonic cloud. Fold
          // this small detuned pair into the centre, under the Core dial.
          if (hasMain && t.cluster > 0) {
            float unused = 0;
            a.centre.run(waves[inner], sharpStep * (1.f - drift1), det, bright,
                         core, unused, stride);
          }
          float strike =
              hasMain && transient > 1.e-7f ? waves[Strike].read(a.hit, bright) : 0;
          a.core += stride * unsigned(anchorStep);
          a.hit += stride * unsigned(headStep);
          a.base += stride * unsigned(lowStep);
          float main =
              tone * (centreGain * core + uGain * mid * bloom +
                      highGain * up * bloom + lGain * (low + lowScale * down)) +
              strike * attackLevel;
          float split = tone * width *
                        ((uGain * side + highGain * upSide) * bloom +
                         lGain * .91f * lowScale * downSide);
          if (ringing)
            string.add(waves, pickStep, stride, spread, strength, middle, top,
                       tip, main, split);
          a.last[0] = env * (main + split);
          a.last[1] = env * (main - split);
          // The first phase precedes the second by half a sample. Centre
          // its weight between adjacent second phases to avoid a gain step.
          const float mix =
              j ? second : 1.f + (1.f - first) * (1.f / halfBand[20] - 1.f);
          l[j] += mix * a.last[0];
          r[j] += mix * a.last[1];
        }
        string.body = decay < 1.e-7f ? 0 : decay * ring;
        string.pitch = string.pitch < 1.e-8f ? 0 : string.pitch * string.settle;
        // Breath is aperiodic and always uses two independent noise samples.
        if (hasMain && transient > .0001f) {
          for (int j = 0; j < 2; ++j) {
            float dust[2];
            for (int ch = 0; ch < 2; ++ch) {
              float white = noise(a.seed);
              a.hiss[ch] += (t.vowel > 0 ? .085f : .14f) * (white - a.hiss[ch]);
              a.air[ch] += (t.vowel > 0 ? .30f : .63f) *
                           (white - a.hiss[ch] - a.air[ch]);
              float aspiration = attackLevel;
              dust[ch] = a.air[ch] * aspiration * t.transient[3] * shelf;
            }
            l[j] += env * (dust[0] + width * dust[1]);
            r[j] += env * (dust[0] - width * dust[1]);
          }
        }
        if (hasMain && nGain > 1.e-8f) {
          float level = env * tone * nGain * a.windLevel *
                        (.72f + .42f * a.force) * a.damp;
          for (int j = 0; j < 2; ++j) {
            float mid = a.wind[0].run(noise(a.windSeed), a.windG, a.windNorm);
            float side =
                a.wind[1].run(noise(a.windSeed), a.windG, a.windNorm) * width;
            l[j] += level * (mid + side);
            r[j] += level * (mid - side);
          }
        }
        a.vibrato += t.motion[0] * inv;
        if (a.vibrato >= 1)
          a.vibrato -= 1;
        a.body = a.body < 1.e-12f ? 0 : a.body * a.bodyFall;
        a.pitch = a.pitch < 1.e-12f ? 0 : a.pitch * a.pitchFall;
        a.attack = a.attack < 1.e-12f ? 0 : a.attack * a.attackFall;
        a.edge = a.edge < 1.e-12f ? 0 : a.edge * a.edgeFall;
        ++a.age;
      }
      unsigned p0 = (pos * 2) & 127;
      float a = filter[0].run(p0, l[0], l[1]),
            b = filter[1].run(p0, r[0], r[1]);
      unsigned before = (pos - delay) & 2047;
      float leftTap = tap[0][before], rightTap = tap[1][before];
      tap[0][pos & 2047] = a;
      tap[1][pos & 2047] = b;
      ++pos;
      float gain = param[Level] * .01f;
      left[i] = (a + width * rot * rightTap) * gain;
      right[i] = (b - width * fabsf(rot) * leftTap) * gain;
    }
  }
};
static_assert(sizeof(Synth) < 4 * 1024 * 1024);
} // namespace

extern "C" void kotone_v1(Synth *s, float *left, float *right, unsigned frames,
                          float sr, const float *p, int key, float hz,
                          float value) {
#ifdef AURORA_PART
  float expanded[Count];
  for (int i = 0; i < Count; ++i)
    expanded[i] = inputs[i] < 0 ? fixed[i] : p[inputs[i]];
  p = expanded;
#endif
  if (key != -1)
    s->event(key, hz, value, sr, p);
  if (frames)
    s->play(left, right, frames, sr, p);
}
