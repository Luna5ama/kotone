// Ebon | a struck midbass for Kotone. A bass note is heard through the partials
// of a piano's middle register, 300 Hz to 2 kHz, while its fundamental is left
// to a separate sub. Every partial is five oscillators, one centre string and
// four detuned ones, so the note is thick and wide before any effect.
#include <math.h>

namespace {
constexpr float tau = 6.28318530718f;
constexpr int poly = 12, groups = 40, partials = groups * 4, quantum = 32;
// Unison strings around the centre one, the first half on the left.
constexpr int outers = 4;
enum Control {
  Weight,
  Body,
  Focus,
  Keys,
  Hammer,
  Tone,
  Decay,
  Release,
  Drive,
  Unison,
  Width,
  Case,
  Glide,
  Level
};
using Quad = float __attribute__((ext_vector_type(4)));
float unit(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }
float clean(float v) { return fabsf(v) < 1.e-20f ? 0.f : v; }
float sum(Quad v) { return (v[0] + v[2]) + (v[1] + v[3]); }
float randf(unsigned &s) {
  s ^= s << 13;
  s ^= s >> 17;
  s ^= s << 5;
  return (s >> 8) * (1.f / 8388608.f) - 1.f;
}
// Unity at 50, twelve decibels in hand above it.
float loudness(float v) { return v * v * .0004f; }
float power4(float x) { return x * x * x * x; }

// One set of strings: a phasor per partial. The outer strings only carry the
// register that can be spread, the centre one also carries the weight.
struct Strings {
  Quad re[groups], im[groups], c[groups], s[groups];
  void phase(int h, float p) {
    re[h >> 2][h & 3] = cosf(p);
    im[h >> 2][h & 3] = sinf(p);
  }
  // Each partial drifts by its own share of the detuning. One common ratio
  // would sweep a comb through the note and sound like a flanger.
  void tune(int count, float w, const float *ratio, float cents, int string) {
    for (int h = 0; h < count * 4; ++h) {
      const float own =
          cents * .00057762f *
          sinf((2.4f + 1.7f * string) * h * h + 1.3f + 2.1f * string);
      float a = fminf(w * ratio[h] * (1 + own), 3.1f);
      c[h >> 2][h & 3] = cosf(a);
      s[h >> 2][h & 3] = sinf(a);
    }
  }
  void settle(int count) {
    for (int g = 0; g < count; ++g) {
      Quad k = 1.5f - .5f * (re[g] * re[g] + im[g] * im[g]);
      re[g] *= k;
      im[g] *= k;
    }
  }
  void turn(int g) {
    Quad x = re[g] * c[g] - im[g] * s[g];
    im[g] = re[g] * s[g] + im[g] * c[g];
    re[g] = x;
  }
};

struct Voice {
  Strings centre, outer[outers];
  float ratio[partials], shape[partials], tone[partials];
  float quick[partials], slow[partials], quickStep[partials],
      slowStep[partials];
  Quad low[groups], mid[groups], lowStep[groups], midStep[groups];
  Quad spread[groups];
  float pitch, target, slide, bend, vel, strike, strikeStep, gate, noise,
      noiseStep, thump, thumpStep, thumpRe, thumpIm, band1, band2, band3;
  float lastLow, lastMid, lastSide;
  unsigned seed;
  float body, focus, unison;
  float centreGain, outerGain;
  float share; // of the quick decay at the strike
  int key, count, far, left0, sinceEvent, slideLeft, refill;
  bool active, down, choked, fresh;

  // Equal power whatever the number of strings heard.
  void blend(float amount) {
    const float c = 1 - .55f * amount, o = .12f + .60f * amount;
    const float g = 1 / sqrtf(c * c + outers * .5f * o * o);
    centreGain = c * g;
    outerGain = o * g;
  }

