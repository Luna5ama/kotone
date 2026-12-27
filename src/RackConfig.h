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
  Count = Band + 6 * 4
};
enum Fx { Chorus, Delay, Reverb, Dirt, EQ, Effects };
constexpr Text names[] = {"chorus", "delay", "reverb", "drive", "eq"};
constexpr Text sources[] = {"ENV 1", "ENV 2", "LFO 1",    "LFO 2", "A",    "B",
                            "C",     "D",     "Velocity", "Key",   "Wheel"};
constexpr float beats[] = {0,   .125f, 1.f / 6, .25f, .375f, 1.f / 3,
                           .5f, .75f,  1,       1.5f, 2,     4};

struct Def {
  std::string id;
  float low, high, initial;
  bool log = false;
  std::vector<std::string> labels{};
  float norm(float x) const {
    return log ? std::log(x / low) / std::log(high / low)
               : (x - low) / (high - low);
  }
  float real(float x) const {
    float y = log ? low * std::pow(high / low, x) : low + (high - low) * x;
    return labels.empty() ? y : std::round(y);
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
      {"lowCut", 20, 5000, 30, true},
      {"highCut", 200, 20000, 18000, true},
      {"bias", -1, 1, 0},
      {"tone", 200, 20000, 15000, true},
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
  require(d.size() == Count);
  return d;
}();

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
  std::array<Step, 64> steps{};
  std::array<int, Effects> order{Dirt, Chorus, EQ, Delay, Reverb};
  bool enabled[Effects]{}, protect = false;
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
      require(list.is_array() && list.size() == Effects);
      bool used[Effects]{};
      int i = 0;
      for (auto &item : list) {
        int fx = int(std::find(std::begin(names), std::end(names), item) -
                     std::begin(names));
        require(fx < Effects && !used[fx]);
        used[fx] = true;
        order[i++] = fx;
      }
    }
    protect = j.value("protect", false);
    auto active = j.value("enabled", Json::object());
    for (int i = 0; i < Effects; ++i)
      enabled[i] = active.value(names[i], false);
    auto index = [&](const std::string &id, bool input) {
      if (input)
        for (int i = 0; i < int(std::size(sources)); ++i)
          if (id == sources[i])
            return -1 - i;
      for (int i = 0; i < Count; ++i)
        if (id == defs[i].id)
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
  Json save() const { return Read(*this).ptr->data; }
  template <class Controls>
  void publish(const Json &j, const Controls &controls) {
    auto next = std::make_unique<Config>(j, controls);
    next->revision = ++revision;
    retired.push_back(std::move(current));
    current = std::move(next);
    active.store(current.get());
    if (!readers.load())
      retired.clear();
  }
};
} // namespace rack
