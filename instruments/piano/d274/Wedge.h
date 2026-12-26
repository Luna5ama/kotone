// A unilateral contact at the edge of a soft damper scatters some of the
// incident wave. In particular, it can excite orders weakly driven at the
// hammer. A small set of passive poles receives the rectified reaction
// during closure. There is no independent release trigger or noise burst.
struct Wedge {
  Vec x, y, c, s, load;
  float work, limit;
  bool active;
  void prepare(const Key &key, float rate, float pitch, float stiff, float gain,
               float compliance) {
    active = false;
    work = 0.f;
    limit = compliance;
    x = y = Vec(0);
    if (gain <= 0.f)
      return;
    float bend = key.b * stiff;
    int orders[4] = {7, 8, 9, 16};
    Vec amount = {-.22f, 1.02f, -.13f, .42f};
    for (int j = 0; j < 4; ++j) {
      float n = float(orders[j]);
      float f = key.f0 * n * sqrtf((1.f + bend * n * n) / (1.f + bend)) * pitch;
      float a = Tau * f / rate;
      float loss = expf(-(2.21f + .00095f * f) / rate);
      c[j] = cosf(a) * loss;
      s[j] = sinf(a) * loss;
      load[j] = amount[j] * gain / (1.f + .00000021f * f * f);
      if (f > .435f * rate)
        load[j] = 0;
    }
  }
  void move(float &l, float &r, float weight) {
    if (!active && weight <= 0.f)
      return;
    active = true;
    // The nonlinearity is local. It responds to the instantaneous
    // displacement of this voice, even on a very soft restrike.
    float reaction = .5f * (fabsf(l) + fabsf(r));
    float force = weight * reaction;
    work += force * limit;
    float available = work * work + 1.e-22f;
    float motion = x[1] * x[1] + y[1] * y[1];
    float coupling = available / (available + motion);
    Vec u = x + load * (force * coupling);
    x = u * c - y * s;
    y = u * s + y * c;
    Vec spread = .18f * x;
    l += sum(y + spread);
    r += sum(y - spread);
  }
};
