// Tutti | procedural orchestral stab for Kotone. Frequencies are modal
// centres at middle C. Amplitudes describe radiation, not audio frames.
#include <math.h>

namespace {
constexpr float tau = 6.28318530718f;
constexpr float ref = 261.625565f;
constexpr int poly = 24, quantum = 32;
enum Control {
  Bass,
  Brass,
  Strings,
  Drum,
  Metal,
  Span,
  Gate,
  Tracking,
  Width,
  Hall,
  Level
};
float unit(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }
float clamp(float v, float a, float b) {
  return a + (b - a) * unit((v - a) / (b - a));
}
float clean(float v) { return fabsf(v) < 1.e-20f ? 0.f : v; }
float randf(unsigned &s) {
  s ^= s << 13;
  s ^= s >> 17;
  s ^= s << 5;
  return (s >> 8) * (1.f / 8388608.f) - 1.f;
}
using Quad = float __attribute__((ext_vector_type(4)));
float sum(Quad v) { return (v[0] + v[2]) + (v[1] + v[3]); }

struct Rank {
  Control family;
  float start, rise, close,
      life; // ms to arrival, attack, cutoff and decay constant
  float scatter, spread,
      scoop; // scattering rate (1/s), pan, initial excess tension
  Quad freq, gain;
};
// Four radiating modes per rank. Broad, overlapping pitches describe
// several desks entering together. The bell register arrives after the skin.
// clang-format off
constexpr Rank ranks[] = {
  // membrane, kettle and shell
  {Drum, 0, 10, 19, 23, 9, .02, .21, {66, 154, 252, 304}, {.33, .268, .104, .078}},
  {Drum, 5, 35, 60, 63, 12, .03, -.13, {92, 113, 179, 218}, {.288, .118, .074, .063}},
  {Drum, 0, 3, 6, 14, 45, .10, .09, {245, 393, 648, 854}, {.161, .105, .040, .029}},
  {Drum, 9, 19, 39, 69, 26, .14, .04, {276, 327, 443, 582}, {.089, .048, .028, .041}},
  // basses, low brass and their first few partials
  {Bass, 1, 36, 108, 117, 1.6, .03, .025, {65.5, 131.2, 196.8, 262.5}, {.039, .167, .051, .081}},
  {Bass, 15.4f, 51, 128, 103, 2, .07, -.037, {67, 135, 201, 266}, {.015, .151, .057, .069}},
  {Bass, 0, 7, 28, 69, 19, .10, .030, {128.6, 260, 326, 395}, {.062, .090, .052, .028}},
  {Bass, 62, 113, 240, 146, 7, .13, -.014, {131.8, 195.3, 330, 396}, {.038, .044, .029, .028}},
  {Bass, 35, 71, 162, 151, 18, .24, .02, {459, 526, 592, 655}, {.027, .018, .051, .023}},
  // inner strings: bow hair and body resonances, delayed octave desks
  {Strings, 0, 10, 35, 69, 62, .46, -.04, {510, 787, 1033, 1325}, {.030, .026, .024, .028}},
  {Strings, 11, 58, 160, 165, 23, .48, .011, {393, 522, 786, 1050}, {.012, .017, .024, .032}},
  {Strings, 99, 98, 225, 139, 13, .38, -.017, {530, 795, 1061, 1322}, {.051, .020, .033, .020}},
  {Strings, 5, 36, 120, 149, 48, .53, -.025, {915, 1180, 1460, 1573}, {.017, .023, .017, .031}},
  {Strings, 8, 38, 115, 125, 62, .49, -.039, {2088, 2382, 2640, 3142}, {.035, .022, .021, .040}},
  {Strings, 18, 53, 144, 108, 82, .68, -.015, {3185, 3690, 4190, 5235}, {.030, .013, .031, .015}},
  {Strings, 9, 53, 120, 101, 107, .64, -.024, {4720, 5838, 6330, 8390}, {.015, .012, .014, .017}},
  // short lip transient, followed by locked bore modes
  {Brass, 0, 5, 12, 28, 46, .33, .017, {1691, 1831, 2032, 2705}, {.047, .081, .040, .032}},
  {Brass, 10, 21, 91, 126, 24, .28, .028, {1331, 1581, 1805, 2108}, {.029, .046, .036, .032}},
  {Brass, 26, 59, 137, 126, 18, .34, -.038, {1053, 2113, 2680, 3162}, {.034, .061, .038, .049}},
  {Brass, 13, 29, 61, 67, 45, .45, -.025, {2078, 3139, 4222, 5271}, {.032, .039, .065, .018}},
  {Brass, 37, 54, 113, 72, 11, .19, .006, {2148, 3221, 4293, 4312}, {.027, .022, .149, .034}},
  {Brass, 28, 39, 103, 119, 64, .60, .017, {2177, 3183, 4067, 4251}, {.026, .023, .029, .031}},
  // Reflected desks and secondary bore resonances, after the initial lock.
  {Bass, 166, 150, 345, 139, 12, .12, .012, {66, 89, 134, 225}, {.026, .037, .090, .027}},
  {Strings, 75, 148, 305, 135, 34, .53, -.009, {390, 658, 918, 1184}, {.021, .018, .012, .013}},
  {Brass, 24, 57, 192, 138, 147, .51, -.023, {2244, 2418, 3521, 3971}, {.024, .019, .017, .026}},
  {Strings, 70, 112, 259, 108, 68, .60, .016, {2139, 2677, 4280, 5321}, {.022, .015, .024, .009}},
  {Bass, 47, 78, 151, 53, 44, .12, .029, {98, 168, 224, 265}, {.045, .048, .063, .072}},
  {Strings, 58, 98, 265, 151, 68, .37, -.019, {315, 466, 688, 792}, {.017, .014, .011, .011}},
  {Bass, 160, 142, 327, 152, 31, .24, .016, {197, 263, 331, 396}, {.015, .024, .014, .013}},
  {Brass, 55, 99, 231, 144, 113, .47, .012, {1191, 1853, 2077, 2733}, {.012, .017, .023, .014}},
  // inharmonic plate modes, bright splash and edge flexure
  {Metal, 0, 4, 9, 22, 236, .42, .021, {3060, 3967, 5012, 6585}, {.042, .033, .052, .044}},
  {Metal, 1, 17, 40, 43, 93, .37, -.022, {4593, 6903, 7077, 9185}, {.041, .056, .036, .031}},
  {Metal, 7, 23, 92, 95, 152, .55, .01, {5352, 6953, 7834, 9284}, {.029, .038, .023, .019}},
  {Metal, 20, 46, 151, 86, 89, .38, -.017, {5234, 6380, 8390, 10500}, {.018, .016, .017, .011}},
  {Metal, 16, 27, 66, 93, 26, .34, .007, {7168, 8441, 8583, 11561}, {.022, .027, .063, .024}},
};
// clang-format on
constexpr int count = sizeof(ranks) / sizeof(Rank);

// Integrate velocity and scaled displacement with a damped rotation.
// Random force redistributes energy as a coherent impulse loses phase.
// The air/bow pressure or impact envelope limits the radiated energy.
struct Cluster {
  Quad x, y, angle, c, s, weight;
  float pole, noise, glide, level, slope, pan, resistance;
  float start, attack, stop, loss, decay, attenuation;
  bool sounding;

