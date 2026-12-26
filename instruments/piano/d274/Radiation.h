// Additional projections for the current D274. All gains are computed
// at the strike, except for the shared evolving pressure and damper states.
// Terms are zero or neutral on programs predating the three new controls.

static inline float shoulderLoss(const Key &k, const Mode &m, int key, float f,
                                 float hz, float bloom) {
  if (m.order > 0 && bloom > 0.f && key > 60 && key < 99) {
    // Off-centre short-lived responses of the bridge radiate
    // promptly. Keep the resolved unison and its beating intact.
    float n = float(m.order);
    float center = k.f0 * n * sqrtf((1.f + k.b * n * n) / (1.f + k.b));
    float excess = fabsf(m.hz - center) / (3.5f + .0032f * center);
    float high =
        clamp((key - 60.f) / 13.f, 0, 1) * clamp((99.f - key) / 10.f, 0, 1);
    float shoulder = clamp(excess - .85f, 0, 1);
    return bloom * high * shoulder * fminf(8.4f, .35f * m.loss);
  }
  if (m.order == -1 && bloom > 0.f) {
    float near = clamp((key - 63.f) / 16.f, 0, 1) * clamp(1.21f - f / hz, 0, 1);
    return 1.26f * near * bloom;
  }
  return 0.f;
}

static inline void woundRadiation(float &amp, const Mode &m, int key, float f,
                                  float cushion, float winding, float light) {
  if (m.order > 0 && cushion > 0.f) {
    // Radiate more of the first returning waves through the low
    // bridge without lifting the sub-bass or the upper wire.
    float u = .86f * (f / 151.f - 151.f / f);
    float wood = (m.order == 1 && key < 30 ? .20f : 1.f) / (1.f + u * u);
    float wire = f * f / (f * f + 880.f * 880.f);
    float top = f * f / (f * f + 3100.f * 3100.f);
    float profile = .68f * wood - (.41f + winding * .52f) * wire -
                    (1.03f + winding * 1.18f + .45f * light) * top;
    amp *= expf(.115129255f * cushion * profile);
  }
}

static inline void damperLoss(Group &g, int lane, const Mode &m, int key,
                              float f, float padDepth) {
  g.contactLoss[lane] = .27f;
  if (padDepth > 0 && m.order > 0) {
    // A finite strip of felt samples a different velocity on each
    // mode. The effective centre is close to a node of the eighth
    // partial. The finite width smooths the pattern on higher orders.
    float n = float(m.order);
    float node = cosf(Tau * .1245f * n) * expf(-.00144f * n * n);
    float reach = clamp((f - 1150.f) / 2300.f, 0.f, 1.f);
    float local = clamp((n - 5.f) * .32f, 0.f, 1.f);
    float woundBias = .32f + .68f * clamp((44.f - key) / 12.f, 0, 1);
    float bedding = (.62f * woundBias + .14f) * (1 - local);
    float taper = .41f + .59f * woundBias;
    float loss = bedding - (.97f - .36f * local) * taper * node - .17f * local +
                 .31f * reach;
    if (m.order == 1)
      loss = -.034f;
    if (m.order == 2)
      loss *= clamp((43.f - key) / 8.f, 0.f, 1.f);
    // A wrapped string bends into the felt before the shorter waves
    // stop. Keep some bridge pressure in the lower returning modes,
    // especially as the single courses give way to paired bass strings.
    float cloth =
        clamp((f - 96.f) / 74.f, 0, 1) * clamp((632.f - f) / 235.f, 0, 1);
    float paired =
        clamp((key - 26.f) / 9.f, 0, 1) * clamp((51.f - key) / 9.f, 0, 1);
    float shortWave = clamp((f - 665.f) / 780.f, 0, 1);
    loss -= cloth * (.182f + paired * .366f);
    loss += shortWave * (.04f + paired * .113f);
    loss += .057f * paired * clamp((f - 476.f) / 214.f, 0, 1);
    g.contactLoss[lane] = fmaxf(-g.feltLoss[lane], .27f + loss);
    // Once seated the body continues to radiate through the bridge.
    float slope = clamp((n - 3.f) / 6.f, 0, 1);
    float ease = (.27f - .17f * reach) * slope;
    g.feltLoss[lane] *= 1.f - (ease + .095f * cloth * paired) * padDepth;
    g.contactLoss[lane] = fmaxf(-g.feltLoss[lane], g.contactLoss[lane]);
  }
}

static inline void frontRadiation(Group &g, int lane, const Mode &m, int key,
                                  float f, float point, float trebleCap) {
  g.edge[lane] = 0;
  if (m.order > 0 && point > 0.f) {
    // Favour the pitched leading wave. Wide structural modes and
    // broadband action noise do not receive this extra radiation.
    float q = f / 2530.f - 2530.f / f;
    float band = 1.f / (1.f + 1.28f * q * q);
    float singing = clamp(1.f - fabsf(key - 67.f) / 20.f, 0, 1);
    float clear = 1.f / (1.f + .009f * m.loss);
    float amount = (.23f + .42f * singing + .19f * trebleCap);
    float top = clamp((key - 84.f) / 12.f, 0, 1);
    float direct = .18f * top * (m.order == 1 ? 1.f : 0.f);
    g.edge[lane] = (amount * band + direct) * clear;
  }
}

static inline void pairPressure(Group &g, int lane, const Mode &m,
                                const Transfer &curve, float depth,
                                float position) {
  // Paired modes of the same string, with different radiation losses.
  // Their common pole carries the slow motion. A second, faster pole
  // contributes the signed difference in bridge pressure. Its frequency
  // and phase follow the parent, including stretch and unison beating.
  g.partner[lane] = 0;
  if (m.order > 0 && m.order <= 14 && depth > 0) {
    float motion = depth * (1.f - .26f * position);
    float late = motion * curve.late[m.order - 1];
    float directLog = motion * curve.initial[m.order - 1];
    float scale = expf(directLog + late);
    g.partner[lane] = expf(-late) - 1.f;
    g.l[lane] *= scale;
    g.ql[lane] *= scale;
    g.r[lane] *= scale;
    g.qr[lane] *= scale;
  }
}
