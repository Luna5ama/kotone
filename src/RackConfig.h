#pragma once
#include <algorithm>
#include <array>
#include <cmath>

namespace rack {
#include "../instruments/arp.h"

enum Param {
  Rate,
  Feel,
  Gate,
  Pattern,
  Octaves,
  Swing,
  Spread,
  Length,
  Voice,
  Glide,
  Curve,
  Attack,
  Decay,
  Sustain,
  Release,
  Attack2,
  Decay2,
  Sustain2,
  Release2,
  Speed,
  Wave,
  Phase,
  Sync,
  Speed2,
  Wave2,
  Phase2,
  Sync2,
  Gain,
  Pan,
  Pitch,
  ChSpeed,
  ChDelay,
  ChDepth,
  ChWidth,
  ChVoices,
  ChFeedback,
  ChMix,
  Time,
  Division,
  Feedback,
  Ping,
  EchoLow,
  EchoHigh,
  Wow,
  EchoMix,
  Room,
  Pre,
  Tail,
  Damp,
  Diffuse,
  VerbLow,
  VerbWidth,
  VerbMix,
  Shape,
  Drive,
  LowCut,
  HighCut,
  Bias,
  Tone,
  Trim,
  DirtMix,
  Band,
  DecimateHz = Band + 6 * 4,
  DecimateMix,
  // Indices double as stable host IDs. Append new controls after these.
  Slope,
  Count = Slope + 6
};
enum Fx { Chorus, Delay, Reverb, Dirt, EQ, Decimate, Effects };
constexpr Text names[] = {"chorus", "delay", "reverb", "drive", "eq", "decimate"};
constexpr Text sources[] = {"ENV 1", "ENV 2", "LFO 1",    "LFO 2", "A",    "B",
                            "C",     "D",     "Velocity", "Key",   "Wheel"};
constexpr float beats[] = {0,   .125f, 1.f / 6, .25f, .375f, 1.f / 3,
                           .5f, .75f,  1,       1.5f, 2,     4};

struct Def {
  std::string id;
  float low, high, initial;
  bool log = false;
  std::vector<std::string> labels{};
  bool stepped() const {
    return !labels.empty() || id == "length" || id == "voices";
  }
  float norm(float x) const {
    return log ? std::log(x / low) / std::log(high / low)
               : (x - low) / (high - low);
  }
  float real(float x) const {
    float y = log ? low * std::pow(high / low, x) : low + (high - low) * x;
    return stepped() ? std::round(y) : y;
  }
  // Match the knob travel for logarithmic controls. Linear and stepped
  // parameters use their physical ranges in CLAP.
  double hostValue(float value) const { return log ? norm(value) : value; }
  float fromHost(double x) const {
    if (log)
      return std::clamp(real(float(std::clamp(x, 0., 1.))), low, high);
    float value = std::clamp(float(x), low, high);
    return stepped() ? std::round(value) : value;
  }
};
inline const auto defs = [] {
  std::vector<std::string> divisions{"Free",  "1/32", "1/16T", "1/16",
                                     "1/16.", "1/8T", "1/8",   "1/8.",
                                     "1/4",   "1/4.", "1/2",   "1/1"};
  std::vector<Def> d{
#include "arp_defs.inc"
      {"length", 1, 64, 16},
      {"voice", 0, 2, 0, false, {"Poly", "Mono", "Legato"}},
      {"glide", 0, 2000, 110},
      {"curve", -1, 1, 0},
      {"attack", 0, 4000, 10},
      {"decay", 1, 5000, 320, true},
      {"sustain", 0, 100, 65},
      {"release", 1, 10000, 470, true},
      {"attack2", 0, 4000, 180},
      {"decay2", 1, 5000, 750, true},
      {"sustain2", 0, 100, 25},
      {"release2", 1, 10000, 900, true},
      {"speed", .01f, 40, 2, true},
      {"wave", 0, 4, 0, false, {"Sine", "Triangle", "Ramp", "Saw", "Square"}},
      {"phase", 0, 360, 0},
      {"sync", 0, 11, 0, false, divisions},
      {"speed2", .01f, 40, .3f, true},
      {"wave2", 0, 4, 1, false, {"Sine", "Triangle", "Ramp", "Saw", "Square"}},
      {"phase2", 0, 360, 0},
      {"sync2", 0, 11, 0, false, divisions},
      {"level", -60, 12, 0},
      {"pan", -100, 100, 0},
      {"pitch", -24, 24, 0},
      {"chRate", .02f, 10, .45f, true},
      {"chDelay", .2f, 40, 12, true},
      {"depth", 0, 15, 4},
      {"width", 0, 180, 110},
      {"voices", 1, 6, 3},
      {"chFeed", -90, 90, 8},
      {"chMix", 0, 100, 38},
      {"time", 1, 4000, 330, true},
      {"division", 0, 11, 7, false, divisions},
      {"feedback", 0, 98, 45},
      {"ping", 0, 100, 100},
      {"echoLow", 20, 3000, 160, true},
      {"echoHigh", 500, 20000, 6400, true},
      {"wow", 0, 10, .4f},
      {"echoMix", 0, 100, 28},
      {"room", 10, 100, 75},
      {"pre", 0, 250, 18},
      {"tail", .15f, 18, 2.7f, true},
      {"damp", 500, 20000, 6500, true},
      {"diffuse", 0, 100, 80},
      {"verbLow", 20, 3000, 140, true},
      {"verbWidth", 0, 150, 100},
      {"verbMix", 0, 100, 24},
      {"shape",
       0,
       5,
       0,
       false,
       {"Soft", "Clip", "Tube", "Fold", "Crush", "Fat"}},
      {"drive", 0, 48, 10},
      {"lowCut", 20, 5000, 20, true},
      {"highCut", 200, 20000, 20000, true},
      {"bias", -1, 1, 0},
      {"tone", 200, 20000, 20000, true},
      {"trim", -36, 6, -6},
      {"dirtMix", 0, 100, 70}};
  int band = 0;
  for (float f : {20, 180, 560, 1800, 5400, 20000}) {
    auto id = "eq" + std::to_string(++band);
    d.push_back(
        {id + "Type",
         0,
         5,
         band == 1   ? 3.f
         : band == 6 ? 4.f
                     : 0.f,
         false,
         {"Bell", "Low shelf", "High shelf", "Low cut", "High cut", "Off"}});
    d.push_back({id + "Freq", 20, 20000, f, true});
    d.push_back({id + "Gain", -24, 24, 0});
    d.push_back(
        {id + "Q", .15f, 18, band == 1 || band == 6 ? .707107f : .8f, true});
  }
  d.push_back({"decimateHz", 8, 32768, 5383, true});
  d.push_back({"decimateMix", 0, 100, 100});
  for (int i = 1; i <= 6; ++i)
    d.push_back({"eq" + std::to_string(i) + "Slope", 0, 8, 1, false,
                 {"6 dB/oct", "12 dB/oct", "18 dB/oct", "24 dB/oct",
                  "30 dB/oct", "36 dB/oct", "48 dB/oct", "72 dB/oct",
                  "96 dB/oct"}});
  require(d.size() == Count);
  return d;
}();

inline int paramIndex(const std::string &id) {
  for (int i = 0; i < Count; ++i)
    if (defs[i].id == id)
      return i;
  return -1;
}

inline std::string paramName(int index) {
  static constexpr Text labels[] = {
      "Arp Rate", "Arp Feel", "Arp Gate", "Arp Pattern", "Arp Octaves",
      "Arp Swing", "Arp Spread", "Arp Steps", "Voicing", "Glide", "Glide Curve",
      "ENV 1 Attack", "ENV 1 Decay", "ENV 1 Sustain", "ENV 1 Release",
      "ENV 2 Attack", "ENV 2 Decay", "ENV 2 Sustain", "ENV 2 Release",
      "LFO 1 Rate", "LFO 1 Shape", "LFO 1 Phase", "LFO 1 Sync",
      "LFO 2 Rate", "LFO 2 Shape", "LFO 2 Phase", "LFO 2 Sync",
      "Level", "Pan", "Pitch",
      "Chorus Rate", "Chorus Delay", "Chorus Depth", "Chorus Stereo",
      "Chorus Voices", "Chorus Feedback", "Chorus Mix",
      "Delay Time", "Delay Sync", "Delay Feedback", "Delay Ping Pong",
      "Delay Low Cut", "Delay High Cut", "Delay Wow", "Delay Mix",
      "Reverb Size", "Reverb Pre-delay", "Reverb Decay", "Reverb Damping",
      "Reverb Diffusion", "Reverb Low Cut", "Reverb Stereo", "Reverb Mix",
      "Distortion Shape", "Distortion Drive", "Distortion Pre Low Cut",
      "Distortion Pre High Cut", "Distortion Bias", "Distortion Tone",
      "Distortion Output", "Distortion Mix"};
  static_assert(std::size(labels) == Band);
  if (index < Band)
    return labels[index];
  if (index == DecimateHz || index == DecimateMix)
    return index == DecimateHz ? "Decimate Clock" : "Decimate Mix";
  static constexpr Text fields[] = {"Type", "Frequency", "Gain", "Q"};
  bool slope = index >= Slope;
  int band = slope ? index - Slope : (index - Band) / 4;
  return "EQ " + std::to_string(band + 1) + " " +
         (slope ? "Slope" : fields[(index - Band) % 4]);
}

inline Json describe() {
  Json a = Json::array();
  for (auto &d : defs)
    a.push_back({{"id", d.id},
                 {"min", d.low},
                 {"max", d.high},
                 {"init", d.initial},
                 {"log", d.log},
                 {"labels", d.labels}});
  return {{"defs", a}, {"sources", sources}, {"fx", names}};
}

using Values = std::array<float, Count>;
// Audio automation and panel drags update only these scalars. Structural
// edits reuse the same cells, so changing a route can't rewind automation.
struct Parameters {
  std::array<std::atomic<float>, Count> values{};
  std::atomic<uint64_t> revision{};
  explicit Parameters(const Values &base) {
    for (int i = 0; i < Count; ++i)
      values[i] = base[i];
  }
  float get(int i) const { return values[i].load(std::memory_order_relaxed); }
  bool set(int i, float value) {
    if (get(i) == value)
      return false;
    values[i].store(value, std::memory_order_relaxed);
    revision.fetch_add(1, std::memory_order_release);
    return true;
  }
};
struct Step {
  bool on = true;
  int pitch = 0;
  float velocity = 1, gate = 1;
  float lane[4]{};
};
struct Route {
  int from, to, direction;
  float depth, offset;
};
struct Config {
  Json data;
  uint64_t revision = 0;
  Values base{};
  std::shared_ptr<Parameters> params;
  std::array<Step, 64> steps{};
  std::array<int, Effects> order{Dirt, Chorus, Decimate, EQ, Delay, Reverb};
  bool decimateFirst = false;
  bool enabled[Effects]{};
  std::vector<Route> routes;

