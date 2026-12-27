// CLAP instrument bridge. Exposes editable global controls through the host
// parameter editor.
#include <atomic>
#include <bit>
#include <clap/clap.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>

#include <windows.h>

#include <WebView2.h>
#include <commctrl.h>
#include <commdlg.h>
#include <deque>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <wrl.h>
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "comdlg32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "shlwapi.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "version.lib")

#include "Runtime.h"
#include "Monitor.h"
#include "Version.h"
namespace {

using Plugin = const clap_plugin_t *;
struct Panel;
constexpr const char *Features[] = {CLAP_PLUGIN_FEATURE_INSTRUMENT,
                                    CLAP_PLUGIN_FEATURE_SYNTHESIZER,
                                    CLAP_PLUGIN_FEATURE_STEREO, nullptr};
const clap_plugin_descriptor_t Descriptor = {CLAP_VERSION,
                                             "dev.luna5ama.kotone.1",
                                             "Kotone",
                                             "Kotone",
                                             "",
                                             "",
                                             "",
                                             KOTONE_VERSION,
                                             "Programmable instrument host",
                                             Features};
constexpr clap_id Base = 2100;
// Local instrument slots in Runtime::values[Num..] never have host IDs.
// Append the rack after K128 without reusing any of those storage locations.
constexpr unsigned HostParams = Num + rack::Count;
double paramValue(Runtime &rt, unsigned index) {
  if (index < Num)
    return rt.values[index];
  int i = int(index) - Num;
  rack::Settings::Read read(rt.rack.settings);
  return rack::defs[i].hostValue(read.ptr->params->get(i));
}
struct Instrument {
  clap_plugin_t plugin{};
  const clap_host_t *host;
  HWND pane = nullptr;
  std::shared_ptr<Panel> panel;
  double scale = GetDpiForSystem() / 96.;
  bool hostScale = false;
  int width = int(1280 * scale), height = int(720 * scale);
  void rescale(double next) {
    width = int(std::lround(width * next / scale));
    height = int(std::lround(height * next / scale));
    scale = next;
  }
  float rate = 48000;
  Monitor monitor;
  fs::path source;
  fs::file_time_type stamp{};
  // "builtin", "file" while following source, or "project".
  std::string origin = "builtin";
  Json error;
  unsigned rev = 1;
  std::atomic<Runtime *> active{};
  std::atomic<unsigned> readers{0};
  std::unique_ptr<Runtime> current;
  std::vector<std::unique_ptr<Runtime>> retired;
  // The audio thread normally has no edits to flush. Only exchange words
  // with pending edits instead of a locked write for every parameter.
  std::atomic<uint64_t> dirty[(HostParams + 63) / 64]{};
  void markEdited(unsigned slot) {
    dirty[slot / 64].fetch_or(uint64_t(1) << (slot % 64));
  }
  void requestFlush() {
    auto ext = (const clap_host_params_t *)host->get_extension(host, CLAP_EXT_PARAMS);
    if (ext && ext->request_flush)
      ext->request_flush(host);
  }
  struct Read {
    Instrument &s;
    Runtime *data;
    Read(Instrument &o) : s(o) {
      s.readers++;
      data = s.active.load();
    }
    ~Read() { s.readers--; }
  };
  explicit Instrument(const clap_host_t *h) : host(h) {
    current = std::make_unique<Runtime>();
    current->prepare(
        Bank::parse(std::string(reinterpret_cast<const char *>(initial),
                                sizeof initial)),
        0, {});
    active = current.get();
  }
  void install(std::unique_ptr<Runtime> next) {
    for (auto &bits : dirty)
      bits.store(0);
    retired.push_back(std::move(current));
    current = std::move(next);
    active.store(current.get());
    if (!readers.load())
      retired.clear();
    ++rev;
    auto ext =
        (const clap_host_params_t *)host->get_extension(host, CLAP_EXT_PARAMS);
    if (ext)
      ext->rescan(host, CLAP_PARAM_RESCAN_VALUES | CLAP_PARAM_RESCAN_INFO);
  }
  void rebind(int index, int target) {
    require(target >= 0 && target < Num);
    auto &old = *current;
    auto &src = old.controls.at(index);
    if (src.slot == target)
      return;
    auto slots = old.bindings;
    if (src.slot < Num)
      std::swap(slots[src.slot], slots[target]);
    else
      slots[target] = src.identity;
    auto next = std::make_unique<Runtime>();
    next->prepare(old.bank(), old.preset, slots, &old);
    for (size_t i = 0; i < old.controls.size(); ++i)
      next->values[next->controls[i].slot] =
          old.values[old.controls[i].slot].load();
    next->rack.settings.publish(old.rack.settings.save(), next->controls);
    install(std::move(next));
  }
  void change(Bank pack, int index, bool follow = false) {
    auto r = std::make_unique<Runtime>();
    r->prepare(std::move(pack), index, current->bindings, current.get(),
               follow);
    install(std::move(r));
  }
  void open(const fs::path &path, bool follow = false) {
    auto time = fs::last_write_time(path);
    std::ifstream file(path, std::ios::binary);
    if (!file)
      throw fs::filesystem_error(
          "Unreadable", std::make_error_code(std::errc::permission_denied));
    auto bank = Bank::load(file);
    auto &data = bank.manifest;
    auto id = data.at("defaultPreset");
    if (follow) {
      if (data.at("instrumentId") != current->pack.at("instrumentId"))
        throw std::domain_error("Different instrument");
      id = current->pack["presets"][current->preset]["id"];
    }
    int i = 0;
    for (auto &p : data.at("presets")) {
      if (p.at("id") == id)
        break;
      ++i;
    }
    change(std::move(bank), i, follow);
    source = path;
    stamp = time;
    origin = "file";
  }
  // Open a file for the panel. A failure keeps the current sound.
  void load(const fs::path &path, bool follow = false) {
    Json failed;
    try {
      open(path, follow);
      error = nullptr;
      return;
    } catch (const fs::filesystem_error &) {
      failed = {{"code", "missing"}};
    } catch (const std::domain_error &) {
      failed = {{"code", "other"}};
    } catch (const std::exception &e) {
      failed = {{"code", "invalid"}, {"detail", e.what()}};
    }
    auto name = path.u8string();
    failed["action"] = "load";
    failed["file"] = std::string(name.begin(), name.end());
    error = std::move(failed);
  }
  // Reload the followed file after it changed. True when there is news.
  bool follow() {
    if (source.empty())
      return false;
    std::error_code err;
    auto t = fs::last_write_time(source, err);
    if (err || t == stamp)
      return false;
    stamp = t;
    load(fs::path(source), true);
    return true;
  }
  void notify(Runtime &rt, const clap_output_events_t *out) {
    if (!out)
      return;
    for (unsigned word = 0; word < std::size(dirty); ++word) {
      if (!dirty[word].load())
        continue;
      for (auto bits = dirty[word].exchange(0); bits; bits &= bits - 1) {
        unsigned i = word * 64 + std::countr_zero(bits);
        clap_event_param_gesture_t g{};
        g.header = {sizeof(g), 0, CLAP_CORE_EVENT_SPACE_ID,
                    CLAP_EVENT_PARAM_GESTURE_BEGIN, 0};
        g.param_id = Base + i;
        out->try_push(out, &g.header);
        clap_event_param_value_t v{};
        v.header = {sizeof(v), 0, CLAP_CORE_EVENT_SPACE_ID,
                    CLAP_EVENT_PARAM_VALUE, 0};
        v.param_id = Base + i;
        v.value = paramValue(rt, i);
        v.note_id = v.port_index = v.channel = v.key = -1;
        out->try_push(out, &v.header);
        g.header.type = CLAP_EVENT_PARAM_GESTURE_END;
        out->try_push(out, &g.header);
      }
    }
  }
  void event(Runtime &rt, const clap_event_header_t *h, float *l = nullptr,
             float *r = nullptr) {
    if (!h || h->space_id != CLAP_CORE_EVENT_SPACE_ID)
      return;
    if (l && h->type == CLAP_EVENT_TRANSPORT) {
      auto tr = (const clap_event_transport_t *)h;
      if (tr->flags & CLAP_TRANSPORT_HAS_TEMPO)
        rt.play(l, r, 0, rate, -4, float(tr->tempo));
    }
    if (h->type == CLAP_EVENT_PARAM_VALUE) {
      auto &v = *(const clap_event_param_value_t *)h;
      unsigned index = v.param_id - Base;
      if (index >= HostParams || !std::isfinite(v.value))
        return;
      if (index < Num)
        rt.values[index] = std::clamp(v.value, 0., 1.);
      else {
        int i = int(index) - Num;
        rack::Settings::Read read(rt.rack.settings);
        read.ptr->params->set(i, rack::defs[i].fromHost(v.value));
      }
    } else if (l) {
      if (h->type <= CLAP_EVENT_NOTE_CHOKE) {
        auto &n = *(const clap_event_note_t *)h;
        if (n.key >= 0)
          rt.play(l, r, 0, rate, n.key,
                  h->type == CLAP_EVENT_NOTE_ON ? float(n.velocity) : 0);
        else
          rt.reset();
      } else if (h->type == CLAP_EVENT_MIDI) {
        auto m = ((const clap_event_midi_t *)h)->data;
        int op = m[0] >> 4;
        if (op == 8 || op == 9)
          rt.play(l, r, 0, rate, m[1], op == 9 ? m[2] / 127.f : 0);
        if (op == 11 && m[1] == 1)
          rt.play(l, r, 0, rate, -2, m[2] / 127.f);
        if (op == 11 && m[1] == 64)
          rt.play(l, r, 0, rate, -5, m[2] / 127.f);
        if (op == 14)
          rt.play(l, r, 0, rate, -3, (m[1] + 128 * m[2] - 8192) / 8192.f);
        if (op == 11 && (m[1] == 123 || m[1] == 120))
          rt.reset();
      }
    }
  }
};
Instrument *obj(Plugin p) { return (Instrument *)p->plugin_data; }
clap_process_status CLAP_ABI process(Plugin p, const clap_process_t *io) {
  auto &s = *obj(p);
  Instrument::Read read(s);
  auto &rt = *read.data;
  s.notify(rt, io->out_events);
  if (!io->audio_outputs_count || !io->audio_outputs[0].data32)
    return CLAP_PROCESS_ERROR;
  auto output = io->audio_outputs[0].data32;
  io->audio_outputs[0].constant_mask = 0;
  if (io->transport && (io->transport->flags & CLAP_TRANSPORT_HAS_TEMPO))
    rt.play(output[0], output[1], 0, s.rate, -4, float(io->transport->tempo));
  auto in = io->in_events;
  unsigned at = 0;
  auto run = [&](unsigned end) {
    if (end > at) {
      rt.play(output[0] + at, output[1] + at, end - at, s.rate);
      at = end;
    }
  };
  for (unsigned i = 0; in && i < in->size(in); ++i) {
    auto h = in->get(in, i);
    run(std::min(io->frames_count, h->time));
    s.event(rt, h, output[0] + at, output[1] + at);
  }
  run(io->frames_count);
  s.monitor.push(output[0], output[1], io->frames_count);
  return CLAP_PROCESS_CONTINUE;
}

const clap_plugin_audio_ports_t audioPorts = {
    [](Plugin, bool input) -> uint32_t { return input ? 0 : 1; },
    [](Plugin, uint32_t idx, bool input, clap_audio_port_info_t *a) {
      if (idx || input)
        return false;
      *a = {};
      a->id = 0;
      std::strcpy(a->name, "Stereo");
      a->flags = CLAP_AUDIO_PORT_IS_MAIN;
      a->port_type = CLAP_PORT_STEREO;
      a->channel_count = 2;
      a->in_place_pair = CLAP_INVALID_ID;
      return true;
    }};
const clap_plugin_note_ports_t notePorts = {
    [](Plugin, bool input) -> uint32_t { return input ? 1 : 0; },
    [](Plugin, uint32_t idx, bool input, clap_note_port_info_t *a) {
      if (idx || !input)
        return false;
      *a = {};
      a->id = 0;
      std::strcpy(a->name, "Notes");
      a->supported_dialects = CLAP_NOTE_DIALECT_CLAP | CLAP_NOTE_DIALECT_MIDI;
      a->preferred_dialect = CLAP_NOTE_DIALECT_MIDI;
      return true;
    }};
const clap_plugin_tail_t tail = {
    [](Plugin p) {
      Instrument::Read read(*obj(p));
      rack::Settings::Read cfg(read.data->rack.settings);
      if (cfg.ptr->enabled[rack::Delay])
        return 0x7fffffffu;
      return unsigned(obj(p)->rate * (cfg.ptr->enabled[rack::Reverb] ? 30 : 10));
    }};
const clap_plugin_params_t params = {
    [](Plugin) -> uint32_t { return HostParams; },
    [](Plugin p, uint32_t j, clap_param_info_t *info) {
      if (j >= HostParams)
        return false;
      *info = {};
      info->id = Base + j;
      info->flags = CLAP_PARAM_IS_AUTOMATABLE | CLAP_PARAM_REQUIRES_PROCESS;
      if (j >= Num) {
        auto &d = rack::defs[j - Num];
        auto name = rack::paramName(j - Num);
        snprintf(info->name, sizeof info->name, "%s", name.c_str());
        info->min_value = d.hostValue(d.low);
        info->max_value = d.hostValue(d.high);
        info->default_value = d.hostValue(d.initial);
        if (d.stepped())
          info->flags |= CLAP_PARAM_IS_STEPPED;
        if (!d.labels.empty())
          info->flags |= CLAP_PARAM_IS_ENUM;
        return true;
      }
      Instrument::Read read(*obj(p));
      auto &rt = *read.data;
      Text name = rt.bindings[j].empty() ? "Free" : "Inactive";
      for (auto &c : rt.controls)
        if (c.slot == j)
          name = c.name.c_str();
      snprintf(info->name, sizeof info->name, "K%03u %s", j + 1, name);
      info->max_value = 1;
      constexpr double defaults[] = {.55, 0., .5569716761534184};
      if (j < 3)
        info->default_value = defaults[j];
      return true;
    },
    [](Plugin p, clap_id id, double *v) {
      if (id - Base >= HostParams)
        return false;
      Instrument::Read read(*obj(p));
      *v = paramValue(*read.data, id - Base);
      return true;
    },
    [](Plugin p, clap_id id, double v, char *text, uint32_t n) {
      if (id - Base >= HostParams || !std::isfinite(v) || !n)
        return false;
      if (id - Base >= Num) {
        auto &d = rack::defs[id - Base - Num];
        auto x = d.fromHost(v);
        if (!d.labels.empty())
          return snprintf(text, n, "%s", d.labels[int(x - d.low)].c_str()) > 0;
        return snprintf(text, n, "%.6g", x) > 0;
      }
      Instrument::Read read(*obj(p));
      for (auto &c : read.data->controls)
        if (c.slot == int(id - Base) && !c.steps.empty())
          return snprintf(text, n, "%s", c.label(v).c_str()) > 0;
      return snprintf(text, n, "%.3f", v) > 0;
    },
    [](Plugin p, clap_id id, Text text, double *v) {
      if (id - Base >= HostParams)
        return false;
      if (id - Base >= Num) {
        auto &d = rack::defs[id - Base - Num];
        for (size_t i = 0; i < d.labels.size(); ++i)
          if (d.labels[i] == text) {
            *v = d.low + double(i);
            return true;
          }
        char *end;
        double x = strtod(text, &end);
        if (end == text || *end || !std::isfinite(x) || float(x) < d.low ||
            float(x) > d.high || (d.stepped() && x != std::round(x)))
          return false;
        *v = d.hostValue(float(x));
        return true;
      }
      Instrument::Read read(*obj(p));
      for (auto &c : read.data->controls)
        for (size_t i = 0; c.slot == int(id - Base) && i < c.steps.size(); ++i)
          if (c.steps[i] == text) {
            *v = c.normalize(c.low + double(i));
            return true;
          }
      char *end;
      *v = strtod(text, &end);
      return end != text && !*end && *v >= 0 && *v <= 1;
    },
    [](Plugin p, const clap_input_events_t *in,
       const clap_output_events_t *out) {
      auto &s = *obj(p);
      Instrument::Read read(s);
      s.notify(*read.data, out);
      for (unsigned i = 0; in && i < in->size(in); i++)
        s.event(*read.data, in->get(in, i));
    }};
const clap_plugin_state_t state = {
    [](Plugin p, const clap_ostream_t *stream) {
      try {
        Instrument::Read read(*obj(p));
        auto data = read.data->snapshot();
        uint32_t n = uint32_t(data.size());
        data.insert(0, (char *)&n, 4);
        size_t offset = 0;
        while (offset < data.size()) {
          auto w =
              stream->write(stream, data.data() + offset, data.size() - offset);
          if (w <= 0)
            return false;
          offset += w;
        }
        return true;
      } catch (...) {
        return false;
      }
    },
    [](Plugin p, const clap_istream_t *stream) {
      try {
        auto take = [&](char *dest, size_t n) {
          while (n) {
            auto r = stream->read(stream, dest, n);
            require(r > 0 && r <= n);
            dest += r;
            n -= r;
          }
        };
        uint32_t size;
        take((char *)&size, 4);
        require(size <= BankLimit);
        std::string data(size, 0);
        take(data.data(), size);
        Json snap;
        auto bank = Bank::parse(std::move(data), &snap);
        auto s = obj(p);
        auto rt = std::make_unique<Runtime>();
        rt->prepare(std::move(bank), snap.at("preset"),
                    snap.at("slots").get<Slots>(), s->current.get());
        for (int i = 0; i < Num * 2; i++) {
          double v = snap.at("values").at(i);
          require(v >= 0 && v <= 1);
          rt->values[i] = v;
        }
        if (snap.contains("rack"))
          rt->rack.settings.publish(snap.at("rack"), rt->controls);
        s->install(std::move(rt));
        s->source.clear();
        s->origin = "project";
        s->error = nullptr;
        return true;
      } catch (...) {
        return false;
      }
    }};

#include "Editor.h"
const void *CLAP_ABI extension(Plugin, const char *id) {
  if (!std::strcmp(id, CLAP_EXT_GUI))
    return &gui;
  if (!std::strcmp(id, CLAP_EXT_AUDIO_PORTS))
    return &audioPorts;
  if (!std::strcmp(id, CLAP_EXT_NOTE_PORTS))
    return &notePorts;
  if (!std::strcmp(id, CLAP_EXT_PARAMS))
    return &params;
  if (!std::strcmp(id, CLAP_EXT_STATE))
    return &state;
  if (!std::strcmp(id, CLAP_EXT_TAIL))
    return &tail;
  return nullptr;
}
const clap_plugin_factory_t factory = {
    [](const clap_plugin_factory_t *) -> uint32_t { return 1; },
    [](const clap_plugin_factory_t *,
       uint32_t index) -> const clap_plugin_descriptor_t * {
      return index ? nullptr : &Descriptor;
    },
    [](const clap_plugin_factory_t *, const clap_host_t *host,
       const char *id) -> Plugin {
      if (!host || !clap_version_is_compatible(host->clap_version) ||
          std::strcmp(id, Descriptor.id))
        return nullptr;
      Instrument *i;
      try {
        i = new Instrument(host);
      } catch (...) {
        return nullptr;
      }
      if (!i)
        return nullptr;
      i->plugin = {&Descriptor,
                   i,
                   [](Plugin) { return true; },
                   [](Plugin p) {
                     if (auto panel = obj(p)->panel)
                       panel->close();
                     gui.destroy(p);
                     delete obj(p);
                   },
                   [](Plugin p, double sr, uint32_t, uint32_t) {
                     if (!(sr >= 1 && sr <= 1536000))
                       return false;
                     auto i = obj(p);
                     try {
                       i->current->rack.prepare(float(sr));
                     } catch (...) {
                       return false;
                     }
                     i->rate = float(sr);
                     i->current->reset();
                     return true;
                   },
                   [](Plugin) {},
                   [](Plugin) { return true; },
                   [](Plugin) {},
                   [](Plugin p) {
                     Instrument::Read read(*obj(p));
                     read.data->reset();
                   },
                   process,
                   extension,
                   [](Plugin) {}};
      return &i->plugin;
    }};
} // namespace
extern "C" CLAP_EXPORT const clap_plugin_entry_t clap_entry = {
    CLAP_VERSION, [](const char *) { return true; }, []() {},
    [](const char *id) -> const void * {
      return !std::strcmp(id, CLAP_PLUGIN_FACTORY_ID) ? &factory : nullptr;
    }};
