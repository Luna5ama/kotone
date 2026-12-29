#pragma once
#include "default.h"
#include <array>
#include <atomic>
#include <cmath>
#include <deque>
#include <filesystem>
#include <fstream>
#include <future>
#include <json.hpp>
#include <memory>
#include <mutex>
#include <windows.h>
using Json = nlohmann::json;
namespace fs = std::filesystem;
using Ptr = void *;
using Text = const char *;
using Render = void (*)(void *, float *, float *, unsigned, float,
                        const float *, int, float, float);
extern "C" IMAGE_DOS_HEADER __ImageBase;
inline fs::path folder() {
  wchar_t path[32768];
  GetModuleFileNameW((HMODULE)&__ImageBase, path, 32768);
  return fs::path(path).parent_path();
}
inline void require(bool ok) {
  if (!ok)
    throw std::runtime_error("Invalid instrument");
}
inline HMODULE backend() {
  static HMODULE lib = LoadLibraryExW(
      (folder() / L"LLVM-C.dll").c_str(), nullptr,
      LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
  if (!lib)
    throw std::runtime_error("Missing LLVM-C.dll");
  return lib;
}
template <class F> F llvm(Text name) {
  auto fn = (F)GetProcAddress(backend(), name);
  require(fn != nullptr);
  return fn;
}
#define API(name, ret, ...) llvm<ret (*)(__VA_ARGS__)>("LLVM" #name)
inline void checked(Ptr error) {
  if (!error)
    return;
  auto msg = API(GetErrorMessage, char *, Ptr)(error);
  std::string reason(msg);
  API(DisposeErrorMessage, void, char *)(msg);
  throw std::runtime_error(reason);
}
inline std::string decodeHex(const std::string &hex) {
  require(hex.size() % 2 == 0);
  std::string bytes(hex.size() / 2, 0);
  auto digit = [](char c) {
    auto p = std::string_view("0123456789abcdef").find(c);
    require(p < 16);
    return int(p);
  };
  for (size_t i = 0; i < bytes.size(); ++i)
    bytes[i] = char(digit(hex[2 * i]) * 16 + digit(hex[2 * i + 1]));
  return bytes;
}
#include "Bank.h"
struct Module {
  Ptr jit = nullptr;
  Render render = nullptr;
  ~Module() {
    if (jit)
      if (auto err = API(OrcDisposeLLJIT, Ptr, Ptr)(jit))
        API(ConsumeError, void, Ptr)(err);
  }
  void compile(const std::string &bc, bool portable) {
    static std::once_flag init;
    std::call_once(init, [] {
      API(InitializeX86TargetInfo, void)();
      API(InitializeX86Target, void)();
      API(InitializeX86TargetMC, void)();
      API(InitializeX86AsmPrinter, void)();
    });
    require(bc.starts_with("BC\xc0\xde"));
    checked(API(OrcCreateLLJIT, Ptr, Ptr *, Ptr)(&jit, nullptr));
    auto raw = API(ContextCreate, Ptr)();
    // LLVM's default bitcode diagnostic handler can terminate the process
    // before ParseBitcodeInContext2 returns an error to the fallback path.
    using Diagnostic = void (*)(Ptr, Ptr);
    API(ContextSetDiagnosticHandler, void, Ptr, Diagnostic,
        Ptr)(raw, [](Ptr, Ptr) {}, nullptr);
    auto ctx = API(OrcCreateNewThreadSafeContextFromLLVMContext, Ptr, Ptr)(raw);
    auto mem = API(CreateMemoryBufferWithMemoryRangeCopy, Ptr, Text, size_t,
                   Text)(bc.data(), bc.size(), "kotone");
    Ptr mod = nullptr;
    auto bad =
        API(ParseBitcodeInContext2, int, Ptr, Ptr, Ptr *)(raw, mem, &mod);
    API(DisposeMemoryBuffer, void, Ptr)(mem);
    if (bad) {
      API(OrcDisposeThreadSafeContext, void, Ptr)(ctx);
      throw std::runtime_error("Unreadable Bitcode");
    }
    // Only retarget the entry point of explicitly portable scalar kernels.
    auto fn = API(GetNamedFunction, Ptr, Ptr, Text)(mod, "kotone_v1");
    auto triple = std::string_view(API(GetTarget, Text, Ptr)(mod));
    if (!fn || !triple.starts_with("x86_64-pc-windows-msvc")) {
      API(DisposeModule, void, Ptr)(mod);
      API(OrcDisposeThreadSafeContext, void, Ptr)(ctx);
      throw std::runtime_error("Incompatible instrument Bitcode");
    }
    if (portable) {
      auto cpu = API(GetHostCPUName, char *)();
      auto features = API(GetHostCPUFeatures, char *)();
      for (Text name : {"target-cpu", "tune-cpu", "target-features"}) {
        API(RemoveStringAttributeAtIndex, void, Ptr, unsigned, Text,
            unsigned)(fn, ~0u, name, unsigned(strlen(name)));
        API(AddTargetDependentFunctionAttr, void, Ptr, Text,
            Text)(fn, name, !strcmp(name, "target-features") ? features : cpu);
      }
      API(DisposeMessage, void, char *)(cpu);
      API(DisposeMessage, void, char *)(features);
    }
    auto tsm = API(OrcCreateNewThreadSafeModule, Ptr, Ptr, Ptr)(mod, ctx);
    API(OrcDisposeThreadSafeContext, void, Ptr)(ctx);
    auto dylib = API(OrcLLJITGetMainJITDylib, Ptr, Ptr)(jit);
    Ptr crt = nullptr;
    checked(API(OrcCreateDynamicLibrarySearchGeneratorForPath, Ptr, Ptr *, Text,
                char, Ptr, Ptr)(&crt, "ucrtbase.dll", 0, nullptr, nullptr));
    API(OrcJITDylibAddGenerator, void, Ptr, Ptr)(dylib, crt);
    checked(API(OrcLLJITAddLLVMIRModule, Ptr, Ptr, Ptr, Ptr)(jit, dylib, tsm));
    uint64_t address = 0;
    checked(API(OrcLLJITLookup, Ptr, Ptr, uint64_t *, Text)(jit, &address,
                                                            "kotone_v1"));
    render = reinterpret_cast<Render>(address);
  }
};
#undef API
constexpr int Num = 128;
constexpr int ArenaSize = 4 * 1024 * 1024;
#include "WasmVoice.h"
struct Control {
  std::string id, name, description, unit, identity;
  double low, high;
  bool log;
  // Names of the positions of a stepped control, one per whole number.
  std::vector<std::string> steps{};
  int slot = -1, dspIndex = -1;
  double normalize(double v) const {
    return log ? std::log(v / low) / std::log(high / low)
               : (v - low) / (high - low);
  }
  double real(double v) const {
    v = log ? low * std::pow(high / low, v) : low + (high - low) * v;
    return steps.empty() ? v : std::round(v);
  }
  std::string label(double v) const {
    size_t i = size_t(std::max(0., real(v) - low));
    return steps.empty() ? "" : steps[std::min(i, steps.size() - 1)];
  }
};
using Slots = std::array<std::string, Num>;
#include "Rack.h"
struct Runtime {
  rack::Rack rack;
  float outputGain = 1;
  Json pack;
  std::shared_ptr<const std::string> archive;
  Bank bank() const { return {pack, archive}; }
  std::string wasmBytes;
  Slots bindings{};
  std::array<std::atomic<double>, Num * 2> values{};
  std::vector<Control> controls;
  int preset = 0;
  std::shared_ptr<Module> code;
  std::unique_ptr<WasmVoice> wasm;
  struct alignas(64) Arena {
    unsigned char bytes[ArenaSize];
  };
  std::unique_ptr<Arena> state;
  void reset() {
    rack.reset();
    if (wasm)
      wasm->reset();
    else
      memset(state->bytes, 0, ArenaSize);
  }
  std::string moduleKey;
  static std::shared_ptr<Module> cached(const std::string &bc, bool portable) {
    // All cache access is on the loader thread. Keep the live ORC sessions,
    // never the mutable instrument state, for the eight latest variants.
    struct Item {
      std::string key;
      bool portable;
      std::shared_ptr<Module> code;
    };
    static std::mutex guard;
    static std::deque<Item> cache;
    std::lock_guard lock(guard);
    for (auto i = cache.begin(); i != cache.end(); ++i)
      if (i->portable == portable && i->key == bc) {
        auto result = i->code;
        std::rotate(cache.begin(), i, i + 1);
        return result;
      }
    auto code = std::make_shared<Module>();
    code->compile(bc, portable);
    cache.push_front({bc, portable, code});
    if (cache.size() > 8)
      cache.pop_back();
    return code;
  }
  void prepare(Bank data, int index, const Slots &old, Runtime *prev = nullptr,
               bool follow = false) {
    pack = std::move(data.manifest);
    archive = std::move(data.archive);
    std::unique_ptr<ZipReader> reader;
    if (archive)
      reader = std::make_unique<ZipReader>(*archive);
    auto bytes = [&](const Json &ref) {
      auto &s = ref.get_ref<const std::string &>();
      if (!reader)
        return decodeHex(s);
      require(s.starts_with("modules/"));
      return reader->read(s);
    };
    preset = index;
    bindings = old;
    constexpr Text target = "x86_64-pc-windows-msvc";
    bool legacy = pack.at("formatVersion") == 1;
    require((legacy || pack.at("formatVersion") == 2) &&
            pack.at("dsp").at("abiVersion") == 1);
    if (legacy)
      require(pack.at("dsp").at("targets").at(0).at("triple") == target);
    else {
      auto &structures = pack.at("structures");
      auto &modules = pack.at("modules");
      require(structures.is_array() && !structures.empty() &&
              modules.is_object());
      for (auto &item : structures) {
        auto &binary = modules.at(item.at("id").get<std::string>())
                           .at("wasm")
                           .get_ref<const std::string &>();
        if (!reader)
          require(binary.size() > 16 && binary.size() % 2 == 0 &&
                  binary.starts_with("0061736d01000000"));
      }
    }
    auto instrument = pack.at("instrumentId").get<std::string>();
    require(!instrument.empty() && pack.at("name").is_string());
    auto &bank = pack.at("presets");
    require(bank.is_array() && !bank.empty());
    for (auto &p : bank)
      require(p.at("name").is_string() && p.at("id").is_string());
    auto &selected = bank.at(index);
    float trim = selected.value("outputGainDb", 0.f);
    require(std::isfinite(trim) && trim >= -60 && trim <= 36);
    outputGain = rack::db(trim);
    moduleKey = selected.at("structure").get<std::string>();
    auto &defs = pack.at("controls");
    require(defs.is_array() && defs.size() <= Num);
    if (pack.at("dsp").value("inlineDecimator", false)) {
      require(defs.size() + 2 <= Num);
      rack.fx.decimateSlot = int(defs.size());
    }
    int dspIndex = 0;
    for (auto &item : defs) {
      // Retired factory controls keep their original ABI positions.
      int position = dspIndex++;
      if (item.value("retired", false))
        continue;
      Control c{item.at("id"),
                item.at("name"),
                item.at("description"),
                item.value("unit", ""),
                "",
                item.at("min"),
                item.at("max"),
                item.at("curve") == "log"};
      c.dspIndex = position;
      require(c.high > c.low && (!c.log || c.low > 0));
      if (item.contains("steps")) {
        c.steps = item.at("steps").get<std::vector<std::string>>();
        require(!c.log && c.low == std::round(c.low) &&
                c.high - c.low + 1 == double(c.steps.size()));
      }
      c.identity = Json::array({item.value("semantic", instrument + "/" + c.id),
                                c.low, c.high, c.unit, c.log})
                       .dump();
      for (auto &other : controls)
        require(c.id != other.id && c.identity != other.identity);
      auto it = std::find(bindings.begin(), bindings.end(), c.identity);
      if (it == bindings.end())
        it = std::find(bindings.begin(), bindings.end(), "");
      if (it == bindings.end() || !item.value("automatable", true)) {
        c.slot = Num + int(controls.size());
      } else {
        *it = c.identity;
        c.slot = int(it - bindings.begin());
      }
      double x = selected.at("values").at(c.id);
      require(x >= c.low && x <= c.high);
      values[c.slot] =
          follow && prev && c.slot < Num && prev->bindings[c.slot] == c.identity
              ? prev->values[c.slot].load()
              : c.normalize(x);
      if (item.value("semantic", "") == "common.arp.mode.v1")
        rack.play.embedded = position;
      controls.push_back(std::move(c));
    }
    auto &payload = pack.at("modules").at(moduleKey);
    bool portable = pack.at("dsp").value("portableEntry", false);
    if (legacy) {
      code = cached(bytes(payload), portable);
    } else {
      auto &structures = pack.at("structures");
      require(std::any_of(structures.begin(), structures.end(),
                          [&](auto &s) { return s.at("id") == moduleKey; }));
      if (payload.contains("bitcode") &&
          payload.at("bitcode").contains(target)) {
        try {
          code = cached(bytes(payload.at("bitcode").at(target)), portable);
        } catch (const std::exception &) {
          // A missing LLVM installation or incompatible optional module
          // must not prevent a portable instrument from opening.
        }
      }
      if (!code) {
        wasmBytes = bytes(payload.at("wasm"));
        WasmVoice::Compiled previous;
        if (prev && prev->wasm && prev->wasmBytes == wasmBytes)
          previous = prev->wasm->module;
        wasm = std::make_unique<WasmVoice>(wasmBytes, std::move(previous));
      }
    }
    if (code)
      state = std::make_unique<Arena>();
    rack.prepare(prev ? prev->rack.sampleRate : 48000);
    // A preset without a rack means a dry, polyphonic patch. Preserve live
    // edits only on an automatic refresh of the same unchanged rack.
    auto settings = selected.value("rack", Json::object());
    if (follow && prev) {
      auto &before = prev->pack.at("presets").at(prev->preset);
      if (settings == before.value("rack", Json::object()))
        settings = prev->rack.settings.save();
    }
    rack.settings.publish(settings, controls);
  }
  void play(float *l, float *r, unsigned frames, float rate, int key = -1,
            float vel = 0) {
    rack.run(
        l, r, frames, rate, key, vel, controls, values,
        [&](float *left, float *right, unsigned n, int event, float amount) {
          float hz = event < 0 ? 0 : 440 * std::exp2((event - 69) / 12.f);
          auto knobs = rack.play.knobs;
          if (wasm)
            wasm->play(left, right, n, rate, knobs, event, hz, amount);
          else
            code->render(state->bytes, left, right, n, rate, knobs, event, hz,
                         amount);
        });
    // The dry fast path bypasses the rack. Apply the same final trim to both paths.
    if (outputGain != 1)
      for (unsigned i = 0; i < frames; ++i) {
        l[i] *= outputGain;
        r[i] *= outputGain;
      }
  }
  std::string snapshot() {
    Json v = Json::array();
    for (auto &x : values)
      v.push_back(x.load());
    Json meta = {{"preset", preset}, {"slots", bindings}, {"values", v}};
    meta["rack"] = rack.settings.save();
    return bank().encode(&meta);
  }
  Bank single() {
    auto data = pack;
    auto p = data.at("presets").at(preset);
    for (auto &c : controls)
      p["values"][c.id] =
          std::clamp(c.real(values[c.slot].load()), c.low, c.high);
    p["rack"] = rack.settings.save();
    data["presets"] = Json::array({p});
    data["defaultPreset"] = p["id"];
    data["modules"] = Json{{moduleKey, pack["modules"][moduleKey]}};
    auto &structures = data["structures"];
    std::erase_if(structures.get_ref<Json::array_t &>(),
                  [&](auto &x) { return x.at("id") != moduleKey; });
    return {std::move(data), archive};
  }
};
