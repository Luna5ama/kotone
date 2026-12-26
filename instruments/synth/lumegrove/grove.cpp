// 绒林 / Lume Grove. A brushed string caught by a slowly opening choir.
#include <math.h>
#include "../../ensemble.h"

namespace {
#include "grove_tables.h"
constexpr float tau = 6.28318530718f;
constexpr int poly = 40;
enum Control { Choir, Root, Stroke, Bow, Ring, Lift, Room, Level, Harmonics, Chorus, Count };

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

// Periodic displacement functions generated analytically at build time.
// There are no stored attacks, recordings, or MIDI-dependent lookup tables.
struct Course {
  float phase, step;
  int bank;
  void set(float f, float sr, float start) {
    phase = start;
    step = f / sr;
    while (bank < bands - 1 && step * limits[bank] > .411f)
      ++bank;
  }
  float run(int type, float speed) {
    phase += step * speed;
    phase -= int(phase);
    return sample(type);
  }
  float sample(int type) const {
    float p = phase * width;
    int i = int(p);
    const float *table = waves[type][bank];
    return table[i] + (table[i + 1] - table[i]) * (p - i);
  }
};

// A short sympathetic string behind the bridge. The bridge receives a
// differently coloured pressure at every position of the moving finger.
// Fractional delay and a one-pole reflection set its pitch and fall time.
struct BackString {
  static constexpr int size = 8192;
  float period, stay, memory, correction, pick;
  float rise, fall, peak, bowDrive, lowpass;
  void set(float f, float rate, float v, float level, float variation) {
    float freq = f * (1.0017f + .0025f * variation);
    period = limit(rate / freq, 3.5f, size * .88f);
    correction = limit(.34f * freq / 315.f, .18f, 1.4f);
    pick = 1 / (1 + correction);
    stay = expf(-6.908f * period / ((1.05f + 1.2f * v) * rate));
    rise = 1 - expf(-1600 / rate);
    fall = expf(-(86 + 35 * v) / rate);
    peak = level * (.32f + .49f * v * v) * unit((rate / freq - 5) * .055f) *
           unit((freq - 23) * .051f);
    bowDrive = level * (.0025f + .0049f * v);
  }
  float run(float *path, unsigned index, float bend, float noise, float bow,
            float pressure) {
    float wait = limit(period / bend - correction, 2, size - 2);
    unsigned integer = unsigned(wait);
    unsigned start = index - integer;
    // Old cells are inaudible until overwritten by the new string.
    float delayed = index >= integer ? path[start & (size - 1)] : 0;
    float older = index > integer ? path[(start - 1) & (size - 1)] : 0;
    delayed += (wait - integer) * (older - delayed);
    memory = clean(memory + pick * (delayed - memory));
    lowpass = clean(lowpass + rise * (peak - lowpass));
    peak = clean(peak * fall);
    float inject = noise * (lowpass + bowDrive * bow) + .13f * pressure;
    path[index & (size - 1)] = clean(inject + stay * memory);
    return memory;
  }
};
struct Voice {
  BackString back;
  Mode m[14], noiseBody[2], silk[6], threads[7];
  unsigned onset[7], threadLen;
  Course overtone, flute;
  Course left, right, root, mistA, mistB, anchor;
  float arc, flare, brightLoss, plume, breathGain, filterPos, midPitch, accent;
  float fund, amount, pan, strokeTint, soft, shadow, low, high, depth,
      brightness;
  float slide, slideLoss, tail, decay, bowEnv, veil, rootEnv, grip, brush, dust;
  float bowAttack, rootAttack, flashLoss, arrival, glide, grainA, grainB,
      grainC;
  float scrape, noisePitch, airL, airR, memL, memR, choirL, choirR;
  float mX, mY, slowX, slowY, delta, slow, opening, center;
  float gate, lightGate, settle, lastL, lastR, releaseForce;
  unsigned age, seed, span, tip, liftAge, liftLen;
  int note, slot;
  bool held, retired;
  void start(int k, float f, float velocity, float sr, const float *p,
             unsigned serial, float bend) {
    *this = {};
    held = true;
    gate = lightGate = 1;
    note = k;
    seed = 0x590da128u + serial * 153967u + (k + 73) * 80329u;
    float v = unit(velocity);
    float variation = randBipolar(seed);
    float ring = unit(p[Ring] * .01f);
    high = unit((k - 70) * .026f);
    low = unit((51 - k) * .037f);
    float hard = unit(.12f + .84f * v * v + .032f * variation);
    amount = (v * (.705f + .26f * v) + .036f * sqrtf(v)) *
             (1 - .50f * high + .075f * low) * (1 + .011f * variation);
    back.set(f, sr, v, amount, variation);
    pan = limit((k - 60) * .005f, -.17f, .17f) + .034f * randBipolar(seed);
    float time =
        limit((.00141f - .00110f * hard) * sqrtf(205 / f), .0001f, .0037f);
    span = unsigned(sr * limit(time, 0, .32f / f) + 1.5f);
    if (span < 3)
      span = 3;
    tip = unsigned(.186f * span + 1.5f);
    if (tip < 2)
      tip = 2;
    liftLen = unsigned(sr * (.00133f + variation * .00034f));
    // The touch excites a short string. A smooth excitation position notch
    // and increasing bending losses keep the transients out of the pad.
    float pos = .181f + .038f * variation + .145f * (1 - v);
    float sigma = 1.62f + 3.75f * (1 - ring) + 2.45f * high;
    float B = .000238f + .000275f * low + .00001f * variation;
    for (int i = 0; i < 14; i++) {
      float n = i + 1.f;
      float drive = sinf(.5f * tau * n * pos) / sinf(.5f * tau * pos);
      float wt = drive * powf(n, -1.19f + .33f * hard) *
                 (1.21f - .21f * cosf(.66f * n));
      float hz = f * n * sqrtf(1 + B * (n * n - 1));
      float loss = sigma + .35f * (n - 1) + .054f * n * n + hz * .00045f;
      m[i].set(hz, sr, loss, wt, bend);
    }
    float t60 = (3.1f + 11.3f * ring * ring + 5.4f * ring) *
                limit(1 + (60 - k) * .008f, .60f, 1.31f);
    decay = expf(-(6.90776f / t60 + high * .86f) / sr);
    tail = amount;
    brightness = 1 - expf(-tau * (1610 + 3980 * hard + .55f * f) / sr);
    soft = 1 - expf(-tau * (680 + 1710 * hard + .43f * f) / sr);
    depth = unit((k - 43) / 19.f) * (1 - .24f * high);
    bowAttack = 1 - expf(-1 / (sr * (.186f - .081f * v + .031f * variation)));
    rootAttack = 1 - expf(-1 / (sr * (.016f - .008f * v)));
    arrival = 1 - expf(-1 / (sr * (.34f + .21f * (1 - v) + .095f * variation)));
    flashLoss = expf(-(4 + 4 * v) / sr);
    grip = 1;
    glide = .019f + .009f * randBipolar(seed);
    slideLoss = expf(-(12 + 5 * v) / sr);
    slide = 1;
    brush = amount * (.67f + 1.05f * v);
    float angle = randBipolar(seed) * tau;
    mX = cosf(angle);
    mY = sinf(angle);
    angle = randBipolar(seed) * tau;
    slowX = cosf(angle);
    slowY = sinf(angle);
    delta = (1.27f + .49f * randBipolar(seed)) * tau / sr;
    slow = (.231f + .142f * randBipolar(seed)) * tau / sr;
    float off = limit(f * .00395f, .21f, 2.68f) * (1 + .19f * variation);
    left.set(f - off, sr, .089f + .071f * variation);
    right.set(f + 1.08f * off, sr, .815f + .111f * randBipolar(seed));
    root.set(f * .5f, sr, .04f + .045f * (1 + variation));
    mistA.set(f + off * .47f, sr, .27f + .11f * randBipolar(seed));
    mistB.set(f - .63f * off, sr, .68f + .11f * randBipolar(seed));
    anchor.set(f, sr, .031f + .016f * variation);
    // Brushing across a loose bundle excites its upper strings in order.
    // Their stagger, dispersion and independent losses give each stroke a
    // grain.
    const float ratios[] = {2.005f, 2.992f, 4.019f, 5.014f,
                            6.014f, 8.028f, 12.021f};
    const float weight[] = {.327f, .244f, .264f, .196f, .174f, .149f, .134f};
    float interval = .0131f - .0013f * v + .0041f * variation;
    threadLen = unsigned(
        sr * limit(.000235f * sqrtf(272 / f), .00009f, .00089f) + 1.5f);
    for (int j = 0; j < 7; j++) {
      onset[j] = unsigned(sr * (.0092f + .0031f * variation +
                                interval * (j + .29f * randBipolar(seed))));
      threads[j].set(f * (ratios[j] + .0061f * randBipolar(seed)), sr,
                     2.2f + .38f * j + high * 6,
                     weight[j] * (.34f + 1.29f * v * v) * (1 - .65f * high),
                     bend);
    }
    overtone.set(f * 2 - .34f * off, sr, .38f + .16f * variation);
    flute.set(f * 3 + .78f * off, sr, .56f + .16f * variation);
    accent = bandwidth(f * 3, sr) * (1 - .74f * high) * (.74f + .45f * v);
    filterPos = 1 - expf(-tau * (1180 + 2500 * hard + f * .3f) / sr);
    // Independent narrow resonances built up by tiny, continuous friction
    // impulses on the moving strings. Their bandwidth is in Hz.
    const float multiple[] = {2.004f, 3.002f, 4.017f, 5.009f, 6.008f, 8.012f};
    for (int j = 0; j < 6; j++) {
      float loss = 21 + 7.3f * j + 8 * high;
      silk[j].set(f * (multiple[j] + .004f * randBipolar(seed)), sr, loss,
                  sqrtf(4 * loss / sr), bend);
    }
    breathGain = (.40f + .57f * v) * (1 - .52f * high);
    flare = 1;
    arc = amount * (.019f + .093f * v * v);
    plume = 1 - expf(-tau * (2850 + 3550 * v) / sr);
    brightLoss = expf(-(2.7f + .4f * variation) / sr);
    midPitch = 1 - expf(-tau * (1280 + 1100 * v + .32f * f) / sr);
    // A narrow resonating strand in the touch noise moves with the key.
    noiseBody[0].set(f * 1.007f, sr, 52, .56f * sqrtf(104 / sr), bend);
    noiseBody[1].set(f * 3.03f, sr, 85, .39f * sqrtf(170 / sr), bend);
  }
  void bendTo(float ratio) {
    for (auto &z : m)
      z.tune(ratio);
    for (auto &z : noiseBody)
      z.tune(ratio);
    for (auto &z : silk)
      z.tune(ratio);
    for (auto &z : threads)
      z.tune(ratio);
  }
  void release() {
    if (!held)
      return;
    held = false;
    releaseForce = .048f * amount + .043f * tail;
    dust = tail * .08f;
  }
  float rank() const {
    return tail * (gate * .51f + lightGate * .49f) *
           (retired ? .05f : (held ? 2.7f : 1));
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
      d[j].fb = expf(-6.907755f * lengths[j] / 2.85f);
    }
    lp = 1 - expf(-tau * 5020 / sr);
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
    l += mix * .62f * (x[0] + x[2] - x[4] - x[5] + x[7]);
    r += mix * .62f * (x[1] - x[3] + x[4] - x[6] + x[7]);
  }
};

