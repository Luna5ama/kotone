// Minimal headless VST3 host. Time IAudioProcessor::process only, with
// sample-offset events and MIDI mapped through the plug-in's own controller.
#define NOMINMAX
#include "pluginterfaces/base/ipluginbase.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "public.sdk/source/common/memorystream.h"
#include "public.sdk/source/vst/hosting/eventlist.h"
#include "public.sdk/source/vst/hosting/hostclasses.h"
#include "public.sdk/source/vst/hosting/parameterchanges.h"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <vector>
#include <windows.h>
using namespace Steinberg;
using namespace Steinberg::Vst;

static void check(bool ok, const char *what) {
  if (!ok)
    throw std::runtime_error(what);
}
struct Midi {
  int frame, key, value;
};
struct Score {
  int length = 0;
  std::vector<Midi> messages;
  explicit Score(const char *path) {
    std::ifstream stream(path);
    stream >> length;
    Midi m;
    while (stream >> m.frame >> m.key >> m.value) {
      check(m.frame >= 0 && m.frame < length &&
                (messages.empty() || m.frame >= messages.back().frame),
            "bad event time");
      messages.push_back(m);
    }
    check(length > 0 && !messages.empty(), "empty score");
  }
};
struct Player {
  HMODULE dll;
  HostApplication host;
  IPluginFactory *factory;
  IComponent *component = nullptr;
  IAudioProcessor *processor = nullptr;
  IMidiMapping *mapping = nullptr;
  ParamID pedal{}, wheel{};
  Player(const char *dllPath, const char *statePath) {
    dll = LoadLibraryA(dllPath);
    check(dll != nullptr, "VST3 load failed");
    auto init = reinterpret_cast<bool (*)()>(GetProcAddress(dll, "InitDll"));
    auto get = reinterpret_cast<IPluginFactory *(PLUGIN_API *)()>(
        GetProcAddress(dll, "GetPluginFactory"));
    check(init && get && init(), "factory init");
    factory = get();
    for (int i = 0; i < factory->countClasses(); i++) {
      PClassInfo info{};
      check(factory->getClassInfo(i, &info) == kResultOk, "class info");
      if (!strcmp(info.category, kVstAudioEffectClass)) {
        check(factory->createInstance(info.cid, IComponent::iid,
                                      (void **)&component) == kResultOk,
              "component");
        break;
      }
    }
    check(component && component->initialize(&host) == kResultOk, "initialize");
    check(component->queryInterface(IAudioProcessor::iid,
                                    (void **)&processor) == kResultOk,
          "processor");
    check(component->queryInterface(IMidiMapping::iid, (void **)&mapping) ==
              kResultOk,
          "MIDI");
    check(mapping->getMidiControllerAssignment(0, 0, 64, pedal) == kResultOk,
          "CC64");
    check(mapping->getMidiControllerAssignment(0, 0, 1, wheel) == kResultOk,
          "CC1");
    std::ifstream in(statePath, std::ios::binary);
    std::vector<char> raw((std::istreambuf_iterator<char>(in)), {});
    check(!raw.empty(), "state bytes");
    MemoryStream state(raw.data(), raw.size());
    check(component->setState(&state) == kResultOk, "component state");
    check(component->activateBus(kAudio, kOutput, 0, true) == kResultOk,
          "output bus");
    check(component->activateBus(kEvent, kInput, 0, true) == kResultOk,
          "event bus");
  }
  ~Player() {
    mapping->release();
    processor->release();
    component->terminate();
    component->release();
    factory->release();
    auto done = reinterpret_cast<bool (*)()>(GetProcAddress(dll, "ExitDll"));
    if (done)
      done();
    FreeLibrary(dll);
  }
  void play(const Score &score, int rate, int block, const char *path,
            int repeats, int reset) {
    check(reset >= 0 && reset % block == 0,
          "reset interval must be block aligned");
    ProcessSetup setup{kRealtime, kSample32, block, double(rate)};
    check(processor->setupProcessing(setup) == kResultOk, "processing setup");
    std::vector<float> left(block), right(block);
    float *channels[] = {left.data(), right.data()};
    AudioBusBuffers out;
    out.numChannels = 2;
    out.channelBuffers32 = channels;
    EventList events(256);
    ParameterChanges input(8), output(256);
    ProcessData data;
    data.processMode = kRealtime;
    data.outputs = &out;
    data.numOutputs = 1;
    data.inputEvents = &events;
    data.inputParameterChanges = &input;
    data.outputParameterChanges = &output;
    std::vector<float> audio(score.length * 2);
    std::vector<double> us;
    us.reserve((score.length / block + 1) * repeats);
    LARGE_INTEGER freq, beg, end;
    QueryPerformanceFrequency(&freq);
    int slow = 0, maxFrame = -1;
    double sum = 0, worst = -1;
    double budget = 1.e6 * block / rate;
    for (int rep = 0; rep < repeats; rep++) {
      check(component->setActive(true) == kResultOk, "activate");
      check(processor->setProcessing(true) == kResultOk, "processing");
      size_t at = 0;
      for (int frame = 0; frame < score.length; frame += block) {
        // Isolated velocity scans reuse the same compiled instrument, with
        // fresh voice and pedal state for every strike.
        if (reset && frame && frame % reset == 0) {
          check(processor->setProcessing(false) == kResultOk, "scan pause");
          check(component->setActive(false) == kResultOk, "scan deactivate");
          check(component->setActive(true) == kResultOk, "scan reactivate");
          check(processor->setProcessing(true) == kResultOk, "scan resume");
        }
        events.clear();
        input.clearQueue();
        output.clearQueue();
        int count = std::min(block, score.length - frame);
        while (at < score.messages.size() &&
               score.messages[at].frame < frame + count) {
          auto m = score.messages[at++];
          if (m.key < 0) {
            int32 index = 0;
            check(m.key == -2 || m.key == -5 ||
                      (m.key <= -100 && m.key >= -227),
                  "unknown controller");
            // Kotone's first global automation slot has VST3 ParamID 2100.
            ParamID id = m.key <= -100 ? 2100 + (-m.key - 100)
                                       : (m.key == -2 ? wheel : pedal);
            auto queue = input.addParameterData(id, index);
            check(queue && queue->addPoint(m.frame - frame, m.value / 127.,
                                           index) == kResultOk,
                  "CC event");
          } else {
            Event e{};
            e.sampleOffset = m.frame - frame;
            e.type = m.value ? Event::kNoteOnEvent : Event::kNoteOffEvent;
            if (m.value)
              e.noteOn = {0, int16(m.key), 0, m.value / 127.f, 0, -1};
            else
              e.noteOff = {0, int16(m.key), 0, -1, 0};
            check(events.addEvent(e) == kResultOk, "note event");
          }
        }
        data.numSamples = count;
        out.silenceFlags = 0;
        QueryPerformanceCounter(&beg);
        const auto result = processor->process(data);
        QueryPerformanceCounter(&end);
        check(result == kResultOk, "process callback");
        double dt = (end.QuadPart - beg.QuadPart) * 1.e6 / freq.QuadPart;
        us.push_back(dt);
        sum += dt;
        if (dt > budget)
          ++slow;
        if (dt > worst) {
          worst = dt;
          maxFrame = frame;
        }
        for (int k = 0; k < count; k++) {
          check(std::isfinite(left[k]) && std::isfinite(right[k]),
                "non-finite audio");
          audio[2 * (frame + k)] = left[k];
          audio[2 * (frame + k) + 1] = right[k];
        }
      }
      check(at == score.messages.size(), "missed notes");
      check(processor->setProcessing(false) == kResultOk, "stop");
      check(component->setActive(false) == kResultOk, "deactivate");
    }
    std::sort(us.begin(), us.end());
    auto quantile = [&](double p) { return us[size_t((us.size() - 1) * p)]; };
    float peak = 0;
    for (float x : audio)
      peak = std::max(peak, std::abs(x));
    check(peak > 1.e-6f, "silent output");
    std::ofstream raw(path, std::ios::binary);
    raw.write((const char *)audio.data(), audio.size() * sizeof(float));
    check(bool(raw), "audio output");
    std::cout << std::fixed << std::setprecision(4)
              << "{\"frames\":" << score.length << ",\"blocks\":" << us.size()
              << ",\"rate\":" << rate << ",\"buffer\":" << block
              << ",\"budget_us\":" << budget
              << ",\"mean_us\":" << sum / us.size()
              << ",\"p50_us\":" << quantile(.5)
              << ",\"p95_us\":" << quantile(.95)
              << ",\"p99_us\":" << quantile(.99)
              << ",\"p999_us\":" << quantile(.999) << ",\"max_us\":" << worst
              << ",\"worst_frame\":" << maxFrame << ",\"overruns\":" << slow
              << ",\"peak\":" << peak << "}" << std::endl;
  }
};
int main(int argc, char **argv) try {
  check(argc == 8 || argc == 9,
        "usage: f308_bench plugin state events sampleRate buffer repeats "
        "out.f32 [resetFrames]");
  int rate = std::stoi(argv[4]), block = std::stoi(argv[5]),
      repeats = std::stoi(argv[6]);
  check(rate >= 22050 && rate <= 192000 && block > 0 && block <= 2048 &&
            repeats >= 1,
        "invalid process settings");
  CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  {
    Player player(argv[1], argv[2]);
    player.play(Score(argv[3]), rate, block, argv[7], repeats,
                argc == 9 ? std::stoi(argv[8]) : 0);
  }
  CoUninitialize();
  return 0;
} catch (const std::exception &e) {
  std::cerr << e.what() << std::endl;
  return 1;
}
