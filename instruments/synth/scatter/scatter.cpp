// Scatter | arpeggiated supersaw for Kotone. 32 free-running saws per note, a
// two-tap chorus, a linked fattener and a fixed tone curve. Notes that lean
// left and right travel on two stereo buses, so the spread stays clean after
// the fattener.
#include <math.h>

namespace {
#include "../../arp.h"

constexpr float tau = 6.28318530718f;
// Level of the saws at the input of the fattener.
constexpr float feed = .0616f;
constexpr int poly = 20, quantum = 16, most = 32;
enum Control {
  Detune = Arp::Knobs,
  Upper,
  Snap,
  Release,
  Chorus,
  Fat,
  Curve,
  Cutoff,
  Level
};
float unit(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }
float power(float db) { return expf(db * .1151292546f); }
using Quad = float __attribute__((ext_vector_type(4)));
using Phase = unsigned __attribute__((ext_vector_type(4)));
using Signed = int __attribute__((ext_vector_type(4)));
Quad top(Quad v) { return __builtin_elementwise_max(v, Quad(0.f)); }
unsigned draw(unsigned &s) {
  s ^= s << 13;
  s ^= s >> 17;
  s ^= s << 5;
  return s;
}

// Four oscillators of eight evenly spaced saws. The last one is an octave up.
// Cents between neighbours and the offset of the group.
constexpr float spacing[4] = {.04f, 1.19f, 2.86f, 5.31f};
constexpr float centre[4] = {0, -2.4f, -1.f, -.5f};

struct Voice {
  Phase phase[8];
  float hz, amp, now, slope, glide, body;
  int key, side, left, age, hold;
  bool active, held;

  void start(int note, float f, float gain, float where, float length,
             unsigned &seed) {
    for (auto &p : phase)
      for (int i = 0; i < 4; ++i)
        p[i] = draw(seed);
    key = note;
    hz = f;
    amp = gain;
    side = where > 0;
    hold = length < 0 ? -1 : int(length + .5f);
    now = slope = 0;
    glide = body = 1;
    left = age = 0;
    active = held = true;
  }
};

// Halfband decimator for four channels at once.
struct Halfband {
  static constexpr int order = 14, size = 64;
  Quad line[size];
  float taps[order];
  unsigned at;
  static float bessel(float x) {
    float sum = 1, term = 1;
    for (int k = 1; k < 16; ++k) {
      term *= x / (2 * k) * (x / (2 * k));
      sum += term;
    }
    return sum;
  }
  void init() {
    float total = 0;
    for (int k = 0; k < order; ++k) {
      float x = 2 * k + 1, r = x / (2 * order);
      taps[k] = (k & 1 ? -1.f : 1.f) / (.5f * tau * x) *
                bessel(7 * sqrtf(1 - r * r)) / bessel(7);
      total += 2 * taps[k];
    }
    for (auto &t : taps)
      t *= .5f / total;
  }
  void put(Quad v) { line[at++ & (size - 1)] = v; }
  Quad get() const {
    constexpr int mid = 2 * order - 1;
    unsigned c = at - 1 - mid;
    Quad sum = .5f * line[c & (size - 1)];
    for (int k = 0; k < order; ++k)
      sum += taps[k] * (line[(c - 2 * k - 1) & (size - 1)] +
                        line[(c + 2 * k + 1) & (size - 1)]);
    return sum;
  }
};

struct Biquad {
  float b0, b1, b2, a1, a2;
  Quad x, y;
  void cut(float f, float q, float sr) {
    float w = tau * f / sr, c = cosf(w), al = sinf(w) / (2 * q * .70710678f);
    float n = 1 / (1 + al);
    b0 = b2 = .5f * (1 + c) * n;
    b1 = -(1 + c) * n;
    a1 = -2 * c * n;
    a2 = (1 - al) * n;
  }
  void bell(float f, float db, float q, float sr) {
    f = fminf(f, .45f * sr);
    float w = tau * f / sr, c = cosf(w), al = sinf(w) / (2 * q * .70710678f);
    float a = power(.5f * db), n = 1 / (1 + al / a);
    b0 = (1 + al * a) * n;
    b1 = a1 = -2 * c * n;
    b2 = (1 - al * a) * n;
    a2 = (1 - al / a) * n;
  }
  Quad run(Quad v) {
    Quad r = b0 * v + x;
    x = b1 * v - a1 * r + y;
    y = b2 * v - a2 * r;
    return r;
  }
};

struct State {
  Arp arp;
  Voice voices[poly];
  Halfband down;
  Biquad eq[5]; // low cut, side low cut, dip, push, air
  Quad delay[4096], hp, stealing, svf1, svf2;
  float ratio[32], upper, tune;
  float bend, env, rate, attack, relax, hpass;
  float fat, wet, curve, width, volume, tone, smooth, steal;
  float g, k, open;
  unsigned seed, cursor, lfo, clock, quiet;
  int over;
  bool ready;

