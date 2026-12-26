// Aeria | a moving, breath-driven vowel field for Kotone ABI 1.
#include <math.h>

namespace {
constexpr float tau = 6.28318530718f;
constexpr int voices = 24, harmonics = 12;
enum Control {
  Vowel,
  Swell,
  Sync,
  Rise,
  Stop,
  Release,
  Air,
  Motion,
  Vibrato,
  Width,
  Space,
  Level
};
constexpr float beats[] = {0, .5f, 1, 2, 3, 4, 6, 8};
float unit(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }
float mix(float a, float b, float x) { return a + x * (b - a); }
float smooth(float x) {
  x = unit(x);
  return x * x * (3 - 2 * x);
}
float clean(float v) { return fabsf(v) < 1.e-19f ? 0.f : v; }
float bell(float x) { return 1.f / (1.f + x * x); }
float noise(unsigned &s) {
  s ^= s << 13;
  s ^= s >> 17;
  s ^= s << 5;
  return (float(s >> 8) - 8388608.f) * (1.7320508f / 8388608.f);
}
using Quad = float __attribute__((ext_vector_type(4)));
Quad random4(unsigned &s) {
  return Quad{noise(s), noise(s), noise(s), noise(s)};
}
float add(Quad a) { return (a[0] + a[2]) + (a[1] + a[3]); }

// Pressure radiated by a soft periodic glottal pulse. The second and
// third tract resonances partly follow pitch. Opening towards /i/ moves
// them up and reduces the low second harmonic. No per-key tables.
float tract(int i, float f, float vowel, float open) {
  if (!i)
    return 1.f;
  constexpr float glottal[] = {1,      .236f,  .109f,  .054f,  .009f,  .006f,
                               .0038f, .0029f, .0021f, .0019f, .0016f, .0015f};
  float h = float(i + 1);
  float reg = unit((f - 410.f) / 480.f);
  float low = unit((275.f - f) / 145.f);
  float round = 4.f - .72f * reg + .89f * low;
  float front = fminf(11.f, 1.1f + 2040.f / f);
  float f2 = mix(round, front, vowel);
  float f3 = mix(round + 2, fminf(12.f, 1.45f + 2610.f / f), vowel);
  float b2 = bell((h - f2) / (.32f + .29f * vowel));
  float b3 = bell((h - f3) / (.37f + .32f * vowel));
  float projection = glottal[i] * (1.f - .50f * vowel);
  projection += (.225f - .059f * vowel) * b2 + (.010f + .090f * vowel) * b3;
  projection *= 1.f + .25f * unit((370.f - f) / 80.f);
  float brightness = mix(i == 2 ? .51f : i <= 3 ? .32f : .21f, 1.f, open);
  if (i == 3)
    projection *= 1.f + .22f * smooth((open - .85f) / .15f);
  return projection * brightness;
}

// Four quadratures per partial (mid cosine/sine, side cosine/sine).
// Damped random motion models the changing early reflections of a
// sustained vowel. A second pole limits wide modulation sidebands.
struct Diffuse {
  Quad drive, field;
  float energy;
  void init(unsigned &seed) {
    field = drive = random4(seed);
    energy = 1.4f;
  }
  Quad evolve(float pole, float force, float lp, unsigned &seed) {
    drive = pole * drive + force * random4(seed);
    field += lp * (drive - field);
    return field;
  }
};

struct Bank {
  Quad re, im, c, s, mc, ms, sc, ss, dmc, dms, dsc, dss;
  Diffuse diffuse[4];
  void init(unsigned &seed, int base, float phase) {
    mc = ms = sc = ss = 0.f;
    for (int j = 0; j < 4; ++j) {
      float arg = phase * (base + j + 1) - .43f * float(base + j);
      re[j] = cosf(arg);
      im[j] = sinf(arg);
      diffuse[j].init(seed);
    }
  }
  void update(int base, float hz, float sr, float v, float opening,
              float movement, float spread, float widthRate, int step,
              unsigned &seed) {
    Quad a, b, d, e;
    for (int j = 0; j < 4; ++j) {
      int k = base + j;
      // The first formant and its distant reflections do not lock to
      // exactly the same pitch. Keep the root and octave centred.
      float offset = (k == 2 || k == 3) ? -.0058f * movement : 0.f;
      float f = hz * (k + 1) * (1.f + offset);
      float angle = tau * f / sr;
      c[j] = cosf(angle);
      s[j] = sinf(angle);
      // As the simulated room builds, the fundamental fans out first.
      float bw = k == 0 ? widthRate : k == 1 ? 2.5f : k < 4 ? 4.85f : 19.f;
      float pole = expf(-tau * bw * (step / sr));
      Quad z = diffuse[j].evolve(pole, sqrtf(1.f - pole * pole),
                                 1.f - expf(-tau *
                                            (k == 0  ? 7.f + 1.72f * widthRate
                                             : k < 4 ? 38.f
                                                     : 79.f) *
                                            step / sr),
                                 seed);
      float amp = tract(k, hz, v, opening) * unit((.465f - f / sr) * 14.f);
      float decorrelate = k > 3 ? .99f : k == 1 ? .59f : .80f;
      float direct = mix(1.f, 1.f - decorrelate, movement);
      float haze = movement * (k > 3 ? .85f : .69f);
      // Gentle pressure regulation keeps a chance phase cancellation in
      // one harmonic from changing the vowel for an entire note.
      float center = direct + haze * z[0];
      float power = center * center + haze * haze * z[1] * z[1] +
                    spread * spread * (z[2] * z[2] + z[3] * z[3]);
      auto &energy = diffuse[j].energy;
      energy += (1.f - expf(-step / (.031f * sr))) * (power - energy);
      amp *= 1.f / sqrtf(.54f + .33f * energy);
      a[j] = amp * center;
      b[j] = amp * haze * z[1];
      d[j] = amp * spread * z[2];
      e[j] = amp * spread * z[3];
    }
    dmc = (a - mc) * (1.f / step);
    dms = (b - ms) * (1.f / step);
    dsc = (d - sc) * (1.f / step);
    dss = (e - ss) * (1.f / step);
    Quad norm = 1.5f - .5f * (re * re + im * im);
    re *= norm;
    im *= norm;
  }
  void run(Quad &m, Quad &side) {
    Quad next = c * re - s * im;
    im = s * re + c * im;
    re = next;
    mc += dmc;
    ms += dms;
    sc += dsc;
    ss += dss;
    m += mc * re + ms * im;
    side += sc * re + ss * im;
  }
};

struct Voice {
  Bank bank[harmonics / 4];
  unsigned seed, age;
  int key, left;
  bool active, down, latched, once, closing;
  float hz, tempoBeats, seconds, velocity, pressure, pitch, vibratoPhase,
      vibratoRate, drift, vowel, motion, swell, air, lastM, lastS, amp, inc,
      wind, dWind, releaseGain;
  double progress, fraction;
  float settled;