  void start(int note, float hz, float v, float sr, const float *p,
             unsigned serial) {
    key = note;
    pitch = target = log2f(hz);
    slide = 0;
    slideLeft = refill = 0;
    vel = v;
    down = active = fresh = true;
    choked = false;
    sinceEvent = left0 = 0;
    gate = strike = 1;
    bend = 0;
    seed = serial * 747796405u + 2891336453u;
    lastLow = lastMid = lastSide = 0;
    band1 = band2 = band3 = 0;

    const float keys = p[Keys] * .01f, hammer = p[Hammer] * .01f;
    // Stiffness stretches the upper partials like a wound bass string.
    const float stiff = keys * keys * 1.5e-4f;
    const float point = .117f;
    const float hold = .14f * exp2f(p[Decay] * .055f); // s
    count = int(fminf(partials, fminf(.40f * sr, 9000) / hz) + 3) / 4;
    count = count < 1 ? 1 : count > groups ? groups : count;
    far = count > 26 ? 26 : count;
    body = focus = unison = -1;
    blend(p[Unison] * .01f);
    share = .05f + .45f * keys;
    for (int h = 0; h < partials; ++h) {
      const float n = h + 1.f;
      ratio[h] = n * sqrtf((1 + stiff * n * n) / (1 + stiff));
      const float f = hz * ratio[h];
      // Even, organ-like rows when smooth. The hammer position carves the
      // familiar gaps as Keys rises.
      const float comb = .22f + 1.13f * fabsf(sinf(.5f * tau * n * point));
      // The octave leads and no two neighbours are alike, so a low note reads
      // as a firm pitch instead of an even buzz.
      const float lead = h & 1 || h == 2 ? 1.10f : .84f;
      shape[h] = (1 + keys * (comb - 1)) * lead *
                 (1 + .30f * sinf(2.7f * n * n + .6f));
      const float loss = 1 + keys * keys * (.4f + f / 700);
      quick[h] = share;
      slow[h] = 1 - quick[h];
      quickStep[h] = expf(-quantum * loss / (sr * (.16f + .14f * hold)));
      slowStep[h] = expf(-quantum * (.35f + .65f * loss) / (sr * hold));
      // The low register starts as one push. Above it, dispersed phases keep
      // the attack dense without a pulse-like buzz.
      const float ph = -.25f * tau + (h < 2 ? 0 : 1.9f * (h - 1) * (h - 1));
      centre.phase(h, ph);
      // The outer strings start apart, otherwise a short note ends before
      // their detuning can be heard. No two strikes part them alike.
      float x[2] = {}, y[2] = {};
      for (int k = 0; k < outers; ++k) {
        const float apart =
            h < 2 ? 0.f
                  : p[Unison] * .01f *
                        (2.9f * sinf((5.1f + 2.3f * k) * h * h + k) +
                         .5f * randf(seed));
        outer[k].phase(h, ph + apart);
        x[k >> 1] += outerGain * cosf(apart);
        y[k >> 1] += outerGain * sinf(apart);
      }
      // A partial whose strings happen to cancel would leave a hole for the
      // whole length of a short note.
      if (h >= 2 && h < far * 4) {
        float met = 0;
        for (int side = 0; side < 2; ++side)
          met += .5f * ((centreGain + x[side]) * (centreGain + x[side]) +
                        y[side] * y[side]);
        const float even = 1.25f / sqrtf(met + .02f);
        shape[h] *= even > 1.9f ? 1.9f : even < .6f ? .6f : even;
      }
    }
    for (int g = 0; g < groups; ++g)
      low[g] = mid[g] = 0.f;
    strikeStep = expf(-quantum / (.050f * sr));
    noise = hammer * (.35f + .65f * v) * v;
    noiseStep = expf(-1 / (.0055f * sr));
    thump = .5f * hammer * v;
    thumpStep = expf(-1 / (.016f * sr));
    thumpRe = 1;
    thumpIm = 0;
  }

