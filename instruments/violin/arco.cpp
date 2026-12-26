// Arco Violin for Kotone. All state, including the room, lives in the host
// arena. Reduced bowed string: average the locked Helmholtz cycle in the
// rotating frame of each mode. This avoids waiting a whole period for a corner
// to return on the long bass strings. The drive never needs a recording or a
// delay lookahead.
#include <cmath>
#include "../ensemble.h"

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
  V high, motion, colour, scatter, quad, quadStep, grain, loss, tilt;
  // Less directly driven transverse polarization, in the rotating frame.
  V u, v, real, imag, feed, radiation, lagU, lagV, stepU, stepV;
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
  float join, outflow, transition, inherited, bowSeed, pull, bowLift, side;
  float pace, crossing, ease, attackTime, finger, slew, accent;
  int departing;
  bool pending;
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
  float early[4096], wall;
  int pos, tap[6];
};
enum {
  Pressure,
  Point,
  Vibrato,
  Grain,
  Tail,
  Space,
  Gain,
  Connection,
  Wood,
  Harmonics,
  Chorus,
  Controls
};
struct Violin {
  String strings[N];
  Plate body[Plates];
  Ring open[4], after;
  Room room;
  Ensemble ensemble;
  float knob[Controls], pedal, wheel, bend, rate, dl, dr, lastL, lastR, hpL,
      hpR;
  float fade, smoothing, noiseLP, noiseHP, noise2;
  unsigned serial;
  int end;
};
static_assert(sizeof(Violin) < 4194304);

// Shared bridge-to-air magnitude after removing the 1/n force spectrum.
// Robust, pooled harmonic measurements on the QMUL Allemanda performance
// and Iowa scales. Smoothed for chord playing. No note-dependent lookup.
struct Band {
  float f, db;
};
constexpr Band envelope[] = {
    {0, -23},      {178, -17},    {196, -15},     {222, -12},     {245, -8},
    {264, -4},     {281, 1.8f},   {296, 1.5f},    {317, -.3f},    {336, -1.2f},
    {352, -1.7f},  {374, -.9f},   {403, 1.4f},    {421, -.8f},    {441, -4.3f},
    {462, -4.7f},  {481, -1.4f},  {497, 1.1f},    {527, .5f},     {557, -1.4f},
    {587, -3.7f},  {617, -5.5f},  {660, -6.5f},   {699, -6.8f},   {742, -7.1f},
    {779, -4.5f},  {822, -3.8f},  {878, -2.4f},   {902, -4.7f},   {945, -7.8f},
    {990, -6.5f},  {1050, -7.2f}, {1110, -3.5f},  {1188, -4},     {1268, -2.6f},
    {1322, -4.5f}, {1388, -5.9f}, {1465, -9.7f},  {1520, -12.3f}, {1585, -8.9f},
    {1655, -5.1f}, {1730, -3.4f}, {1810, -4.9f},  {1886, -3.4f},  {1952, -4.1f},
    {2010, -6.1f}, {2090, -1.6f}, {2175, .1f},    {2240, -2.6f},  {2315, -8.4f},
    {2400, -8.3f}, {2480, -5.4f}, {2560, -4.4f},  {2660, -5.1f},  {2740, -4.7f},
    {2840, -2.3f}, {2944, -3.7f}, {3044, -4.6f},  {3150, -3.3f},  {3285, -5.9f},
    {3430, -3.9f}, {3570, -3.6f}, {3690, -.9f},   {3860, -7.4f},  {4010, -10.f},
    {4220, -5.3f}, {4460, -8.8f}, {4720, -11.2f}, {5100, -9.2f},  {5400, -13},
    {5810, -12},   {6210, -15},   {6900, -18},    {7560, -19.4f}, {8410, -21},
    {9520, -23},   {11350, -27},  {13300, -34},   {16200, -43},   {40000, -80}};
