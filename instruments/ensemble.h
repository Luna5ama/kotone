#pragma once
#include <math.h>

// Short moving taps on the upper part of the direct sound. There is no
// feedback, pitch change on the direct attack or effect on room decay.
struct Ensemble {
  float line[4096];
  unsigned cursor;
  float bass, top, hp, lp, ms, rate1, rate2, x, y, u, v;

  void init(float sr, float cutoff, float speed) {
    ms = fminf(sr * .001f, 250.f);
    hp = 1 - expf(-6.2831853f * cutoff / sr);
    lp = 1 - expf(-6.2831853f * 5400 / sr);
    rate1 = 6.2831853f * speed / sr;
    rate2 = rate1 * 1.493f;
    x = 1;
    v = 1;
  }

  float read(float time) const {
    float delay = ms * time;
    unsigned d = unsigned(delay);
    unsigned i = cursor - d;
    float a = line[i & 4095];
    return a + (delay - d) * (line[(i - 1) & 4095] - a);
  }

  static void normalize(float &a, float &b) {
    float scale = 1.5f - .5f * (a * a + b * b);
    a *= scale;
    b *= scale;
  }

  void add(float &l, float &r, float amount) {
    const float mid = .5f * (l + r);
    bass += hp * (mid - bass);
    top += lp * (mid - bass - top);
    if (fabsf(bass) < 1e-20f) bass = 0;
    if (fabsf(top) < 1e-20f) top = 0;
    line[cursor & 4095] = top;
    y += rate1 * x;
    x -= rate1 * y;
    v += rate2 * u;
    u -= rate2 * v;
    if (!(cursor & 1023)) {
      normalize(x, y);
      normalize(u, v);
    }
    if (amount > 0) {
      const float a = .69f * read(6.7f + 1.21f * x) + .48f * read(12.9f + .92f * v);
      const float b = .69f * read(8.4f - 1.17f * y) + .48f * read(14.8f - .88f * u);
      // Give the side signal more movement than the sum. Do not notch
      // the fundamental with a strong fixed delay when folded to mono.
      l += amount * (.58f * a - .22f * b);
      r += amount * (.58f * b - .22f * a);
    }
    ++cursor;
  }
};