  void move(int note, float hz, float seconds, float sr) {
    key = note;
    target = log2f(hz);
    down = true;
    sinceEvent = 0;
    slideLeft = 1 + int(seconds * sr / quantum);
    slide = (target - pitch) / slideLeft;
    // Put back the energy lost so far, without a new hammer blow. A long
    // legato line would otherwise fade away under the player.
    refill = 1 + int(.12f * sr / quantum);
  }

  // The balance of the partials, fixed in Hz like the case of an instrument.
  // Falling by three decibels per octave gives every octave from 300 Hz to
  // 1.5 kHz the same power: a full sound, not one hump. A played line keeps
  // its colour while the partials move through it.
  void voice(float hz, float thick, float peak) {
    for (int h = 0; h < count * 4; ++h) {
      const float f = hz * ratio[h];
      const float base = sqrtf(600 / f) / sqrtf(1 + f * f / (3400.f * 3400.f));
      const float under = 1 / (1 + power4(f / 560));
      const float edge = (212 / f) * (212 / f);
      auto ring = [f](float at) {
        const float d = 6 * log2f(f / at);
        return 1 / (1 + d * d);
      };
      tone[h] = base / (1 + edge * edge * edge) * (1 + under * (thick - 1)) *
                (1 + peak * (.6f * ring(330) + .6f * ring(540) + ring(980) +
                             .7f * ring(1500)));
      spread[h >> 2][h & 3] = 1 / (1 + power4(330 / f));
    }
  }

  // Slow controls are evaluated on the voice's own clock, so splitting the
  // host block does not move them.
  void prepare(float sr, const float *p, float wheel, float bendNow,
               bool pedal) {
    if (slideLeft) {
      pitch = --slideLeft ? pitch + slide : target;
      fresh = true;
    }
    if (bend != bendNow) {
      bend = bendNow;
      fresh = true;
    }
    const float hz = exp2f(pitch + bend * (1.f / 6));
    const float w = tau * hz / sr;
    if (fresh || unison != p[Unison]) {
      const float own = p[Unison] * .01f;
      unison = p[Unison];
      centre.tune(count, w, ratio, 0, 0);
      for (int k = 0; k < outers; ++k)
        outer[k].tune(far, w, ratio, 1.5f + 8 * own, k + 1);
      blend(own);
    }
    if (fresh || body != p[Body] || focus != p[Focus]) {
      body = p[Body];
      focus = p[Focus];
      voice(hz, .30f + body * .025f, focus * .016f);
      fresh = false;
    }
    centre.settle(count);
    for (auto &x : outer)
      x.settle(far);

    if (choked)
      gate *= expf(-quantum / (.0035f * sr));
    else if (!down && !pedal)
      gate *= expf(-quantum / (.006f * exp2f(p[Release] * .06f) * sr));

    const float touch = .28f + .72f * vel;
    const float open = 1 + (.15f + 2.6f * p[Hammer] * .01f) * strike * touch;
    const float cut = 900 * exp2f((p[Tone] * .01f + .3f * wheel) * 4.4f) *
                      (.45f + .55f * vel) * open;
    strike *= strikeStep;
    // Low register: full between roughly 50 and 95 Hz and falling steeply
    // after it. Notes near 45 Hz then speak with their octave, and higher
    // notes mostly with their fundamental. The corner follows the key only once
    // the note itself moves above it.
    const float corner = 103 * fmaxf(1, hz / 82);
    const float heavy = .55f * p[Weight] * .01f * (.35f + .65f * vel);
    // A high note has few partials inside the register, a low one dozens.
    const float few = sqrtf(fminf(hz, 1200) / 65);
    const float upper = .058f * few * touch * vel;
    const float feed = refill ? 1 - expf(-quantum / (.03f * sr)) : 0;
    refill -= refill > 0;
    float peak = 0;
    for (int h = 0; h < count * 4; ++h) {
      const float f = hz * ratio[h];
      const float e = gate * (quick[h] + slow[h]);
      quick[h] = quick[h] * quickStep[h] + feed * (share - quick[h]);
      slow[h] = slow[h] * slowStep[h] + feed * (1 - share - slow[h]);
      const float x8 = power4(f / corner) * power4(f / corner);
      const float a = heavy * e / ((1 + power4(41 / f)) * sqrtf(1 + x8 * x8));
      const float y = f / cut;
      const float edge = f > .43f * sr ? 0 : 1;
      const float b = upper * e * edge * shape[h] * tone[h] / (1 + y * y);
      lowStep[h >> 2][h & 3] = (a - low[h >> 2][h & 3]) * (1.f / quantum);
      midStep[h >> 2][h & 3] = (b - mid[h >> 2][h & 3]) * (1.f / quantum);
      peak = fmaxf(peak, fmaxf(a, b));
    }
    if (peak < 3e-6f && sinceEvent > quantum * 8)
      active = false;
    left0 = quantum;
  }

