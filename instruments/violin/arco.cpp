// Arco Violin for Kotone. All state, including the room, lives in the host
// arena. Reduced bowed string: average the locked Helmholtz cycle in the
// rotating frame of each mode. This avoids waiting a whole period for a corner
// to return on the long bass strings. The drive never needs a recording or a
// delay lookahead.
#include <cmath>

namespace {
constexpr float Tau = 6.28318530718f;
constexpr int N = 96, Partials = 64, Step = 32, Plates = 12;
using V = float __attribute__((ext_vector_type(4)));
inline float sum(V x) { return (x[0] + x[1]) + (x[2] + x[3]); }
inline float limit(float x, float a = 0, float b = 1) {
  return fminf(b, fmaxf(a, x));
}
inline float sq(float x) { return x * x; }
inline float flush(float x) { return fabsf(x) < 1e-20f ? 0.f : x; }

inline float noise(unsigned &x) {
  x ^= x << 13;
  x ^= x >> 17;
  x ^= x << 5;
  return float(int(x)) * (1.f / 2147483648.f);
}
inline V white(unsigned &seed) {
  return V{noise(seed), noise(seed), noise(seed), noise(seed)};
}
struct Modes {
  V x, y, c, s, cs, sn, w;    // complex rotation, base angle and current step
  V gain, slope, drive, damp; // modal envelope, bow projection, contact loss
  V high, motion, colour, scatter, quad, quadStep, grain;
};
struct String {
  Modes m[Partials / 4];
  unsigned rng, order;
  int key, groups, age, tick, off;
  bool down, pedal, choke;
  float vel, level, bow, pitch, angle, speed, start, colour;
  float wander, rough, jitter, contact, attack, pan, power, last, lastN;
  float hiss, hissStep, hold, drift, drift2, bowTime, bias, stroke;
  float rail[2048], flight, lag, reflected, hair, friction, fibre;
  int cursor;
};
struct Plate {
  float a, b, k, x, y, side;
};
struct Ring {
  V a, b, k, x, y;
};
struct Room {
  float diffuser[6][3072];
  int at[6], length[6];
  float line[8][16384], lp[8], loss[8];
  int p[8], len[8];
};
enum { Pressure, Point, Vibrato, Grain, Tail, Space, Gain, Controls };
struct Violin {
  String strings[N];
  Plate body[Plates];
  Ring open[4];
  Room room;
  float knob[Controls], pedal, wheel, bend, rate, dl, dr, lastL, lastR, hpL,
      hpR;
  float fade, smoothing, noiseLP, noiseHP, noise2;
  unsigned serial;
  int end;
};
static_assert(sizeof(Violin) < 4194304);

// Common bridge-to-air magnitude, in dB. Broad, regularized bands from
// multiple Iowa arco scales after removing the 1/n bridge-force slope.
// Peaks are deliberately reduced for chord playing. No per-key spectra.
struct Band {
  float f, db;
};
constexpr Band envelope[] = {
    {0, -24},      {183, -20},    {209, -16},    {238, -9},    {274, -1},
    {295, 2.7f},   {334, .4f},    {367, 1.8f},   {410, 4.5f},  {436, .4f},
    {492, -5},     {536, -1},     {610, -3.7f},  {681, -8},    {741, -2},
    {856, -1},     {960, -5},     {1080, -1},    {1130, .2f},  {1240, -5},
    {1410, -3.2f}, {1540, -4.5f}, {1670, 2.1f},  {1800, -2},   {1900, -1.5f},
    {2010, 4.7f},  {2110, 7.6f},  {2250, 2.7f},  {2380, 1.6f}, {2550, -2.5f},
    {2720, 1.3f},  {2940, -2.2f}, {3170, 2.2f},  {3390, -1},   {3550, 1.5f},
    {3780, 2.4f},  {4160, -2.5f}, {4400, -1.6f}, {4770, -7},   {5320, -11},
    {5840, -10},   {6700, -16},   {7850, -16},   {9200, -21},  {11000, -27},
    {13200, -35},  {16500, -48},  {40000, -80}};
float bridge(float f) {
  int i = 1;
  while (i < int(sizeof(envelope) / sizeof(Band)) - 1 && f > envelope[i].f)
    ++i;
  auto a = envelope[i - 1], b = envelope[i];
  return a.db + (b.db - a.db) * limit((f - a.f) / (b.f - a.f));
}
void init(Violin &v, float sr, const float *p) {
  v.rate = sr;
  v.fade = expf(-1.f / (.0018f * sr));
  v.smoothing = 1 - expf(-1.f / (.012f * sr));
  for (int i = 0; i < Controls; i++)
    v.knob[i] = p[i] * .01f;
  // Parallel, damped velocity modes for the air, plates and bridge.
  constexpr float freq[] = {279,  408,  535,  760,  876,  1112,
                            1650, 2017, 2130, 2790, 3320, 3860};
  constexpr float bw[] = {27, 32, 44, 53, 71, 82, 95, 92, 115, 161, 192, 210};
  constexpr float mix[] = {.39f, .38f, .31f, .32f, .22f, .31f,
                           .33f, .34f, .39f, .28f, .31f, .25f};
  for (int i = 0; i < Plates; i++) {
    float r = expf(-.5f * Tau * bw[i] / sr);
    v.body[i] = {2 * r * cosf(Tau * freq[i] / sr),
                 -r * r,
                 (1 - r) * mix[i],
                 0,
                 0,
                 (i % 2 ? -.46f : .46f)};
  }
  // Four undriven strings share the bridge. Reflected energy persists
  // at the open pitches after the moving bow or the finger has lifted.
  constexpr float open[] = {195.998f, 293.665f, 440.f, 659.255f};
  for (int j = 0; j < 4; j++)
    for (int i = 0; i < 4; i++) {
      Ring &r = v.open[j];
      float radius =
          expf(-6.90776f * (1 + .39f * j) / (sr * (.52f - .058f * i)));
      r.a[i] = 2 * radius *
               cosf(Tau * open[i] * (j + 1) * sqrtf(1 + .000061f * j * j) / sr);
      r.b[i] = -radius * radius;
      r.k[i] = (.133f - .022f * j) * (1 - radius);
    }
  constexpr float times[] = {.00419f, .00691f, .00917f,
                             .00547f, .00793f, .01139f};
  for (int i = 0; i < 6; i++)
    v.room.length[i] = int(times[i] * sr) | 1;
  constexpr float len[] = {.02113f, .02539f, .03031f, .03479f,
                           .03883f, .04451f, .05243f, .05957f};
  for (int i = 0; i < 8; i++) {
    v.room.len[i] = int(len[i] * sr) | 1;
    v.room.loss[i] = expf(-6.90776f * len[i] / 1.23f);
  }
}
void strike(Violin &v, int key, float hz, float vel) {
  int id = 0;
  float best = 1e12f;
  for (int i = 0; i < N; i++) {
    auto &s = v.strings[i];
    if (s.groups && s.key == key && !s.down) {
      s.choke = true;
      s.pedal = false;
    }
    float score =
        !s.groups ? -1.f
                  : (s.down ? 10.f : 0.f) + s.power + (s.pedal ? .03f : 0.f);
    if (score < best) {
      id = i;
      best = score;
    }
  }
  auto &s = v.strings[id];
  if (s.groups) {
    v.dl += s.last * (1 - s.pan);
    v.dr += s.last * (1 + s.pan);
  }
  if (id >= v.end)
    v.end = id + 1;
  s = {};
  s.order = ++v.serial;
  s.down = true;
  s.key = key;
  s.rng = 0xba791eb5u ^ (s.order * 0x9e3779b9u) ^ (unsigned(key) * 831991u);
  if (!s.rng)
    s.rng = 1;
  hz = fminf(hz, v.rate * .425f);
  s.vel = vel;
  s.hold = 1;
  s.power = 1;
  float bass = limit((55 - key) / 22.f), high = limit((key - 75) / 23.f);
  s.angle = Tau * noise(s.rng);
  s.speed = 5.55f + .51f * noise(s.rng) + .32f * vel;
  s.start = (noise(s.rng) * 10.f - 7.f);
  s.colour = noise(s.rng);
  s.bias = noise(s.rng);
  s.stroke = 3.63f + .54f * s.bias - .54f * vel;
  s.pan = limit((key - 66) * .0045f, -.16f, .16f) + .038f * noise(s.rng);
  s.attack =
      1 - expf(-Step / (v.rate * (.00365f - .0014f * vel + .00025f * bass)));
  s.level = .082f * (.087f + .913f * powf(vel, 1.14f)) *
            (1 - .24f * bass - .49f * high);
  float pressure = v.knob[Pressure], point = v.knob[Point];
  float beta =
      (.164f - .105f * point) * (1 + .06f * s.colour - .11f * (vel - .5f));
  // Round-trip between bow and bridge = beta times the string period.
  // The two fixed-end reflections have like sign in the sticking phase.
  s.flight = limit(beta * v.rate / hz, 1.f, 1830.f);
  s.hair = limit(36000.f / v.rate, .05f, .89f);
  float scale = powf(fminf(hz / 196.f, 1.f), .73f);
  float initial = Tau * noise(s.rng);
  float energy = 0;
  int count = 0;
  for (int i = 0; i < Partials; i++) {
    int n = i + 1;
    float f = n * hz;
    if (n > 1 && (f > v.rate * .418f || f > 14300 || (bass > .2f && f > 10000)))
      break;
    auto &m = s.m[i / 4];
    int j = i % 4;
    float w = Tau * f / v.rate;
    float colourF = f / (scale + (1 - scale) * limit(f / 1950));
    float u = limit((f - 350) / 2850.f), upper = limit((f - 760) / 3100.f);
    float rad = bridge(colourF);
    if (n == 1)
      rad = fmaxf(rad, -13.f + 10 * bass);
    if (n == 2)
      rad = fmaxf(rad, -6.f);
    // Restore the bridge hill and suppress the woody low-mid shelf.
    // Scale it down on the virtual bass so it supports the melody.
    float hill = limit((f - 1050) / 705.f) * limit((8400 - f) / 3800.f);
    float hollow = limit((f - 490) / 305.f) * limit((1580 - f) / 390.f);
    rad +=
        (4.7f * hill - 2.1f * hollow) * (1 - .77f * bass) * (1 - .76f * high);
    float treble = limit((key - 69) / 14.f);
    rad -=
        treble * limit((f - 1450) / 460.f) * limit((3200 - f) / 940.f) * 3.8f;
    rad +=
        treble * limit((f - 3100) / 1700.f) * limit((10500 - f) / 2200.f) * 2.f;
    rad -= bass * limit((f - 380) / 1900.f) * 6.7f;
    // On the A string let the upper-mid bridge modes speak even when
    // the pitch sits on a strong body fundamental.
    float A = limit(1 - fabsf(key - 70.f) / 5.8f);
    rad += A * limit((f - 1240) / 1020) * limit((7000 - f) / 2000) * 2.05f;
    rad -=
        limit(1 - fabsf(key - 64.f) / 4.5f) * limit((f - 780) / 1600.f) * 2.3f;
    rad -= limit((key - 73.f) / 6.f) * limit((f - 1600) / 400.f) *
           limit((2640 - f) / 400.f) * 1.5f;
    if (n == 1)
      rad += treble * 1.6f;
    rad += s.colour * 1.0f * u + noise(s.rng) * (1.1f + 2.5f * u);
    rad += upper * ((vel - .58f) * 9 + (pressure - .5f) * 8 +
                    (point - .5f) * 7 - 5 * bass);
    // Finite contact width rounds the slipping corner. Loss and bow
    // position govern the strength of each Helmholtz partial.
    float z = Tau * .5f * n * beta;
    float coupling = .60f + .4f * sqrtf(.025f + sq(sinf(z) / z));
    float amp = expf(.11512925f * rad) * coupling / n;
    if (n == 1)
      amp *= 1 - .24f * bass;
    if (n == 2)
      amp *= 1 + .53f * bass;
    if (n == 3)
      amp *= 1 + .22f * bass;
    if (n > 1)
      amp *= limit((v.rate * .429f - f) / (.055f * v.rate));
    float phase = n * initial + 1.9f * sinf(.0073f * colourF) +
                  2.5f * cosf(.00379f * f) + .37f * noise(s.rng);
    m.x[j] = cosf(phase);
    m.y[j] = sinf(phase);
    m.c[j] = cosf(w);
    m.s[j] = sinf(w);
    m.w[j] = w;
    m.drive[j] = amp;
    m.high[j] = upper;
    m.colour[j] = noise(s.rng) * (.1f + .22f * u);
    m.motion[j] =
        limit((bridge(colourF * 1.009f) - bridge(colourF * .991f)) * .097f,
              -.37f, .37f) +
        noise(s.rng) * (.049f + .11f * u);
    m.grain[j] = .20f + .8f * limit((f - 280) / 2020.f);
    m.damp[j] =
        1 - expf(-Step / (v.rate * (.00155f + .0035f * upper + .0007f * bass)));
    energy += amp * amp;
    ++count;
  }
  s.groups = (count + 3) / 4;
  s.level /= sqrtf(fmaxf(energy, .000000001f));
}
void event(Violin &v, int key, float f, float val) {
  if (key == -5) {
    v.pedal = val;
    if (val < .5f)
      for (int i = 0; i < v.end; i++)
        v.strings[i].pedal = false;
  } else if (key == -2)
    v.wheel = val;
  else if (key == -3)
    v.bend = limit(val, -1, 1);
  else if (key >= 0 && key < 128) {
    if (val > 0) {
      strike(v, key, f, limit(val));
      return;
    }
    // FIFO for repeated note-ons, including overlaps from two piano staves.
    String *s = nullptr;
    for (int i = 0; i < v.end; i++) {
      auto &a = v.strings[i];
      if (a.groups && a.key == key && a.down && (!s || a.order < s->order))
        s = &a;
    }
    if (s) {
      s->down = false;
      s->pedal = v.pedal >= .5f;
    }
  }
}
void control(Violin &v, String &s) {
  const float dt = Step / v.rate, t = s.age / v.rate;
  const float *p = v.knob;
  s.tick = Step;
  s.wander += limit(dt * 11.f) * (.95f * noise(s.rng) - s.wander);
  s.drift += limit(dt * 3.7f) * (noise(s.rng) - s.drift);
  s.drift2 += limit(dt * 20) * (s.drift - s.drift2);
  s.rough += limit(dt * 195.f) * (noise(s.rng) - s.rough);
  s.jitter += limit(dt * 390.f) * (noise(s.rng) - s.jitter);
  s.angle +=
      Tau * dt * (s.speed + .15f * sinf(3.7f * t + s.colour) + 1.6f * s.wander);
  if (s.angle > Tau)
    s.angle -= Tau;
  float vib = limit((t - .061f) * 3.38f);
  vib = vib * vib * (3 - 2 * vib);
  float bowCycle = sinf(2.28f * t + s.colour);
  float depth = (p[Vibrato] * 37 + v.wheel * 22) * vib *
                (.91f + .18f * bowCycle + 1.58f * s.drift2 +
                 .094f * sinf(t * 6.5f + s.bias)) *
                (.44f + .56f * limit((s.key - 33) / 28.f));
  float wobble = sinf(s.angle) + .095f * sinf(2 * s.angle + .9f);
  s.bowTime += dt;
  if (s.bowTime > s.stroke + .17f) {
    s.bowTime -= s.stroke;
    s.stroke = 3.3f + .58f * noise(s.rng) - .41f * s.vel;
  }
  float turn = limit(1 - fabsf(s.bowTime - s.stroke) / .096f);
  turn *= turn;
  float scrape = (t < .58f ? expf(-t * 44) : 0.f) + .54f * turn;
  float settle = t < 1.f ? expf(-t * 22) : 0.f;
  float cents = s.start * settle + depth * wobble + 10 * s.wander +
                42 * s.drift2 + (2.7f + 16 * scrape) * s.jitter;
  s.pitch = flush(s.pitch + limit(dt * 220.f) * (200 * v.bend - s.pitch));
  float relative = exp2f((s.pitch + cents) / 1200.f) - 1;
  float bowSpeed =
      (1 + .076f * bowCycle + .063f * sinf(4.1f * t + s.colour * 3) +
       .53f * s.wander + .047f * s.rough);
  float bloom = t < 4.f ? expf(-t * 5.4f) : 0.f;
  bowSpeed *=
      (1 - (.33f - .10f * s.vel) * settle - .077f * bloom) * (1 - .24f * turn);
  bowSpeed *= 1 + .047f * sinf(6.35f * s.bowTime + s.bias) * (1 - settle);
  // A lifted key under pedal coasts, attenuating old harmony. A held key
  // retains the bow. The minimum contact also resolves very short notes.
  if (!s.down && t > .010f) {
    s.off += Step;
    if (s.pedal) {
      s.hold *= expf(-dt / .63f);
      bowSpeed *=
          s.hold *
          (.36f +
           .64f * (s.off > v.rate ? 0.f : expf(-s.off / (v.rate * .058f))));
    } else
      bowSpeed = 0;
  }
  float pressure = limit(.27f + .38f * s.vel + .57f * p[Pressure] +
                             .067f * s.rough + .28f * s.wander,
                         .1f, 1.35f);
  float slip = bowSpeed - s.bow;
  s.lag = limit(s.flight / (1 + relative), 1.f, 2045.f);
  s.contact = .08f + .078f * pressure;
  s.friction = .42f + .22f * pressure - .13f * scrape;
  // Regularized static / sliding friction in the averaged contact law.
  float stick = 1 / (1 + sq(2.4f * slip));
  float traction = (.76f + .24f * stick) * (.8f + .32f * pressure);
  if (bowSpeed > 0)
    s.bow += slip * limit(s.attack * traction);
  else {
    // Fast repetitions finish with a shorter bow lift. For a held note
    // the underlying string and room can decay more freely.
    float length = limit((s.age - s.off) / (.172f * v.rate));
    float release = .006f + .045f * p[Tail] * (.11f + .89f * length * length);
    s.bow *= expf(-dt / (s.choke ? .0048f : release));
  }
  if (!s.down && s.bow < .00065f && t > .032f) {
    s.groups = 0;
    return;
  }
  float force = s.bow * s.level;
  s.power = force;
  float tone = (.77f + .32f * pressure + .105f * s.rough + .97f * s.wander +
                .071f * wobble * vib + .061f * sinf(9.7f * t + s.bias)) *
               (1 - .40f * scrape - .12f * settle) * (1 - .42f * (1 - s.hold));
  if (!s.down && !s.pedal && s.off)
    tone *= .48f;
  float hiss = force * p[Grain] * (.48f + 2.61f * scrape + .34f * fabsf(slip));
  hiss *= .54f + .46f * limit((s.key - 34) / 22.f);
  float roughness = p[Grain] * (1.8f + 3.5f * scrape + .95f * settle);
  float smooth = limit(dt * 187.f);
  s.hissStep = (hiss - s.hiss) / Step;
  for (int g = 0; g < s.groups; g++) {
    Modes &m = s.m[g];
    V d = m.w * relative;
    V dc = 1.f - .5f * d * d + (1.f / 24) * d * d * d * d;
    V ds = d * (1.f - d * d * (1.f / 6));
    m.cs = m.c * dc - m.s * ds;
    m.sn = m.c * ds + m.s * dc;
    V err = 1.5f - .5f * (m.x * m.x + m.y * m.y);
    m.x *= err;
    m.y *= err;
    V shape = (1.f + m.high * (tone - 1)) *
              (1.f + m.motion * limit(cents / 16.f, -1.4f, 1.4f) +
               m.colour * (s.rough * .25f + s.wander * 1.1f + .19f * bowCycle));
    // The moving contact scatters energy to both quadratures of each
    // damped mode. Independent perturbations break perfect phase lock.
    m.scatter += smooth * (white(s.rng) - m.scatter);
    V a = m.drive * force;
    V target = a * (shape + m.scatter * m.grain * roughness);
    V q = a * white(s.rng) * m.grain * (roughness * 1.72f);
    m.slope = (target - m.gain) * m.damp * (1.f / Step);
    m.quadStep = (q - m.quad) * m.damp * (1.f / Step);
  }
}
inline float sample(String &s) {
  V out = {};
  for (int g = 0; g < s.groups; g++) {
    auto &m = s.m[g];
    V x = m.x;
    m.x = x * m.cs - m.y * m.sn;
    m.y = m.y * m.cs + x * m.sn;
    m.gain += m.slope;
    m.quad += m.quadStep;
    out += m.gain * m.y + m.quad * m.x;
  }
  s.tick--;
  s.age++;
  s.hiss += s.hissStep;
  s.lastN = s.hiss * noise(s.rng);
  float modal = sum(out);
  // A short, lossy travelling-wave section resolves the reflected velocity
  // beneath the bow hair. Bounded sliding traction rounds hard contacts.
  int whole = int(s.lag), read = (s.cursor - whole) & 2047;
  float back = s.rail[read] +
               (s.lag - whole) * (s.rail[(read - 1) & 2047] - s.rail[read]);
  s.reflected = flush(s.reflected + s.hair * (back - s.reflected));
  s.fibre = flush(s.fibre + .69f * s.hair * (s.lastN - s.fibre));
  float incident = modal + 1.52f * s.fibre;
  float delta = incident - s.reflected;
  float shear = delta / (1.f + .31f * fabsf(delta) / (s.power + .0002f));
  float wave = s.reflected + (1.f - s.friction) * delta + .21f * shear;
  s.rail[s.cursor] = flush(wave);
  s.cursor = (s.cursor + 1) & 2047;
  return s.last = modal + s.contact * (s.reflected - incident) + .13f * shear;
}
void radiate(Violin &v, float &l, float &r, float scratch) {
  float input = (l + r) * .5f;
  float ns = scratch - v.noiseHP;
  v.noiseHP = flush(v.noiseHP + limit(4600.f / v.rate) * ns);
  v.noiseLP = flush(v.noiseLP + limit(24300.f / v.rate) * (ns - v.noiseLP));
  v.noise2 = flush(v.noise2 + limit(22500.f / v.rate) * (v.noiseLP - v.noise2));
  float push = input + 7 * v.noise2, mid = 0, side = 0;
  V rings = {};
  for (auto &b : v.open) {
    V x = b.a * b.x + b.b * b.y + b.k * push;
    rings += x - b.y;
    b.y = b.x;
    V tiny = {1.e-19f, 1.e-19f, 1.e-19f, 1.e-19f};
    b.x = (x + tiny) - tiny;
  }
  mid += sum(rings);
  side += .22f * (rings[0] - rings[1] + rings[2] - rings[3]);
  for (auto &b : v.body) {
    float x = b.a * b.x + b.b * b.y + b.k * push;
    float y = x - b.y;
    b.y = b.x;
    b.x = flush(x);
    mid += y;
    side += b.side * y;
  }
  l += mid + side + v.noise2 * .47f;
  r += mid - side + v.noise2 * .47f;
}
inline float diffuse(Room &b, int i, float x) {
  float &old = b.diffuser[i][b.at[i]];
  float y = old - .57f * x;
  old = flush(x + .57f * y);
  if (++b.at[i] >= b.length[i])
    b.at[i] = 0;
  return y;
}
void space(Violin &v, float &l, float &r) {
  Room &b = v.room;
  float y[8], total = 0;
  for (int i = 0; i < 8; i++) {
    float x = b.line[i][b.p[i]];
    b.lp[i] = flush(b.lp[i] + limit(23500.f / v.rate) * (x - b.lp[i]));
    y[i] = b.lp[i];
    total += y[i];
  }
  for (int i = 0; i < 8; i++) {
    float x = (i % 2 ? l : r) * (i & 2 ? .42f : -.42f);
    b.line[i][b.p[i]] = x + (total * .25f - y[i]) * b.loss[i];
    if (++b.p[i] >= b.len[i])
      b.p[i] = 0;
  }
  float a = v.knob[Space] * .545f;
  float wl = y[0] + y[1] - y[3] + y[5] - y[6] + y[7];
  float wr = y[2] - y[4] + y[3] + y[6] - y[0] - y[7];
  for (int i = 0; i < 3; i++) {
    wl = diffuse(b, i, wl);
    wr = diffuse(b, i + 3, wr);
  }
  l += a * wl;
  r += a * wr;
}
float protect(float x) {
  float a = fabsf(x);
  if (a <= .64f)
    return x;
  float d = a - .64f;
  return copysignf(.64f + d / (1 + d / .29f), x);
}
} // namespace
extern "C" void kotone_v1(void *arena, float *left, float *right,
                          unsigned frames, float sr, const float *p, int key,
                          float hz, float value) {
  auto &v = *static_cast<Violin *>(arena);
  if (!v.rate)
    init(v, sr, p);
  if (!frames) {
    event(v, key, hz, value);
    return;
  }
  for (unsigned k = 0; k < frames; k++) {
    for (int j = 0; j < Controls; j++)
      v.knob[j] = flush(v.knob[j] + v.smoothing * (p[j] * .01f - v.knob[j]));
    float l = v.dl, r = v.dr, scratch = 0;
    v.dl = flush(v.dl * v.fade);
    v.dr = flush(v.dr * v.fade);
    for (int i = 0; i < v.end; i++) {
      auto &s = v.strings[i];
      if (!s.groups)
        continue;
      if (!s.tick) {
        control(v, s);
        if (!s.groups)
          continue;
      }
      float y = sample(s);
      l += y * (1 - s.pan);
      r += y * (1 + s.pan);
      scratch += s.lastN;
    }
    while (v.end > 0 && !v.strings[v.end - 1].groups)
      --v.end;
    radiate(v, l, r, scratch);
    space(v, l, r);
    float a = 1 - 67.f / sr;
    v.hpL = flush(l - v.lastL + a * v.hpL);
    v.hpR = flush(r - v.lastR + a * v.hpR);
    v.lastL = l;
    v.lastR = r;
    left[k] = protect(v.hpL * v.knob[Gain]);
    right[k] = protect(v.hpR * v.knob[Gain]);
  }
}
