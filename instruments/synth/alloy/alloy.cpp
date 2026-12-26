// Alloy | Drop Midbass. Each note has its own non-linear path. The low mids
// belong to a single harmonic series. Only the upper partials get side voices.
#include <math.h>

namespace {
constexpr int voices = 12, groups = 64, tick = 32;
constexpr float tau = 6.283185307179586f;
using V = float __attribute__((ext_vector_type(4)));
enum Param {
  Body,
  Stack,
  Bite,
  Drive,
  Silk,
  Air,
  Grain,
  Strike,
  Hold,
  Release,
  Motion,
  Width,
  Level,
  Params
};

float unit(float x) { return fminf(1, fmaxf(0, x)); }
float tiny(float x) { return fabsf(x) < 1.e-20f ? 0.f : x; }
float sq(float x) { return x * x; }
float output(float value) {
  // Unity halfway, then a further 21 dB spread over the top half.
  return value < .5f ? sq(2 * value) : exp2f(7.f * (value - .5f));
}
float fourth(float x) { return sq(sq(x)); }
float sum(V x) { return (x[0] + x[2]) + (x[1] + x[3]); }
float smooth(float value) {
  const float x = unit(value);
  return x * x * (3 - 2 * x);
}
float vary(unsigned &state) {
  state ^= state << 13;
  state ^= state >> 17;
  state ^= state << 5;
  return (state >> 8) * (1.f / 8388608.f) - 1.f;
}

// Mid and side are carried separately up to the stereo output.
struct Pair {
  float m, s;
  void add(Pair x) {
    m += x.m;
    s += x.s;
  }
  void scale(float x) {
    m *= x;
    s *= x;
  }
};

// A mild asymmetric clipper run at 4x, excited only by the first ~1.5 kHz
// of ONE note. Take out the linear component, roll off the top and remove
// the low intermodulation products before mixing the residual in parallel.
struct Heat {
  float last, lp[5], dc[3], low, high;
  void reset(float sr) {
    last = 0;
    for (float &v : lp)
      v = 0;
    for (float &v : dc)
      v = 0;
    low = 1 - expf(-tau * fminf(14900, .34f * sr) / (4 * sr));
    high = 1 - expf(-tau * 680 / sr);
  }
  static float roundOff(float x) { return x / sqrtf(1 + x * x); }
  float run(float input, float amount) {
    const float step = .25f * (input - last);
    const float push = 1.05f + amount * (4.45f + .34f * amount);
    const float bias = .11f + amount * (.39f - .21f * amount);
    const float cancel = push / sqrtf(1 + .83f * push * push);
    for (int i = 0; i < 4; ++i) {
      last += step;
      float x = roundOff(last * push + bias) - cancel * last;
      for (float &z : lp) {
        z += low * (x - z);
        x = z;
      }
    }
    last = input;
    float y = lp[4];
    for (float &z : dc) {
      z += high * (y - z);
      y -= z;
    }
    return y;
  }
};

struct Rotor {
  V x, y, c, s;
  void phase(int lane, float a) {
    x[lane] = cosf(a);
    y[lane] = sinf(a);
  }
  void speed(V baseCos, V baseSin, V angle) {
    // The stretch is at most 3.3%, so the offset stays below 0.11 rad
    // for audible rows. Use the absolute offset from the unison clock.
    const V a2 = angle * angle;
    const V dc = 1 + a2 * (-.5f + a2 * (1.f / 24 - a2 / 720.f));
    const V ds = angle * (1 + a2 * (-1.f / 6 + a2 / 120.f));
    c = baseCos * dc - baseSin * ds;
    s = baseSin * dc + baseCos * ds;
  }
  void turn() {
    const V re = x * c - y * s;
    y = y * c + x * s;
    x = re;
  }
  void normalize() {
    const V norm = 1.5f - .5f * (x * x + y * y);
    x *= norm;
    y *= norm;
  }
};

// Small, band-limited fluctuations of the upper partials broaden the
// audible overtones. Both channels remain silent without a carrier.
struct Drift {
  float a, b;
  float run(float sample, float coeff, float scale) {
    a += coeff * (sample - a);
    b += coeff * (a - b);
    const float x = scale * b;
    return x / sqrtf(1 + .32f * x * x);
  }
};

struct Row {
  Rotor main, left, right;
  V gain, step, source, pilot, body, bite, edge, air, stereo;
  V offsetL, offsetR, diffuse, chest;
  V baseCos, baseSin, spread, stretch;
  void move(float depth) {
    const V rate = spread * depth;
    main.speed(baseCos, baseSin, stretch * depth);
    left.speed(baseCos, baseSin, rate * offsetL);
    right.speed(baseCos, baseSin, -rate * offsetR);
  }
};

// All slopes are fixed in Hz, including the transition into stereo. The
// harmonic spacing follows the key. A changing bass line keeps its register.
struct Voice {
  Row row[groups];
  Heat heat;
  Pair prior;
  float keyHz, velocity, vGain, on, gate, tail, accent, fast, bend, motion;
  float strength, dirt, dirtStep, haze, noiseRate, noiseScale;
  float halfX, halfY, halfCos, halfSin, stack, feedGain;
  Drift midPhase, sidePhase;
  float hit, noiseLow, noiseHigh, noiseCut, noiseTop, noiseEnv, noiseFall;
  unsigned random;
  float amp, ampStep, grit, gritStep, span, spanStep, flow, flowStep;
  int key, count, exciteCount, remain;
  bool active, down, choked, held;