  void mix(float *low_, float *mid_, float *side_, float *hit_, float *blow_,
           int n, float sr, const float *p, float wheel, float bendNow,
           bool pedal) {
    const float air = 1 - expf(-tau * 3400 / sr),
                wood = 1 - expf(-tau * 700 / sr);
    const float knockC = cosf(tau * 172 / sr), knockS = sinf(tau * 172 / sr);
    // Struck wood and felt, and how hard: both act after the saturation, which
    // would otherwise level the blow of a piano into the sustained sound.
    const float level = 1.1f, touched = p[Hammer] * .01f * vel * gate;
    int i = 0;
    while (i < n && active) {
      if (!left0)
        prepare(sr, p, wheel, bendNow, pedal);
      int m = left0 < n - i ? left0 : n - i;
      for (int j = 0; j < m; ++j, ++i) {
        Quad a = 0.f, b = 0.f, d = 0.f;
        // The weight ends within the first six partials by design.
        for (int g = 0; g < count; ++g) {
          mid[g] += midStep[g];
          b += centreGain * mid[g] * centre.re[g];
          if (g < 3) {
            low[g] += lowStep[g];
            a += low[g] * centre.re[g];
          }
          if (g < far) {
            const Quad x = outer[0].re[g] + outer[1].re[g],
                       y = outer[2].re[g] + outer[3].re[g];
            const Quad v = .5f * outerGain * mid[g];
            b += v * (x + y);
            d += v * spread[g] * (x - y);
            for (auto &s : outer)
              s.turn(g);
          }
          centre.turn(g);
        }
        // Felt and key bed.
        float hit = 0;
        if (noise > 1e-6f || thump > 1e-6f) {
          const float x = randf(seed) * noise;
          band1 += air * (x - band1);
          band2 += air * (band1 - band2);
          band3 += wood * (band2 - band3);
          noise *= noiseStep;
          const float t = thumpRe * knockC - thumpIm * knockS;
          thumpIm = thumpRe * knockS + thumpIm * knockC;
          thumpRe = t;
          thump *= thumpStep;
          hit = level * gate *
                (.62f * (band2 - .8f * band3) + .18f * thump * thumpIm);
        }
        lastLow = sum(a);
        lastMid = sum(b);
        lastSide = sum(d);
        low_[i] += lastLow;
        mid_[i] += lastMid;
        side_[i] += lastSide;
        hit_[i] += hit;
        const float blow = strike * touched;
        blow_[i] = blow > blow_[i] ? blow : blow_[i];
      }
      left0 -= m;
      sinceEvent += m;
    }
  }
};

// The wood around the strings: four short, mutually fed delays. It gives the
// note a size and a tail without a hall.
struct Box {
  static constexpr int size = 8192;
  float line[4][size], damp[4], lowIn[2], lowSide;
  int at;
  void run(float l, float r, float sr, float amount, float &x, float &y) {
    static constexpr float time[4] = {.0071f, .0113f, .0167f, .0229f};
    const float dark = 1 - expf(-tau * 3800 / sr), keep = .52f + .26f * amount;
    const float cut = 1 - expf(-tau * 190 / sr);
    lowIn[0] = clean(lowIn[0] + cut * (l - lowIn[0]));
    lowIn[1] = clean(lowIn[1] + cut * (r - lowIn[1]));
    l -= lowIn[0];
    r -= lowIn[1];
    float o[4], total = 0;
    for (int i = 0; i < 4; ++i) {
      const int d = int(time[i] * sr);
      damp[i] =
          clean(damp[i] + dark * (line[i][(at - d) & (size - 1)] - damp[i]));
      o[i] = damp[i];
      total += o[i];
    }
    for (int i = 0; i < 4; ++i)
      line[i][at] = clean((i & 1 ? r : l) + keep * (o[i] - .5f * total));
    at = (at + 1) & (size - 1);
    const float a = o[0] - o[2] + .5f * o[3], b = o[1] - o[3] + .5f * o[2];
    const float side = .5f * (a - b);
    lowSide = clean(lowSide + 2 * cut * (side - lowSide));
    x = .5f * (a + b);
    y = side - lowSide;
  }
};

struct State {
  Voice voices[poly];
  unsigned serial;
  float wheel, wheelNow, pedal, bend, bendNow, slew, width, level, drive;
  float stolenLow, stolenMid, stolenSide, fade, dc, dcStep;
  float blow, blowStep;
  float room, under[4], underStep, sideLow[2];
  Box box;
  bool ready;
  void init(float sr, const float *p) {
    slew = 1 - expf(-160 / sr);
    fade = expf(-1800 / sr);
    dcStep = 1 - expf(-tau * 7 / sr);
    width = p[Width] * .01f;
    level = loudness(p[Level]);
    drive = p[Drive] * .01f;
    room = p[Case] * .01f;
    blowStep = 1 - expf(-1 / (.0008f * sr));
    underStep = 1 - expf(-tau * 75 / sr);
    ready = true;
  }
  void event(int key, float hz, float v, float sr, const float *p) {
    if (key == -2)
      wheel = unit(v);
    if (key == -3)
      bend = v < -1 ? -1 : v > 1 ? 1 : v;
    if (key == -5)
      pedal = unit(v);
    if (key < 0)
      return;
    if (v <= 0) {
      for (auto &x : voices)
        if (x.active && x.key == key)
          x.down = false;
      return;
    }
    // Overlapping notes slide. Notes struck together stay a chord, and an
    // octave pair is taken over one voice at a time.
    const float seconds = p[Glide] * .001f;
    if (seconds > 0) {
      Voice *from = nullptr;
      for (auto &x : voices)
        if (x.active && x.down && !x.choked && x.key != key &&
            x.sinceEvent > .015f * sr &&
            (!from ||
             fabsf(x.target - log2f(hz)) < fabsf(from->target - log2f(hz))))
          from = &x;
      if (from) {
        from->move(key, hz, seconds, sr);
        return;
      }
    }
    Voice *pick = nullptr;
    for (auto &x : voices) {
      if (x.active && x.key == key)
        x.choked = true; // the hammer returns to the same strings
      if (!x.active && !pick)
        pick = &x;
    }
    if (!pick) {
      pick = voices;
      auto rank = [](const Voice &x) {
        return x.gate * (x.quick[0] + x.slow[0]) - (x.down ? 0 : 1) -
               (x.choked ? 2 : 0);
      };
      for (auto &x : voices)
        if (rank(x) < rank(*pick))
          pick = &x;
      stolenLow += pick->lastLow;
      stolenMid += pick->lastMid;
      stolenSide += pick->lastSide;
    }
    pick->start(key, hz, unit(v), sr, p, ++serial);
  }
};
static_assert(sizeof(State) <= 4 * 1024 * 1024);

float ceiling(float v) {
  float x = fabsf(v) - .70f;
  return x > 0 ? copysignf(.70f + x / (1 + 4 * x), v) : v;
}
// Rational saturation, exact enough to need no oversampling at this register.
float soft(float x) { return x / sqrtf(1 + x * x); }
} // namespace