  void init(const Rank &r, float scale, float sr, float time, float gain,
            float velocity, float roll, float step, unsigned &seed) {
    start = r.start * time;
    attack = 1.f / (r.rise * time);
    stop = r.close * time;
    loss = 1.f / (r.life * time);
    attenuation = expf(-step * loss);
    decay = 1;
    level = slope = 0;
    pan = r.spread * (randf(seed) > 0 ? 1.f : -1.f);
    float scatter = r.scatter * (.46f + .10f * velocity) / time;
    if (r.family == Drum)
      scatter *= .16f;
    if (r.family == Bass)
      scatter *= .55f;
    if (r.family == Strings)
      scatter *= 1.85f;
    if (r.family == Brass && r.scatter > 13)
      scatter *= 1.55f;
    resistance =
        (1 - expf(-quantum * 63.f / sr)) * (r.family == Metal ? .13f : .78f);
    pole = expf(-scatter / sr);
    noise = sqrtf(3 * (1 - pole * pole));
    glide = r.scoop * (.52f + .55f * velocity);
    for (int k = 0; k < 4; ++k) {
      float hz =
          r.freq[k] * scale * (1 + randf(seed) * (.0012f + .0018f * r.spread));
      float phase = tau * (.19f + .371f * k + (r.freq[k] * .00373f) +
                           randf(seed) * (.036f + .27f * r.spread));
      float band = unit((.437f - hz * (1 + fmaxf(glide, 0)) / sr) * 9.f) *
                   unit((hz - 17) / 19);
      // Radiation falls off above the passband of the section and microphone.
      float tint = hz / (hz + 2100);
      float radiation = (1 + roll * tint) / (1 + hz * hz * 1.6e-9f);
      weight[k] = gain * r.gain[k] * band * radiation;
      x[k] = cosf(phase);
      y[k] = sinf(phase);
      angle[k] = tau * fminf(hz / sr, .42f);
    }
  }

