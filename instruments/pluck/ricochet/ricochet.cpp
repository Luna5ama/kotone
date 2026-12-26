// Include the author's original 1.1 source via -I.
#include "Voice.h"

namespace pluck {
struct Player : Engine {
  unsigned strike;
  struct Position {
    float side, pan;
  };
  Position position[Poly];

  void pluckKey(int k, float velocity) {
    // A slide keeps the current attack, including its place in the stereo field.
    if (!(mono && count && voice[0].active)) {
      // Equal excursions on both sides, with different depths on successive hits.
      constexpr Position spread[] = {
          {-.90f, -.08f}, {1.f, .20f},   {-.78f, -.01f}, {.98f, .13f},
          {-1.f, -.20f},  {.78f, .01f},  {-.98f, -.13f}, {.90f, .08f}};
      position[nextSlot()] = spread[strike++ % (sizeof(spread) / sizeof(Position))];
    }
    note(0, k, velocity);
  }

  Stereo render() {
    for (int j = 0; j < Num; ++j)
      knob[j] += (target[j] - knob[j]) * fadeMs;
    Stereo mix{};
    for (int i = 0; i < Poly; ++i) {
      auto &v = voice[i];
      if (!v.active)
        continue;
      auto x = v.next(knob, bend[v.channel]);
      // The measured attack already leans right. Mirror its side signal and
      // give the body a smaller pan. Leave the mono sum and old tails intact.
      float mid = .5f * (x.l + x.r);
      auto pos = position[i];
      float side = pos.side * (.5f * (x.r - x.l)) + pos.pan * knob[Width] * mid;
      mix.add({mid - side, mid + side});
    }
    auto x = space.run(mix, knob[Room], knob[Echo]);
    return {soft(knob[Level] * x.l), soft(knob[Level] * x.r)};
  }
};
} // namespace pluck

static_assert(sizeof(pluck::Player) < 4 * 1024 * 1024);
extern "C" void kotone_v1(pluck::Player *e, float *l, float *r, unsigned n,
                          float sr, const float *p, int k, float, float v) {
  bool first = !e->sr;
  if (first) {
    e->reset(sr);
    e->strike = 0;
  }
  for (int j = 0; j < pluck::Num; j++)
    e->set(j, p[j], first && j == pluck::Width);
  if (k == -4)
    e->space.tempo(v);
  if (k == -2)
    e->mod[0] = v;
  if (k == -3)
    e->bend[0] = exp2f(v / 6.f);
  if (k >= 0 && k <= 127) {
    if (v > 0)
      e->pluckKey(k, v);
    else
      e->off(0, k);
  }
  for (unsigned i = 0; i < n; i++) {
    auto x = e->render();
    l[i] = x.l;
    r[i] = x.r;
  }
}
