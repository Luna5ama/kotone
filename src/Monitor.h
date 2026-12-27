#pragma once
#include <complex>

// The audio thread only copies the latest stereo samples while the panel is
// visible. The UI may skip frames. No wait, FFT, allocation or window call
// belongs in process().
struct Monitor {
  static constexpr unsigned Size = 4096, Bins = 192;
  struct Pair { float l, r; };
  static_assert(std::atomic<uint64_t>::is_always_lock_free);
  std::array<std::atomic<uint64_t>, Size> history{};
  std::atomic<unsigned> head{};
  std::atomic<bool> visible{};
  unsigned last = 0;
  bool quiet = true;

  void push(const float *l, const float *r, unsigned frames) {
    if (!visible.load(std::memory_order_relaxed))
      return;
    unsigned end = head.load(std::memory_order_relaxed);
    for (unsigned i = frames > Size ? frames - Size : 0; i < frames; ++i) {
      auto bits = std::bit_cast<uint64_t>(Pair{l[i], r[i]});
      history[(end + i) % Size].store(bits, std::memory_order_relaxed);
    }
    head.store(end + frames, std::memory_order_release);
  }
  Json read(float sr) {
    auto end = head.load(std::memory_order_acquire);
    if (last == end)
      return nullptr;
    last = end;
    // Packing L+iR lets one transform measure both channels, including
    // out-of-phase signals which would disappear in a mono sum.
    using Complex = std::complex<float>;
    std::array<Complex, Size> x;
    static const auto window = [] {
      std::array<float, Size> w;
      for (unsigned i = 0; i < Size; ++i)
        w[i] = .5f - .5f * std::cos(2 * rack::pi * i / Size);
      return w;
    }();
    float left = 0, right = 0;
    for (unsigned i = 0; i < Size; ++i) {
      auto sample = std::bit_cast<Pair>(
          history[(end + i) % Size].load(std::memory_order_relaxed));
      left = std::max(left, std::abs(sample.l));
      right = std::max(right, std::abs(sample.r));
      x[i] = Complex(sample.l, sample.r) * window[i];
    }
    bool silent = std::max(left, right) < 1.e-5f;
    if (silent && quiet)
      return nullptr;
    quiet = silent;
    Json spectrum = Json::array();
    if (!silent) {
      for (unsigned i = 1, j = 0; i < Size; ++i) {
        unsigned bit = Size / 2;
        for (; j & bit; bit >>= 1)
          j ^= bit;
        j ^= bit;
        if (i < j)
          std::swap(x[i], x[j]);
      }
      for (unsigned len = 2; len <= Size; len *= 2) {
        Complex step = std::polar(1.f, -2 * rack::pi / len);
        for (unsigned i = 0; i < Size; i += len) {
          Complex w{1, 0};
          for (unsigned j = i; j < i + len / 2; ++j, w *= step) {
            auto a = x[j], b = x[j + len / 2] * w;
            x[j] = a + b;
            x[j + len / 2] = a - b;
          }
        }
      }
      // Unit-amplitude sine on both channels reads 0 dBFS with a Hann window.
      auto power = [&](unsigned i) {
        return (std::norm(x[i]) + std::norm(x[Size - i])) * (4.f / (Size * Size));
      };
      for (unsigned k = 0; k < Bins; ++k) {
        float bin = (20 * Size / sr) * std::pow(1000.f, float(k) / (Bins - 1));
        float peak = 0;
        if (bin <= Size / 2) {
          auto i = std::max(1u, unsigned(bin));
          peak = std::lerp(power(i), power(i + 1), std::max(0.f, bin - i));
          for (unsigned j = unsigned(bin * .982f + 1); j < bin * 1.0182f && j < Size / 2; ++j)
            peak = std::max(peak, power(j));
        }
        spectrum.push_back(int(std::round(10 * std::log10(std::max(1.e-10f, peak)))));
      }
    }
    return {{"type", "monitor"}, {"left", left}, {"right", right}, {"bins", spectrum}};
  }
};