  void init(float sr, const float *p) {
    over = sr < 70000 ? 2 : 1;
    rate = sr * over;
    seed = 0x5ca77e4bu;
    bend = 1;
    tune = -1;
    attack = 1 - expf(-1 / (.010f * rate));
    relax = power(-28.9f / rate);
    hpass = 1 - expf(-tau * 64 / rate);
    smooth = 1 - expf(-120 / sr);
    steal = expf(-900 / rate);
    down.init();
    eq[1].cut(610.9f, 1.036f, sr);
    eq[0].cut(310.8f, 1.136f, sr);
    eq[2].bell(3596.7f, -3.12f, 1, sr);
    eq[3].bell(1493.9f, 2.13f, 1.099f, sr);
    eq[4].bell(16846, .35f, 1, sr);
    follow(p, 1);
    ready = true;
  }
  void follow(const float *p, float speed) {
    fat += speed * (p[Fat] * .01f - fat);
    wet += speed * (p[Chorus] * .01f - wet);
    curve += speed * (p[Curve] * .01f - curve);
    width += speed * (p[Arp::Spread] * .01f - width);
    volume += speed * (loudness(p[Level]) - volume);
    tone += speed * (logf(p[Cutoff]) - tone);
  }
  // 50 is the factory level of the library. 100 adds 24 dB, which is enough
  // to stand in for a finished channel at an open fader.
  static float loudness(float v) {
    v *= .02f;
    return .0589f * v * v * v * v;
  }

  void event(int key, float hz, float v) {
    if (key == -3)
      bend = exp2f(v / 6);
    if (key == -4)
      arp.tempo(v);
    if (key == -5)
      arp.pedal(v);
    if (key >= 0)
      arp.note(key, hz, v);
  }

  void start(int key, float hz, float velocity, float where, float hold) {
    Voice *pick = voices;
    for (auto &v : voices) {
      if (!v.active) {
        pick = &v;
        break;
      }
      if (v.now * v.amp < pick->now * pick->amp)
        pick = &v;
    }
    // The stolen note leaves a short ramp in place of a step.
    if (pick->active)
      stealing += pick->side ? Quad{0, 0, last(*pick, 0), last(*pick, 1)}
                             : Quad{last(*pick, 0), last(*pick, 1), 0, 0};
    pick->start(key, hz, .35f + .83f * velocity, where, hold, seed);
    quiet = 0;
  }
  void stop(int key) {
    for (auto &v : voices)
      if (key < 0 || (v.key == key && v.hold < 0))
        v.held = false;
  }
  float last(const Voice &v, int channel) const {
    float sum = 0;
    for (int g = 0; g < 8; ++g)
      for (int i = 0; i < 4; ++i)
        if ((((i + 1) >> 1 & 1) ^ (g & 1)) == channel)
          sum += float(int(v.phase[g][i])) * 0x1p-31f * (g > 5 ? upper : 1);
    return sum * v.now * v.amp;
  }

  void retune(float amount) {
    if (amount == tune)
      return;
    tune = amount;
    for (int i = 0; i < 32; ++i) {
      int o = i >> 3;
      float cents = centre[o] + spacing[o] * ((i & 7) - 3.5f) * amount * .01f;
      ratio[i] = exp2f(cents / 1200 + (o == 3));
    }
  }

