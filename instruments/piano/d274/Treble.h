// Long-lived secondary polarization of the lowest open treble courses.
// These narrow peaks recur under other strikes in all four mic images.
// A shared coordinate retains phase across successive hammer impulses.
struct Treble {
  Modes x, y, c, s, feed[Block];
  Vec secondary[Block], u, v, a, b;
  int remaining;
  bool ready;

  void init(float sr) {
    constexpr float hz[8] = {1670.5f, 1770.f,  1876.f,  1990.f,
                             2100.5f, 2233.3f, 2375.5f, 2503.f};
    constexpr float loss[8] = {1.61f, 1.50f, 1.55f, 1.73f,
                               1.66f, 1.53f, 2.12f, 2.25f};
    for (int i = 0; i < Lanes; ++i) {
      float phase = Tau * hz[i] / sr;
      float z = expf(-loss[i] / sr);
      c[i] = z * cosf(phase);
      s[i] = z * sinf(phase);
    }
    // Four additional narrow responses recur across other strikes.
    // The lowest one decays faster than the truly open treble.
    constexpr float f[4] = {1554.4f, 1987.6f, 2435.5f, 3577.5f};
    constexpr float d[4] = {3.28f, 1.83f, 2.56f, 1.71f};
    for (int j = 0; j < 4; ++j) {
      float angle = Tau * f[j] / sr;
      a[j] = expf(-d[j] / sr) * cosf(angle);
      b[j] = expf(-d[j] / sr) * sinf(angle);
    }
    ready = true;
  }

  static Modes input(int key, float srms, Vec &extra) {
    extra = 0;
    if (key < 66 || !srms)
      return Modes(0);
    float fraction = fminf(1, (key - 66.f) / 33.f);
    float spatial = fraction * fraction;
    spatial *= .08f + .92f * spatial * spatial;
    Modes gain = {.028f, -.023f, .018f, -.021f, .016f, .03f, -.018f, -.016f};
    for (int i = 0; i < Lanes; ++i) {
      int distance = key - 92 - i;
      // Do not return the primary string to itself.
      float cross = 1 + .24f * cosf(.31f * distance + .13f * key);
      gain[i] *= distance ? spatial * srms * cross : 0.f;
    }
    float shortScale = fminf(1.f, (key - 66.f) / 36.f);
    float edge = shortScale * shortScale * shortScale;
    float pressure = srms * edge * edge * edge;
    extra = Vec{.164f, -.026f, .019f, -.0027f} * pressure;
    if (key == 91)
      extra[0] = 0;
    if (key == 95)
      extra[1] = 0;
    if (key == 99)
      extra[2] = 0;
    if (key == 105)
      extra[3] = 0;
    return gain;
  }

  void ring(int frame, float &left, float &right, float amount) {
    if (!remaining)
      return;
    Vec moved = u + secondary[frame];
    secondary[frame] = 0;
    u = moved * a - v * b;
    v = moved * b + v * a;
    Modes impulse = x + feed[frame];
    feed[frame] = Modes(0);
    x = impulse * c - y * s;
    y = impulse * s + y * c;
    Vec mid = x.lo + x.hi;
    Vec side = mid * Vec{.24f, -.18f, .17f, .25f} + .5f * (y.hi - y.lo);
    mid += u;
    side += v * Vec{.29f, -.34f, .38f, -.28f};
    left += amount * sum(mid - side);
    right += amount * sum(mid + side);
    if (!--remaining) {
      x = y = Modes(0);
      u = v = Vec(0);
    }
  }
};
