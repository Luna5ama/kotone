#pragma once
#include <wasmtime.h>

// Only compiled code can be shared. Each Runtime owns a separate Wasmtime
// store, instance, globals, stack, DSP arena and scratch buffers.
struct WasmVoice {
  static constexpr int Block = 4096;
  static constexpr int Limit = 64 * 1024 * 1024;
  using Compiled = std::shared_ptr<wasmtime_module_t>;
  Compiled module;
  std::unique_ptr<wasmtime_store_t, decltype(&wasmtime_store_delete)> store{
      nullptr, wasmtime_store_delete};
  wasmtime_context_t *ctx = nullptr;
  wasmtime_func_t entry{};
  uint8_t *base = nullptr;
  int state{}, left{}, right{}, params{};
  bool failed = false;

  static wasm_engine_t *engine() {
    static std::unique_ptr<wasm_engine_t, decltype(&wasm_engine_delete)> engine(
        [] {
          auto config = wasm_config_new();
          // A DAW may unload the DLL. Avoid process-wide trap handlers
          // and compiler workers surviving the plug-in.
          wasmtime_config_signals_based_traps_set(config, false);
          wasmtime_config_parallel_compilation_set(config, false);
          return wasm_engine_new_with_config(config);
        }(),
        wasm_engine_delete);
    require(engine != nullptr);
    return engine.get();
  }
  static void check(wasmtime_error_t *error) {
    if (!error)
      return;
    wasm_name_t message;
    wasmtime_error_message(error, &message);
    std::string reason(message.data, message.size);
    wasm_name_delete(&message);
    wasmtime_error_delete(error);
    throw std::runtime_error(reason);
  }

  explicit WasmVoice(const std::string &hex, Compiled previous) {
    if (previous)
      module = std::move(previous);
    else {
      auto binary = decodeHex(hex);
      wasmtime_module_t *compiled = nullptr;
      check(wasmtime_module_new(engine(), (const uint8_t *)binary.data(),
                                binary.size(), &compiled));
      module.reset(compiled, wasmtime_module_delete);
    }
    store.reset(wasmtime_store_new(engine(), nullptr, nullptr));
    require(store != nullptr);
    wasmtime_store_limiter(store.get(), Limit, -1, 1, -1, 1);
    ctx = wasmtime_store_context(store.get());
    wasmtime_instance_t instance{};
    wasm_trap_t *trap = nullptr;
    check(
        wasmtime_instance_new(ctx, module.get(), nullptr, 0, &instance, &trap));
    if (trap) {
      wasm_trap_delete(trap);
      throw std::runtime_error("Wasm start trapped");
    }
    auto get = [&](Text name, wasmtime_extern_kind_t kind) {
      wasmtime_extern_t item;
      require(wasmtime_instance_export_get(ctx, &instance, name, strlen(name),
                                           &item));
      bool ok = item.kind == kind;
      auto value = item.of;
      wasmtime_extern_delete(&item);
      require(ok);
      return value;
    };
    entry = get("kotone_v1", WASMTIME_EXTERN_FUNC).func;
    auto memory = get("memory", WASMTIME_EXTERN_MEMORY).memory;
    auto heap = get("__heap_base", WASMTIME_EXTERN_GLOBAL).global;
    wasmtime_val_t v;
    wasmtime_global_get(ctx, &heap, &v);
    bool valid = v.kind == WASMTIME_I32 && v.of.i32 > 0 && v.of.i32 < Limit;
    if (valid)
      state = (v.of.i32 + 63) & ~63;
    wasmtime_val_unroot(&v);
    require(valid);
    left = state + ArenaSize;
    right = left + Block * sizeof(float);
    params = right + Block * sizeof(float);
    size_t needed = params + Num * sizeof(float);
    require(needed <= Limit);
    size_t bytes = wasmtime_memory_data_size(ctx, &memory);
    if (needed > bytes) {
      uint64_t old;
      check(wasmtime_memory_grow(ctx, &memory, (needed - bytes + 65535) / 65536,
                                 &old));
      bytes = wasmtime_memory_data_size(ctx, &memory);
    }
    require(bytes >= needed);
    wasmtime_store_limiter(store.get(), bytes, -1, 1, -1, 1);
    base = wasmtime_memory_data(ctx, &memory);
    memset(base + state, 0, needed - state);
    // A checked zero-frame call verifies the full argument and result
    // signature before installation, outside the audio callback.
    require(invoke(0, 48000, -1, 0, 0));
    reset();
  }

  void reset() {
    memset(base + state, 0, ArenaSize);
    failed = false;
  }

  bool invoke(int n, float rate, int key, float hz, float vel) {
    wasmtime_val_t args[9]{};
    auto integer = [&](int i, int x) {
      args[i].kind = WASMTIME_I32;
      args[i].of.i32 = x;
    };
    auto real = [&](int i, float x) {
      args[i].kind = WASMTIME_F32;
      args[i].of.f32 = x;
    };
    integer(0, state);
    integer(1, left);
    integer(2, right);
    integer(3, n);
    real(4, rate);
    integer(5, params);
    integer(6, key);
    real(7, hz);
    real(8, vel);
    wasm_trap_t *trap = nullptr;
    if (auto err =
            wasmtime_func_call(ctx, &entry, args, 9, nullptr, 0, &trap)) {
      wasmtime_error_delete(err);
      return false;
    }
    if (trap) {
      wasm_trap_delete(trap);
      return false;
    }
    return true;
  }

  void play(float *l, float *r, unsigned frames, float rate, const float *knobs,
            int key, float hz, float vel) {
    memcpy(base + params, knobs, Num * sizeof(float));
    unsigned offset = 0;
    do {
      unsigned n = std::min<unsigned>(Block, frames - offset);
      if (failed || !invoke(n, rate, key, hz, vel)) {
        failed = true;
        if (frames) {
          std::fill(l + offset, l + frames, 0.f);
          std::fill(r + offset, r + frames, 0.f);
        }
        return;
      }
      if (n) {
        memcpy(l + offset, base + left, n * sizeof(float));
        memcpy(r + offset, base + right, n * sizeof(float));
      }
      offset += n;
      key = -1;
      hz = vel = 0;
    } while (offset < frames);
  }
};