  // Adds n oversampled frames of one voice to its bus.
  void render(Voice &v, Quad *out, int n, const float *p) {
    while (n > 0 && v.active) {
      if (!v.left) {
        v.left = quantum * over;
        float next, step = v.left / rate;
        if (v.held && v.hold >= 0) {
          v.held = v.hold > 0;
          v.hold = v.hold > quantum ? v.hold - quantum : 0;
        }
        v.age += v.left;
        if (!v.held)
          v.body = fmaxf(0, (v.body + .025f) *
                                    expf(-step * 3714 / p[Release]) -
                                .025f);
        float rise = sinf(.25f * tau * fminf(1, (v.age + .0008f * rate) / (.010f * rate)));
        next = rise * rise * v.body;
        v.slope = (next - v.now) / v.left;
        // Every note drops onto its pitch within 15 ms.
        v.glide = fmaxf(0, 1.168f * expf(-v.age / (.00768f * rate)) - .168f);
      }
      int m = n < v.left ? n : v.left;
      float f = v.hz * bend * exp2f(p[Snap] * -v.glide / 12) / rate;
      Quad inc[8], width[8];
      Phase move[8];
      for (int g = 0; g < 8; ++g) {
        for (int i = 0; i < 4; ++i)
          inc[g][i] = fminf(f * ratio[4 * g + i], .45f);
        move[g] = __builtin_convertvector(inc[g] * 0x1p31f, Phase) * 2;
        width[g] = .5f / inc[g];
      }
      for (int s = 0; s < m; ++s) {
        Quad sum[2] = {0.f, 0.f};
        for (int g = 0; g < 8; ++g) {
          Quad x = __builtin_convertvector((Signed)v.phase[g], Quad) * 0x1p-31f;
          Quad a = top(1 - (x + 1) * width[g]), b = top(1 - (1 - x) * width[g]);
          x += a * a - b * b;
          sum[g & 1] += g > 5 ? x * upper : x;
          v.phase[g] += move[g];
        }
        v.now += v.slope;
        float gain = v.amp * v.now;
        // Hard panned as L R R L R L L R.
        float l = sum[0][0] + sum[0][3] + sum[1][1] + sum[1][2];
        float r = sum[0][1] + sum[0][2] + sum[1][0] + sum[1][3];
        if (v.side)
          out[s] += Quad{0, 0, l, r} * gain;
        else
          out[s] += Quad{l, r, 0, 0} * gain;
      }
      v.left -= m;
      out += m;
      n -= m;
      if (!v.left && !v.held && v.body <= 0)
        v.active = false;
    }
  }

  Quad tap(float ms, float depth, float phase) const {
    float d = (ms + depth * sinf(phase)) * .001f * rate;
    unsigned n = unsigned(d);
    Quad a = delay[(cursor - n) & 4095], b = delay[(cursor - n - 1) & 4095];
    return a + (d - n) * (b - a);
  }

  // Chorus, compressor and clipper at the oversampled rate.
  Quad fatten(Quad x) {
    delay[cursor & 4095] = x;
    float angle = lfo * (tau * 0x1p-32f);
    Quad one = tap(6.8f, 1.7f, angle), two = tap(6.8f, -1.7f, angle);
    Quad three = tap(6.8f, 1.7f, angle + .25f * tau);
    Quad four = tap(6.8f, -1.7f, angle + .25f * tau);
    ++cursor;
    lfo += unsigned(.608f / rate * 0x1p32f);
    Quad taps = {one[0] + two[0], three[1] + four[1], one[2] + two[2],
                 three[3] + four[3]};
    x += wet * (taps - x);
    hp += hpass * (x - hp);
    x -= hp;
    // The four channels share one gain. 10:1 above a threshold that rises
    // with the drive, 10 ms attack and a release that is linear in decibels.
    float l = x[0] + x[2], r = x[1] + x[3];
    float peak = fmaxf(fabsf(l), fabsf(r));
    env = peak > env ? env + attack * (peak - env) : env * relax;
    float drive = .9f + 39 * fat, limit = 5 * fat - .73f - drive;
    float over = 8.685889638f * logf(env + 1e-9f) - limit;
    float gain = power(drive - (over > 0 ? .9f * over : 0));
    auto clip = [](float v) {
      float a = fabsf(v);
      return a <= .92f ? 1.f : (.989f - .069f * expf((.92f - a) / .069f)) / a;
    };
    float a = gain * clip(gain * l), b = gain * clip(gain * r);
    // Loudness stays put while the drive moves. Zero is the plain synth.
    float dry = 1 - unit(fat * 20);
    float trim = 1.2f * logf(1 + expf((.335f - fat) * 30)) - 2.9f * (fat - .48f);
    return x * (dry * 5 + (1 - dry) * power(trim) * Quad{a, b, a, b});
  }