extern "C" void kotone_v1(void *state, float *l, float *r, unsigned frames,
                          float sr, const float *p, int key, float hz,
                          float value) {
  auto &st = *static_cast<State *>(state);
  if (!st.ready)
    st.init(sr, p);
  if (!frames) {
    st.event(key, hz, value, sr, p);
    return;
  }
  while (frames) {
    const int n = frames > 32 ? 32 : int(frames);
    float low[32] = {}, mid[32] = {}, side[32] = {}, hit[32] = {},
          blow[32] = {};
    const float blockSlew = 1 - expf(-n * 90 / sr);
    st.wheelNow = clean(st.wheelNow + blockSlew * (st.wheel - st.wheelNow));
    st.bendNow += blockSlew * (st.bend - st.bendNow);
    if (fabsf(st.bend - st.bendNow) < 1e-5f)
      st.bendNow = st.bend;
    for (auto &v : st.voices)
      if (v.active)
        v.mix(low, mid, side, hit, blow, n, sr, p, st.wheelNow, st.bendNow,
              st.pedal >= .5f);
    for (int i = 0; i < n; ++i) {
      st.width += st.slew * (p[Width] * .01f - st.width);
      st.level += st.slew * (loudness(p[Level]) - st.level);
      st.drive += st.slew * (p[Drive] * .01f - st.drive);
      const float a = low[i] + st.stolenLow, b = mid[i] + st.stolenMid;
      st.room += st.slew * (p[Case] * .01f - st.room);
      const float s = 1.8f * st.width * (side[i] + st.stolenSide);
      st.stolenLow = clean(st.stolenLow * st.fade);
      st.stolenMid = clean(st.stolenMid * st.fade);
      st.stolenSide = clean(st.stolenSide * st.fade);
      // Each channel is driven on its own so Width survives the saturation.
      // The bias adds even harmonics, removed at DC below.
      const float push = 1 + 30 * st.drive * st.drive, lean = .30f * st.drive;
      // An octave played firmly comes back at the level it went in.
      const float back = sqrtf(1 / (push * push) + .055f), rest = soft(lean);
      const float wet = unit(2.2f * st.drive);
      auto press = [&](float x) {
        const float y = soft(push * (x + .07f * st.drive * a) + lean) - rest;
        return x + wet * (y * back - x);
      };
      const float bottom =
          soft(a * (1 + .55f * st.drive)) / (1 + .30f * st.drive);
      st.blow = clean(st.blow + st.blowStep * (blow[i] - st.blow));
      const float accent = 1 + 1.1f * st.blow;
      float x = accent * press(b + s) + hit[i],
            y = accent * press(b - s) + hit[i];
      // Difference tones of the dense register belong to the sub, not here.
      for (int k = 0; k < 2; ++k) {
        float *u = st.under + 2 * k;
        x -= u[0] = clean(u[0] + st.underStep * (x - u[0]));
        y -= u[1] = clean(u[1] + st.underStep * (y - u[1]));
      }
      // Saturating the two sides apart also parts their lowest octave again.
      float half = .5f * (x - y);
      for (float &low : st.sideLow)
        half -= low = clean(low + 2.2f * st.underStep * (half - low));
      const float middle = .5f * (x + y);
      x = middle + half;
      y = middle - half;
      float wetMid, wetSide;
      st.box.run(x, y, sr, st.room, wetMid, wetSide);
      wetSide *= 1.4f * st.width;
      x += bottom + .7f * st.room * (wetMid + wetSide);
      y += bottom + .7f * st.room * (wetMid - wetSide);
      st.dc = clean(st.dc + st.dcStep * (.5f * (x + y) - st.dc));
      const float gain = .164f * st.level;
      *l++ = ceiling(gain * (x - st.dc));
      *r++ = ceiling(gain * (y - st.dc));
    }
    frames -= n;
  }
}
