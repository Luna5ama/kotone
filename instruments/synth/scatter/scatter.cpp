// Scatter | 32 free-running saws per note. The host supplies the arp and FX.
#include <math.h>

namespace {
constexpr float tau = 6.28318530718f;
constexpr int poly = 20, quantum = 16, most = 32;
enum Control {
  Detune = 7, // Keep the original bank ABI.
  Upper,
  Snap,
  Release,
  Level = 15
};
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
  int key, left, age;
  bool active, held, down;

  void start(int note, float f, float gain, unsigned &seed) {
    for (auto &p : phase)
      for (int i = 0; i < 4; ++i)
        p[i] = draw(seed);
    key = note;
    hz = f;
    amp = gain;
    now = slope = 0;
    glide = body = 1;
    left = age = 0;
    active = held = down = true;
  }
};

// Stereo halfband decimator.
using Stereo = float __attribute__((ext_vector_type(2)));
struct Halfband {
  static constexpr int order = 14, size = 64;
  Stereo line[size];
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
  void put(Stereo v) { line[at++ & (size - 1)] = v; }
  Stereo get() const {
    constexpr int mid = 2 * order - 1;
    unsigned c = at - 1 - mid;
    Stereo sum = .5f * line[c & (size - 1)];
    for (int k = 0; k < order; ++k)
      sum += taps[k] * (line[(c - 2 * k - 1) & (size - 1)] +
                        line[(c + 2 * k + 1) & (size - 1)]);
    return sum;
  }
};

struct State {
  Voice voices[poly];
  Halfband down;
  Stereo stealing;
  float ratio[32], upper, tune, bend, rate, volume, smooth, steal;
  unsigned seed, quiet;
  int over;
  bool ready, pedal;

  void init(float sr, const float *p) {
    over = sr < 70000 ? 2 : 1;
    rate = sr * over;
    seed = 0x5ca77e4bu;
    bend = 1;
    tune = -1;
    smooth = 1 - expf(-120 / sr);
    steal = expf(-900 / rate);
    down.init();
    volume = loudness(p[Level]);
    ready = true;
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
    if (key == -5) {
      pedal = v >= .5f;
      if (!pedal)
        for (auto &voice : voices)
          if (!voice.down)
            voice.held = false;
    }
    if (key < 0)
      return;
    for (auto &voice : voices)
      if (voice.key == key && voice.down) {
        voice.down = false;
        voice.held = pedal && v <= 0;
      }
    if (v <= 0)
      return;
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
      stealing += Stereo{last(*pick, 0), last(*pick, 1)};
    pick->start(key, hz, .35f + .83f * v, seed);
    quiet = 0;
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
  void render(Voice &v, Stereo *out, int n, const float *p) {
    while (n > 0 && v.active) {
      if (!v.left) {
        v.left = quantum * over;
        float next, step = v.left / rate;
        v.age += v.left;
        if (!v.held)
          v.body = fmaxf(0, (v.body + .025f) * expf(-step * 3714 / p[Release]) -
                                .025f);
        float rise = sinf(.25f * tau *
                          fminf(1, (v.age + .0008f * rate) / (.010f * rate)));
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
        out[s] += Stereo{l, r} * gain;
      }
      v.left -= m;
      out += m;
      n -= m;
      if (!v.left && !v.held && v.body <= 0)
        v.active = false;
    }
  }

  void run(float *l, float *r, int n, float sr, const float *p) {
    // One second after the last note every line has emptied.
    bool sounding = false;
    for (auto &v : voices)
      sounding |= v.active;
    if (!sounding && quiet > unsigned(sr)) {
      for (int i = 0; i < n; ++i)
        l[i] = r[i] = 0;
      volume = loudness(p[Level]);
      return;
    }
    quiet = sounding ? 0 : quiet + n;
    retune(p[Detune]);
    upper = p[Upper] * .01f;
    Stereo mix[2 * most];
    for (int i = 0; i < n * over; ++i) {
      mix[i] = stealing;
      stealing *= steal;
    }
    for (int c = 0; c < 2; ++c)
      if (fabsf(stealing[c]) < 1e-15f)
        stealing[c] = 0;
    for (auto &v : voices)
      if (v.active)
        render(v, mix, n * over, p);
    for (int i = 0; i < n; ++i) {
      Stereo x = mix[i];
      if (over == 2) {
        down.put(mix[2 * i]);
        down.put(mix[2 * i + 1]);
        x = down.get();
      }
      volume += smooth * (loudness(p[Level]) - volume);
      x *= .308f * volume;
      l[i] = x[0];
      r[i] = x[1];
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
    int n = left < most ? left : most;
    st.run(l, r, n, sr, p);
    l += n;
    r += n;
    left -= n;
  }
}
