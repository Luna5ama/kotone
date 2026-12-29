// Below the first strong soundboard resonance the fitted pickup mostly
// captures the second and third orders. Model the slower projection of
// the first transverse mode separately. The damper, strike and tuning
// belong to the parent string. No audio is sent back into the bridge.
struct BassBridge {
  float x, y, c, s, drive, rise, step;

  // Keep the middle register's body intact even when a bass note is held.
  // Each course gets its own weight, fading over the octave from C2 to C3.
  static float lowRegister(int key) {
    float t = fminf(1.f, fmaxf(0.f, (48.f - key) / 12.f));
    return t * t * (3.f - 2.f * t);
  }

  void strike(float frequency, float rate, float decay, float pressure) {
    // Turn down the additional projection as the measured one takes over.
    float bottom = fminf(1.f, fmaxf(0.f, (frequency - 26.f) / 18.f));
    float top = fminf(1.f, fmaxf(0.f, (65.f - frequency) / 10.f));
    // Supplement the fitted fundamental without doubling its full pressure.
    drive = .58f * pressure * bottom * top * top * (3.f - 2.f * top);
    if (drive <= 0)
      return;
    float angle = Tau * frequency / rate;
    float loss = expf(-.52f / (rate * decay));
    c = loss * cosf(angle);
    s = loss * sinf(angle);
    x = y = rise = 0;
    step = 1.f - expf(-frequency / (.84f * rate));
  }

  void add(float force, float &left, float &right) {
    float u = x + drive * force;
    x = u * c - y * s;
    y = y * c + u * s;
    rise += step * (1 - rise);
    float motion = rise * y;
    left += motion;
    right += motion;
  }
};
