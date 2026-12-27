#pragma once

// Exercise the actual sections, including their inter-block history. Measure
// the fundamental so the 96 dB/oct test is not dominated by float roundoff.
static double cutGain(float rate, float type, float cutoff, int slope, int hz) {
  rack::BandFilter filter;
  float band[] = {type, cutoff, 0, .70710678f};
  double real = 0, imag = 0;
  const int length = int(rate) / 2;
  const double step = 6.283185307179586 * hz / rate;
  for (int start = 0; start < 2 * length; start += 127) {
    float l[127], r[127];
    float *out[]{l, r};
    int n = std::min(127, 2 * length - start);
    for (int i = 0; i < n; ++i)
      l[i] = r[i] = float(std::sin(step * (start + i)));
    filter.run(out, n, rate, band, slope);
    for (int i = 0; i < n; ++i) {
      assert(std::isfinite(l[i]) && l[i] == r[i]);
      if (start + i >= length) {
        real += l[i] * std::cos(step * (start + i));
        imag += l[i] * std::sin(step * (start + i));
      }
    }
  }
  return 20 * std::log10(2 * std::hypot(real, imag) / length);
}

static void checkFilters() {
  for (float rate : {44100.f, 48000.f, 96000.f}) {
    for (float type : {3.f, 4.f}) {
      bool hp = type == 3;
      for (int slope = 0; slope < int(std::size(rack::orders)); ++slope) {
        int order = rack::orders[slope];
        for (int hz : {500, 1000, 2000}) {
          double x = std::tan(3.141592653589793 * hz / rate) /
                     std::tan(3.141592653589793 * 1000 / rate);
          double expected = -10 * std::log10(1 + std::pow(x, hp ? -2 * order : 2 * order));
          double actual = cutGain(rate, type, 1000, slope, hz);
          assert(std::abs(expected - actual) < .03);
        }
        assert(std::abs(cutGain(rate, type, hp ? 21 : 19900, slope, hp ? 20 : 20000)) < .02);
        rack::BandFilter filter;
        float band[] = {type, 1000, 0, 1};
        float l[]{.7f, .3f}, r[]{.1f, -.2f};
        float *out[]{l, r};
        filter.run(out, 2, rate, band, slope);
        band[1] = hp ? 20.f : 20000.f;
        l[0] = .1234f;
        r[1] = -.5f;
        filter.run(out, 2, rate, band, slope);
        assert(l[0] == .1234f && r[1] == -.5f);
      }
    }
    // At the stops the pre-filters and Tone must pass the exact samples,
    // retaining only the shaper's own oversampling and DC blocker.
    rack::Shaper shaper;
    rack::Values v{};
    for (int i = 0; i < rack::Count; ++i)
      v[i] = rack::defs[i].initial;
    v[rack::DirtMix] = 100;
    v[rack::Shape] = 1;
    v[rack::Drive] = v[rack::Trim] = 0;
    float l[256], r[256], expected[256];
    float *out[]{l, r};
    rack::Filter dc;
    float previous = 0;
    for (int i = 0; i < 256; ++i) {
      l[i] = r[i] = .7f * std::sin(i * 2.67f);
      float mid = .5f * (previous + l[i]);
      expected[i] = dc.high(.25f * (previous + 2 * mid + l[i]), rack::pole(12, rate));
      previous = l[i];
    }
    shaper.run(out, 256, rate, v.data());
    for (int i = 0; i < 256; ++i)
      assert(l[i] == expected[i] && r[i] == expected[i]);
  }
  std::cout << "All EQ slopes, open filter stops and distortion pre-filters passed" << std::endl;
}