  void tune(float sr, float wheel, float depth) {
    const float hz = keyHz * exp2f(wheel / 6);
    halfCos = cosf(.5f * tau * hz / sr);
    halfSin = sinf(.5f * tau * hz / sr);
    const float end = fminf(16200, .43f * sr);
    float energy = 0, feed = 0;
    exciteCount = 0;
    for (int g = 0; g < count; ++g) {
      auto &r = row[g];
      for (int k = 0; k < 4; ++k) {
        const float n = 4 * g + k + 1.f, f = n * hz;
        const float w = tau * f / sr;
        // Each pair has a slightly different drift, so the static bass
        // centre cannot be swept out by a single moving comb filter.
        const float space = smooth((f - 365) / 280);
        const float angle = fminf(w, 3.12f);
        r.baseCos[k] = cosf(angle);
        r.baseSin[k] = sinf(angle);
        r.spread[k] = angle * space * .0130f / sqrtf(1 + sq(f / 5200));
        r.stretch[k] =
            angle * space * .005f * sq(f / 2300) / (1 + sq(f / 5900));
        const float low = sq(299 / f);
        const float base = 1 / (1 + fourth(low));
        const float high =
            (1 + .69f / (1 + fourth(8500 / f))) / sqrtf(1 + sq(f / 1680.f));
        const float stop = 1 - smooth((f - .73f * end) / (.27f * end));
        const float presence = 1 + .26f / (1 + sq(3.2f * log2f(f / 680))) +
                               .10f / (1 + sq(4.f * log2f(f / 1310)));
        const float comb = 1 + .095f * cosf(2.31f * n) + .07f * cosf(.87f * n);
        const float oct = (k & 1) ? 1.08f : .93f;
        const float weight =
            stop * base * high * comb * presence * oct / sqrtf(n);
        r.source[k] = weight;
        energy += weight * weight;
        // Cut broadly, but add weight only on the locked upper shoulder.
        // Turning Body up must not bring the 200-270 Hz skirt back.
        r.body[k] = 1 / (1 + fourth(f / 495));
        r.chest[k] = smooth((f - 258) / 58) * (1 - smooth((f - 385) / 120));
        r.bite[k] = 1 / (1 + fourth(590 / f)) / (1 + fourth(f / 1930));
        r.edge[k] = 1 / (1 + fourth(2040 / f)) / (1 + fourth(f / 4900));
        r.air[k] = 1 / (1 + fourth(3400 / f));
        r.stereo[k] = space;
        r.diffuse[k] = 1 / (1 + fourth(1720 / f));
        const float x =
            (1 - smooth((f - 970) / 570)) * smooth((f - 92) / 148) / sqrtf(n);
        if (x > 0)
          exciteCount = g + 1;
        r.pilot[k] = x;
        feed += x * x;
      }
    }
    // Normalize the carrier and the distortion input independently of note.
    const float norm = 1 / sqrtf(fmaxf(.60f, energy));
    const float driveIn = 1 / sqrtf(fmaxf(.65f, feed));
    for (int g = 0; g < count; ++g) {
      row[g].move(depth);
      row[g].source *= norm;
      row[g].pilot *= driveIn;
    }
    bend = wheel;
    motion = depth;
  }