  void update(float now, float step, float ratio, float tension) {
    float t = now + step;
    sounding = t > start && (level > .00001f || t <= stop + step);
    if (!sounding)
      return;
    // Soft limit-cycle feedback: pressure restores weak oscillations
    // while nonlinear losses absorb excess energy in strong ones.
    Quad e = x * x + y * y;
    Quad correction = 1 + resistance * (1 - e) / (1 + e);
    x *= correction;
    y *= correction;
    float env = unit((t - start) * attack);
    if (t > stop)
      decay *= now >= stop ? attenuation : expf(-(t - stop) * loss);
    slope = (env * decay - level) / quantum;
    // Half-angle series, then double and normalize for long bass decays.
    Quad a = angle * (.5f * ratio * (1 + glide * tension));
    Quad u = a * a;
    Quad sn =
        a * (1.f + u * (-1.f / 6 +
                        u * (1.f / 120 + u * (-1.f / 5040 + u / 362880.f))));
    Quad cs =
        1.f + u * (-.5f + u * (1.f / 24 + u * (-1.f / 720 + u / 40320.f)));
    Quad mag = (2.f - (sn * sn + cs * cs)) * pole;
    c = (cs * cs - sn * sn) * mag;
    s = (2.f * sn * cs) * mag;
  }

  void run(const float *force, float *mid, float *side, int n) {
    Quad a = x, b = y;
    for (int i = 0; i < n; ++i) {
      Quad next = c * a - s * b + (noise * force[i]);
      b = s * a + c * b;
      a = next;
      level += slope;
      Quad v = weight * a;
      mid[i] += level * sum(v);
      side[i] += level * pan * ((v[0] - v[2]) + (v[3] - v[1]));
    }
    x = a;
    y = b;
  }
};

// White strike / scrape excites a broad band of unresolved modes.
// TPT band pass with a fixed physical centre and sample-rate compensation.
struct Band {
  float d, f, a, b, c, gain;
  void set(float hz, float q, float sr, float amp) {
    float g = tanf(tau * .5f * fminf(.415f, hz / sr));
    a = 1 / (1 + g * (g + 1 / q));
    b = g * a;
    c = g * b;
    gain = amp * sqrtf(3 * (1 + g * g + g / q) / (g * q));
    d = f = 0;
  }
  float run(float u) {
    float v = u - f;
    float p = a * d + b * v;
    float l = f + b * d + c * v;
    d = 2 * p - d;
    f = 2 * l - f;
    return gain * p;
  }
};

// A small string choir. A short bow impulse and sliding friction feed
// three fractional-delay strings through one mobile bridge. Travel losses
// suppress short wavelengths. Old buffer contents are never read on reuse.
struct String {
  float line[4096], length, lp, hp, reflection, tone, hipass;
  void init(float f, float sr, float decay) {
    length = clamp(sr / f - 1.f / (expf(tau * 6170 / sr) - 1), 3, 4094);
    lp = hp = 0;
    reflection = expf(-length / (sr * decay));
    tone = 1 - expf(-tau * 6170 / sr);
    hipass = 1 - expf(-tau * 290 / sr);
  }
  float read(unsigned age, float bend) {
    float d = clamp(length / bend, 2, 4094);
    unsigned n = unsigned(d);
    unsigned i = age - n;
    float a = age >= n ? line[i & 4095] : 0;
    float b = age > n ? line[(i - 1) & 4095] : 0;
    lp += tone * (a + (d - n) * (b - a) - lp);
    hp += hipass * (lp - hp);
    return lp - hp;
  }
  void put(unsigned age, float drive, float bridge) {
    line[age & 4095] = reflection * (.961f * lp + .039f * bridge) + drive;
  }
};

// Frequency-dependent absorption. The first few ms retain the metallic
// splash; after the stroke the diffuse upper partials die away first.
struct Radiation {
  float a, b, c, top, bottom, multiplier, dm, fm, ds, fs;
  void init(float rate, float color, float pressure, float step) {
    float scale = clamp(.75f + .25f * color + .23f * pressure, .65f, 1.27f);
    bottom = fminf(.29f, 5650 * scale / rate);
    top = fminf(.401f, 18100 * scale / rate) - bottom;
    multiplier = expf(-step / 252);
    dm = fm = ds = fs = 0;
  }
  void update() {
    float g = tanf(.5f * tau * (bottom + top));
    a = 1 / (1 + g * (g + 1.34f));
    b = g * a;
    c = g * b;
    top *= multiplier;
  }
  float apply(float u, float &d, float &f) {
    float v = u - f;
    float p = a * d + b * v;
    float l = f + b * d + c * v;
    d = 2 * p - d;
    f = 2 * l - f;
    return l;
  }
};

struct Voice {
  Radiation radiator;
  String choir[3];
  unsigned bowAge;
  float rosin, rosinRate;
  Cluster ranksOnKey[count];
  Band wood, grain, fizz, sheen, air;
  float step, age, stringRatio, bendRate, tension, settle;
  float breath, hair, strike, cloud;
  float breathLoss, hairLoss, strikeLoss, cloudLoss;
  float touch, touchRate, damp, lastM, lastS;
  Quad bowlX, bowlY, bowlC, bowlS, coupling;
  unsigned random;
  int key, left;
  bool active, down;

