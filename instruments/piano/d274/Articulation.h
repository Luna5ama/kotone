// At the capo end the principal string motion can almost disappear between
// two beats of the unison. The weaker transverse polarization reaches the
// bridge later. It shares the actual hammer pulse, pitch and damper.
struct AfterRing {
  Vec x, y, c, s, drive, quadrature;
  float transfer, loss;
  int remaining;

  void start(const Key &k, int key, float rate, float tuning, float stretch,
             float unison, float decay, float velocity, float sigma,
             float skin, float level, float softness, int hi, float fraction,
             float origin) {
    remaining = 0;
    if (level <= 0 || key <= 72)
      return;
    float lift = fminf(1.f, (key - 72.f) / 8.f);
    float cap = fminf(1.f, fmaxf(0.f, (key - 87.f) / 12.f));
    float upper = fminf(1.f, fmaxf(0.f, (key - 100.f) / 8.f));
    float slow = 3.84f + 2.12f * cap + 3.35f * upper;
    float scale = rate * decay;
    float projected = level * lift * (1.30f - .45f * cap) * (1.f - .74f * upper);
    float front = level * lift * (.58f + .68f * velocity) *
                  (1.f - .48f * softness);
    // Two slightly split polarizations and the next two partials. The
    // faster components distinguish impacts even on the open courses.
    Vec pressure = {.89f * projected, .50f * projected,
                    .28f * front, .15f * front};
    Vec damping = {slow, slow * 1.34f, 21.f + 9.f * cap, 37.f + 12.f * cap};
    float offset = .00062f * unison;
    Vec ratio = {1.f - offset, 1.f + 1.18f * offset, 2.f, 3.f};
    for (int j = 0; j < 4; ++j) {
      float n = ratio[j], b = k.b * stretch;
      float f = tuning * k.f0 * n * sqrtf((1.f + b * n * n) / (1.f + b));
      float w = Tau * f;
      float a = w * sigma, d = w * skin;
      float pulse = .48f * expf(-.5f * a * a) + .52f * expf(-.5f * d * d);
      float aa = fminf(1.f, fmaxf(0.f, (.44f - f / rate) * 14.f));
      // Keep the phase origin of the parent partial. A fixed phase here
      // would sweep through interference nulls as the hammer speed changes.
      auto &offsets = angleOffset[key - 21][j < 2 ? 0 : j - 1];
      float phase = w * origin + offsets[hi - 1] +
                    fraction * (offsets[hi] - offsets[hi - 1]);
      if (j < 2) {
        // Directions of the two bridge responses, in twelfths of a turn.
        // Selected against the model's unison beats over several dynamics
        // and listening positions. Keep the parent's changing phase.
        static constexpr unsigned char turns[36][2] = {
          {1, 9}, {6, 11}, {4, 5}, {5, 5}, {8, 6}, {5, 7},
          {4, 5}, {2, 9}, {1, 6}, {1, 7}, {11, 3}, {9, 10},
          {11, 3}, {6, 8}, {6, 8}, {7, 10}, {8, 8}, {9, 9},
          {10, 7}, {6, 6}, {5, 3}, {4, 3}, {9, 1}, {0, 4},
          {10, 4}, {11, 2}, {8, 0}, {6, 9}, {0, 1}, {11, 10},
          {3, 7}, {8, 9}, {2, 8}, {1, 8}, {6, 4}, {1, 7}};
        phase += turns[key - 73][j] * (Tau / 12.f);
      }
      float gain = aa * pressure[j] / fmaxf(.22f, pulse);
      drive[j] = gain * cosf(phase);
      quadrature[j] = gain * sinf(phase);
      float r = expf(-damping[j] / scale);
      c[j] = r * cosf(w / rate);
      s[j] = r * sinf(w / rate);
    }
    x = y = Vec(0);
    transfer = 1.f;
    loss = expf(-1.f / (.043f * scale));
    remaining = int(13.f * scale / slow);
  }

  void add(float force, float &left, float &right) {
    Vec u = x + drive * force;
    Vec v = y + quadrature * force;
    x = u * c - v * s;
    y = v * c + u * s;
    float late = 1.f - transfer;
    transfer *= loss;
    float a = late * y[0], b = late * x[1];
    float mid = a + b + y[2] + y[3];
    float side = .48f * late * (x[0] - y[1]) + .22f * (x[2] - x[3]);
    left += mid - side;
    right += mid + side;
    --remaining;
  }
};