  void start(int note, float f, float vel, const float *p, unsigned serial,
             float bend) {
    key = note;
    active = down = true;
    latched = closing = false;
    once = p[Stop] > .5f;
    hz = f;
    int sync = int(p[Sync] + .5f);
    tempoBeats = beats[sync < 0 ? 0 : sync > 7 ? 7 : sync];
    seconds = .001f * p[Rise];
    progress = fraction = 0.;
    settled = 0.f;
    releaseGain = 1.f;
    lastM = lastS = amp = wind = drift = 0.f;
    age = 0;
    left = 0;
    // The same first touch keeps its character when transposed.
    // Successive presses and chord members have independent motion.
    seed = serial * 0x9e3779b9u ^ 0x8757147fu;
    if (!seed)
      seed = 1;
    float phase = 3.1f * noise(seed);
    for (int k = 0; k < harmonics / 4; ++k)
      bank[k].init(seed, 4 * k, phase);
    vibratoPhase = phase;
    vibratoRate = 4.86f + .37f * noise(seed);
    pitch = bend;
    vowel = p[Vowel] * .01f;
    motion = p[Motion] * .01f;
    swell = p[Swell] * .01f;
    air = p[Air] * .01f;
    velocity = vel;
    // Taper the sub-bass and upper register outside the singing range.
    pressure = (.25f * sqrtf(vel) + .75f * vel) * unit((hz - 10.f) / 105.f) /
               sqrtf(1.f + .00085f * fmaxf(0.f, hz - 575.f));
  }
  void update(float sr, const float *p, float bend, float wheel,
              double advance) {
    // Keep slow motion at 750 Hz, independently of the DAW sample rate
    // and callback size. Carry fractional samples between updates.
    fraction += sr / 750.;
    int step = int(fraction);
    if (step < 1)
      step = 1;
    fraction -= step;
    float dt = step / sr;
    float glide = 1.f - expf(-dt * 82.f);
    pitch = mix(pitch, bend, 1.f - expf(-dt * 180.f));
    vowel = mix(vowel, unit(p[Vowel] * .01f + .74f * wheel), glide);
    motion = mix(motion, .01f * p[Motion], glide);
    swell = mix(swell, .01f * p[Swell], glide);
    air = mix(air, .01f * p[Air], glide);
    // Only extrapolate the control values. Count the actual beat position
    // per sample, so a tempo event can land inside this control interval.
    float x = unit(float(progress + (closing ? 0. : step * advance)));
    if (x >= 1.f)
      settled += (1.f - settled) * (1.f - expf(-dt / .46f));
    float sec = float(age) / sr;
    float driftPole = expf(-tau * 2.5f * dt);
    drift =
        driftPole * drift + sqrtf(1.f - driftPole * driftPole) * noise(seed);
    vibratoPhase += tau * vibratoRate * dt;
    if (vibratoPhase > tau)
      vibratoPhase -= tau;
    float wobble =
        p[Vibrato] * .000156f * smooth(sec / .42f) * sinf(vibratoPhase);
    float freq =
        hz * pitch *
        (1.f + wobble + .00315f * motion * drift - .007f * expf(-sec * 14.f));
    float arc = smooth((x - .16f) / .44f) * (1.f - smooth((x - .59f) / .41f));
    float contour = mix(1.f - (1.f - x) * (1.f - x) * (1.f - x),
                        x * (.57f + .43f * x) + .157f * arc, swell);
    contour *= 1.f - .12f * settled;
    // Quiet entrance, broad middle, one last intake of air at the crest.
    float intake =
        swell * smooth((x - .854f) / .146f) * (1.f - settled) * (1.f - settled);
    contour *= 1.f - .265f * swell * (1.f - smooth((x - .19f) / .24f));
    contour *= 1.f + .10f * intake;
    float crest = smooth((x - .56f) / .44f) * (1.f - .6f * settled);
    float brightness = mix(
        .94f, .08f * x + .92f * smooth((x - .255f) / .745f) - .18f * settled,
        swell);
    float opening = brightness * (.65f + .43f * velocity);
    float widthRate =
        1.08f +
        (6.1f * crest + 2.2f * (1.f - smooth((x - .13f) / .22f))) * swell;
    float spread = (.17f + .52f * motion) * (.89f + .24f * crest * swell);
    for (int k = 0; k < harmonics / 4; ++k)
      bank[k].update(4 * k, freq, sr, vowel, opening, motion, spread, widthRate,
                     step, seed);
    inc = (pressure * contour - amp) / step;
    float breath = air * (.062f + .046f * swell * crest +
                          .032f * swell * crest * crest + .045f * intake);
    dWind = (breath - wind) / step;
    left = step;
  }
  void render(float *m, float *s, float *hiss, int n, float sr, const float *p,
              float bend, float wheel, float bpm, float release, float choke) {
    const double advance = tempoBeats > 0 ? bpm / (60. * sr * tempoBeats)
                                          : 1. / (double(sr) * seconds);
    for (int i = 0; i < n && active; ++i) {
      if (!left)
        update(sr, p, bend, wheel, advance);
      if (closing ||
          (once ? progress >= 1. - .5 * advance : !down && !latched)) {
        closing = true;
        releaseGain *= once ? choke : release;
        if (releaseGain < .00001f) {
          active = false;
          break;
        }
      }
      if (!closing && progress < 1.)
        progress += advance;
      Quad mid = 0.f, side = 0.f;
      for (auto &b : bank)
        b.run(mid, side);
      amp += inc;
      wind += dWind;
      float g = amp * releaseGain;
      m[i] += lastM = g * add(mid);
      s[i] += lastS = g * add(side);
      hiss[i] += g * g * wind * wind;
      --left;
      ++age;
    }
  }
};

// Two cascaded bandpasses. Their white-noise gains are compensated
// across sample rates. The high bands are the aspirated part of the sound.
struct AirBand {
  float b, a1, a2, gain;
  struct Pole {
    float x, y;
    float filter(float u, float b, float a1, float a2) {
      float z = b * u + x;
      x = clean(y - a1 * z);
      y = clean(-b * u - a2 * z);
      return z;
    }
  } first, second;
  void init(float sr, float center, float q, float amount) {
    float w = tau * fminf(.419f, center / sr);
    float alpha = sinf(w) / (2.f * q);
    b = alpha / (1.f + alpha);
    a1 = -2.f * cosf(w) / (1.f + alpha);
    a2 = 1.f - 2.f * b;
    gain = amount * sqrtf(2.f / (b * (1.f + b)));
  }
  float sample(float u) {
    return gain * second.filter(first.filter(u, b, a1, a2), b, a1, a2);
  }
};
struct Breath {
  AirBand mouth, throat, shimmer, top;
  unsigned random;
  void init(float sr, unsigned seed) {
    random = seed;
    mouth.init(sr, 1660, 1.52f, .386f);
    throat.init(sr, 2940, 1.60f, .134f);
    shimmer.init(sr, 7620, 2.7f, .56f);
    top.init(sr, 13100, 2.5f, .84f);
  }
  float sample() {
    float u = noise(random);
    return mouth.sample(u) + throat.sample(u) + shimmer.sample(u) +
           top.sample(u);
  }
};

// Eight decorrelated paths. The feedback reflection is orthogonal before
// air absorption, and the loop gain compensates for each path length.
struct Hall {
  static constexpr unsigned mask = 16383;
  float line[8][mask + 1], lp[8], loss[8], cutoff, bass, highpass;
  unsigned pos, tap[8];
  void init(float sr) {
    constexpr float ms[] = {29.3f, 35.9f, 41.8f, 46.7f,
                            53.3f, 60.4f, 71.9f, 78.1f};
    for (int i = 0; i < 8; i++) {
      tap[i] = unsigned(fminf(mask, sr * .001f * ms[i])) | 1u;
      loss[i] = expf(-6.90776f * tap[i] / (2.19f * sr));
    }
    cutoff = 1.f - expf(-tau * 4550 / sr);
    highpass = 1.f - expf(-tau * 185 / sr);
  }
  void process(float &m, float &s, float amount) {
    float out[8], sum = 0.f;
    for (int i = 0; i < 8; ++i) {
      float a = line[i][(pos - tap[i]) & mask];
      lp[i] = clean(lp[i] + cutoff * (a - lp[i]));
      sum += out[i] = lp[i] * loss[i];
    }
    bass = clean(bass + highpass * (m - bass));
    float u = m - .78f * bass;
    for (int i = 0; i < 8; ++i) {
      float drive = (i & 1 ? u : -u) + (i & 2 ? s : -s);
      line[i][pos & mask] = drive + .25f * sum - out[i];
    }
    ++pos;
    float a = out[0] - out[1] + out[2] - out[3];
    float b = out[4] - out[5] + out[6] - out[7];
    float c = out[0] + out[1] - out[2] - out[3];
    float d = out[4] + out[5] - out[6] - out[7];
    m += amount * .141f * (a - b);
    s += amount * .159f * (c - d);
  }
};

struct State {
  Hall hall;
  Breath center, edge;
  Voice pool[voices];
  unsigned serial;
  bool ready, sustain;
  float tempo, bend, wheel, width, volume, space, slew, stolenM, stolenS, fade,
      choke;
  void init(float sr, const float *p) {
    center.init(sr, 0x34ad2bc1u);
    edge.init(sr, 0xa732423u);
    hall.init(sr);
    width = p[Width] * .01f;
    space = p[Space] * .01f;
    volume = p[Level] * .01f;
    bend = 1;
    tempo = 128;
    slew = 1.f - expf(-220.f / sr);
    fade = expf(-1900.f / sr);
    choke = expf(-6.90776f / (sr * .046f));
    ready = true;
  }
  void event(int key, float hz, float vel, const float *p) {
    if (key == -2)
      wheel = unit(vel);
    if (key == -3)
      bend = exp2f(vel / 6.f);
    if (key == -4 && vel >= 10.f && vel <= 999.f)
      tempo = vel;
    if (key == -5) {
      sustain = vel >= .5f;
      if (!sustain)
        for (auto &v : pool)
          v.latched = false;
    }
    if (key < 0)
      return;
    if (vel <= 0) {
      for (auto &v : pool) {
        if (v.active && v.down && v.key == key) {
          v.down = false;
          v.latched = sustain;
        }
      }
      return;
    }
    Voice *pick = pool;
    float best = 1.e9f;
    for (auto &v : pool) {
      if (!v.active) {
        pick = &v;
        break;
      }
      float cost = (v.closing   ? .25f * v.releaseGain
                    : v.latched ? .6f
                                : 1.f) +
                   .15f / (1.f + .0002f * v.age);
      if (cost < best) {
        best = cost;
        pick = &v;
      }
    }
    if (pick->active) {
      stolenM += pick->lastM;
      stolenS += pick->lastS;
    }
    pick->start(key, hz, unit(vel), p, ++serial, bend);
  }
};
static_assert(sizeof(State) <= 4 * 1024 * 1024);
float protect(float x) {
  float a = fabsf(x) - .72f;
  return a <= 0.f ? x : copysignf(.72f + a / (1.f + 4.5f * a), x);
}
} // namespace

