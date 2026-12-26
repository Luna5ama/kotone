// Headless test against Kotone's actual file loader and synthesis runtime.
// Build from the matching Kotone checkout, see README.
#include "plugin.cpp"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <iostream>
int main(int argc, char **argv) try {
  require(argc == 3);
  clap_host_t host{};
  host.clap_version = CLAP_VERSION;
  host.get_extension = [](const clap_host_t *, const char *) -> const void * {
    return nullptr;
  };
  Instrument inst(&host);
  inst.open(argv[1]);
  auto package = inst.current->pack;
  bool native = std::string(argv[2]) == "llvm";
  require(bool(inst.current->code) == native &&
          bool(inst.current->wasm) != native);
  require(package["presets"][inst.current->preset]["id"] ==
          package["defaultPreset"]);
  require(inst.current->controls.size() == 10);
  require(inst.current->controls[8].id == "harmonics" &&
          inst.current->controls[9].id == "ensemble");
  float l[2048] = {}, r[2048] = {};
  float peak = 0;
  for (int j = 0; j < int(package["presets"].size()); ++j) {
    inst.change(package, j);
    auto &rt = *inst.current;
    require(rt.preset == j);
    require(bool(rt.code) == native);
    rt.play(l, r, 2048, 48000);
    for (int i = 0; i < 2048; ++i)
      require(l[i] == 0 && r[i] == 0);
    rt.play(l, r, 0, 48000, 59, .533f);
    rt.play(l, r, 2048, 48000);
    float pk = *std::max_element(l, l + 2048);
    require(pk > .005f && pk < 1);
    rt.reset();
    rt.play(l, r, 2048, 48000);
    for (int i = 0; i < 2048; ++i)
      require(l[i] == 0 && r[i] == 0);
    rt.values[rt.controls[0].slot] = .4125;
    auto single = rt.single();
    require(std::abs(single.at("presets")[0]["values"]["choir"].get<double>() -
                     41.25) < 1.e-6);
    require(single.at("presets").size() == 1);
    Runtime copy;
    copy.prepare(single, 0, {}, &rt);
    require(copy.controls.size() == 10 && bool(copy.code) == native);
    for (float rate : {44100.f, 48000.f, 96000.f, 192000.f}) {
      copy.reset();
      copy.play(l, r, 0, rate, -5, 1);
      for (int k = 0; k < 128; ++k)
        copy.play(l, r, 0, rate, k, (k % 2) ? 1.f : .07f);
      for (int j = 0; j < 26; j++) {
        if (j == 2)
          for (int k = 0; k < 128; ++k)
            copy.play(l, r, 0, rate, k, 0);
        if (j == 9)
          copy.play(l, r, 0, rate, -5, 0);
        copy.play(l, r, 0, rate, -3, (j % 3) - 1.f);
        copy.play(l, r, 0, rate, -2, j % 2);
        copy.play(l, r, 2048, rate);
        for (int i = 0; i < 2048; ++i) {
          require(std::isfinite(l[i]) && std::isfinite(r[i]));
          peak = std::max({peak, std::abs(l[i]), std::abs(r[i])});
        }
      }
      require(peak > 0 && peak < .961f);
      if (copy.wasm)
        require(!copy.wasm->failed);
    }
    std::cout << j << " loaded, sounded, reset and exported. peak " << pk
              << "\n";
  }
  inst.open(argv[1], true);
  require(inst.current->preset == int(package["presets"].size()) - 1);
  std::cout << argv[2]
            << " full file, bank, reload, all keys, extreme controls: PASS. "
               "Stress peak "
            << peak << "\n";
  return 0;
} catch (const std::exception &e) {
  std::cerr << e.what() << "\n";
  return 1;
}
