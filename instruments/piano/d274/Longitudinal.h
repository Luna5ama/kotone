// Reduced longitudinal response of a single string. Geometric extension
// is quadratic in transverse deflection. The product of two analytic
// coordinates isolates the sum component, including the doubled partial
// for equal orders. This is a sparse forced response, not a full axial PDE.
#include "AxialModes.h"
struct Longitudinal {
  Modes x1, y1, c1, s1, x2, y2, c2, s2;
  Modes l, ql, r, qr;
  int end;

  void start(int key, float rate, float speed, float scale, float pitch,
             float stiffness, float decay, float sigma, int offset,
             float cushion) {
    end = 0;
    if (key > 56 || scale <= 0 || speed < .024f ||
        !axial[key - 21][offset].order)
      return;
    const auto &k = keys[key - 21];
    float b = k.b * stiffness;
    auto partial = [&](int n) {
      return pitch * k.f0 * n * sqrtf((1.f + b * n * n) / (1.f + b));
    };
    x1 = y1 = x2 = y2 = 0;
    float incident = speed * (.38f + .62f * speed);
    for (int j = 0; j < Lanes; ++j) {
      const auto &m = axial[key - 21][j + offset];
      int i = m.order / 2;
      float fa = partial(i), fb = partial(m.order - i);
      if (!i || fa + fb >= .43f * rate) {
        c1[j] = s1[j] = c2[j] = s2[j] = 0;
        l[j] = r[j] = ql[j] = qr[j] = 0;
        continue;
      }
      float loss = expf(-.5f * m.loss / (rate * decay));
      c1[j] = cosf(Tau * fa / rate) * loss;
      s1[j] = sinf(Tau * fa / rate) * loss;
      c2[j] = cosf(Tau * fb / rate) * loss;
      s2[j] = sinf(Tau * fb / rate) * loss;
      // Refer the coupling to the nominal felt pulse. Preserve the
      // computed contact's spectral nulls; never invert a pressure zero.
      float w = .5f * Tau * (fa + fb) * sigma;
      float contact = .52f + .48f * expf(-.5f * w * w);
      float amp = scale * m.gain * powf(incident, m.touch) /
                  fmaxf(.32f, contact * contact);
      if (cushion > 0.f) {
        float f = fa + fb;
        float profile = f * f / (f * f + 1340.f * 1340.f);
        amp *= expf(-.115129255f * cushion * (.46f + 1.84f * profile));
      }
      float phase = .47f * m.order + .207f * key;
      float pan = .18f * sinf(.245f * m.order + .115f * key);
      float spread = .32f * sinf(.93f * m.order);
      l[j] = amp * (1 - pan) * cosf(phase - spread);
      ql[j] = amp * (1 - pan) * sinf(phase - spread);
      r[j] = amp * (1 + pan) * cosf(phase + spread);
      qr[j] = amp * (1 + pan) * sinf(phase + spread);
      int frames = int(rate * decay * fminf(8.f, 12.f / m.loss));
      end = frames > end ? frames : end;
    }
  }

  void add(int first, int frames, int age, int contacts, const float *force,
           Modes *left, Modes *right, const float *absorption, float felt) {
    if (age >= end)
      return;
    int i = first;
    for (; i < frames && age < contacts; ++age, ++i) {
      x1 += force[age];
      x2 += force[age];
      Modes u = x1 * x2 - y1 * y2;
      Modes v = x1 * y2 + x2 * y1;
      left[i] += u * l + v * ql;
      right[i] += u * r + v * qr;
      if (age + 1 == contacts) {
        // After separation the complex product advances by the product
        // of the poles. Collapse exactly to one damped rotor per pair.
        Modes c = c1 * c2 - s1 * s2;
        s1 = s1 * c2 + c1 * s2;
        c1 = c;
        x1 = u * c1 - v * s1;
        y1 = u * s1 + v * c1;
      } else {
        Modes a = x1 * c1 - y1 * s1;
        y1 = x1 * s1 + y1 * c1;
        x1 = a;
        Modes b = x2 * c2 - y2 * s2;
        y2 = x2 * s2 + y2 * c2;
        x2 = b;
      }
    }
    if (absorption) {
      // The geometric term is a product of two transverse amplitudes.
      // The common envelope already supplies one factor. Apply the
      // extra contact loss to the product itself so that lifting the
      // damper cannot restore energy already spent in the felt.
      for (; i < frames && age < end; ++age, ++i) {
        left[i] += x1 * l + y1 * ql;
        right[i] += x1 * r + y1 * qr;
        float loss = 1.f - absorption[i] * felt;
        Modes a = x1 * c1 - y1 * s1;
        y1 = (y1 * c1 + x1 * s1) * loss;
        x1 = a * loss;
      }
      return;
    }
    for (; i < frames && age < end; ++age, ++i) {
      left[i] += x1 * l + y1 * ql;
      right[i] += x1 * r + y1 * qr;
      Modes a = x1 * c1 - y1 * s1;
      y1 = x1 * s1 + y1 * c1;
      x1 = a;
    }
  }
};