extern "C" void kotone_v1(void *state, float *l, float *r, unsigned frames,
                          float sr, const float *p, int key, float hz,
                          float vel) {
  auto &st = *static_cast<State *>(state);
  if (!st.ready)
    st.init(sr, p);
  if (!frames) {
    st.event(key, hz, vel, p);
    return;
  }
  float release = expf(-6907.76f / (sr * p[Release]));
  while (frames) {
    int n = frames > 128 ? 128 : int(frames);
    float mid[128] = {}, side[128] = {}, wind[128] = {};
    for (auto &v : st.pool)
      if (v.active)
        v.render(mid, side, wind, n, sr, p, st.bend, st.wheel, st.tempo,
                 release, st.choke);
    for (int i = 0; i < n; ++i) {
      st.width = mix(st.width, p[Width] * .01f, st.slew);
      st.volume = mix(st.volume, p[Level] * .01f, st.slew);
      st.space = mix(st.space, p[Space] * .01f, st.slew);
      float power = sqrtf(.5f * wind[i]);
      float m = mid[i] + st.stolenM + power * st.center.sample();
      float s = side[i] + st.stolenS + power * st.edge.sample();
      st.stolenM = clean(st.stolenM * st.fade);
      st.stolenS = clean(st.stolenS * st.fade);
      st.hall.process(m, s, st.space);
      float gain = .0714f * st.volume;
      float spread = 1.46f * st.width * s;
      *l++ = protect(gain * (m + spread));
      *r++ = protect(gain * (m - spread));
    }
    frames -= n;
  }
}
