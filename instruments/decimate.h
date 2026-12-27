#pragma once
#include <math.h>

// Stereo zero-order hold. One fractional clock samples both channels. Shared
// by the desktop rack and oversampled inserts compiled into portable voices.
struct Decimator {
  float phase, rate, target, slew, left, right, mix;

  void set(float increment, float sr, float wet) {
    target = fminf(1.f, increment);
    if (rate == 0) {
      rate = target;
      slew = 1 - expf(-1 / (.007f * sr));
    }
    mix = wet;
  }

  void tick(float &l, float &r) {
    rate += slew * (target - rate);
    phase += rate;
    if (phase >= 1) {
      phase -= 1;
      left = l;
      right = r;
    }
    if (mix == 1) {
      l = left;
      r = right;
    } else {
      l += mix * (left - l);
      r += mix * (right - r);
    }
  }
};
