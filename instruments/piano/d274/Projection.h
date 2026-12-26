#include "Perspective.h"

// Reorient the complex left/right radiation of a *single partial*.
// The normalized quaternion interpolates along a unitary transformation.
// A common rotation for all unisons of this order preserves their relative
// motion and total L/R energy; colour is an independent, bounded gain.
// c - i q is the complex coefficient of a counterclockwise modal rotor.
static inline void aim(const Perspective &u, float seat, Modes &left, Modes &ql,
                       Modes &right, Modes &qr, int j) {
  float a = 1.f + seat * (u.a - 1.f);
  float b = seat * u.z, c = seat * u.y, d = seat * u.x;
  float g = expf(seat * u.logGain) / sqrtf(a * a + b * b + c * c + d * d);
  float l = left[j], r = right[j], p = ql[j], q = qr[j];
  left[j] = g * (a * l + b * p + c * r + d * q);
  ql[j] = g * (a * p - b * l + c * q - d * r);
  right[j] = g * (a * r - b * q - c * l + d * p);
  qr[j] = g * (a * q + b * r - c * p - d * l);
}
