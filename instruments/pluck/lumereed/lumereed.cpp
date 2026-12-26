// Lume Reed / 萤簧  —  a struck lamella with a light-following synthesizer.
// Instance memory belongs to the Kotone ABI arena. No samples or wavetables.
#include <math.h>
#include "../../ensemble.h"

namespace {
constexpr float tau = 6.28318530718f;
constexpr int poly = 40;
enum Control { Glow, Tip, Ring, Drift, Wood, Lift, Room, Level, Harmonics, Chorus, Count };

float limit(float x, float a, float b) { return x < a ? a : (x > b ? b : x); }
float unit(float x) { return limit(x, 0, 1); }
float sq(float x) { return x * x; }
float clean(float x) { return fabsf(x) < 1.e-19f ? 0.f : x; }
void normalize(float &x, float &y) {
  // One Newton step near the unit circle keeps long-held carriers in bounds.
  float gain = 1.5f - .5f * (x * x + y * y);
  x *= gain;
  y *= gain;
}
float bandwidth(float f, float sr) {
  // Reserve 2 semitones of headroom for bent notes and fade out upper partials.
  return unit((.432f - f / sr) * 9.f);
}
float randBipolar(unsigned &n) {
  n ^= n << 13;
  n ^= n >> 17;
  n ^= n << 5;
  return (n >> 8) * (1.f / 8388608.f) - 1.f;
}

// x and y are velocity and displacement scaled by the mode's angular frequency.
// A normalized contact force drives x. Free rotation has a specified radial
// loss.
struct Mode {
  float x, y, c, s, theta, radius, weight;
  void tune(float ratio) {
    float a = theta * ratio;
    c = cosf(a) * radius;
    s = sinf(a) * radius;
  }
  void set(float hz, float sr, float loss, float drive, float ratio = 1) {
    theta = tau * hz / sr;
    radius = expf(-loss / sr);
    weight = drive * bandwidth(hz, sr);
    tune(ratio);
  }
  void run(float force = 0) {
    float a = c * x - s * y + force * weight;
    y = s * x + c * y;
    x = a;
  }
};

struct Voice {
  Mode m[10], a, b;
  int note;
  bool held, retired;
  unsigned seed, age, contact, snap;
  float amount, hardness, pan, gate, tail, shadow, loss, fadeIn, attack;
  float brightness, band2, band3, band4, band5, band6, band7, band8, rate;
  float brush, n1, n2, soft, click, glide, glideLoss, flash, flashFall;
  float warp, warpFall, lightGate, settle, touchNoise, registerAir;
  float felt, knee, releaseForce;
  unsigned liftAge, liftLen;
  float lastL, lastR, orbitX, orbitY;
  void start(int k, float f, float velocity, float sr, const float *p,
             unsigned serial, float bend) {
    *this = {};
    note = k;
    held = true;
    gate = lightGate = 1;
    seed = 0x7231bd59u + serial * 26797u + (k + 19) * 117193u;
    float touch = unit(p[Tip] * .01f);
    float ring = unit(p[Ring] * .01f);
    float high = unit((k - 68) * .026f);
    float low = unit((53 - k) * .035f);
    float v = unit(velocity);
    float variation = randBipolar(seed);
    hardness = unit(.52f * touch + .54f * v * v + .022f * variation);
    amount = v * (.69f + .33f * v) * (1.f - .52f * high + .03f * low) *
             (1 + .013f * variation);
    // Very soft notes still have a defined centre. No thresholded velocity
    // layers.
    amount += .019f * sqrtf(v);
    pan = limit((k - 61) * .0065f, -.23f, .23f) + .022f * randBipolar(seed);
    float dur = limit((.00153f - .00114f * hardness) * sqrtf(255.f / f),
                      .00013f, .0035f);
    dur = limit(dur, 0, .39f / f);
    contact = unsigned(sr * dur + 1.5f);
    if (contact < 3)
      contact = 3;
    snap = unsigned(.26f * contact + 1.5f);
    if (snap < 2)
      snap = 2;
    float t60 = (2.45f + 10.2f * ring * ring + 3.9f * ring) *
                limit(1 + (60 - k) * .011f, .38f, 1.36f);
    float damp = 6.907755f / t60 + 2.09f * sq(high) + .34f * high;
    float h = hardness;
    float metal = (.31f + 1.93f * h * h) * (1 - .58f * high);
    float eps = .001f * variation;
    m[0].set(f, sr, damp, .92f, bend);
    m[1].set(f * (2.0014f + eps), sr, 2.2f * damp + 1.63f,
             .16f + .19f * h + .135f * low, bend);
    m[2].set(f * (3.006f - eps), sr, 2.9f * damp + 1.6f,
             .108f + .24f * h * h + .08f * low, bend);
    m[3].set(f * (4.026f + .036f * low + eps), sr, 4.1f + 2 * damp,
             .215f * metal, bend);
    m[4].set(f * (6.071f + .14f * low + eps), sr, 7.1f + 3 * damp, .30f * metal,
             bend);
    m[5].set(f * (9.26f - .17f * low + eps), sr, 39 + 5 * damp, .21f * metal,
             bend);
    m[6].set(f * (8.027f + .082f * low + eps), sr, 6.7f + 2 * damp,
             .172f * metal, bend);
    m[7].set(f * (13.54f + .8f * low + eps), sr, 66 + 6 * damp, .18f * metal,
             bend);
    // A split fundamental and a rapidly damped transverse mode in the mount.
    m[8].set(f * (1.0036f + .0007f * variation), sr, damp + 3.7f,
             .22f + .23f * high, bend);
    m[9].set(f * (2.693f + .053f * variation), sr, 33 + 5 * damp,
             .217f + .32f * h + .12f * high, bend);
    // A second pair of very slightly mistuned phases drives the synthetic reed.
    // Their amplitudes will come from the physical oscillator, not a key ADSR.
    float offset = limit(.00124f * f, .18f, 1.62f) * (.94f + .13f * variation);
    a.set(f - offset, sr, 0, 1, bend);
    b.set(f + 1.234f * offset, sr, 0, 1, bend);
    a.x = .8f;
    a.y = -.6f;
    b.x = .96f;
    b.y = .28f;
    // A pitched glint which briefly falls toward the beating carriers.
    glide = limit(f * .014f, .88f, 5.2f) * tau / sr;
    glideLoss = expf(-9.3f / sr);
    flash = 1;
    flashFall = expf(-(7.6f + 3 * high) / sr);
    warp = limit(f * (.0045f + .014f * h), 0, 12) * tau / sr;
    warpFall = expf(-(21.f + 26 * high) / sr);
    touchNoise = amount * (.25f + .45f * h);
    registerAir = 1 - .44f * low - .45f * high;
    band2 = bandwidth(f * 2, sr);
    band3 = bandwidth(f * 3, sr);
    band4 = bandwidth(f * 4, sr);
    band5 = bandwidth(f * 5, sr);
    band6 = bandwidth(f * 6, sr);
    band7 = bandwidth(f * 7, sr);
    band8 = bandwidth(f * 8, sr);
    knee = 1 - expf(-tau * (1370 + 7370 * h * h + .41f * f) / sr);
    liftLen = unsigned((.00191f + .00045f * variation + .00028f * low) * sr);
    brightness = (1 - .63f * high) * (.74f + .35f * h);
    attack = 1 - expf(-1 / (sr * (.00356f - .00294f * h)));
    rate = (.37f + .22f * randBipolar(seed) + .23f * v) * tau / sr;
    float angle = tau * randBipolar(seed);
    orbitX = cosf(angle);
    orbitY = sinf(angle);
    loss = expf(-damp / sr);
    tail = amount;
    brush = amount * (.28f + .24f * h);
  }
  void bendTo(float ratio) {
    for (auto &z : m)
      z.tune(ratio);
    a.tune(ratio);
    b.tune(ratio);
  }
  void release() {
    if (!held)
      return;
    held = false;
    click = tail * .092f + amount * .028f;
    releaseForce =
        (amount * .069f + tail * .056f) * (1 + .23f * randBipolar(seed));
  }
  float rank() const {
    return tail * (.72f * gate + .28f * lightGate) *
           (retired ? .05f : (held ? 3.f : 1.f));
  }
};

struct Line {
  float buf[12289], lp, fb;
  int head, len;
};

// Scattering junction with unequal delay paths and frequency dependent losses.
struct Space {
  Line d[8];
  float lp, pre;
  void init(float sr) {
    const float lengths[] = {.01813f, .02257f, .02771f, .03203f,
                             .03691f, .04187f, .04859f, .05683f};
    for (int j = 0; j < 8; j++) {
      d[j].len = int(limit(sr * lengths[j], 5, 12286)) | 1;
      d[j].fb = expf(-6.907755f * lengths[j] / 2.23f);
    }
    lp = 1 - expf(-tau * 4670 / sr);
    pre = 1 - expf(-tau * 202 / sr);
  }
  float bass;
  void add(float &l, float &r, float mix) {
    float in = (l + r) * .5f;
    bass = clean(bass + pre * (in - bass));
    float x[8], avg = 0;
    for (int j = 0; j < 8; j++) {
      Line &q = d[j];
      q.lp = clean(q.lp + lp * (q.buf[q.head] - q.lp));
      x[j] = q.lp;
      avg += q.lp;
    }
    avg *= .25f;
    float hi = (in - .77f * bass) * .29f;
    float side = (l - r) * .1f;
    for (int j = 0; j < 8; j++) {
      Line &q = d[j];
      q.buf[q.head] = clean((avg - x[j]) * q.fb + ((j & 1) ? hi : -hi) +
                            ((j & 2) ? side : -side));
      if (++q.head == q.len)
        q.head = 0;
    }
    l += mix * .55f * (x[0] + x[2] - x[4] - x[5] + x[7]);
    r += mix * .55f * (x[1] - x[3] + x[4] - x[6] + x[7]);
  }
};

struct Engine {
  Voice voices[poly];
  int active;
  unsigned serial, clock;
  float sr, p[Count], wheel, target, pedal, bend, bendGoal;
  float smooth, follow, hitLP, stickLP, brushFall, clickFall, highpass, dp[2];
  float stealL, stealR, stealFall, close, linger;
  Mode board[5];
  Space space;
  Ensemble ensemble;
  void init(float sampleRate, const float *knobs) {
    sr = sampleRate;
    ensemble.init(sr, 235.f, .47f);
    bend = bendGoal = 1;
    for (int i = 0; i < Count; i++)
      p[i] = unit(knobs[i] * .01f);
    smooth = 1 - expf(-91.f / sr);
    follow = 1 - expf(-5.9f / sr);
    close = 1 - expf(-63 / sr);
    linger = 1 - expf(-17 / sr);
    hitLP = 1 - expf(-tau * 3470 / sr);
    stickLP = 1 - expf(-tau * 770 / sr);
    brushFall = expf(-102.f / sr);
    clickFall = expf(-84.f / sr);
    highpass = 1 - expf(-tau * 26 / sr);
    stealFall = expf(-1950.f / sr);
    board[0].set(143.3f, sr, 40, .078f);
    board[1].set(251.8f, sr, 52, .093f);
    board[2].set(419.6f, sr, 59, .069f);
    board[3].set(732.7f, sr, 73, .056f);
    board[4].set(1253.f, sr, 113, .046f);
    space.init(sr);
  }
  void event(int k, float hz, float v, const float *knobs) {
    if (k == -2)
      target = unit(v);
    if (k == -3)
      bendGoal = exp2f(limit(v, -1, 1) / 6);
    if (k == -5)
      pedal = unit(v);
    if (k < 0 || k > 127)
      return;
    for (int i = 0; i < active; i++)
      if (voices[i].note == k) {
        voices[i].release();
        if (v > 0)
          voices[i].retired = true;
      }
    if (v <= 0 || !(hz > 0))
      return;
    int ix = active;
    if (ix == poly) {
      ix = 0;
      for (int i = 1; i < poly; i++)
        if (voices[i].rank() < voices[ix].rank())
          ix = i;
      stealL += voices[ix].lastL;
      stealR += voices[ix].lastR;
    } else
      ++active;
    voices[ix].start(k, hz, v, sr, knobs, ++serial, bend);
  }
};

static_assert(sizeof(Engine) < 4 * 1024 * 1024);

float pulse(unsigned age, unsigned len) {
  // Unit area raised cosine, with zero slope at both endpoints.
  return age < len ? (1 - cosf(tau * (float(age) + .5f) / len)) / len : 0;
}
float ceiling(float x) {
  float a = fabsf(x);
  if (a <= .62f)
    return x;
  float d = a - .62f;
  float y = .62f + .34f * d / (.34f + d);
  return x < 0 ? -y : y;
}
void render(Engine &e, float *left, float *right, unsigned frames,
            const float *knobs) {
  for (unsigned i = 0; i < frames; i++) {
    for (int j = 0; j < Count; j++)
      e.p[j] = clean(e.p[j] + e.smooth * (unit(knobs[j] * .01f) - e.p[j]));
    e.wheel = clean(e.wheel + e.smooth * (e.target - e.wheel));
    if ((e.clock++ & 15u) == 0 && e.bend != e.bendGoal) {
      e.bend += limit(16 * 890 / e.sr, 0, 1) * (e.bendGoal - e.bend);
      if (fabsf(e.bendGoal - e.bend) < .000002f)
        e.bend = e.bendGoal;
      for (int k = 0; k < e.active; k++)
        e.voices[k].bendTo(e.bend);
    }
    float glow = e.p[Glow] + e.wheel * (1.46f - e.p[Glow]);
    float drift = e.p[Drift] + e.wheel * (1.23f - e.p[Drift]);
    float contact = 1 - unit((e.pedal - .06f) * 2.35f);
    float damping = contact * (57.f / (1 + 9 * sq(e.p[Lift]))) / e.sr;
    float l = e.stealL, r = e.stealR, body = 0;
    e.stealL = clean(e.stealL * e.stealFall);
    e.stealR = clean(e.stealR * e.stealFall);
    for (int k = 0; k < e.active;) {
      Voice &v = e.voices[k];
      if (!v.held) {
        v.settle += e.close * (contact - v.settle);
        v.gate *= v.retired ? 1 - 74.f / e.sr
                            : 1 - damping * (.74f + 1.59f * v.settle);
        v.lightGate +=
            (v.retired ? e.close : e.linger) * (v.gate - v.lightGate);
      }
      if (v.lightGate * v.tail < .000008f) {
        if (--e.active != k)
          v = e.voices[e.active];
        continue;
      }
      ++k;
      float force = 0, chip = 0;
      if (v.age < v.contact) {
        force = v.amount * pulse(v.age, v.contact);
        chip = v.amount * pulse(v.age, v.snap);
        body += chip;
      }
      if (!v.held && v.liftAge < v.liftLen)
        body -= v.releaseForce * pulse(v.liftAge++, v.liftLen) *
                (.58f + .42f * contact);
      float noise = 0;
      if (v.brush + v.click + v.touchNoise > 1.e-6f) {
        float z = randBipolar(v.seed);
        v.n1 += e.hitLP * (z - v.n1);
        v.n2 += e.stickLP * (v.n1 - v.n2);
        v.soft += e.stickLP * (v.n2 - v.soft);
        noise = (v.n1 - .37f * v.n2) * v.brush + v.n2 * v.click +
                (v.n2 - v.soft) * v.touchNoise;
        v.touchNoise *= e.clickFall;
        v.brush *= e.brushFall;
        v.click *= e.clickFall;
      }
      v.m[0].run(force);
      v.m[1].run(.81f * force + .19f * chip);
      v.m[2].run(.63f * force + .37f * chip);
      float tap = .28f * force + .72f * chip;
      v.m[3].run(tap);
      v.m[4].run(tap);
      v.m[5].run(tap);
      v.m[6].run(chip);
      v.m[7].run(chip);
      v.m[8].run(force);
      v.m[9].run(chip);
      if (v.warp > 1.e-9f) {
        // A short strain-dependent pitch relaxation, local to the lamella.
        v.m[0].y += v.warp * v.m[0].x;
        v.m[0].x -= v.warp * v.m[0].y;
        v.warp *= v.warpFall;
      }
      float x = v.m[0].x, y = v.m[0].y;
      float power = x * x + y * y;
      float pickup = y + v.band2 * (.20f + .37f * v.hardness) * x * y +
                     v.band3 * .087f * y * (3 * x * x - y * y);
      // Follow each tine's own phase and envelope. Let its lower overtones
      // outlive the hammer modes without intermodulation between notes.
      float radius = sqrtf(power);
      float scale = 1.f / (radius + .035f);
      float h2 = 2.f * x * y * scale;
      float h3 = y * (3.f * x * x - y * y) * scale * scale;
      float h4 = 2.f * h2 * (x * x - y * y) * scale * scale;
      pickup += e.p[Harmonics] *
                (.50f * v.band2 * h2 + .34f * v.band3 * h3 + .16f * v.band4 * h4) *
                (.68f + .32f * v.registerAir) * (1.f - .54f * v.flash);
      float reed = pickup + v.m[1].y + .83f * v.m[2].y + v.m[8].y;
      float edge = v.m[3].y + v.m[4].y + .83f * v.m[5].y + v.m[6].y + v.m[7].y +
                   v.m[9].y * (.24f + 1.64f * e.p[Wood]);
      v.fadeIn += v.attack * (1 - v.fadeIn);
      v.shadow += e.follow * (radius - v.shadow);
      v.a.run();
      v.b.run();
      if ((v.age & 511u) == 511u) {
        normalize(v.a.x, v.a.y);
        normalize(v.b.x, v.b.y);
        normalize(v.orbitX, v.orbitY);
        // Retire sub-audible high modes before floating point underflow.
        for (auto &z : v.m)
          if (fabsf(z.x) + fabsf(z.y) < 1.e-18f)
            z.x = z.y = 0;
      }
      if (v.glide > 1.e-9f) {
        v.a.y -= v.glide * v.a.x;
        v.a.x += v.glide * v.a.y;
        v.b.y += v.glide * v.b.x;
        v.b.x -= v.glide * v.b.y;
        v.glide *= v.glideLoss;
      }
      v.flash = clean(v.flash * v.flashFall);
      // Morph between hollow and even spectra on two beating phase axes.
      // The summands below are sin(2t), sin(3t), ... by complex powers.
      v.orbitY += v.rate * v.orbitX;
      v.orbitX -= v.rate * v.orbitY;
      float orbit = v.orbitY * drift;
      float u = v.a.y, w = v.b.y;
      float q = 2 * u * v.a.x, z = 2 * w * v.b.x;
      float oddA = u * (3 - 4 * u * u), oddB = w * (3 - 4 * w * w);
      float shA = .29f * u + v.band2 * (.49f + .24f * orbit) * q +
                  v.band3 * (.26f - .18f * orbit) * oddA +
                  v.band4 * .245f * q * (2 - 4 * u * u) +
                  v.band5 * (.085f + .06f * orbit) *
                      (u * (5 + u * u * (-20 + 16 * u * u)));
      float shB = .29f * w + v.band2 * (.49f - .24f * orbit) * z +
                  v.band3 * (.26f + .18f * orbit) * oddB +
                  v.band4 * .245f * z * (2 - 4 * w * w) +
                  v.band5 * (.085f - .06f * orbit) *
                      (w * (5 + w * w * (-20 + 16 * w * w)));
      float air = glow * v.shadow * v.brightness * v.lightGate * v.registerAir;
      float fourthA = q * (2 - 4 * u * u), fourthB = z * (2 - 4 * w * w);
      float sixth = (q * (3 - 4 * q * q) + z * (3 - 4 * z * z)) * v.band6;
      // sin(7t) = 2 cos(4t) sin(3t) + sin(t).
      float seventh =
          ((2 - 4 * q * q) * oddA + u + (2 - 4 * z * z) * oddB + w) * v.band7;
      float eighth =
          (fourthA * (2 - 4 * q * q) + fourthB * (2 - 4 * z * z)) * v.band8;
      float spark = (.101f + .065f * orbit) * sixth +
                    (.04f - .029f * orbit) * seventh +
                    (.088f - .068f * orbit) * eighth;
      float prism =
          v.band4 * (fourthA + fourthB) * (.16f + .25f * v.orbitX * drift) +
          v.band2 * (q + z) * (.22f - .16f * orbit);
      float dry = (reed * (.715f + .306f * v.flash) + edge) * v.fadeIn +
                  (.09f + e.p[Wood]) * noise * unit(v.fadeIn * 2.5f);
      v.felt += v.knee * (dry - v.felt);
      float core = v.felt * v.gate;
      float mid =
          core + air * (.57f * (shA + shB) + (.135f + .78f * e.wheel) * prism +
                        (.46f + .68f * e.wheel) * spark);
      float side =
          air * (.18f + .26f * drift) * (shA - shB) + mid * .105f * orbit;
      v.lastL = mid * (1 - v.pan) + side;
      v.lastR = mid * (1 + v.pan) - side;
      l += v.lastL;
      r += v.lastR;
      ++v.age;
      v.tail *= v.loss;
    }
    float plinth = 0;
    for (auto &mode : e.board) {
      mode.run(body);
      if (fabsf(mode.y) + fabsf(mode.x) < 1.e-18f)
        mode.y = mode.x = 0;
      plinth += mode.y;
    }
    l += plinth * e.p[Wood] * 3.05f;
    r += plinth * e.p[Wood] * 3.05f;
    e.dp[0] = clean(e.dp[0] + e.highpass * (l - e.dp[0]));
    e.dp[1] = clean(e.dp[1] + e.highpass * (r - e.dp[1]));
    l -= e.dp[0];
    r -= e.dp[1];
    e.ensemble.add(l, r, e.p[Chorus]);
    e.space.add(l, r, e.p[Room]);
    float output = .312f * e.p[Level];
    left[i] = ceiling(l * output);
    right[i] = ceiling(r * output);
  }
}
} // namespace

extern "C" void kotone_v1(void *state, float *left, float *right,
                          unsigned frames, float sr, const float *params,
                          int key, float hz, float value) {
  Engine &e = *static_cast<Engine *>(state);
  if (!e.sr)
    e.init(sr, params);
  if (key != -1)
    e.event(key, hz, value, params);
  if (frames)
    render(e, left, right, frames, params);
}