  void start(int note, float hz, float vel, float sr, const float *p,
             float pitch, unsigned serial) {
    key = note;
    keyHz = hz;
    velocity = vel;
    vGain = vel * (.55f + .45f * vel) / sqrtf(1 + sq(hz / 370));
    on = amp = span = flow = grit = 0;
    halfX = 1;
    halfY = 0;
    gate = tail = accent = fast = 1;
    remain = 0;
    active = down = true;
    held = choked = false;
    prior = {};
    heat.reset(sr);
    // A short band of felt noise at key-down gives the harder eighths
    // a clear start without another low oscillator or a bass drum.
    noiseLow = noiseHigh = hit = 0;
    noiseEnv = 1;
    noiseRate = 1 - expf(-tau * 210 / sr);
    noiseScale = sqrtf(12 / noiseRate);
    midPhase = sidePhase = {};
    noiseFall = expf(-1 / (sr * .0095f));
    noiseCut = 1 - expf(-tau * 870 / sr);
    noiseTop = 1 - expf(-tau * 4800 / sr);
    random = serial * 1664525u + 1013904223u;
    const float stop = fminf(16200, .43f * sr) * 1.124f;
    count = int(fminf(groups * 4.f, stop / hz) + 3) / 4;
    if (count < 1)
      count = 1;
    unsigned seed = serial * 747796405u + 2891336453u;
    for (int g = 0; g < count; ++g) {
      auto &r = row[g];
      r.gain = 0.f;
      for (int k = 0; k < 4; ++k) {
        const float n = 4 * g + k + 1.f;
        // Phase dispersion leaves a definite leading edge, without a
        // stack of simultaneous saw resets. A fifth puts harmonics 2 and
        // 3 at nearly the same frequency. Start them in quadrature
        // in the low mids where both voices are phase-stable.
        const float flex = smooth((n * hz - 390) / 620);
        const float lead =
            1.69f * n * (n - 1) + .84f * sinf(1.71f * n) +
            flex * (.59f * vary(seed) + .41f * cosf(1.1f * n * n));
        const float lock = 1 - smooth((n * hz - 380) / 190);
        const float a = lead + lock * ((k == 1   ? .1f
                                        : k == 2 ? 1.61f
                                        : k == 3 ? -1.25f
                                                 : -2.9f) -
                                       lead);
        r.main.phase(k, a);
        r.left.phase(k, a + 3.05f * sinf(2.76f * n + .41f * n * n) +
                            .99f * vary(seed));
        r.right.phase(k, a + 2.93f * sinf(1.14f * n + .73f * n * n + 1.8f) +
                             .99f * vary(seed));
        r.offsetL[k] = .75f + .32f * sinf(3.1f * n + .17f * n * n);
        r.offsetR[k] = .79f + .34f * sinf(1.7f * n + .19f * n * n);
      }
    }
    tune(sr, pitch, p[Motion]);
    dirt = p[Drive];
  }