  void start(int note, float hz, float vel, float sr, const float *knob,
             unsigned tag, float bend) {
    random = 0x71e1819bu ^ (tag * 0x9e3779b9u) ^ ((note + 1u) * 11939u);
    if (!random)
      random = 1;
    key = note;
    active = down = true;
    left = 0;
    age = lastM = lastS = touch = 0;
    damp = tension = 1;
    stringRatio = bend;
    bendRate = 1 - expf(-260 / sr);
    float pitch = hz / ref;
    float track = knob[Tracking] * .01f;
    float size = clamp(powf(pitch, -.16f - .84f * track), .46f, 2.08f);
    float duration = size * exp2f((knob[Span] - 50) * .020f);
    float speed = 1000 / (duration * sr);
    step = quantum * speed;
    settle = expf(-step / 27);
    touchRate = 1 - expf(-990.f / sr);
    float power = vel * (.39f + .78f * vel);
    float bright = 1.06f * (vel - .89f);
    float scale[] = {pitch, pitch, pitch,
                     clamp(powf(pitch, .55f + .45f * track), .414f, 3.25f),
                     clamp(powf(pitch, .25f + .75f * track), .39f, 2.4f)};
    float send[5];
    for (int k = 0; k < 5; ++k)
      send[k] = power * (knob[k] / 72.f);
    send[Brass] *= .76f + .28f * vel;
    send[Metal] *= .48f + .58f * vel;
    send[Drum] *= .71f + .32f * vel;
    for (int j = 0; j < count; ++j) {
      const auto &r = ranks[j];
      float travel = 1 + .038f * randf(random);
      ranksOnKey[j].init(r, scale[r.family], sr, travel, send[r.family], vel,
                         bright, step, random);
    }
    // Weak sympathetic pickup of low strings and shell by the shared body.
    // Modes are driven by the live pressure sum, with no stored response.
    constexpr Quad bodyHz = {67, 91, 132, 396};
    constexpr Quad bodyLoss = {7, 10, 6, 8};
    constexpr Quad transfer = {.29, .23, .49, .29};
    bowlX = bowlY = 0.f;
    for (int j = 0; j < 4; ++j) {
      float f = bodyHz[j] * (j == 1 ? scale[Drum] : pitch);
      float angle = tau * f / sr;
      float loss = bodyLoss[j] / (sr * duration);
      bowlC[j] = cosf(angle) * expf(-loss);
      bowlS[j] = sinf(angle) * expf(-loss);
      coupling[j] = 2 * loss * transfer[j] * unit((.4f - f / sr) * 12) *
                    unit((f - 21) / 21);
    }
    bowAge = 0;
    choir[0].init(hz * .493f, sr, .086f * duration);
    choir[1].init(hz * .508f, sr, .076f * duration);
    choir[2].init(hz * 1.002f, sr, .066f * duration);
    rosin = .045f * send[Strings] * sqrtf(sr / 48000) * (1 + .48f * bright);
    rosinRate = expf(-speed / 165);
    float color = clamp(powf(pitch, .17f + .83f * track), .37f, 1.64f);
    radiator.init(sr, color, bright, step);
    wood.set(324 * color, 1.09f, sr, .046f * send[Drum]);
    grain.set(1250 * color, 1.32f, sr, .036f * send[Strings]);
    fizz.set(3030 * color, 1.52f, sr, .047f * send[Brass]);
    sheen.set(6430 * color, 1.46f, sr, .083f * send[Metal]);
    air.set(11100 * color, 1.73f, sr, .065f * send[Metal]);
    breath = hair = strike = cloud = 1;
    breathLoss = expf(-speed / 153);
    hairLoss = expf(-speed / 176);
    strikeLoss = expf(-speed / 60);
    cloudLoss = expf(-speed / 98);
  }