  template <class Controls>
  Config(const Json &j, const Controls &controls) : data(j) {
    require(j.is_object());
    auto range = [](float v, float a, float b) {
      require(std::isfinite(v) && v >= a && v <= b);
      return v;
    };
    auto params = j.value("params", Json::object());
    for (int i = 0; i < Count; ++i) {
      auto &d = defs[i];
      base[i] = range(params.value(d.id, d.initial), d.low, d.high);
      if (!d.labels.empty())
        base[i] = std::round(base[i]);
    }
    for (int id : {Length, ChVoices})
      require(base[id] == std::round(base[id]));
    if (j.contains("steps")) {
      auto &seq = j.at("steps");
      require(seq.is_array() && seq.size() <= steps.size());
      int i = 0;
      for (auto &row : seq) {
        auto &s = steps[i++];
        s.on = row.value("on", true);
        s.pitch = int(range(row.value("pitch", 0.f), -36, 36));
        s.velocity = range(row.value("velocity", 1.f), 0, 1);
        s.gate = range(row.value("gate", 1.f), .01f, 2);
        for (int a = 0; a < 4; ++a)
          s.lane[a] = range(row.value(sources[4 + a], 0.f), 0, 1);
      }
    }
    if (j.contains("order")) {
      auto &list = j.at("order");
      // Pre-0.6.3 projects store a permutation of the original five effects.
      require(list.is_array() && (list.size() == Decimate || list.size() == Effects));
      bool used[Effects]{};
      int i = 0;
      for (auto &item : list) {
        int fx = int(std::find(std::begin(names), std::end(names), item) -
                     std::begin(names));
        require(fx < Effects && !used[fx]);
        used[fx] = true;
        order[i++] = fx;
      }
      if (i == Decimate) {
        require(!used[Decimate]);
        order[i] = Decimate;
      }
    }
    data.erase("protect"); // Ignore the retired output clipper in old snapshots.
    auto active = j.value("enabled", Json::object());
    for (int i = 0; i < Effects; ++i)
      enabled[i] = active.value(names[i], false);
    for (int fx : order)
      if (enabled[fx]) {
        decimateFirst = fx == Decimate;
        break;
      }
    auto index = [&](const std::string &id, bool input) {
      if (input)
        for (int i = 0; i < int(std::size(sources)); ++i)
          if (id == sources[i])
            return -1 - i;
      if (int i = paramIndex(id); i >= 0)
        return i;
      for (int i = 0; i < int(controls.size()); ++i)
        if (id == "@" + controls[i].identity)
          return Count + i;
      return -1000;
    };
    if (j.contains("routes")) {
      auto &links = j.at("routes");
      require(links.is_array() && links.size() <= 128);
      for (auto &link : links) {
        int a = index(link.at("from"), true), b = index(link.at("to"), false);
        // A route to a control absent from this instrument stays dormant.
        if (a == -1000 || b < 0)
          continue;
        routes.push_back({a, b, int(range(link.at("direction"), 0, 2)),
                          range(link.at("depth"), 0, 1),
                          range(link.at("offset"), -1, 1)});
      }
    }
  }
};

// The UI owns and reclaims immutable snapshots. Audio never parses JSON,
// blocks on an editor gesture, or frees the previous route list.
class Settings {
  uint64_t revision = 0;
  std::unique_ptr<Config> current;
  std::vector<std::unique_ptr<Config>> retired;
  std::atomic<const Config *> active{};
  mutable std::atomic<unsigned> readers{};

public:
  struct Read {
    const Settings &owner;
    const Config *ptr;
    Read(const Settings &s) : owner(s) {
      ++s.readers;
      ptr = s.active.load();
    }
    ~Read() { --owner.readers; }
    Read(const Read &) = delete;
  };
  Json save() const {
    Read read(*this);
    auto &cfg = *read.ptr;
    Json result = cfg.data;
    for (int i = 0; i < Count; ++i) {
      auto v = cfg.params->get(i);
      if (v != cfg.base[i])
        result["params"][defs[i].id] = v;
    }
    return result;
  }
  template <class Controls>
  void edit(const Json &patch, const Controls &controls) {
    require(patch.is_object() && !patch.contains("params"));
    auto next = current->data;
    next.update(patch);
    publish(next, controls, current->params);
  }
  template <class Controls>
  void publish(const Json &j, const Controls &controls,
               std::shared_ptr<Parameters> params = {}) {
    auto next = std::make_unique<Config>(j, controls);
    next->params = params ? std::move(params) : std::make_shared<Parameters>(next->base);
    next->revision = ++revision;
    retired.push_back(std::move(current));
    current = std::move(next);
    active.store(current.get());
    if (!readers.load())
      retired.clear();
  }
};
} // namespace rack
