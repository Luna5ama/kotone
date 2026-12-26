// Local impact at the rail and the short-lived bending response of the
// adjoining frame. The forced motion is shared by the contact and the
// soundboard. The two pressure paths build on different time scales.
// Each anchor specifies a pressure rise, a contact width and a
// bridge load. Interpolate physical coefficients at the strike. No
// oscillator state or audio is crossfaded when a control moves.
struct Attack {
  float width, rise, intensity, transmission, speed, push, balance;
  static Attack at(float value) {
    auto blend = [value](float a, float b, float c, float d) {
      float n = value < 1.f ? 0.f : (value < 2.f ? 1.f : 2.f);
      float u = value - n;
      float low = n == 0.f ? a : (n == 1.f ? b : c);
      float high = n == 0.f ? b : (n == 1.f ? c : d);
      return (1.f - u) * low + u * high;
    };
    return {blend(1.43f, 1.4014f, 1.1583f, 1.0868f),
            blend(1.f, .93f, .68f, .495f),
            blend(1.43f, 1.43f, 1.42f, 1.38f),
            blend(0.f, .82f, .83f, .98f),
            blend(0.f, 0.f, .22f, .382f),
            blend(0.f, 0.f, .078f, .15f),
            fminf(1.f, value)};
  }
};

struct Keybed {
  struct Bank {
    Modes x, y, c, s, input, side, mobility;
  } bank[5];
  float follow, followStep, rail, railStep, plate, plateStep, path, centre,
      interval;
  int travel;
  Vec first, second;
  int count, ease;
  static float sat(float x) { return fmaxf(0.f, fminf(x, 1.f)); }
  void strike(int key, float rate, float velocity, float sigma, float felt,
              float energy, float origin, float softness, float depth,
              const Attack &profile) {
    count = ease = travel = 0;
    if (depth <= 0)
      return;
    centre = origin;
    follow = 1.f;
    followStep = expf(-1.f / (rate * .034f));
    path = rate * (profile.width * (.000055f + .000019f * (.64f - velocity))) *
           depth * (1.f - .68f * sat((key - 78.f) / 15));
    interval = rate * (.00235f + .00044f * (1 - velocity));
    travel = int(centre + interval);
    first = second = Vec(0);
    // Finite bending pulse at a compliant stop. High modes receive
    // soundboard loading from the same contact, with a shorter rise.
    rail = plate = 1;
    railStep = expf(-1 / (rate * (profile.rise * (.0095f - .0045f * velocity +
                                                  1.1f * sigma))));
    plateStep = expf(-1 / (rate * (profile.rise * (.0063f - .0022f * velocity +
                                                   .55f * sigma))));
    count = int(.133f * rate);
    ease = int(.025f * rate);
    constexpr float pole[5][8] = {
        {97.f, 123.f, 161.f, 190.f, 228.f, 271.f, 321.f, 373.f},
        {414.f, 459.f, 515.f, 564.f, 637.f, 690.f, 762.f, 832.f},
        {903.f, 956.f, 1034.f, 1110.f, 1216.f, 1318.f, 1401.f, 1516.f},
        {1625.f, 1780.f, 1883.f, 2055.f, 2245.f, 2450.f, 2618.f, 2862.f},
        {3020.f, 3315.f, 3595.f, 3851.f, 4210.f, 4592.f, 5053.f, 5525.f}};
    float treble = sat((key - 60.f) / 25);
    float bright = sat((key - 72.f) / 15);
    float body = sat((key - 26.f) / 23) * sat((102.f - key) / 11);
    float load = sat((velocity - .19f) * 1.2f) * felt * (1 - .33f * softness);
    float upper = profile.balance * sat((key - 65.f) / 14);
    float pressure = sat((key - 30.f) / 14) * sat((102.f - key) / 12);
    float bridge = profile.transmission * pressure * depth;
    float power = energy * profile.intensity * depth * (.43f + .57f * body) *
                  (1 - .19f * softness);
    float weight[5] = {
        .185f * (1 - .54f * upper) * (.63f + .54f * velocity),
        .307f * (1 - .19f * upper) * (.74f + .29f * velocity),
        .201f * (1 - .20f * upper) * (.42f + .89f * load + 1.36f * bright),
        .128f * (1 - .12f * upper) * (.16f + .86f * load + .38f * treble),
        .036f * (1 - .16f * upper) * (.09f + .94f * load + .25f * treble)};
    float x = (key - 20.f) / 89.f;
    for (int g = 0; g < 5; g++) {
      auto &a = bank[g];
      a.x = a.y = Modes(0);
      for (int j = 0; j < 8; j++) {
        int n = g * 8 + j;
        float position =
            3.14159265f * x * (1.f + float((5 * n + g) % 19)) + .671f * n;
        float phase = 2.174f * n + .27f * g;
        float f =
            pole[g][j] * (1.f + (.018f + .003f * g) * cosf(position * .67f));
        float w = Tau * f / rate;
        float damping = (31.f + .0251f * f) * (.92f + .21f * sinf(phase));
        float radius = expf(-damping / rate);
        a.c[j] = radius * cosf(w);
        a.s[j] = radius * sinf(w);
        float shape = cosf(position) * (.86f + .25f * cosf(phase));
        a.input[j] = power * weight[g] * shape;
        // The outgoing string wave loads the same bending mode. Two
        // projections at the bridge give the squared mode shape. Do not
        // feed the resulting radiation back into the incident pressure.
        float transfer = (.22f + .78f * shape * shape) * (g < 3 ? 1.f : .61f);
        a.mobility[j] = bridge * transfer * (1.f - radius);
        a.side[j] = .16f * (2 * x - 1) + (.24f + .07f * g) * sinf(phase + .31f);
      }
    }
  }
  void transmit(float &l, float &r, float &hl, float &hr, int age) {
    // The incident force has a narrow surface peak. A finite contact
    // width distributes its load before the two travelling fronts
    // separate. Both local reaction and string see the same mobility.
    float t = sat((age - centre) / interval);
    float delay = path * (1.f - t * t * (3.f - 2.f * t));
    float mix = 1.f / (1.f + delay);
    Vec pressure = {l, r, hl, hr};
    first += mix * (pressure - first);
    second += mix * (first - second);
    l = second[0];
    r = second[1];
    hl = second[2];
    hr = second[3];
  }
  void ring(int start, int frames, int age, int contacts, const float *force,
            const float *strings, float *left, float *right) {
    if (age >= count)
      return;
    int end = frames;
    if (age + frames - start > count)
      end = start + count - age;
    float wood[Block], front[Block], key[Block];
    for (int i = start; i < end; i++) {
      float tail = fminf(1.f, (count - age - i + start) / float(ease));
      tail = tail * tail * (3 - 2 * tail);
      key[i] = follow * strings[i];
      follow *= followStep;
      rail *= railStep;
      plate *= plateStep;
      wood[i] = (1 - rail) * tail;
      front[i] = (1 - plate) * tail;
    }
    for (int g = 0; g < 5; g++) {
      auto &a = bank[g];
      Modes x = a.x, y = a.y;
      const float *rise = g < 2 ? wood : front;
      for (int i = start; i < end; i++) {
        int t = age + i - start;
        if (t < contacts)
          x += a.input * force[t];
        y += a.mobility * key[i];
        Modes nx = x * a.c - y * a.s;
        y = y * a.c + x * a.s;
        x = nx;
        Modes z = y * a.side;
        float mid = sum(y.lo + y.hi);
        float side = sum(z.lo + z.hi);
        left[i] += rise[i] * (mid + side);
        right[i] += rise[i] * (mid - side);
      }
      a.x = x;
      a.y = y;
    }
  }
};