  void mix(float *m, float *s, int frames, float bend, float damper) {
    while (frames > 0 && active) {
      if (left == 0) {
        left = quantum;
        for (auto &r : ranksOnKey)
          r.update(age, step, stringRatio, tension);
        radiator.update();
        tension *= settle;
        age += step;
      }
      int n = frames < left ? frames : left;
      float hit[quantum], bow[quantum], plate[quantum], center[quantum],
          edge[quantum];
      for (int i = 0; i < n; ++i) {
        hit[i] = randf(random);
        bow[i] = randf(random);
        plate[i] = randf(random);
        float splash = sheen.run(plate[i]) * cloud +
                       air.run(randf(random)) * (.70f * strike + .30f * cloud);
        float scratch = grain.run(bow[i]) * hair + fizz.run(hit[i]) * breath;
        center[i] = wood.run(hit[i]) * strike + scratch + splash;
        stringRatio += bendRate * (bend - stringRatio);
        float a = choir[0].read(bowAge, stringRatio);
        float b = choir[1].read(bowAge, stringRatio);
        float c = choir[2].read(bowAge, stringRatio);
        float bridge = (choir[0].lp + choir[1].lp + choir[2].lp) / 3;
        choir[0].put(bowAge, bow[i] * rosin, bridge);
        choir[1].put(bowAge, hit[i] * rosin, bridge);
        choir[2].put(bowAge, plate[i] * rosin, bridge);
        ++bowAge;
        rosin *= rosinRate;
        center[i] += (a + b + c) * .83f;
        edge[i] = .34f * scratch - .19f * splash + .68f * (a - b);
        strike *= strikeLoss;
        breath *= breathLoss;
        hair *= hairLoss;
        cloud *= cloudLoss;
      }
      for (int k = 0; k < count; ++k) {
        auto &r = ranksOnKey[k];
        Control family = ranks[k].family;
        if (r.sounding)
          r.run(family == Metal     ? plate
                : family == Strings ? bow
                                    : hit,
                center, edge, n);
      }
      float tail = unit((1180.f - age) / 140.f);
      for (int i = 0; i < n; ++i) {
        touch += touchRate * (1 - touch);
        if (!down)
          damp *= damper;
        float amp = touch * damp * tail;
        Quad x = bowlC * bowlX - bowlS * bowlY + coupling * center[i];
        bowlY = bowlS * bowlX + bowlC * bowlY;
        bowlX = x;
        m[i] += lastM =
            radiator.apply(center[i] + sum(x), radiator.dm, radiator.fm) * amp;
        s[i] += lastS = radiator.apply(edge[i], radiator.ds, radiator.fs) * amp;
      }
      left -= n;
      frames -= n;
      m += n;
      s += n;
      if (tail == 0 || damp < .000015f)
        active = false;
    }
  }
};

// A short eight-path hall. A Householder reflection preserves energy at
// the junction. Each return loses more energy at high frequencies.
struct Hallway {
  static constexpr int mask = 16383;
  float memory[8][mask + 1], filter[8], feedback[8], cut, low, bass;
  unsigned index, delay[8];
  void init(float sr) {
    constexpr float paths[8] = {17.7f, 23.9f, 30.1f, 37.7f,
                                43.1f, 51.3f, 57.9f, 67.1f};
    for (int i = 0; i < 8; ++i) {
      delay[i] = unsigned(fminf(mask, .001f * paths[i] * sr)) | 1u;
      feedback[i] = expf(-6.908f * delay[i] / (.83f * sr));
    }
    cut = 1 - expf(-tau * 4800 / sr);
    low = 1 - expf(-tau * 145 / sr);
  }
  void process(float &mid, float &side, float amount) {
    float total = 0, a[8];
    for (int k = 0; k < 8; ++k) {
      float x = memory[k][(index - delay[k]) & mask];
      filter[k] = clean(filter[k] + cut * (x - filter[k]));
      total += a[k] = filter[k] * feedback[k];
    }
    bass = clean(bass + low * (mid - bass));
    float send = mid - .65f * bass;
    for (int k = 0; k < 8; ++k) {
      float source = (k & 1 ? -send : send) + (k & 2 ? side : -side);
      memory[k][index & mask] = source + .25f * total - a[k];
    }
    ++index;
    mid +=
        amount * .30f * (a[0] + a[1] - a[2] - a[3] + a[4] - a[5] - a[6] + a[7]);
    side +=
        amount * .44f * (a[0] - a[1] - a[2] + a[3] + a[4] + a[5] - a[6] - a[7]);
  }
};

struct State {
  Voice voices[poly];
  Hallway room;
  unsigned serial;
  float lift, crossover, lowerM, lowerS;
  float wheel, pedal, pitch, slew, width, wet, volume, stealM, stealS, fade,
      sideBass;
  bool ready;
  void init(float sr, const float *p) {
    room.init(sr);
    pitch = 1;
    width = p[Width] * .01f;
    wet = p[Hall] * .01f;
    volume = p[Level] * .01f;
    slew = 1 - expf(-180 / sr);
    fade = expf(-2250 / sr);
    crossover = 1 - expf(-tau * 1520 / sr);
    ready = true;
  }
  void event(int key, float hz, float vel, float sr, const float *p) {
    if (key == -2)
      wheel = unit(vel);
    if (key == -3)
      pitch = exp2f(vel / 6);
    if (key == -5)
      pedal = unit(vel);
    if (key < 0)
      return;
    if (vel <= 0) {
      for (auto &v : voices)
        if (v.active && v.key == key)
          v.down = false;
      return;
    }
    Voice *pick = voices;
    for (auto &v : voices) {
      if (!v.active) {
        pick = &v;
        break;
      }
      if (v.age + 500 * (1 - v.damp) > pick->age + 500 * (1 - pick->damp))
        pick = &v;
    }
    if (pick->active) {
      stealM += pick->lastM;
      stealS += pick->lastS;
    }
    pick->start(key, hz, unit(vel), sr, p, ++serial, pitch);
  }
};
static_assert(sizeof(State) <= 4 * 1024 * 1024);

float ceiling(float v) {
  float x = fabsf(v) - .70f;
  return x > 0 ? copysignf(.70f + x / (1 + 4 * x), v) : v;
}
} // namespace