  void prepare(float sr, const float *p, float wheel, float pitch) {
    if (pitch != bend) {
      tune(sr, pitch, p[Motion]);
    } else if (p[Motion] != motion) {
      motion = p[Motion];
      for (int g = 0; g < count; ++g)
        row[g].move(motion);
    }
    const float dt = tick / sr;
    remain = tick;
    if (choked || (!down && !held)) {
      const float release = choked ? .0022f : .0033f * exp2f(5.5f * p[Release]);
      gate *= expf(-dt / release);
    }
    if (gate < 1.e-5f) {
      active = false;
      return;
    }
    on = fminf(1.f, on + dt / .0022f);
    const float touch = p[Strike] * (.35f + .65f * velocity);
    hit = touch;
    const float strike = touch * (.52f * accent + .48f * fast);
    const float sustain = .13f + .87f * p[Hold];
    const float env = gate * smooth(on) * (sustain + (1 - sustain) * tail);
    const float weight = env * vGain * (1 + strike * .85f);
    tail = tiny(tail * expf(-dt / .146f));
    accent = tiny(accent * expf(-dt / .066f));
    fast = tiny(fast * expf(-dt / .012f));

    // The colour controls work on separate bands. Air can rise above the
    // sensitive 2–5 kHz region while Silk takes the edge off that region.
    const float body = exp2f((p[Body] - .52f) * 2.65f) - 1;
    const float bite = exp2f((p[Bite] - .50f) * 1.6f) - 1;
    const float soften =
        exp2f(-1.70f * (p[Silk] - .38f) - .18f * sq(p[Drive])) - 1;
    const float shine = exp2f(2.10f * (p[Air] - .50f) + .66f * wheel +
                              .44f * (p[Drive] - .48f) +
                              .36f * (velocity - .78f) + 1.26f * strike) -
                        1;
    const float m = p[Motion] * 1.32f, w = p[Width] * 1.60f;
    const float divider = 1.5f - .5f * (halfX * halfX + halfY * halfY);
    halfX *= divider;
    halfY *= divider;
    stack = p[Stack] * smooth((keyHz - 29) / 41) *
            (1 - smooth((keyHz - 275) / 275));
    feedGain = 1 / sqrtf(1 + sq(stack));
    const float compensate = 1 / sqrtf(1 + .5f * sq(.91f * stack)) - 1;
    const float norm = 1 / sqrtf(1 + w * w + m * m);
    const float spread = norm * w * .70710678f,
                movement = norm * m * .70710678f;
    const float top = 1 + .28f * strike;
    haze = p[Grain] * (.95f + .37f * p[Drive]);
    for (int g = 0; g < count; ++g) {
      auto &r = row[g];
      r.main.normalize();
      r.left.normalize();
      r.right.normalize();
      const V weightBand = body > 0 ? r.chest : r.body;
      const V colour = (1 + body * weightBand) * (1 + bite * r.bite) *
                       (1 + soften * r.edge) * (1 + shine * r.air);
      const V gain = r.source * colour * (1 + (top - 1) * r.bite) *
                     (1 - .22f * haze * haze * r.diffuse) *
                     (1 + compensate * r.stereo);
      r.step = (gain - r.gain) * (1.f / tick);
    }
    const float drive = p[Drive];
    const float push = drive * (1.95f - drive * (1.27f - .32f * drive));
    const float target = weight * (1 - .16f * push);
    dirtStep = (push - dirt) * (1.f / tick);
    const float parallel =
        weight * (.10f + 1.47f * push) * (1.24f - .67f * p[Silk]);
    ampStep = (target - amp) * (1.f / tick);
    gritStep = (parallel - grit) * (1.f / tick);
    spanStep = (spread - span) * (1.f / tick);
    flowStep = (movement - flow) * (1.f / tick);
    strength = norm;
  }

  void mix(Pair *out, int frames, float sr, const float *p, float wheel,
           float pitch) {
    int i = 0;
    while (i < frames && active) {
      if (remain == 0)
        prepare(sr, p, wheel, pitch);
      if (!active)
        break;
      const int n = remain < frames - i ? remain : frames - i;

      for (int j = 0; j < n; ++j, ++i) {
        V centre = 0.f, shimmer = 0.f, side = 0.f, pilot = 0.f;
        const float dm =
            haze * midPhase.run(vary(random), noiseRate, noiseScale);
        const float ds =
            haze * sidePhase.run(vary(random), noiseRate, noiseScale);
        // The divider has no direct outlet. It adds the missing odd
        // partials of the lower octave to the upper rows by modulation,
        // and drives the clipper without layering a second bass note.
        const float sub = halfY;
        const float re = halfX * halfCos - halfY * halfSin;
        halfY = halfY * halfCos + halfX * halfSin;
        halfX = re;
        const float split = .91f * stack * sub;
        for (int g = 0; g < count; ++g) {
          auto &r = row[g];
          r.gain += r.step;
          const V x = r.main.x, a = r.left.x, b = r.right.x;
          const V wideGain = r.gain * r.stereo;
          const V shifted = split * r.stereo;
          const V grain = dm * r.diffuse + shifted;
          centre +=
              (x + grain * r.main.y) * (r.gain + (strength - 1) * wideGain);
          shimmer += (a + b + grain * (r.left.y + r.right.y)) * wideGain;
          side +=
              (a - b + (ds * r.diffuse - shifted) * (r.left.y - r.right.y)) *
              wideGain;
          if (g < exciteCount)
            pilot += (x + (.31f * dirt) * r.stereo * (a + b)) * r.pilot;
          r.main.turn();
          r.left.turn();
          r.right.turn();
        }
        amp += ampStep;
        grit += gritStep;
        span += spanStep;
        flow += flowStep;
        dirt += dirtStep;
        float click = 0;
        if (noiseEnv > 1.e-5f) {
          noiseHigh += noiseTop * (vary(random) - noiseHigh);
          noiseLow += noiseCut * (noiseHigh - noiseLow);
          click = 1.12f * hit * noiseEnv * (noiseHigh - noiseLow);
          noiseEnv *= noiseFall;
        }
        const float lowFeed = stack * sub * (.93f + .36f * (3 - 4 * sub * sub));
        const float wet = heat.run((sum(pilot) + lowFeed) * feedGain, dirt);
        prior = {amp * (sum(centre) + flow * sum(shimmer) + click) + grit * wet,
                 amp * span * sum(side)};
        out[i].add(prior);
      }
      remain -= n;
    }
  }
};

struct State {
  Voice note[voices];
  Pair stolen;
  float settings[Params], mod, wheel, target, bend, slew, fade, master,
      smoothLevel;
  unsigned serial;
  int until;
  bool ready, pedal;

