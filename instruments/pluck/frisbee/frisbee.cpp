// Include the author's original 1.1 source via -I.
#include "Voice.h"
static_assert(sizeof(pluck::Engine) < 4 * 1024 * 1024);
extern "C" void kotone_v1(pluck::Engine *e, float *l, float *r, unsigned n,
                          float sr, const float *p, int k, float, float v) {
  if (!e->sr)
    e->reset(sr);
  for (int j = 0; j < pluck::Num; j++)
    e->set(j, p[j]);
  if (k == -4)
    e->space.tempo(v);
  if (k == -2)
    e->mod[0] = v;
  if (k == -3)
    e->bend[0] = exp2f(v / 6.f);
  if (k >= 0) {
    if (v > 0)
      e->note(0, k, v);
    else
      e->off(0, k);
  }
  for (unsigned i = 0; i < n; i++) {
    auto x = e->step();
    l[i] = x.l;
    r[i] = x.r;
  }
}