struct Engine {
  Voice voices[poly];
  float paths[poly][BackString::size];
  int active;
  unsigned serial, clock;
  float sr, p[Count], wheel, target, pedal, bend, bendGoal;
  float smooth, follow, brushFall, clickFall, highpass, dp[2];
  float stealL, stealR, stealFall, close, linger;
  Mode board[5];
  Mode vowel[2][4];
  float pitchSmooth, breath, ringNoise, swirl;
  float prev[2];
  Space space;
  Ensemble ensemble;
  void init(float sampleRate, const float *knobs) {
    sr = sampleRate;
    ensemble.init(sr, 295.f, .29f);
    for (int i = 0; i < poly; i++)
      voices[i].slot = i;
    bend = bendGoal = 1;
    for (int i = 0; i < Count; i++)
      p[i] = unit(knobs[i] * .01f);
    smooth = 1 - expf(-91.f / sr);
    follow = 1 - expf(-228.f / sr);
    pitchSmooth = 1 - expf(-31 / sr);
    breath = 1 - expf(-tau * 5300 / sr);
    ringNoise = 1 - expf(-tau * 1340 / sr);
    swirl = 1 - expf(-tau * 580 / sr);
    for (int ch = 0; ch < 2; ch++) {
      float detune = ch ? 1.017f : .987f;
      vowel[ch][0].set(337 * detune, sr, 480, 960 / sr);
      vowel[ch][1].set(619 * detune, sr, 660, 1320 / sr);
      vowel[ch][2].set(1060 * detune, sr, 816, 1632 / sr);
      vowel[ch][3].set(2230 * detune, sr, 1360, 2720 / sr);
    }
    close = 1 - expf(-63 / sr);
    linger = 1 - expf(-11 / sr);
    brushFall = expf(-39.f / sr);
    clickFall = expf(-79.f / sr);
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
    int slot = voices[ix].slot;
    voices[ix].start(k, hz, v, sr, knobs, ++serial, bend);
    voices[ix].slot = slot;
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

// Parallel body resonances colour the slow choir independently of pitch.
float sing(Engine &e, int ch, float x, float open) {
  auto m = e.vowel[ch];
  for (int i = 0; i < 4; i++) {
    m[i].run(x);
    if (fabsf(m[i].x) + fabsf(m[i].y) < 1.e-18f)
      m[i].x = m[i].y = 0;
  }
  return x * .45f + (1.02f - .62f * open) * m[0].x +
         (.39f + .95f * open) * m[1].x + (.92f - .44f * open) * m[2].x +
         (.29f + .57f * open) * m[3].x;
}
float mellow(float x) { return x / sqrtf(1 + .098f * x * x); }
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
    float contact = 1 - unit((e.pedal - .06f) * 2.35f);
    float damping = contact * (37.f / (1 + 11 * sq(e.p[Lift]))) / e.sr;
    float fog = e.p[Choir] + e.wheel * (1.33f - e.p[Choir]);
    float l = e.stealL, r = e.stealR, body = 0, cl = 0, cr = 0;
    e.stealL = clean(e.stealL * e.stealFall);
    e.stealR = clean(e.stealR * e.stealFall);
    for (int k = 0; k < e.active;) {
      Voice &v = e.voices[k];
      if (!v.held) {
        v.settle = clean(v.settle + e.close * (contact - v.settle));
        v.gate *= v.retired ? 1 - 58.f / e.sr
                            : 1 - damping * (.66f + 1.61f * v.settle);
        v.lightGate +=
            (v.retired ? e.close : e.linger) * (v.gate - v.lightGate);
      }
      if (v.lightGate * v.tail < .00001f) {
        if (--e.active != k) {
          int slot = v.slot;
          v = e.voices[e.active];
          e.voices[e.active].slot = slot;
        }
        continue;
      }
      ++k;
      if ((v.age & 511u) == 511u) {
        normalize(v.mX, v.mY);
        normalize(v.slowX, v.slowY);
        for (auto &z : v.m)
          if (fabsf(z.x) + fabsf(z.y) < 1.e-17f)
            z.x = z.y = 0;
        for (auto &z : v.threads)
          if (fabsf(z.x) + fabsf(z.y) < 1.e-17f)
            z.x = z.y = 0;
      }
      float pressure = 0, tap = 0;
      if (v.age < v.span) {
        pressure = v.amount * pulse(v.age, v.span);
        tap = v.amount * pulse(v.age, v.tip);
        body += .75f * pressure + .25f * tap;
      }
      if (!v.held && v.liftAge < v.liftLen)
        body -= v.releaseForce * pulse(v.liftAge++, v.liftLen);
      float force = .39f * pressure + .61f * tap;
      float string = 0;
      for (auto &z : v.m) {
        z.run(force);
        string += z.y;
      }
      float yarnL = 0, yarnR = 0;
      for (int j = 0; j < 7; j++) {
        auto &t = v.threads[j];
        unsigned since = v.age - v.onset[j];
        float drive =
            since < v.threadLen ? v.amount * pulse(since, v.threadLen) : 0;
        t.run(drive);
        yarnL += t.y * ((j & 1) ? .52f : 1.15f);
        yarnR += t.y * ((j & 1) ? 1.15f : .52f);
      }
      float energy = sqrtf(sq(v.m[0].x) + sq(v.m[0].y));
      v.shadow = clean(v.shadow + e.follow * (energy - v.shadow));
      float z = randBipolar(v.seed);
      v.grainA += e.breath * (z - v.grainA);
      v.grainB += e.ringNoise * (v.grainA - v.grainB);
      v.grainC += e.swirl * (v.grainB - v.grainC);
      v.noisePitch += e.pitchSmooth * (z - v.noisePitch);
      for (auto &m : v.noiseBody)
        m.run(z);
      for (auto &m : v.silk)
        m.run(z);
      float rasp = v.grainA - .65f * v.grainB - .35f * v.grainC;
      float hair = v.noiseBody[0].y + .84f * v.noiseBody[1].y;
      float stroke =
          (string + (1.28f * rasp + .37f * hair) * v.brush + v.grainB * v.dust);
      v.fund = clean(v.fund + v.brightness * (stroke - v.fund));
      v.opening += e.follow * (1 - v.opening);
      v.rootEnv += v.rootAttack * (1 - v.rootEnv);
      v.bowEnv += v.bowAttack * (1 - v.bowEnv);
      v.veil += v.arrival * (v.bowEnv - v.veil);
      v.mY += v.delta * v.mX;
      v.mX -= v.delta * v.mY;
      v.slowY += v.slow * v.slowX;
      v.slowX -= v.slow * v.slowY;
      float bloom = v.slowY * .45f + v.mX * .55f;
      float wobble = .00160f * v.mY + .00142f * v.slowX + .073f * v.noisePitch;
      float bend = e.bend;
      float slip = v.glide * v.slide;
      float a0 = v.anchor.run(2, bend * (1 + .23f * wobble));
      // The unison changes shape as the bow takes over from the brush.
      // Use the anchor's own pitch, octave bank and phase, with no extra
      // fundamental or sub-octave. The root course already supplies those.
      a0 += v.anchor.sample(4) * e.p[Harmonics] * (.84f + .16f * bloom);
      float a = v.left.run(0, bend * (1 + wobble - slip));
      float b = v.right.run(1, bend * (1 - .87f * wobble + slip * .59f));
      float root = v.root.run(3, bend * (1 + .21f * wobble));
      float f = v.mistA.run(
          2, bend * (1 + v.mX * .0027f + .41f * wobble - .023f * v.slide));
      float g = v.mistB.run(
          0, bend * (1 + v.slowY * .0019f - .53f * wobble + .009f * v.slide));
      // A travelling octave / twelfth, held back while the touch is loud.
      // Starting below pitch, it settles and changes colour as the bow opens.
      float chime =
          v.overtone.run(2, bend * (1 + .58f * wobble - .036f * v.flare));
      float chime2 =
          v.flute.run(3, bend * (1 - .33f * wobble + .023f * v.flare));
      v.airL += v.filterPos * (chime - v.airL);
      v.airR += v.filterPos * (chime2 - v.airR);
      // A soft brush leads into two continuously evolving body courses.
      v.center += v.midPitch * (a0 - v.center);
      v.memL += v.soft * (a - v.memL);
      v.memR += v.soft * (b - v.memR);
      v.choirL += v.soft * (f - v.choirL);
      v.choirR += v.soft * (g - v.choirR);
      // Radiation at the bridge favours the short high-frequency motion.
      // The little slip at the end of each catch is driven by the same hand.
      v.strokeTint = clean(v.strokeTint + v.soft * (v.fund - v.strokeTint));
      float landing = v.fund + .19f * (v.fund - v.strokeTint);
      float friction = rasp * (.42f + .52f * v.grip + .21f * v.mY) * v.arc;
      v.scrape = clean(v.scrape + v.plume * (friction - v.scrape));
      float front = (landing * (.39f + .61f * v.opening) * 1.12f + v.scrape) *
                    e.p[Stroke];
      float ripple = v.back.run(e.paths[v.slot], v.age, e.bend, z,
                                v.bowEnv * v.flare, pressure);
      float wood = ripple * e.p[Stroke] * v.gate;
      float low = root * v.depth * v.rootEnv * e.p[Root] * v.tail * .832f;
      float mass = v.tail * (.88f + .16f * bloom) + .14f * v.shadow;
      float eb = v.bowEnv * e.p[Bow] * mass * (.794f - .208f * v.grip);
      float u =
          eb * (v.memL + .068f * hair + .071f * rasp) * (.92f + .12f * v.mY);
      float w = eb * (v.memR - .051f * hair + .055f * rasp) * (1 - .12f * v.mY);
      float mid =
          (front + low + eb * .71f * v.center + .487f * (u + w)) * v.gate;
      float side = (u - w) * .388f * v.gate;
      v.lastL =
          mid * (1 - v.pan) + side + e.p[Stroke] * v.gate * yarnL + .86f * wood;
      v.lastR = mid * (1 + v.pan) - side + e.p[Stroke] * v.gate * yarnR +
                1.08f * wood;
      l += v.lastL;
      r += v.lastR;
      float halo = fog * v.veil * v.tail * v.lightGate *
                   (.85f + .155f * v.mY + .13f * e.wheel) * (1 - .45f * v.low);
      cl += halo * (.53f * v.choirL + .15f * v.choirR);
      cr += halo * (.13f * v.choirL + .57f * v.choirR);
      float ribbon = halo * v.accent * (.755f + .405f * e.wheel);
      float seventh = .43f + .32f * v.slowX + .19f * e.wheel;
      float ice = v.airL * (1.13f - seventh), wind = v.airR * seventh;
      cl += ribbon * (ice * 1.4f + wind * .56f);
      cr += ribbon * (ice * .52f + wind * 1.37f);
      float sweep = v.flare;
      float transient = e.p[Stroke] * v.shadow * (.07f + .198f * sweep);
      float breath = eb * (.211f + .131f * v.slowY + .26f * e.wheel);
      float haze = (transient + breath) * v.breathGain * v.lightGate;
      float lower = .83f * v.silk[0].x + .67f * v.silk[1].y;
      float upper = .75f * v.silk[2].x + .57f * v.silk[3].x +
                    .49f * v.silk[4].y + .39f * v.silk[5].y;
      float silkA = haze * (lower * (1.16f - .48f * sweep) +
                            upper * (.83f + .34f * v.mX));
      float silkB = haze * (lower * (.74f + .43f * sweep) +
                            upper * (1.07f - .34f * v.mX));
      l += silkA;
      r += silkB;
      v.arc = clean(v.arc * v.flashLoss);
      v.flare = clean(v.flare * v.brightLoss);
      v.grip = clean(v.grip * v.flashLoss);
      v.slide = clean(v.slide * v.slideLoss);
      v.brush = clean(v.brush * e.brushFall);
      v.dust = clean(v.dust * e.clickFall);
      ++v.age;
      v.tail *= v.decay;
    }
    float plinth = 0;
    for (auto &m : e.board) {
      m.run(body);
      if (fabsf(m.x) + fabsf(m.y) < 1.e-18f)
        m.x = m.y = 0;
      plinth += m.y;
    }
    float open = .21f + .77f * e.wheel;
    l += sing(e, 0, cl, open) + plinth * e.p[Stroke] * 1.19f;
    r += sing(e, 1, cr, open) + plinth * e.p[Stroke] * 1.19f;
    e.dp[0] = clean(e.dp[0] + e.highpass * (l - e.dp[0]));
    e.dp[1] = clean(e.dp[1] + e.highpass * (r - e.dp[1]));
    l = mellow(l - e.dp[0]);
    r = mellow(r - e.dp[1]);
    e.ensemble.add(l, r, e.p[Chorus]);
    e.space.add(l, r, e.p[Room]);
    // Suppress offset produced by the asymmetric crest of layered strings.
    e.prev[0] = clean(e.prev[0] + .37f * e.highpass * (l - e.prev[0]));
    e.prev[1] = clean(e.prev[1] + .37f * e.highpass * (r - e.prev[1]));
    l -= e.prev[0];
    r -= e.prev[1];
    float output = .243f * e.p[Level];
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
