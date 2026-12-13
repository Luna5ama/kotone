// Reduced-order stiff-string piano. No recorded audio in the instrument.
#include <cmath>
constexpr float OutputGain = 0.85114f;
constexpr int N = 36;
struct Anchor {
  int key;
  float tune, B, amp[3][N], early[N], late[N];
};
#include "PianoModes.h"
#if __has_include("Loss.h")
#include "Loss.h"
#else
static constexpr float correction[88] = {};
#endif
static float lerp(float a, float b, float t) { return a + (b - a) * t; }
struct Mode {
  float x, y, u, v, cosA, sinA, cosB, sinB, fast, slow, gain, feedback;
};
struct Voice {
  Mode modes[N];
  int count, key;
  bool held;
  float age, pan, hammer, velocity, dt, env, noise, contact, release;
  unsigned seed;
};
struct Body {
  float line[6][8192], loss[6], returnL, returnR;
  int pos[6], len[6];
};
struct Piano {
  Voice voices[32];
  unsigned cursor;
  Body body;
  bool pedal;
};
static_assert(sizeof(Piano) < 4194304);
static float amplitude(const Anchor &a, int j, float vel) {
  float v = vel * 127;
  if (v < 45)
    return a.amp[0][j] * v / 45;
  if (v < 98)
    return lerp(a.amp[0][j], a.amp[1][j], (v - 45) / 53);
  return lerp(a.amp[1][j], a.amp[2][j], (v - 98) / 22);
}
static void strike(Voice &v, int k, float vel, float hz, float sr,
                   const float *p) {
  int idx = 0;
  while (idx + 2 < sizeof(anchors) / sizeof(Anchor) && k > anchors[idx + 1].key)
    ++idx;
  auto &a = anchors[idx];
  auto &b = anchors[idx + 1];
  float t = float(k - a.key) / (b.key - a.key);
  float base = hz * lerp(a.tune, b.tune, t);
  float B = p[1] * lerp(a.B, b.B, t);
  v.key = k;
  v.age = 0;
  v.count = 0;
  v.held = true;
  v.env = 1;
  v.pan = (k - 61) * .010f * p[6];
  v.seed = 7613 * k + 47;
  v.noise = vel * vel * .018f;
  // Non-dimensional Hertz felt contact. The integrated force excites each mode.
  v.hammer = 0;
  v.velocity = .65f + .7f * vel;
  v.dt = fminf(.78f, (5700.f + 5.4f * base) * sqrtf(p[0]) / sr);
  v.contact = v.velocity;
  v.release = expf(-(16.f + .32f * k) / sr);
  for (int j = 0; j < N; j++) {
    float n = j + 1;
    float f = base * n * sqrtf((1 + B * n * n) / (1 + B));
    if (f > sr * .455f)
      break;
    float gain = lerp(amplitude(a, j, vel), amplitude(b, j, vel), t);
    if (gain < .000001f)
      continue;
    auto &m = v.modes[v.count++];
    m.x = m.y = m.u = m.v = 0;
    float detune = k < 33 ? 0 : p[3] * (.00035f + .00014f * (j % 4));
    float angle = 6.2831853f * f / sr;
    m.cosA = cosf(angle * (1 - detune));
    m.sinA = sinf(angle * (1 - detune));
    m.cosB = cosf(angle * (1 + detune));
    m.sinB = sinf(angle * (1 + detune));
    float early = lerp(a.early[j], b.early[j], t);
    float damper = k < 65 ? .76f : (k > 85 ? 1.10f : 1.f);
    m.fast = expf(-early * damper / (sr * p[2]));
    m.slow = expf(-fmaxf(.23f, damper * lerp(a.late[j], b.late[j], t) +
                                   correction[k - 21]) /
                  (sr * p[2]));
    float tilt = (p[0] - 1) * f / (f + 1800) + .034f * (k > 93 ? k - 93 : 0);
    m.gain = gain * expf(early * .047f + tilt) * ((j / 7) % 2 ? -1 : 1);
    m.feedback = .000006f / n;
  }
}
static void soundboard(Body &b, float in, float sr) {
  constexpr float ms[] = {.0117f, .0173f, .0231f, .0299f, .0373f, .0431f};
  float total = 0;
  for (int j = 0; j < 6; j++) {
    if (!b.len[j])
      b.len[j] = (int(ms[j] * sr) % 8191) | 1;
    b.loss[j] += .42f * (b.line[j][b.pos[j]] - b.loss[j]);
    total += b.loss[j];
  }
  for (int j = 0; j < 6; j++) {
    b.line[j][b.pos[j]] = in * .24f + .69f * (b.loss[j] - total / 3);
    if (++b.pos[j] == b.len[j])
      b.pos[j] = 0;
  }
  b.returnL = b.loss[0] - b.loss[2] + b.loss[4];
  b.returnR = b.loss[1] - b.loss[3] + b.loss[5];
}
extern "C" void kotone_v1(Piano *s, float *l, float *r, unsigned frames,
                          float sr, const float *p, int key, float hz,
                          float vel) {
  if (key == -5)
    s->pedal = vel >= .5f;
  if (key >= 21 && key <= 108) {
    if (vel > 0)
      strike(s->voices[s->cursor++ % 32], key, vel, hz, sr, p);
    else
      for (auto &v : s->voices)
        if (v.key == key)
          v.held = false;
  }
  auto &b = s->body;
  for (unsigned i = 0; i < frames; ++i) {
    float left = 0, right = 0;
    for (auto &v : s->voices) {
      if (!v.count)
        continue;
      if (!v.held && !s->pedal && p[5] < .5f && v.key < 89)
        v.env *= v.release;
      if (v.env < .0001f || v.age > 16) {
        v.count = 0;
        continue;
      }
      float impulse = 0;
      if (v.contact > 0) {
        v.hammer += v.velocity * v.dt;
        if (v.hammer <= 0)
          v.contact = 0;
        else {
          float force = v.hammer * sqrtf(v.hammer);
          v.velocity -= force * v.dt;
          impulse = force * v.dt / (2 * v.contact);
        }
      }
      float a = 0, d = 0;
      for (int j = 0; j < v.count; j++) {
        auto &m = v.modes[j];
        float decay = v.age < .31f ? m.fast : m.slow;
        float drive =
            impulse * m.gain + (b.returnL + b.returnR) * p[4] * m.feedback;
        float x = m.x * decay + drive, y = m.y * decay;
        m.x = x * m.cosA - y * m.sinA;
        m.y = y * m.cosA + x * m.sinA;
        float u = m.u * decay + drive, w = m.v * decay;
        m.u = u * m.cosB - w * m.sinB;
        m.v = w * m.cosB + u * m.sinB;
        a += m.y;
        d += m.v;
      }
      v.seed = v.seed * 1664525u + 1013904223u;
      float felt = float(int(v.seed)) * 4.656613e-10f * v.noise;
      v.noise *= 1 - 230 / sr;
      float mid = (a + d) * .6f + felt,
            side = .23f * (a - d) * p[6] + mid * v.pan;
      left += (mid - side) * v.env;
      right += (mid + side) * v.env;
      v.age += 1 / sr;
    }
    soundboard(b, .5f * (left + right), sr);
    left += b.returnL * p[4];
    right += b.returnR * p[4];
    l[i] = OutputGain * (left / sqrtf(1 + left * left));
    r[i] = OutputGain * (right / sqrtf(1 + right * right));
  }
}
