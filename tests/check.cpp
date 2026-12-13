#include "../src/plugin.cpp"
#include <cassert>
#include <iostream>
#include <windows.h>
int main() try {
  clap_host_t host{};
  host.clap_version = CLAP_VERSION;
  host.get_extension = [](const clap_host_t *, const char *) -> const void * {
    return nullptr;
  };
  auto p = factory.create_plugin(&factory, &host, Descriptor.id);
  assert(p && p->init(p));
  auto frame =
      CreateWindowExW(0, L"STATIC", L"Test", WS_POPUP, 0, 0, W, H, nullptr,
                      nullptr, GetModuleHandleW(nullptr), nullptr);
  clap_window_t w{};
  w.api = CLAP_WINDOW_API_WIN32;
  w.win32 = frame;
  assert(frame && gui.create(p, w.api, false) && gui.set_parent(p, &w) &&
         gui.show(p));
  auto s = obj(p);
  auto click = [&](int x, int y) {
    SendMessageW(s->pane, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(x, y));
    SendMessageW(s->pane, WM_LBUTTONUP, 0, MAKELPARAM(x, y));
  };
  click(590, 106);
  assert(s->current->preset == 1);
  click(319, 168);
  assert(s->current->values[0] == .5);
  s->open("Wire.kotone");
  assert(s->current->controls[0].slot == 3 &&
         s->current->controls[1].slot == 0);
  click(319, 168);
  s->stamp = {};
  SendMessageW(s->pane, WM_TIMER, 1, 0);
  assert(s->current->values[3] == .5 && s->current->controls[0].slot == 3);
  s->rebind(0, 1);
  assert(s->current->controls[0].slot == 1 && s->current->values[1] == .5);
  auto before = s->current.get();
  try {
    s->change(Json::object(), 0);
    assert(false);
  } catch (const std::exception &) {
  }
  assert(before == s->current.get());
  Slots filled;
  filled.fill("reserved");
  auto spill = std::make_unique<Runtime>();
  spill->prepare(s->current->pack, 0, filled);
  assert(spill->controls[0].slot >= Num && spill->bindings == filled);
  for (auto file : {"Piano.kotone", "F308 Model.kotone"}) {
    if (!fs::exists(file))
      continue;
    s->open(file);
    auto &rt = *s->current;
    float l[1024], r[1024];
    rt.play(l, r, 1024, 48000, 60, .8f);
    assert(*std::max_element(l, l + 1024) > .0001f);
    auto single = rt.single();
    auto copy = std::make_unique<Runtime>();
    copy->prepare(single, 0, {});
    assert(copy->code == rt.code);
    float a[1024], b[1024];
    copy->play(a, b, 1024, 48000, 60, .8f);
    for (int i = 0; i < 1024; i++)
      assert(std::abs(a[i] - l[i]) < 1.e-5f);
    std::cout << file << " opened and exported" << std::endl;
  }
  gui.destroy(p);
  DestroyWindow(frame);
  p->destroy(p);
  std::cout << "Panel, reload, remap and failed replacement passed"
            << std::endl;
  // Test routing independently of the editor and of any optional DLL.
  auto glass = Json::parse(std::ifstream("Glass.kotone"));
  auto &module = glass["modules"]["pair"];
  constexpr auto win = "x86_64-pc-windows-msvc";
  auto verify = [&](bool native) {
    auto rt = std::make_unique<Runtime>();
    rt->prepare(glass, 0, {});
    assert(bool(rt->code) == native && bool(rt->wasm) != native);
    auto clone = std::make_unique<Runtime>();
    clone->prepare(rt->single(), 0, {}, rt.get());
    float l[512], r[512], a[512], b[512];
    rt->play(l, r, 0, 48000, 60, .8f);
    rt->play(l, r, 512, 48000);
    clone->play(a, b, 512, 48000);
    assert(*std::max_element(l, l + 512) > .001f);
    for (int i = 0; i < 512; ++i)
      assert(a[i] == 0 && b[i] == 0);
    clone->play(a, b, 0, 48000, 60, .8f);
    clone->play(a, b, 512, 48000);
    for (int i = 0; i < 512; ++i)
      assert(a[i] == l[i] && b[i] == r[i]);
  };
  verify(fs::exists(folder() / "LLVM-C.dll") &&
         module.at("bitcode").contains(win));
  if (fs::exists(folder() / "LLVM-C.dll") &&
      module.at("bitcode").contains(win)) {
    auto legacy = glass;
    legacy["formatVersion"] = 1;
    legacy["dsp"]["targets"] = Json::array({Json{{"triple", win}}});
    for (auto &payload : legacy["modules"]) {
      auto bc = payload.at("bitcode").at(win);
      payload = std::move(bc);
    }
    auto rt = std::make_unique<Runtime>();
    rt->prepare(legacy, 0, {});
    assert(rt->code && !rt->wasm && rt->single()["formatVersion"] == 1);
  }
  module["bitcode"] = Json::object();
  verify(false);
  module["bitcode"]["aarch64-apple-darwin"] = "4243c0de00000000";
  verify(false);
  module["bitcode"][win] = "4243c0de00000000";
  verify(false);
  module.erase("wasm");
  try {
    auto invalid = std::make_unique<Runtime>();
    invalid->prepare(glass, 0, {});
    assert(false);
  } catch (const std::exception &) {
  }
  std::cout << "Routing, fallback and instance isolation passed" << std::endl;
  Slots slots{};
  for (auto name : {"Glass", "Wire", "Glass"}) {
    Json data = Json::parse(std::ifstream(std::string(name) + ".kotone"));
    for (int i = 0; i < data.at("presets").size(); i++) {
      auto a = std::make_unique<Runtime>();
      a->prepare(data, i, slots);
      slots = a->bindings;
      auto b = std::make_unique<Runtime>();
      b->prepare(a->single(), 0, slots);
      float l[512], r[512], x[512], y[512];
      float peak = 0;
      for (int n = 0; n < 96; n++) {
        int key = n == 0 ? 60 : n == 12 ? 67 : -1;
        a->play(l, r, 512, 48000, key, 0.8);
        b->play(x, y, 512, 48000, key, 0.8);
        for (int j = 0; j < 512; j++) {
          assert(l[j] == x[j] && r[j] == y[j] && std::isfinite(l[j]));
          peak = std::max(peak, std::abs(l[j]));
        }
      }
      assert(peak > .001f);
      assert(a->controls[name[0] == 'G' ? 0 : 1].slot == 0);
      std::cout << name << i << " peak " << peak << std::endl;
    }
  }
} catch (std::exception &e) {
  std::cerr << e.what();
  return 1;
}