float bridge(float f) {
  int i = 1;
  while (i < int(sizeof(envelope) / sizeof(Band)) - 1 && f > envelope[i].f)
    ++i;
  auto a = envelope[i - 1], b = envelope[i];
  return a.db + (b.db - a.db) * limit((f - a.f) / (b.f - a.f));
}
void init(Violin &v, float sr, const float *p) {
  v.rate = sr;
  v.ensemble.init(sr, 325.f, .38f);
  v.fade = expf(-1.f / (.0018f * sr));
  v.smoothing = 1 - expf(-1.f / (.012f * sr));
  for (int i = 0; i < Controls; i++)
    v.knob[i] = p[i] * .01f;
  // Parallel, damped velocity modes for the air, plates and bridge.
  constexpr float freq[] = {276,  392,  497,  547,  732,  866,
                            1106, 1260, 1710, 2174, 2820, 3580};
  constexpr float bw[] = {35, 38, 37, 58, 64, 74, 110, 104, 95, 142, 207, 191};
  constexpr float mix[] = {.37f, .29f, .34f, .28f, .36f, .39f,
                           .29f, .43f, .24f, .19f, .26f, .27f};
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
      r.k[i] = (.169f - .029f * j) * (1 - radius);
    }
  // Short string lengths behind the bridge receive transient energy
  // through the shared wood. Their tuning is independent of the finger.
  for (int i = 0; i < 4; i++) {
    float f = open[i] * (5.91f + .037f * i);
    float r = expf(-1 / (sr * (.013f - .0019f * i)));
    v.after.a[i] = 2 * r * cosf(Tau * f / sr);
    v.after.b[i] = -r * r;
    v.after.k[i] = (.107f - .013f * i) * (1 - r);
  }
  constexpr float times[] = {.00419f, .00691f, .00917f,
                             .00547f, .00793f, .01139f};
  for (int i = 0; i < 6; i++)
    v.room.length[i] = int(times[i] * sr) | 1;
  constexpr float path[] = {.00387f, .00533f, .00809f,
                            .01051f, .01473f, .01769f};
  for (int i = 0; i < 6; i++)
    v.room.tap[i] = int(sr * path[i] + .5f);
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
      // Repeated strokes retain the core without a second legato slide.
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
  s.pending = true;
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
  s.speed = 5.21f + .46f * noise(s.rng) + .50f * vel;
  s.start = (noise(s.rng) * 13.f - 7.f);
  s.colour = noise(s.rng);
  s.bias = noise(s.rng);
  s.stroke = 3.63f + .54f * s.bias - .54f * vel;
  s.pan = limit((key - 66) * .0045f, -.16f, .16f) + .038f * noise(s.rng);
  s.attack =
      1 - expf(-Step / (v.rate * (.0055f - .00185f * vel + .00038f * bass)));
  s.level = .097f * (.087f + .913f * powf(vel, 1.17f)) *
            (1 - .23f * bass - .44f * high);
  s.pace = 3.6f + .65f * s.bias + 1.41f * vel;
  s.attackTime = 1;
  s.slew = .016f;
  s.finger = limit(.50f + .34f * s.colour + .23f * vel);
  s.ease = limit((key - 39.f) / 19.f);
  s.accent = .14f * s.bias;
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
    // Retain the low-order modes on which the bowed, hollow tone rests.
    // A gentle slope above the bridge hill keeps air without a nasal peak.
    if (n == 2)
      rad = fmaxf(rad, -6.1f);
    float middle = limit((f - 420) / 220.f) * limit((1600 - f) / 360.f);
    float hill = limit((f - 880) / 900.f) * limit((6400 - f) / 1800.f);
    float edge = limit((f - 1430) / 1250.f);
    float silk = limit((f - 2940) / 2010.f);
    float A = limit(1 - fabsf(key - 70.f) / 4.5f);
    rad += .25f * middle + 2.65f * hill + 2.9f * edge + 3.3f * silk;
    rad += (2.35f * A + 1.1f * limit((key - 73.f) / 9.f)) *
           limit((f - 1180) / 810.f);
    rad -= limit((key - 85.f) / 12.f) * edge * 2.4f;
    rad -= limit((f - 8100.f) / 3400.f) * 2.5f;
    rad += limit((hz - 410) / 180.f) * limit((820 - hz) / 170.f) *
           limit((f - 2450) / 1300.f) * limit((8600 - f) / 3000.f) * 1.5f;
    rad -= bass * limit((f - 380) / 1900.f) * 5.2f;
    if (n == 1)
      rad += limit((key - 70.f) / 10.f) * .8f;
    if (n == 2)
      rad += .38f * (1 - bass);
    if (n == 3)
      rad += .90f * (1 - bass);
    // Low strings lose some upper partials to the winding. On the E
    // string retain the first mode under the moving bridge resonances.
    float lower = limit((70.f - key) / 5.f);
    float presence = limit((key - 73.f) / 3.f) * limit((84.f - key) / 5.f);
    rad -= lower * (.8f * middle + 2.3f * edge + 1.35f * hill);
    rad -= presence * limit((f - 1350) / 470.f) * limit((5000 - f) / 1700.f) *
           2.25f;
    if (n == 1)
      rad += presence * 3.25f;
    if (n == 2)
      rad -= 1.35f * limit((key - 70.f) / 4.f);
    rad += 1.22f * hill * lower;
    // The bridge hill radiates the fine edge above the strongest formants.
    rad += 1.18f * limit((f - 2450.f) / 1240.f) * limit((6750.f - f) / 1650.f);
    rad -= 2.19f * limit((f - 1310.f) / 320.f) * limit((2810.f - f) / 550.f);
    rad += 1.36f * limit((f - 1810.f) / 700.f) * limit((4220.f - f) / 530.f) *
           lower;
    rad -= 1.12f * limit((key - 75.f) / 7.f) * edge;
    rad +=
        limit((f - 5000) / 2100.f) * (2.0f + 3.3f * limit((key - 68.f) / 9.f));
    rad += s.colour * .72f * u + noise(s.rng) * (.48f + 1.68f * u);
    rad += upper * ((vel - .58f) * 7 + (pressure - .5f) * 7.5f +
                    (point - .5f) * 8 - 4 * bass);
    // Fill the middle of the bowed spectrum below the bridge hill. This
    // precedes energy normalization, so bow pressure still sets dynamics.
    if (n >= 2 && n <= 6) {
      float body = limit((3150.f - f) / 1640.f) * limit((f - 110.f) / 200.f);
      float support = n == 2 ? 2.65f : (n == 3 ? 3.10f : 2.05f);
      rad += v.knob[Harmonics] * body * support;
    }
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
    m.high[j] = limit((f - 640) / 1650.f) * limit((n - 1) * .71f);
    m.loss[j] = limit((n - 1) * .35f + .68f * u) * limit((f - 340.f) / 956.f);
    m.colour[j] = noise(s.rng) * (.13f + .26f * u);
    m.tilt[j] =
        (.31f + .69f * s.ease) *
        (.74f * sinf(.0142f * colourF) + .26f * cosf(.0063f * colourF)) *
        (n == 1 ? .41f : .84f);
    m.motion[j] =
        limit((bridge(colourF * 1.009f) - bridge(colourF * .991f)) * .081f,
              -.37f, .37f) +
        noise(s.rng) * (.052f + .097f * u);
    m.grain[j] = .20f + .8f * limit((f - 280) / 2020.f);
    m.damp[j] =
        1 - expf(-Step / (v.rate * (.0021f + .0051f * upper + .00068f * bass)));
    // Frequency splitting follows tension and the reactive load at the
    // bridge. This passive mode cannot create a second sustained pitch.
    float width = .016f + .022f * (1 - u) + .011f * middle;
    float pole = expf(-Step / (v.rate * width));
    float split = 1.9f + .0028f * f + 1.6f * middle;
    float spin = Tau * Step / v.rate * split * ((n % 2) ? 1.f : -1.f);
    m.real[j] = pole * cosf(spin);
    m.imag[j] = pole * sinf(spin);
    m.feed[j] = (1 - pole) * (1.05f - .63f * u);
    m.radiation[j] =
        .63f * cosf(.0157f * colourF) + .37f * sinf(.0109f * colourF);
    energy += amp * amp;
    ++count;
  }
  s.groups = (count + 3) / 4;
  s.level /= sqrtf(fmaxf(energy, .000000001f));
}
// Resolve a phrase after the host has delivered all events at this sample.
// A simultaneous chord and a repeated key must not turn into a glissando.
// A key still held by the player is never stopped by this association.
void prepareBow(Violin &v, String &s) {
  s.pending = false;
  const float amount = v.knob[Connection];
  if (amount < .001f || s.key < 45)
    return;
  String *prev = nullptr;
  float best = 0;
  int voices = 0;
  for (int i = 0; i < v.end; i++) {
    String &old = v.strings[i];
    if (&s == &old || !old.groups)
      continue;
    if (old.age <= 1)
      return;
    if (old.down && old.key >= 50)
      ++voices;
    int distance = old.key - s.key;
    int span = distance < 0 ? -distance : distance;
    float age = old.age / v.rate;
    float gap = old.off / v.rate;
    if (span == 0 && age < .20f && gap < .080f) {
      s.attackTime = 1.78f;
      return;
    }
    if (age < .036f || span > 9 || gap > .093f || old.choke)
      continue;
    if (span == 0 && (old.down || gap < .05f))
      return;
    if (span == 0 || old.key < 45)
      continue;
    float proximity = limit((10 - span) / 5.f);
    float recency =
        old.down ? .88f * limit((1.75f - age) / .88f)
                 : limit(1.13f - gap / .102f) * limit(1.40f - gap / .119f);
    float score = recency * proximity * limit((age - .03f) / .052f) *
                  limit(1.25f - fabsf(s.vel - old.vel));
    if (score > best) {
      best = score;
      prev = &old;
    }
  }
  if (!prev || voices >= 3)
    return;
  auto &a = *prev;
  float join = limit(1.28f * amount * best) * (voices >= 2 ? .46f : 1.f);
  if (join < .035f)
    return;
  s.join = join;
  // Short strokes need a faster draw. Infer a local pace from note-ons
  // that have actually happened, never from a future note-off.
  float fast = limit((.28f - a.age / v.rate) / .186f);
  s.attackTime = 1 + .98f * fast;
  s.pace *= 1 + .46f * fast;
  float bowChange = limit(fabsf(s.vel - a.vel) * 3.2f);
  s.accent += join * limit((s.vel - a.vel) * .60f, -.18f, .18f);
  // A slight, critically damped finger movement. Allow less movement
  // when the next note is accented, detached or fast.
  s.slew =
      (.0082f + .0078f * s.finger) * (1 - .42f * fast) * (1 - .24f * bowChange);
  // Carry a fraction of the previous bow velocity through the change.
  s.bowSeed = a.bow;
  s.crossing = a.down ? 1.f : limit(1 - a.off / (.030f * v.rate));
  s.transition =
      limit((a.key - s.key) * (18.f + 15.f * s.finger), -57.f, 57.f) * join *
      (1 - .62f * fast) * (1 - .41f * bowChange) * (a.pedal ? .38f : 1.f);
  s.inherited = limit((a.age / v.rate - .043f) / .21f) * join;
  s.angle += join * atan2f(sinf(a.angle - s.angle), cosf(a.angle - s.angle));
  if (join > .30f) {
    // Let the first few cycles meet in phase near the change of finger.
    // Only the initial phase is handed off, not the previous pitch.
    int groups = s.groups < a.groups ? s.groups : a.groups;
    for (int g = 0; g < groups; g++) {
      auto &m = s.m[g];
      auto &old = a.m[g];
      for (int j = 0; j < 4; j++) {
        if (m.w[j] == 0 || old.w[j] == 0)
          continue;
        float turns = limit((m.w[j] - old.w[j]) * v.rate * .011f, -45, 45);
        float angle = atan2f(old.y[j], old.x[j]) - turns;
        float theta = atan2f(m.y[j], m.x[j]);
        float amount = join * limit(1.28f - (4 * g + j) * .28f);
        float phi =
            theta + atan2f(sinf(angle - theta), cosf(angle - theta)) * amount;
        m.x[j] = cosf(phi);
        m.y[j] = sinf(phi);
        // Map the previous transverse polarization into the new mode.
        // Limit the carried state on an accented-to-soft interval.
        float share = amount * .46f * limit(s.level / (a.level + .0001f)) *
                      limit(m.drive[j] / (old.drive[j] + .0001f));
        m.u[j] = share * old.u[j];
        m.v[j] = share * old.v[j];
      }
    }
    a.pull = -.72f * s.transition;
  }
  s.speed += .72f * join * (a.speed - s.speed);
  s.wander = a.wander * join;
  s.drift = a.drift * join;
  s.drift2 = a.drift2 * join;
  s.bowTime = join > .27f ? a.bowTime : 0;
  if (s.bowTime > a.stroke + .15f)
    s.bowTime = 0;
  s.stroke = a.stroke;
  s.bias += .52f * join * (a.bias - s.bias);
  s.colour += .61f * join * (a.colour - s.colour);
  if (a.down) {
    a.departing = int(.065f * v.rate);
    a.outflow = join;
  } else {
    a.outflow = join;
    a.departing = -1;
  }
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
      if (s->departing > 0)
        s->departing = -1;
      else
        s->outflow = 0;
      s->pedal = v.pedal >= .5f;
    }
  }
}
void control(Violin &v, String &s) {
  const float dt = Step / v.rate, t = s.age / v.rate;
  const float *p = v.knob;
  s.tick = Step;
  if (s.pending)
    prepareBow(v, s);
  if (s.departing > 0 && (s.departing -= Step) <= 0) {
    s.departing = 0;
    s.outflow = 0;
  }
  s.wander += limit(dt * 11.f) * (.95f * noise(s.rng) - s.wander);
  s.drift += limit(dt * 3.7f) * (noise(s.rng) - s.drift);
  s.drift2 += limit(dt * 20) * (s.drift - s.drift2);
  s.rough += limit(dt * 195.f) * (noise(s.rng) - s.rough);
  s.jitter += limit(dt * 390.f) * (noise(s.rng) - s.jitter);
  s.angle +=
      Tau * dt *
      (s.speed + .34f * sinf(4.7f * s.bowTime + s.colour) + 2.3f * s.wander);
  if (s.angle > Tau)
    s.angle -= Tau;
  float vib = limit((t - (.084f + .119f * (1 - s.finger))) *
                    (2.48f + 1.51f * s.finger));
  vib = vib * vib * (3 - 2 * vib);
  float bowCycle = sinf(2.07f * s.bowTime + s.colour);
  vib += .52f * s.inherited * (1 - vib);
  float depth = (p[Vibrato] * (26 + 25 * s.finger) + v.wheel * 22) * vib *
                (.90f + .25f * bowCycle + 2.05f * s.drift2 +
                 .18f * sinf(t * 7.1f + s.bias * 3)) *
                (.44f + .56f * limit((s.key - 33) / 28.f));
  float wobble = sinf(s.angle) + .095f * sinf(2 * s.angle + .9f);
  s.bowTime += dt;
  if (s.bowTime > s.stroke + .17f) {
    s.bowTime -= s.stroke;
    s.stroke = 3.3f + .58f * noise(s.rng) - .41f * s.vel;
  }
  float turn = limit(1 - fabsf(s.bowTime - s.stroke) / .096f);
  turn *= turn;
  float leg = s.join;
  float change = t < .29f ? (1 + t / s.slew) * expf(-t / s.slew) : 0;
  float scrape =
      (t < .58f ? expf(-t * 43) : 0.f) * (1 - .81f * leg) + .37f * turn;
  float settle = t < 1.f ? expf(-t * 25) : 0.f;
  float relax = s.off ? limit(s.off / (v.rate * .089f)) : 0.f;
  float cents = s.start * settle * (1 - .69f * leg) + s.transition * change +
                depth * wobble * (1 - .71f * relax) + 9 * s.wander +
                80 * s.drift2 + (2.f + 14.f * scrape) * s.jitter - 6.8f * relax;
  if (s.departing < 0 && !s.down && !s.pedal)
    cents += s.pull * limit(s.bowLift / .021f);
  s.pitch = flush(s.pitch + limit(dt * 220.f) * (200 * v.bend - s.pitch));
  float relative = exp2f((s.pitch + cents) / 1200.f) - 1;
  float bowSpeed = 1.f + .118f * bowCycle +
                   .085f * sinf(4.3f * s.bowTime + s.colour * 3) +
                   .62f * s.wander + .037f * s.rough;
  // Finite forearm travel: an arc of increasing speed, yielding to a
  // lighter sustaining draw. A linked finger keeps the underlying stroke.
  float bloom = t < 2.3f ? expf(-t * 8.1f) : 0.f;
  float carry = leg * limit(s.bowSeed, 0, 1);
  float progress = t * s.pace;
  float arch =
      progress < 11.f ? sq(progress) * expf(2.f - 2.f * progress) : 0.f;
  float wave = sinf(5.7f * s.bowTime + s.bias * 2.7f);
  // Taper a sustained draw towards the tip, carry its slow pressure
  // variation across short changes of pitch and ease into a new stroke.
  float span = limit(s.bowTime / s.stroke);
  float energy =
      1 + (.12f * sinf(Tau * span + 1.71f * s.colour) - .14f * span) *
              limit(t * 1.82f + leg * .62f);
  float tip = (.355f + .121f * s.vel) + .34f * carry - .044f * leg * s.crossing;
  // A still-held finger could also be the start of a chord. Reserve
  // some headroom for that short double stop without cutting either key.
  if (s.join > 0 && s.crossing >= .999f)
    tip -= .051f * leg;
  tip += .115f * (s.attackTime - 1);
  float sustain = .738f + .078f * s.vel + .138f * wave +
                  .056f * sinf(10.6f * s.bowTime + s.bias);
  float front = t < 1.65f ? expf(-t * 6.25f * s.attackTime) : 0;
  float draw =
      sustain + (tip - sustain) * front + (.372f + .117f * s.colour) * arch;
  draw += leg * (1 - s.crossing) * .245f * front;
  draw *= energy * (1 + s.accent * arch);
  // Pressure transferred during an exchange between the two fingers.
  float transfer = leg * (.78f + .44f * s.crossing) * limit(1 - t / .095f);
  draw += transfer * .138f;
  // Keep bow and finger buildup separate. Even the shortest key receives
  // the low-order component from sample zero.
  bowSpeed *= ((1 - s.ease) * (.94f - .34f * settle) + s.ease * draw) *
              (1 - .31f * turn);
  if (!s.down && t > .013f) {
    s.off += Step;
    if (s.pedal) {
      s.hold *= expf(-dt / (.56f - .25f * s.outflow));
      bowSpeed *=
          s.hold *
          (.33f +
           .67f * (s.off > v.rate ? 0.f : expf(-s.off / (v.rate * .061f))));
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
    // Lift the hair before damping the string. Short notes and an incoming
    // finger take up energy sooner than a phrase ending.
    float length = limit(((s.age - s.off) / v.rate - .044f) / .168f);
    float release = .0046f + (.015f + .095f * p[Tail]) * length;
    release += .005f * p[Tail] * (1 - length);
    float joinRel = .008f + .012f * length;
    release += (joinRel - release) * s.outflow;
    s.bowLift += dt;
    float rate = .24f + .76f * limit(s.bowLift / (.0011f + .031f * length));
    s.bow *= expf(-dt * (s.choke ? 420.f : rate / release));
  }
  if (!s.down && s.bow < .00065f && t > .044f) {
    s.groups = 0;
    return;
  }
  float force = s.bow * s.level;
  s.power = force;
  float shade = 1.f - .43f * (1 - s.hold);
  float breath = .37f * scrape + .146f * bloom + .115f * settle;
  float tone = (.84f + .25f * pressure + .071f * s.rough + .77f * s.wander +
                .09f * wobble * vib + .117f * sinf(7.7f * s.bowTime + s.bias) +
                .33f * (s.bow - .76f)) *
               (1 - breath + .12f * carry * settle) * shade;
  float rotation = (.36f * sinf(7.3f * s.bowTime + 3 * s.colour) +
                    .23f * sinf(13.4f * t + 4 * s.bias) + .37f * (arch - .5f) +
                    .48f * vib * wobble) *
                   (.63f + .54f * p[Wood]);
  float lift = limit(s.bowLift / .036f);
  tone *= 1 - .69f * lift * (2 - lift);
  // With the bow lifted, the high partials die out first. The lower
  // modes continue to drive the box without a second plucked impulse.
  float decay = limit(s.bowLift / .067f);
  float lost = .85f * decay * (2 - decay);
  float hiss =
      force * p[Grain] *
      (.34f + 2.32f * scrape + .38f * fabsf(slip) + 1.08f * leg * change) *
      (1 - .73f * lift);
  hiss *= .53f + .47f * limit((s.key - 34) / 22.f);
  float roughness =
      p[Grain] * (.82f + 2.42f * scrape + .57f * settle + .69f * leg * change) *
      (1 - .67f * lift);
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
    V shape =
        (1.f + m.high * (tone - 1)) *
        (1.f + m.tilt * rotation + m.motion * limit(cents / 18.f, -1.4f, 1.4f) +
         m.colour * (s.rough * .32f + s.wander * 1.6f + .34f * bowCycle +
                     .61f * (arch - .41f)));
    // The moving contact scatters energy to both quadratures of each
    // damped mode. Independent perturbations break perfect phase lock.
    m.scatter += smooth * (white(s.rng) - m.scatter);
    V a = m.drive * force * (1.f - lost * m.loss);
    V target = a * (shape + m.scatter * m.grain * roughness);
    V q = a * white(s.rng) * m.grain * (roughness * 1.72f);
    // Transverse energy builds after the initial bow contact. Pressure and
    // finger damping shorten its memory on a lift or a repeated key.
    float mute = s.choke ? .36f : limit(s.bowLift * .71f, 0.f, .12f);
    V ax = m.real * m.u - m.imag * m.v + m.feed * target;
    V ay = m.imag * m.u + m.real * m.v + m.feed * (q + .12f * target * s.rough);
    m.u = ax * (1 - mute);
    m.v = ay * (1 - mute);
    m.stepU = (m.u * p[Wood] - m.lagU) * (1.f / Step);
    m.stepV = (m.v * p[Wood] - m.lagV) * (1.f / Step);
    m.slope = (target - m.gain) * m.damp * (1.f / Step);
    m.quadStep = (q - m.quad) * m.damp * (1.f / Step);
  }
}
inline float sample(String &s) {
  V out = {}, cross = {};
  for (int g = 0; g < s.groups; g++) {
    auto &m = s.m[g];
    V x = m.x;
    m.x = x * m.cs - m.y * m.sn;
    m.y = m.y * m.cs + x * m.sn;
    m.gain += m.slope;
    m.quad += m.quadStep;
    m.lagU += m.stepU;
    m.lagV += m.stepV;
    V transverse = m.lagU * m.x - m.lagV * m.y;
    cross += transverse * (m.radiation + .37f);
    out +=
        m.gain * m.y + m.quad * m.x + transverse * (.73f + .31f * m.radiation);
  }
  s.tick--;
  s.age++;
  s.hiss += s.hissStep;
  s.lastN = s.hiss * noise(s.rng);
  s.side = .66f * sum(cross);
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
  float push = input + 5.4f * v.noise2, mid = 0, side = 0;
  V rings = {};
  for (auto &b : v.open) {
    V x = b.a * b.x + b.b * b.y + b.k * push;
    rings += x - b.y;
    b.y = b.x;
    V tiny = {1.e-19f, 1.e-19f, 1.e-19f, 1.e-19f};
    b.x = (x + tiny) - tiny;
  }
  auto &a = v.after;
  V y =
      a.a * a.x + a.b * a.y + a.k * (input + .75f * scratch + 6.3f * v.noise2);
  V tail = y - a.y;
  a.y = a.x;
  V tiny = {1.e-19f, 1.e-19f, 1.e-19f, 1.e-19f};
  a.x = (y + tiny) - tiny;
  mid += sum(rings) + sum(tail);
  side += .58f * (tail[0] - tail[1] + tail[2] - tail[3]);
  side += .22f * (rings[0] - rings[1] + rings[2] - rings[3]);
  for (auto &b : v.body) {
    float x = b.a * b.x + b.b * b.y + b.k * push;
    float y = x - b.y;
    b.y = b.x;
    b.x = flush(x);
    mid += y;
    side += b.side * y;
  }
  float wood = .47f + 1.02f * v.knob[Wood];
  l += (mid + side) * wood + v.noise2 * .38f;
  r += (mid - side) * wood + v.noise2 * .38f;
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
    float x = (i % 2 ? l : r) * (i & 2 ? .30f : -.30f);
    b.line[i][b.p[i]] = x + (total * .25f - y[i]) * b.loss[i];
    if (++b.p[i] >= b.len[i])
      b.p[i] = 0;
  }
  // Low-passed, asymmetric first reflections arrive before the diffuse field.
  b.wall = flush(b.wall + limit(19200.f / v.rate) * ((l + r) * .5f - b.wall));
  b.early[b.pos] = b.wall;
  float e[6];
  for (int j = 0; j < 6; j++)
    e[j] = b.early[(b.pos - b.tap[j]) & 4095];
  b.pos = (b.pos + 1) & 4095;
  float a = v.knob[Space] * .44f;
  float wl = y[0] + y[1] - y[3] + y[5] - y[6] + y[7];
  float wr = y[2] - y[4] + y[3] + y[6] - y[0] - y[7];
  for (int i = 0; i < 3; i++) {
    wl = diffuse(b, i, wl);
    wr = diffuse(b, i + 3, wr);
  }
  float center = .215f * (wl + wr);
  l +=
      a * (wl - center + .61f * e[0] - .37f * e[2] + .23f * e[3] + .32f * e[5]);
  r +=
      a * (wr - center + .56f * e[1] + .24f * e[2] - .41f * e[3] + .34f * e[4]);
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
      l += y * (1 - s.pan) + s.side;
      r += y * (1 + s.pan) - s.side;
      scratch += s.lastN;
    }
    while (v.end > 0 && !v.strings[v.end - 1].groups)
      --v.end;
    radiate(v, l, r, scratch);
    v.ensemble.add(l, r, v.knob[Chorus]);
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