  // Tone curve in mid/side, low pass and the two leaning buses.
  void finish(Quad v, float sr, const float *p, float &l, float &r) {
    follow(p, smooth);
    if (!(clock++ & 15)) {
      float f = expf(tone);
      open = unit((f - 16000) / 3900);
      g = tanf(.5f * tau * fminf(f / sr, .42f));
      k = 1 / (1 + g * (g + 1.1f));
      for (auto &q : eq) {
        q.x = clean(q.x);
        q.y = clean(q.y);
      }
      svf1 = clean(svf1);
      svf2 = clean(svf2);
      hp = clean(hp);
      stealing = clean(stealing);
    }
    Quad m = {.5f * (v[0] + v[1]), .5f * (v[0] - v[1]), .5f * (v[2] + v[3]),
              .5f * (v[2] - v[3])};
    Quad e = eq[0].run(m), narrow = eq[1].run(e);
    e = Quad{e[0], narrow[1], e[2], narrow[3]};
    for (int i = 2; i < 5; ++i)
      e = eq[i].run(e);
    m += curve * (e - m);
    Quad band = k * (svf1 + g * (m - svf2)), deep = svf2 + g * band;
    svf1 = 2 * band - svf1;
    svf2 = 2 * deep - svf2;
    m = deep + open * (m - deep);
    // Fade the far channel and fold it into the near one only towards the end,
    // so that a note keeps its own width while it leans. The two channels are
    // a little alike, which the .26 allows for. The level stays the same.
    float c = cosf(.25f * tau * width), s = width * width * width * width;
    float al = m[0] + m[1], ar = m[0] - m[1];
    float bl = m[2] + m[3], br = m[2] - m[3];
    float gain = volume * sqrtf(2 / (1 + c * c + s * s + .52f * s));
    l = gain * (al + s * ar + c * bl);
    r = gain * (c * ar + br + s * bl);
  }
  static Quad clean(Quad v) {
    for (int i = 0; i < 4; ++i)
      if (fabsf(v[i]) < 1e-15f)
        v[i] = 0;
    return v;
  }

  void run(float *l, float *r, int n, float sr, const float *p) {
    // One second after the last note every line has emptied.
    bool sounding = false;
    for (auto &v : voices)
      sounding |= v.active;
    if (!sounding && quiet > unsigned(sr)) {
      for (int i = 0; i < n; ++i)
        l[i] = r[i] = 0;
      env = 0;
      follow(p, 1);
      clock += n;
      cursor += n * over;
      lfo += unsigned(.608f / rate * 0x1p32f) * (n * over);
      return;
    }
    quiet = sounding ? 0 : quiet + n;
    retune(p[Detune]);
    upper = p[Upper] * .01f;
    Quad mix[2 * most];
    for (int i = 0; i < n * over; ++i) {
      mix[i] = stealing;
      stealing *= steal;
    }
    for (auto &v : voices)
      if (v.active)
        render(v, mix, n * over, p);
    for (int i = 0; i < n; ++i) {
      Quad x;
      if (over == 2) {
        down.put(fatten(feed * mix[2 * i]));
        down.put(fatten(feed * mix[2 * i + 1]));
        x = down.get();
      } else
        x = fatten(feed * mix[i]);
      finish(x, sr, p, l[i], r[i]);
    }
  }
};
static_assert(sizeof(State) <= 4 * 1024 * 1024);
} // namespace

extern "C" void kotone_v1(void *state, float *l, float *r, unsigned frames,
                          float sr, const float *p, int key, float hz,
                          float value) {
  auto &st = *static_cast<State *>(state);
  if (!st.ready)
    st.init(sr, p);
  if (!frames) {
    st.event(key, hz, value);
    return;
  }
  int left = int(frames);
  while (left) {
    int n = st.arp.until(
        left < most ? left : most, sr, p,
        [&](int k, float f, float v, float side, float hold) {
          st.start(k, f, v, side, hold);
        },
        [&](int k) { st.stop(k); });
    st.run(l, r, n, sr, p);
    st.arp.advance(n);
    l += n;
    r += n;
    left -= n;
  }
}
