// Sparse continuation above the measured string modes. Up to eight
// shortest waves are excited by the centre of the contact impulse. Their
// projected pressure follows the parent voice's rise and damper.
struct UpperStrings {
  Modes x, y, c, s, side;
  int left, fade;

  void strike(const Key &k, float tuning, float stretch, float rate,
              float velocity, float centre, float pressure) {
    left = 0;
    if (pressure <= 0)
      return;
    constexpr float targets[] = {4920, 5620, 6410,  7340,
                                 8430, 9660, 11150, 13100};
    float b = k.b * stretch, fundamental = k.f0 * tuning;
    int previous = 1;
    float intensity = pressure * (.17f + 2.25f * velocity * velocity);
    for (int i = 0; i < Lanes; ++i) {
      // Invert the stiff-string dispersion relation, keeping distinct orders.
      float h = targets[i] / fundamental;
      float u = h * h * (1 + b);
      int order = int(.5f + sqrtf(2 * u / (1 + sqrtf(1 + 4 * b * u))));
      if (order <= previous)
        order = previous + 1;
      previous = order;
      float f = fundamental * order * sqrtf((1 + b * order * order) / (1 + b));
      float margin = fminf(1.f, fmaxf(0.f, (.44f - f / rate) * 17.f));
      float band = fminf(1.f, fmaxf(0.f, (15500.f - f) / 2600.f));
      float phase = Tau * f / rate;
      float loss = expf(-(6.f + .0011f * f) / rate);
      c[i] = cosf(phase) * loss;
      s[i] = sinf(phase) * loss;
      // A finite hammer footprint and the nodes at the strike point.
      float q = f / 5400.f;
      float node = sinf(.393f * order);
      float level = intensity * margin * band * (.46f + .54f * fabsf(node)) *
                    .0098f / (1 + q * q * q * sqrtf(q));
      float origin = -phase * centre + .52f * order;
      x[i] = level * cosf(origin);
      y[i] = level * sinf(origin);
      side[i] = .37f * sinf(1.81f * order);
    }
    left = int(.42f * rate);
    fade = int(.05f * rate);
  }

  void add(float &l, float &r) {
    Modes lateral = x * side;
    float a = left < fade ? float(left) / fade : 1.f;
    float mid = a * sum(y.lo + y.hi);
    float width = a * sum(lateral.lo + lateral.hi);
    l += mid - width;
    r += mid + width;
    Modes u = x * c - y * s;
    y = y * c + x * s;
    x = u;
    --left;
  }
};
