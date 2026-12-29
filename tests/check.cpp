#include "../src/plugin.cpp"
#include <cassert>
#include <chrono>
#include <iostream>
#include <thread>
#include <windows.h>
using namespace Microsoft::WRL;
template <class... I>
using Object = RuntimeClass<RuntimeClassFlags<ClassicCom>, I...>;
// DAW windows register a drop target of their own, FL Studio among them. OLE
// asks the innermost registered window, so the panel must be one.
struct HostTarget : Object<IDropTarget> {
  STDMETHODIMP DragEnter(IDataObject *, DWORD, POINTL, DWORD *e) override {
    *e = DROPEFFECT_COPY;
    return S_OK;
  }
  STDMETHODIMP DragOver(DWORD, POINTL, DWORD *e) override {
    *e = DROPEFFECT_COPY;
    return S_OK;
  }
  STDMETHODIMP DragLeave() override { return S_OK; }
  STDMETHODIMP Drop(IDataObject *, DWORD, POINTL, DWORD *) override {
    std::cout << "host took the drop" << std::endl;
    return S_OK;
  }
};
struct Source : Object<IDropSource> {
  ULONGLONG end = GetTickCount64() + 800;
  STDMETHODIMP QueryContinueDrag(BOOL, DWORD) override {
    return GetTickCount64() < end ? S_OK : DRAGDROP_S_DROP;
  }
  STDMETHODIMP GiveFeedback(DWORD) override {
    return DRAGDROP_S_USEDEFAULTCURSORS;
  }
};
// Drop a file on the middle of the window with the real OLE protocol. A hidden
// desktop has no mouse, so its messages are made up for OLE's drag window.
void drag(HWND frame, const std::wstring &file) {
  OleInitialize(nullptr);
  RECT r;
  GetWindowRect(frame, &r);
  auto at = MAKELPARAM((r.left + r.right) / 2, (r.top + r.bottom) / 2);
  std::atomic<bool> done = false;
  std::thread mouse([&, thread = GetCurrentThreadId()] {
    for (; !done; Sleep(30))
      for (HWND h = nullptr; (h = FindWindowExW(
                                  HWND_MESSAGE, h, L"CLIPBRDWNDCLASS", nullptr));)
        if (GetWindowThreadProcessId(h, nullptr) == thread)
          PostMessageW(h, WM_MOUSEMOVE, MK_LBUTTON, at);
  });
  ComPtr<IShellItem> item;
  ComPtr<IDataObject> data;
  DWORD effect = 0;
  if (SUCCEEDED(SHCreateItemFromParsingName(file.c_str(), nullptr,
                                            IID_PPV_ARGS(&item))) &&
      SUCCEEDED(
          item->BindToHandler(nullptr, BHID_DataObject, IID_PPV_ARGS(&data))))
    DoDragDrop(data.Get(), Make<Source>().Get(), DROPEFFECT_COPY, &effect);
  done = true;
  mouse.join();
  std::cout << "drop effect " << effect << std::endl;
  OleUninitialize();
}
#include "panel_timing.h"
#include "filters.h"

Json legacyJson(const char *name) {
  std::ifstream file(name, std::ios::binary);
  auto bank = Bank::load(file);
  if (!bank.archive)
    return bank.manifest;
  ZipReader reader(*bank.archive);
  auto hex = [&](Json &ref) {
    std::string text;
    constexpr auto digits = "0123456789abcdef";
    for (unsigned char b : reader.read(ref.get<std::string>())) {
      text += digits[b >> 4];
      text += digits[b & 15];
    }
    ref = text;
  };
  for (auto &m : bank.manifest["modules"]) {
    hex(m["wasm"]);
    for (auto &bc : m["bitcode"])
      hex(bc);
  }
  bank.manifest.erase("containerVersion");
  return bank.manifest;
}

