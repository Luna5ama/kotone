// Arpeggiator shared by Kotone instruments. tools/arp.py lists the matching
// controls, which must be the first ones on the panel. Include this inside the
// instrument's anonymous namespace, after <math.h>.
//
//   arp.note(key, hz, velocity);  arp.pedal(v);  arp.tempo(bpm);    // events
//   while (frames) {
//     int n = arp.until(frames, sr, knobs, start, stop);            // fires
//     ... render n frames ...
//     arp.advance(n);
//   }
//
// start(key, hz, velocity, side, hold) begins a sound. side is -1 or +1 and
// alternates from step to step, hold is its length in samples and negative
// while a key decides. stop(key) releases that key, or everything for -1.
// All zero bytes are a valid initial state.
struct Arp {
  enum Knob { Rate, Feel, Gate, Mode, Octaves, Swing, Spread, Knobs };
  enum { Off, Up, Down, UpDown, DownUp, Played, Random, Chord };
  struct Key {
    int key;
    float hz, velocity;
    bool fresh, again, up, gone;
  };
  Key keys[32];
  int count, mode, last;
  unsigned step, side, seed;
  double beat, fired, rest, perSample;
  float bpm;
  bool running, sustain;

  void tempo(float v) {
    if (v > 0)
      bpm = v;
  }
  void note(int key, float hz, float velocity) {
    int i = 0;
    while (i < count && (keys[i].gone || keys[i].key != key))
      ++i;
    if (velocity <= 0) {
      if (i == count)
        return;
      // The new note may arrive before the end of the old one on this sample.
      if (keys[i].again)
        keys[i].again = false;
      else if (sustain)
        keys[i].up = true;
      else
        keys[i].gone = true;
      return;
    }
    bool held = i < count;
    if (!held) {
      if (count == 32)
        return;
      ++count;
    }
    keys[i] = {key, hz, velocity, true, held && !keys[i].up, false, false};
  }
  void pedal(float v) {
    sustain = v >= .5f;
    for (int i = 0; !sustain && i < count; ++i)
      if (keys[i].up)
        keys[i].gone = true;
  }

  static int pick(const float *p, Knob k, int low, int high) {
    int v = int(p[k] + .5f);
    return v < low ? low : v > high ? high : v;
  }
  // Quarter notes per step.
  static double length(const float *p) {
    constexpr double feel[] = {1, 1.5, 2. / 3};
    return 4. / (1 << pick(p, Rate, 0, 6)) * feel[pick(p, Feel, 0, 2)];
  }
  // Every second step is late. Full swing puts it on the last triplet.
  static double at(long long k, double len, const float *p) {
    return len * (double(k) + (k & 1 ? p[Swing] * (.01 / 3) : 0));
  }

  template <class Start>
  void fire(double len, float sr, const float *p, Start &start) {
    int order[32], n = count, span = pick(p, Octaves, 1, 4);
    for (int i = 0; i < n; ++i) {
      int j = i;
      while (mode != Played && j && keys[order[j - 1]].key > keys[i].key) {
        order[j] = order[j - 1];
        --j;
      }
      order[j] = i;
    }
    int total = n * span, i = 0;
    int turn = total > 1 ? 2 * total - 2 : 1;
    switch (mode) {
    case Down:
      i = total - 1 - int(step % total);
      break;
    case UpDown:
      i = int(step % turn);
      i = i < total ? i : turn - i;
      break;
    case DownUp:
      i = int(step % turn);
      i = total - 1 - (i < total ? i : turn - i);
      break;
    case Random:
      if (!seed)
        seed = 0x9e3779b9u;
      seed ^= seed << 13;
      seed ^= seed >> 17;
      seed ^= seed << 5;
      i = int((seed >> 8) % unsigned(total));
      if (i == last && total > 1)
        i = (i + 1) % total;
      break;
    default:
      i = int(step % total);
    }
    last = i;
    float hold = float(len * p[Gate] * .01 / perSample);
    hold = hold < .004f * sr ? .004f * sr : hold;
    float where = side++ & 1 ? 1.f : -1.f;
    auto play = [&](const Key &k, int octave) {
      start(k.key + 12 * octave, k.hz * float(1 << octave), k.velocity, where,
            hold);
    };
    if (mode == Chord)
      for (int j = 0; j < n; ++j)
        play(keys[order[j]], int(step % span));
    else
      play(keys[order[i % n]], i / n);
    ++step;
  }

  // Send what is due now. Returns how many frames follow without an event.
  template <class Start, class Stop>
  int until(int frames, float sr, const float *p, Start start, Stop stop) {
    perSample = (bpm > 0 ? bpm : 120.) / (60. * sr);
    int next = pick(p, Mode, 0, 7), n = 0;
    bool changed = next != mode, all = true;
    mode = next;
    for (int i = 0; i < count; ++i) {
      if (keys[i].gone) {
        if (mode == Off)
          stop(keys[i].key);
        continue;
      }
      keys[i].again = false;
      all = all && keys[i].fresh;
      keys[n++] = keys[i];
    }
    count = n;
    if (changed)
      stop(-1);
    if (!count) {
      if (running)
        stop(-1);
      running = false;
      return frames;
    }
    if (mode == Off) {
      running = false;
      for (int i = 0; i < count; ++i)
        if (keys[i].fresh || changed) {
          stop(keys[i].key);
          start(keys[i].key, keys[i].hz, keys[i].velocity,
                side++ & 1 ? 1.f : -1.f, -1.f);
        }
    }
    double len = length(p);
    // New keys alone restart the pattern on their own beat. Keys that join a
    // held chord take their place at the next step.
    if (mode != Off && (!running || all)) {
      if (rest > .25 * len)
        side = 0;
      if (running)
        stop(-1);
      running = true;
      beat = fired = 0;
      step = 0;
      last = -1;
      fire(len, sr, p, start);
    }
    for (int i = 0; i < count; ++i)
      keys[i].fresh = false;
    rest = 0;
    if (mode == Off)
      return frames;
    // A new rate joins its own grid, counted from the start of the pattern.
    // Steps fall half a millisecond late: a chord change on the same beat then
    // replaces the old chord before it can sound once more.
    double guard = .0005 * sr * perSample;
    long long k = (long long)(floor(fired / len + 1e-6)) + 1;
    if (at(k, len, p) + guard < beat - 2 * perSample)
      k = (long long)(ceil((beat - guard - 1.5 * perSample) / len));
    double due = at(k, len, p) + guard, slack = .001 * perSample;
    if (due <= beat + slack) {
      fired = k * len;
      fire(len, sr, p, start);
      due = at(k + 1, len, p) + guard;
    }
    double gap = ceil((due - beat - slack) / perSample);
    return gap < 1 ? 1 : gap < frames ? int(gap) : frames;
  }
  void advance(int frames) {
    if (running)
      beat += frames * perSample;
    else
      rest += frames * perSample;
  }
};
