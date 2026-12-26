// Voice a hard blow toward softer felt while keeping its actual speed,
// pitch, key travel, hammer history and level calibration.
// Coefficients are computed once at note-on, outside the sample loop.
struct Forte {
  float depth, fundamental, levelRise;
  static constexpr int middle = 5, loud = 8;
  static_assert(layers[middle] == 71.f && layers[loud] == 120.f);

  static Forte at(float speed, float hz, float control, int key) {
    if (speed <= 68.f || control <= 0.f)
      return {};
    float u = clamp((speed - 68.f) / 59.f, 0.f, 1.f);
    // Bend the knee slightly toward mezzo-forte without a discontinuity
    // in pressure or its derivative at the bottom of the range.
    u *= 1.f + .20f * (1.f - u);
    float amount = control * .01f * u * u * (3.f - 2.f * u);
    // Short treble strings have few audible overtones. Ease the change
    // there and preserve the fundamental of every speaking length.
    amount *= 1.f - .60f * clamp((key - 75.f) / 23.f, 0.f, 1.f);
    // drive[] is in log pressure before the calibration gain.
    const auto &r = strikeLog[key - 21];
    const auto &c = calibration[key - 21];
    float rise = r[loud] - r[middle] - (c[loud][0] - c[middle][0]);
    return {amount, hz, rise};
  }

  // Bounded short-wave loss for the pressure footprint. For a pitched
  // mode the spatial average is relative to the first string mode.
  float patch(float f, float base) const {
    float q = fmaxf(0.f, (f - base) * (f + base)) / (2500.f * 2500.f);
    return q / (1.f + .57f * q);
  }

  float excitation(float f) const {
    return expf(-depth * patch(f, 0.f));
  }

  float surface(float f) const {
    // The high mechanical residue is a little more diffuse than the
    // pitched front. Reduce its fast and slow reservoirs together.
    float upper = clamp((f - 2000.f) / 4000.f, 0.f, 1.f);
    return excitation(f) * (1.f - .18f * depth * upper);
  }

  float drive(const Mode &m, float f, float &relief) const {
    if (m.order <= 0)
      return excitation(f);
    if (m.order == 1)
      return 1.f;
    // Subtract the rise in total pressure before using the mode's
    // loading trend. Limit outliers near notches in the strike spectrum.
    float band = patch(f, fundamental);
    float rise = m.drive[loud] - m.drive[middle] - levelRise;
    float change = clamp(rise, 0.f, 1.40f * band);
    // At the same frequency, the dense high orders of wound bass strings
    // benefit from more spreading than the first few treble harmonics.
    // Use the order, not an absolute crossover between adjacent keys.
    float n = float(m.order - 1);
    float order = n * n / (n * n + 81.f);
    float shortWave = f * f / (f * f + 1350.f * 1350.f);
    float loss = .41f * band + .47f * change + .45f * order * shortWave;
    // Only the prompt radiation carries the whole short-wave loss.
    // Keep the long-lived, resolved string partials. Fleeting modes
    // radiate most of their pressure before the bridge has settled.
    float fast = m.loss / (m.loss + 18.f);
    float sustainedShare = .14f + .55f * fast;
    float total = depth * loss;
    relief = 1.f - expf(-total * (1.f - sustainedShare) * 1.03f);
    return expf(-total * sustainedShare);
  }
};