extern "C" void kotone_v1(void *state, float *l, float *r, unsigned frames,
                          float sr, const float *p, int key, float hz,
                          float vel) {
  auto &st = *static_cast<State *>(state);
  if (!st.ready)
    st.init(sr, p);
  if (!frames) {
    st.event(key, hz, vel, sr, p);
    return;
  }
  float gate = p[Gate] * .01f * unit(1 - 2 * st.pedal);
  float damp = expf(-gate * (16 + 105 * gate) / sr);
  while (frames) {
    int n = frames > 128 ? 128 : int(frames);
    float mid[128] = {}, side[128] = {};
    for (auto &v : st.voices)
      if (v.active)
        v.mix(mid, side, n, st.pitch, damp);
    for (int i = 0; i < n; ++i) {
      st.width += st.slew * (p[Width] * .01f - st.width);
      st.wet += st.slew * (p[Hall] * .01f - st.wet);
      st.volume += st.slew * (p[Level] * .01f - st.volume);
      float m = mid[i] + st.stealM, s = side[i] + st.stealS;
      st.stealM = clean(st.stealM * st.fade);
      st.stealS = clean(st.stealS * st.fade);
      // Continuous CC1 shelf. Simultaneous CC and note events may arrive
      // in either order; neither needs to be processed one sample early.
      st.lift = clean(st.lift + st.slew * (st.wheel - st.lift));
      st.lowerM = clean(st.lowerM + st.crossover * (m - st.lowerM));
      st.lowerS = clean(st.lowerS + st.crossover * (s - st.lowerS));
      m += st.lift * (.56f * m - .52f * st.lowerM);
      s += st.lift * (.56f * s - .52f * st.lowerS);
      st.room.process(m, s, st.wet);
      // Keep the shared low end centered, including the hall return.
      st.sideBass = clean(st.sideBass + st.room.low * (s - st.sideBass));
      s -= .91f * st.sideBass;
      float gain = .296f * st.volume;
      *l++ = ceiling(gain * (m + st.width * s));
      *r++ = ceiling(gain * (m - st.width * s));
    }
    frames -= n;
  }
}