  void init(const float *p, float sr) {
    for (int i = 0; i < Params; ++i)
      settings[i] = unit(.01f * p[i]);
    slew = 1 - expf(-tick / (sr * .009f));
    smoothLevel = 1 - expf(-1 / (sr * .006f));
    fade = expf(-1800 / sr);
    master = output(settings[Level]);
    ready = true;
  }
  void event(int key, float hz, float value, float sr) {
    if (key == -2)
      mod = unit(value);
    if (key == -3)
      target = fmaxf(-1, fminf(1, value));
    if (key == -5) {
      pedal = value >= .5f;
      if (!pedal)
        for (auto &x : note)
          x.held = false;
    }
    if (key < 0)
      return;
    if (value <= 0) {
      for (auto &x : note)
        if (x.active && x.down && x.key == key) {
          x.held = pedal;
          x.down = false;
        }
      return;
    }
    Voice *pick = nullptr;
    for (auto &x : note) {
      if (x.active && x.key == key) {
        x.choked = true;
        x.down = x.held = false;
      }
      if (!x.active && !pick)
        pick = &x;
    }
    if (!pick) {
      pick = note;
      auto rank = [](const Voice &x) {
        return x.amp + (x.down ? 2.f : 0.f) - (x.choked ? 2.f : 0.f);
      };
      for (auto &x : note)
        if (rank(x) < rank(*pick))
          pick = &x;
      stolen.add(pick->prior);
    }
    pick->start(key, hz, unit(value), sr, settings, bend, ++serial);
  }

  void update(const float *p) {
    auto to = [this](float &a, float b) {
      a += slew * (b - a);
      if (fabsf(a - b) < 1.e-5f)
        a = b;
    };
    for (int i = 0; i < Params; ++i)
      to(settings[i], unit(.01f * p[i]));
    to(bend, target);
    to(wheel, mod);
    until = tick;
  }
};
static_assert(sizeof(State) <= 4 * 1024 * 1024);
float safety(float x) {
  const float peak = fabsf(x) - .68f;
  return peak > 0 ? copysignf(.68f + peak / (1 + 4 * peak), x) : x;
}
} // namespace

extern "C" void kotone_v1(void *memory, float *l, float *r, unsigned frames,
                          float sr, const float *p, int key, float hz,
                          float value) {
  auto &s = *static_cast<State *>(memory);
  if (!s.ready)
    s.init(p, sr);
  if (!frames) {
    s.event(key, hz, value, sr);
    return;
  }
  while (frames) {
    if (!s.until)
      s.update(p);
    const int n = frames < unsigned(s.until) ? int(frames) : s.until;
    Pair buffer[tick] = {};
    for (auto &v : s.note)
      if (v.active)
        v.mix(buffer, n, sr, s.settings, s.wheel, s.bend);
    const float gain = output(.01f * p[Level]);
    for (int i = 0; i < n; ++i) {
      Pair a = buffer[i];
      a.add(s.stolen);
      s.stolen.scale(s.fade);
      s.stolen.m = tiny(s.stolen.m);
      s.stolen.s = tiny(s.stolen.s);
      s.master += s.smoothLevel * (gain - s.master);
      a.scale(.093f * s.master);
      *l++ = safety(a.m + a.s);
      *r++ = safety(a.m - a.s);
    }
    frames -= n;
    s.until -= n;
  }
}
