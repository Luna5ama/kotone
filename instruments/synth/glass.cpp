// The host supplies a zeroed instance and splits blocks at event offsets.
constexpr float OutputGain = 0.72563f;
struct Voice {
  float phase, amp, age, step;
  int note, down;
};
struct State {
  Voice voices[16];
  unsigned next;
};
static float sine(float p) {
  p -= int(p);
  if (p < 0)
    p += 1;
  float x = 4 * p - 2;
  float y = x * (x < 0 ? 2 + x : 2 - x);
  return -y * (.775f + .225f * (y < 0 ? -y : y));
}
extern "C" void kotone_v1(State *s, float *l, float *r, unsigned frames,
                          float sr, const float *p, int key, float hz,
                          float velocity) {
  if (key >= 0) {
    if (velocity > 0)
      s->voices[s->next++ % 16] = {0, velocity, 0, hz / sr, key, 1};
    else
      for (auto &v : s->voices)
        if (v.note == key)
          v.down = 0;
  }
  for (unsigned i = 0; i < frames; i++) {
    float a = 0, b = 0;
    for (auto &v : s->voices)
      if (v.amp > .00001f) {
        float depth = p[1] * .159155f / (1 + v.age * (20 - .17f * p[0]));
        float x = sine(v.phase + depth * sine(2 * v.phase));
#ifdef TWIN
        x = .6f * x +
            .4f * sine(3 * v.phase + depth * .35f * sine(v.phase * 4));
#endif
        float y = x * v.amp * .19f * (v.age < .003f ? v.age / .003f : 1);
        float pan = (v.note % 7 - 3) * .07f;
        a += y * (1 - pan);
        b += y * (1 + pan);
        v.phase += v.step;
        v.phase -= int(v.phase);
        v.age += 1 / sr;
        v.amp *= 1 - (v.down ? 4200 / p[2] : 32) / sr;
      }
    l[i] = OutputGain * (a / (1 + (a < 0 ? -a : a)));
    r[i] = OutputGain * (b / (1 + (b < 0 ? -b : b)));
  }
}