// Show the real panel for tests/editor.py. --hidden puts it on a separate
// desktop, so a test run takes neither focus nor mouse from the user.
int show(int argc, char **argv) {
  if (!strcmp(argv[1], "--hidden")) {
    auto desk = CreateDesktopW(L"KotoneTest", nullptr, nullptr, 0, GENERIC_ALL,
                               nullptr);
    require(desk != nullptr);
    std::wstring line = GetCommandLineW();
    line.replace(line.find(L"--hidden"), 8, L"--panel ");
    wchar_t name[] = L"WinSta0\\KotoneTest";
    STARTUPINFOW start{sizeof start};
    start.lpDesktop = name;
    start.dwFlags = STARTF_USESTDHANDLES;
    start.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    start.hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE);
    start.hStdError = GetStdHandle(STD_ERROR_HANDLE);
    PROCESS_INFORMATION child{};
    require(CreateProcessW(nullptr, line.data(), nullptr, nullptr, TRUE, 0,
                           nullptr, nullptr, &start, &child));
    WaitForSingleObject(child.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(child.hProcess, &code);
    return int(code);
  }
  SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
  OleInitialize(nullptr);
  // Exercise the host menu bridge, including hosts which decline a popup.
  static clap_host_context_menu_t context{};
  static clap_id lastMenu = CLAP_INVALID_ID;
  static bool acceptMenu = false;
  context.can_popup = [](const clap_host_t *) { return true; };
  context.popup = [](const clap_host_t *, const clap_context_menu_target_t *t,
                     int32_t screen, int32_t x, int32_t y) {
    require(t && t->kind == CLAP_CONTEXT_MENU_TARGET_KIND_PARAM);
    require(screen == 0 && x > 0 && y > 0);
    lastMenu = t->id;
    return acceptMenu;
  };
  clap_host_t host{};
  host.clap_version = CLAP_VERSION;
  host.get_extension = [](const clap_host_t *, const char *id) -> const void * {
    return !strcmp(id, CLAP_EXT_CONTEXT_MENU) ? &context : nullptr;
  };
  auto p = factory.create_plugin(&factory, &host, Descriptor.id);
  require(p && p->init(p));
  static Instrument *s = obj(p);
  bool timing = argc > 2 && !strcmp(argv[2], "--timing");
  bool lifecycle = argc > 2 && !strcmp(argv[2], "--lifecycle");
  if (!lifecycle && argc > (timing ? 3 : 2))
    s->open(argv[timing ? 3 : 2]);
  uint32_t w, h;
  gui.get_size(p, &w, &h);
  WNDCLASSW cls{};
  cls.lpszClassName = L"KotoneTest";
  cls.hInstance = GetModuleHandleW(nullptr);
  cls.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
  cls.lpfnWndProc = [](HWND h, UINT m, WPARAM w, LPARAM l) -> LRESULT {
    if (m == WM_SIZE && s->pane)
      gui.set_size(&s->plugin, LOWORD(l), HIWORD(l));
    if (m == WM_APP + 2) {
      if (w) {
        acceptMenu = !acceptMenu;
        lastMenu = CLAP_INVALID_ID;
      }
      std::cout << lastMenu << std::endl;
      return 0;
    }
    if (m == WM_APP + 3) {
      std::array<float, Monitor::Size> left, right;
      for (unsigned i = 0; i < left.size(); ++i) {
        left[i] = .5f * std::sin(2 * rack::pi * i / 32);
        right[i] = -left[i];
      }
      s->monitor.push(left.data(), right.data(), Monitor::Size);
      s->panel->sendValues();
      std::cout << "sent" << std::endl;
      return 0;
    }
    if (m == WM_APP + 1) {
      auto p = &s->plugin;
      if (w) {
        gui.destroy(p);
        assert(!s->pane && s->panel && s->panel->parking);
        assert(!s->panel->pane && s->panel->inbox.empty());
        std::cout << "parked" << std::endl;
      } else {
        auto old = s->panel;
        clap_window_t window{CLAP_WINDOW_API_WIN32};
        window.win32 = h;
        assert(gui.create(p, window.api, false) && gui.set_parent(p, &window) &&
               gui.show(p));
        assert(s->panel == old && old->pane == s->pane && !old->parking);
        std::cout << "resumed" << std::endl;
      }
      return 0;
    }
    if (m == WM_APP) {
      // Typing in the panel, then what has the keyboard afterwards.
      if (w) {
        SetFocus(h);
        s->panel->tick();
        s->panel->controller->MoveFocus(
            COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
      }
      auto focus = GetFocus();
      std::cout << "focus "
                << (focus == h                    ? "host"
                    : IsChild(s->pane, focus) ? "panel"
                                              : "none")
                << std::endl;
    }
    if (m == WM_DESTROY)
      PostQuitMessage(0);
    return DefWindowProcW(h, m, w, l);
  };
  RegisterClassW(&cls);
  RECT r{0, 0, LONG(w), LONG(h)};
  AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);
  auto frame = CreateWindowW(cls.lpszClassName, L"Kotone panel",
                             WS_OVERLAPPEDWINDOW | WS_VISIBLE | WS_CLIPCHILDREN,
                             40, 40, r.right - r.left, r.bottom - r.top,
                             nullptr, nullptr, cls.hInstance, nullptr);
  require(frame != nullptr);
  clap_window_t window{};
  window.api = CLAP_WINDOW_API_WIN32;
  window.win32 = frame;
  if (timing || lifecycle) {
    if (timing)
      timePanel(p, window);
    else
      checkPanelLifecycle(p, window);
    p->destroy(p);
    DestroyWindow(frame);
    return 0;
  }
  require(gui.create(p, window.api, false) && gui.set_parent(p, &window) &&
          gui.show(p));
  auto target = Make<HostTarget>();
  RegisterDragDrop(frame, target.Get());
  // Lines from the test are commands or files to drop. The end closes the panel.
  if (GetFileType(GetStdHandle(STD_INPUT_HANDLE)) == FILE_TYPE_PIPE)
    std::thread([frame] {
      for (std::string line; std::getline(std::cin, line);) {
        if (line == "enter" || line == "focus")
          PostMessageW(frame, WM_APP, line == "enter", 0);
        else if (line == "park" || line == "resume")
          PostMessageW(frame, WM_APP + 1, line == "park", 0);
        else if (line == "toggleMenu" || line == "lastMenu")
          PostMessageW(frame, WM_APP + 2, line == "toggleMenu", 0);
        else if (line == "spectrum")
          PostMessageW(frame, WM_APP + 3, 0, 0);
        else
          drag(frame, wide(line));
      }
      PostMessageW(frame, WM_CLOSE, 0, 0);
    }).detach();
  MSG msg;
  while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
    TranslateMessage(&msg);
    DispatchMessageW(&msg);
  }
  p->destroy(p);
  return 0;
}
int main(int argc, char **argv) try {
  _set_error_mode(_OUT_TO_STDERR);
  if (argc > 1)
    return show(argc, argv);
  checkFilters();
  clap_host_t host{};
  host.clap_version = CLAP_VERSION;
  host.get_extension = [](const clap_host_t *, const char *) -> const void * {
    return nullptr;
  };
  auto p = factory.create_plugin(&factory, &host, Descriptor.id);
  assert(p && p->init(p));
  auto s = obj(p);
  uint32_t wide = 0, tall = 0;
  assert(gui.set_scale(p, 1.5) && gui.get_size(p, &wide, &tall) &&
         wide == 1920 && tall == 1080);
  assert(gui.set_scale(p, 1) && gui.get_size(p, &wide, &tall) &&
         wide == 1280 && tall == 720);
  auto frame =
      CreateWindowExW(0, L"STATIC", L"Test", WS_POPUP, 0, 0, s->width,
                      s->height, nullptr, nullptr, GetModuleHandleW(nullptr),
                      nullptr);
  clap_window_t w{};
  w.api = CLAP_WINDOW_API_WIN32;
  w.win32 = frame;
  assert(frame && gui.create(p, w.api, false) && gui.set_parent(p, &w) &&
         gui.show(p));
  auto tell = [&](Json msg) {
    msg["rev"] = s->rev;
    s->panel->handle(msg);
  };
  auto set = [&](int slot, double v) {
    tell({{"type", "set"}, {"slot", slot}, {"value", v}});
  };
  // Host-side rack edits must be exportable before another audio block.
  Json patch = {{"params", {{"mode", 1}, {"length", 7}, {"eq3Gain", 5}}},
                {"enabled", {{"eq", true}}},
                {"steps", Json::array({Json{{"A", .63}}})},
                {"routes", Json::array({Json{{"from", "A"},
                                             {"to", "@" + s->current->controls[1].identity},
                                             {"direction", 2}, {"depth", .4}, {"offset", -.1}}})}};
  tell({{"type", "rack"}, {"rack", patch}});
  auto exported = std::make_unique<Runtime>();
  exported->prepare(Bank::parse(s->current->single().encode()), 0, {});
  assert(exported->rack.settings.save() == patch);
  float left[500], right[500];
  exported->play(left, right, 500, 48000, 60, .8f);
  assert(exported->rack.cursor == 0 && exported->rack.play.knobs[1] > 0);
  auto malformed = patch;
  malformed["params"]["length"] = 0;
  try {
    tell({{"type", "rack"}, {"rack", malformed}});
    assert(false);
  } catch (const std::exception &) {
    assert(s->current->rack.settings.save() == patch);
  }
  tell({{"type", "preset"}, {"index", 1}});
  // Release Glass may have a factory output guard. In either build this
  // must be precisely the destination preset, with no temporary routes.
  assert(s->current->rack.settings.save() ==
         s->current->pack["presets"][1].value("rack", Json::object()));
  assert(s->current->preset == 1);
  // No previous pattern, voice, steps, routes or effects may reach the next
  // sound. Check audio as well as the state that the panel receives.
  auto compareDry = [&] {
    auto clean = std::make_unique<Runtime>();
    clean->prepare(s->current->bank(), s->current->preset, {});
    float a[500], b[500];
    for (auto *rt : {clean.get(), s->current.get()}) {
      rt->play(left, right, 0, 48000, 60, .8f);
      rt->play(left, right, 0, 48000, 67, .7f);
    }
    clean->play(a, b, 500, 48000);
    s->current->play(left, right, 500, 48000);
    assert(s->current->rack.cursor == -1);
    for (int i = 0; i < 500; ++i)
      assert(a[i] == left[i] && b[i] == right[i]);
  };
  compareDry();
  auto customized = s->current->bank();
  customized.manifest["presets"][0]["rack"] = patch;
  customized.manifest["presets"][1]["rack"] = {{"params", {{"voice", 2}}}};
  s->change(std::move(customized), 0);
  assert(s->current->rack.settings.save() == patch);
  tell({{"type", "preset"}, {"index", 1}});
  assert(s->current->rack.settings.save() ==
         s->current->pack["presets"][1]["rack"]);
  set(0, .5);
  assert(s->current->values[0] == .5);
  // One gesture per edited slot, ordered across both words. Multiple edits
  // before a flush report only the last value. Local controls stay local.
  set(127, .125);
  set(64, .75);
  set(63, .5);
  set(127, .625);
  set(Num, 1.);
  std::vector<std::pair<unsigned, double>> edits;
  clap_output_events_t out{
      &edits, [](const clap_output_events_t *out, const clap_event_header_t *h) {
        auto &events = *static_cast<decltype(edits) *>(out->ctx);
        if (h->type == CLAP_EVENT_PARAM_VALUE) {
          auto e = reinterpret_cast<const clap_event_param_value_t *>(h);
          events.emplace_back(e->param_id - Base, e->value);
        }
        return true;
      }};
  params.flush(p, nullptr, nullptr);
  params.flush(p, nullptr, &out);
  params.flush(p, nullptr, &out);
  assert((edits == decltype(edits){{0, .5}, {63, .5}, {64, .75}, {127, .625}}));
  // A rack knob and a local instrument control can have the same offset
  // after K128. They must never share storage, gestures or a menu target.
  assert(params.count(p) == HostParams);
  for (unsigned i = Num; i < HostParams; ++i) {
    clap_param_info_t info;
    assert(params.get_info(p, i, &info) && info.id == Base + i &&
           info.flags & CLAP_PARAM_IS_AUTOMATABLE);
    double value = -1, parsed = -1;
    char label[128]{};
    assert(params.get_value(p, info.id, &value) &&
           value >= info.min_value && value <= info.max_value &&
           params.value_to_text(p, info.id, value, label, sizeof label) &&
           params.text_to_value(p, info.id, label, &parsed) &&
           std::abs(parsed - value) < .0001);
  }
  edits.clear();
  tell({{"type", "rackParams"}, {"params", {{"eq1Slope", 5}, {"eq1Freq", 125}}}});
  params.flush(p, nullptr, &out);
  assert(edits.size() == 2 && edits[0].first == Num + rack::Band + 1 &&
         edits[1].first == Num + rack::Slope && edits[1].second == 5);
  assert(s->current->values[Num] == 1.);
  clap_event_param_value_t automation{};
  automation.header = {sizeof automation, 0, CLAP_CORE_EVENT_SPACE_ID,
                       CLAP_EVENT_PARAM_VALUE, 0};
  automation.param_id = Base + Num + rack::Gain;
  automation.value = -12;
  s->event(*s->current, &automation.header);
  tell({{"type", "rackEdit"}, {"patch", {{"protect", true}}}});
  auto automated = s->current->rack.settings.save();
  assert(automated["params"]["level"] == -12 &&
         automated["params"]["eq1Slope"] == 5 && !automated.contains("protect"));
  s->current->play(left, right, 32, 48000);
  assert(s->current->rack.play.v[rack::Gain] == -12);
  assert(s->current->single().manifest["presets"][0]["rack"] == automated);
  Json snap;
  Bank::parse(s->current->snapshot(), &snap);
  assert(snap["rack"] == automated);
  edits.clear();
  params.flush(p, nullptr, &out);
  assert(edits.empty());
  s->panel->handle(
      {{"type", "set"}, {"rev", s->rev - 1}, {"slot", 0}, {"value", .9}});
  assert(s->current->values[0] == .5);
  tell({{"type", "rack"}, {"rack", patch}});
  tell({{"type", "load"}, {"path", "Wire.kotone"}});
  assert(s->current->rack.settings.save() ==
         s->current->pack["presets"][s->current->preset].value("rack", Json::object()));
  compareDry();
  assert(s->error.is_null() && s->origin == "file" &&
         s->current->controls[0].slot == 3 &&
         s->current->controls[1].slot == 0);
  set(3, .5);
  tell({{"type", "rack"}, {"rack", patch}});
  s->stamp = {};
  assert(s->follow() && s->error.is_null() && !s->follow());
  assert(s->current->values[3] == .5 && s->current->controls[0].slot == 3);
  assert(s->current->rack.settings.save() == patch);
  auto updated = s->current->bank();
  auto &entry = updated.manifest["presets"][s->current->preset];
  entry["rack"] = {{"enabled", {{"chorus", true}}}};
  s->change(updated, s->current->preset, true);
  assert(s->current->rack.settings.save() == entry["rack"]);
  entry.erase("rack");
  s->change(updated, s->current->preset, true);
  assert(s->current->rack.settings.save() == Json::object());
  auto saved = s->current->snapshot();
  assert(saved.starts_with("PK"));
  Json settings;
  auto restored = Bank::parse(saved, &settings);
  assert(restored.manifest == s->current->pack && settings["values"][3] == .5);
  auto kept = s->current.get();
  tell({{"type", "load"}, {"path", "Nowhere.kotone"}});
  assert(s->error["code"] == "missing" && s->source == "Wire.kotone");
  std::ofstream("Damaged.kotone", std::ios::binary)
      << saved.substr(0, saved.size() / 2);
  tell({{"type", "load"}, {"path", "Damaged.kotone"}});
  assert(s->error["code"] == "invalid" && s->current.get() == kept);
  std::ofstream("Damaged.kotone") << "{";
  tell({{"type", "load"}, {"path", "Damaged.kotone"}});
  fs::remove("Damaged.kotone");
  assert(s->error["code"] == "invalid" && s->current.get() == kept);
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
  spill->prepare(s->current->bank(), 0, filled);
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
  // A control with labelled steps. The host sees labels and whole numbers.
  auto geared = legacyJson("Glass.kotone");
  auto &gear = geared["controls"][0];
  gear["type"] = "steps";
  gear["steps"] = {"1/4", "1/8", "1/16"};
  gear["min"] = 0;
  gear["max"] = 2;
  gear["default"] = 1;
  for (auto &preset : geared["presets"])
    preset["values"][gear["id"].get<std::string>()] = 1;
  std::ofstream("Geared.kotone") << geared;
  tell({{"type", "load"}, {"path", "Geared.kotone"}});
  assert(s->error.is_null());
  const int slot = s->current->controls[0].slot;
  char text[64];
  double value = -1;
  for (auto [v, name] : {std::pair{0., "1/4"}, {.45, "1/8"}, {1., "1/16"}}) {
    set(slot, v);
    assert(params.value_to_text(p, Base + slot, v, text, sizeof text) &&
           !strcmp(text, name));
    assert(params.text_to_value(p, Base + slot, name, &value) &&
           std::abs(value - v) < .06);
  }
  assert(s->current->controls[0].real(.45) == 1);
  gear["steps"] = {"1/4", "1/8"};
  std::ofstream("Geared.kotone") << geared;
  tell({{"type", "load"}, {"path", "Geared.kotone"}});
  assert(s->error["code"] == "invalid");
  fs::remove("Geared.kotone");
  gui.destroy(p);
  DestroyWindow(frame);
  p->destroy(p);
  std::cout << "Panel, reload, remap and failed replacement passed"
            << std::endl;
  // Test routing independently of the editor and of any optional DLL.
  auto glass = legacyJson("Glass.kotone");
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
    assert(rt->code && !rt->wasm &&
           rt->single().manifest["formatVersion"] == 1);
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
    std::ifstream file(std::string(name) + ".kotone", std::ios::binary);
    auto data = Bank::load(file);
    for (int i = 0; i < data.manifest.at("presets").size(); i++) {
      auto a = std::make_unique<Runtime>();
      a->prepare(data, i, slots);
      slots = a->bindings;
      auto b = std::make_unique<Runtime>();
      b->prepare(Bank::parse(a->single().encode()), 0, slots);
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
