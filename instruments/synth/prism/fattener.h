#pragma once
#include <math.h>

// Linked 10:1 compression followed by a soft ceiling. Call at the processing
// rate (including oversampling). Leave makeup and dry blend to the instrument.
namespace fattener {
inline float gain(float peak, float amount, float attack, float relax,
                  float &env) {
  env = peak > env ? env + attack * (peak - env) : env * relax;
  float drive = .9f + 39 * amount, limit = 5 * amount - .73f - drive;
  float over = 8.685889638f * logf(env + 1e-9f) - limit;
  return expf((drive - (over > 0 ? .9f * over : 0)) * .1151292546f);
}
inline float trim(float v) {
  float a = fabsf(v);
  return a <= .92f ? 1.f : (.989f - .069f * expf((.92f - a) / .069f)) / a;
}
} // namespace fattener
