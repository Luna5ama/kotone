// Frontline lead. Phase-coherent unison per note, no recorded material.
// Amplitudes describe a smooth spectral envelope, independent of note timing.
#include <cmath>
namespace {
constexpr float tau = 6.28318530718f;
constexpr int count = 13;
constexpr float cents[count] = {0,      -3.1f, 3.8f,  8.2f,   -9.1f,
                                -14.3f, 15.8f, 23.7f, -24.9f, -35.7f,
                                38.8f,  51,    -54};
constexpr float pans[count] = {0,  -1, 1,  -.93f, .93f, -.96f, .96f,
                               -1, 1,  -1, 1,     -1,   1};
constexpr float strength[count] = {.88f, .90f, .90f, .81f, .81f, .70f, .70f,
                                   .59f, .59f, .48f, .48f, .33f, .33f};
constexpr float seed[count] = {.8133f, .327f,  .8122f, .9634f, .7663f,
                               .1315f, .2218f, .8819f, .5645f, .7491f,
                               .2067f, .229f,  .3566f};
constexpr float levels[] = {1,     .85f,  .373f, .36f,  .231f, .248f,
                            .173f, .177f, .133f, .127f, .11f,  .117f,
                            .091f, .085f, .075f, .068f};
float clamp(float x) { return x < 0 ? 0 : x > 1 ? 1 : x; }
struct Voice {
  float phase[count], step[count], amp[64], tilt[64];
  float age, velocity, release, bend, bendDecay, pluck, pluckDecay, hard;
  int key, n;
  bool up;
  void start(int note, float f, float v, float sr, const float *p) {
    key = note;
    age = 0;
    release = 1;
    up = false;
    pluck = 1;
    hard = clamp(.5f + (127 * v - p[0]) * .0625f);
    velocity = .32f + .68f * v;
    bend = (hard * 2.7f - .48f) * p[7];
    bendDecay = expf(-1 / (sr * (.014f - hard * .008f)));
    pluckDecay = expf(-1 / (sr * .044f));
    for (int j = 0; j < count; j++) {
      phase[j] = seed[j];
      step[j] = f / sr * exp2f(cents[j] * p[5] / 1200);
    }
    // Base bandwidth. The playback loop also tapers partials during bends.
    const float top = fminf(20200.f, .43f * sr);
    n = 0;
    for (int i = 0; i < 64; i++) {
      float h = i + 1, hz = h * f;
      if (hz >= top)
        break;
      float a = i < 16 ? levels[i] : .068f * powf(16 / h, 1.38f);
      // Small octave emphasis on the accented articulation.
      if (i == 0)
        a *= 1 - .13f * hard;
      if (i == 1)
        a *= 1 + .24f * hard;
      // Extend the slope through the missing codec band, with a gentle top
      // taper.
      a *= powf(f / 554.365f, .72f * clamp((h - 2) / 5));
      a *= 1 + .26f * clamp((hz - 1000) / 1050) * clamp((12600 - hz) / 5200);
      a *= 1 - .18f * clamp((hz - 13400) / 3900);
      a *= clamp((top - hz) / 3200);
      float air = clamp((hz - 5300) / 7600);
      amp[i] = a * (1 - air);
      tilt[i] = a * air;
      n++;
    }
  }
};
struct Synth {
  Voice voices[12];
  unsigned next, write;
  float echo[96000][2], damp[2], bend, tempo;
};
static_assert(sizeof(Synth) < 4 * 1024 * 1024);
} // namespace
extern "C" void kotone_v1(Synth *s, float *left, float *right, unsigned frames,
                          float sr, const float *p, int key, float hz,
                          float v) {
  if (key >= 0) {
    if (v > 0)
      s->voices[s->next++ % 12].start(key, hz, v, sr, p);
    else
      for (auto &a : s->voices)
        if (a.key == key)
          a.up = true;
  } else if (key == -3)
    s->bend = v * 2;
  else if (key == -4 && v >= 30 && v <= 360)
    s->tempo = v;
  if (!frames)
    return;
  const unsigned lag =
      unsigned(fminf(95999, sr * 45 / (s->tempo > 0 ? s->tempo : 128)));
  const float rel = expf(-1000 / (p[1] * sr)), inv = 1 / sr;
  for (unsigned i = 0; i < frames; i++) {
    float mid = 0, side = 0;
    for (auto &a : s->voices) {
      if (!a.n)
        continue;
      if (a.up)
        a.release *= rel;
      if (a.release < .001f) {
        a.n = 0;
        continue;
      }
      float pitch =
          exp2f((s->bend + a.bend + .043f * sinf(31.31f * a.age)) / 12);
      float edge = p[4] * (1 + .23f * a.pluck);
      // Compute the spectrum once per sample, shared by all oscillators.
      // .47 leaves room for the highest detuned oscillator at maximum spread.
      float spectrum[64];
      float base = a.step[0] * pitch;
      for (int h = 0; h < a.n; h++)
        spectrum[h] =
            (a.amp[h] + edge * a.tilt[h]) * clamp((.47f - (h + 1) * base) * 32);
      float body = 0, width = 0;
      for (int j = 0; j < count; j++) {
        float phase = a.phase[j], x = sinf(tau * phase), y = cosf(tau * phase);
        float sn = x, cs = y, z = 0;
        // Rotate the fundamental to build a band-limited, octave-rich saw
        // stack.
        for (int h = 0; h < a.n; h++) {
          z += sn * spectrum[h];
          float tmp = sn * y + cs * x;
          cs = cs * y - sn * x;
          sn = tmp;
        }
        body += z * strength[j];
        width += z * (strength[j] * pans[j]);
        phase += a.step[j] * pitch;
        a.phase[j] = phase - int(phase);
      }
      // Every note gets its own attack. No beat clock or gain recovery curve.
      float att = clamp(a.age * 1000 / p[6]);
      att *= 2 - att;
      float gain = .036f * a.velocity * a.release * att * (1 + p[8] * a.pluck);
      // Accented notes settle faster without a gate on held keys.
      gain *= 1 - .26f * a.hard * clamp((a.age - .080f) / .135f);
      mid += body * gain;
      side += width * gain;
      a.pluck *= a.pluckDecay;
      a.bend *= a.bendDecay;
      a.age += inv;
    }
    auto tap = s->echo[(s->write + 96000 - lag) % 96000];
    for (int c = 0; c < 2; c++) {
      float dry = mid + (c ? 1 : -1) * side * p[2];
      s->damp[c] += .52f * (tap[1 - c] - s->damp[c]);
      s->echo[s->write][c] = dry + .27f * s->damp[c];
      (c ? right : left)[i] = (dry + p[3] * s->damp[c]) * p[9];
    }
    if (++s->write == 96000)
      s->write = 0;
  }
}
