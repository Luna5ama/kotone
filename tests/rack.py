"""Run the real VST3 through Pedalboard, including old project state and recall."""

import argparse
import json
import struct
import sys
from pathlib import Path

import numpy as np
from mido import Message
from pedalboard import load_plugin

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
from bank import read_bank, read_state, write_bank

SR = 48000
parser = argparse.ArgumentParser()
parser.add_argument("--vst", type=Path, default=ROOT / "build/host/Release/Kotone.vst3")
parser.add_argument("--demo", type=Path)
args = parser.parse_args()
vst = str(args.vst.resolve())
p = load_plugin(vst)
original = p.preset_data
base = read_state(original[52:-48])
base.pop("rack", None)
# Isolate the rack from the factory output trim.
base["pack"]["presets"][base["preset"]]["outputGainDb"] = 0
base["values"][2] = 1  # a sustained Glass tone
fm = "@" + base["slots"][1]


def load(rack, base=base):
    data = json.dumps(base if rack is None else dict(base, rack=rack)).encode()
    chunk = struct.pack("<I", len(data)) + data
    size = 48 + len(chunk)
    p.preset_data = (
        original[:40]
        + struct.pack("<Q", size)
        + chunk
        + struct.pack(
            "<4sI4sQQ4sQQ", b"List", 2, b"Comp", 48, len(chunk), b"Cont", size, 0
        )
    )
    saved = read_state(p.preset_data[52:-48])
    preset = base["pack"]["presets"][base["preset"]]
    expected = preset.get("rack", {}) if rack is None else rack
    assert saved["rack"] == {k: v for k, v in expected.items() if k != "protect"}
    assert saved["pack"]["instrumentId"] == base["pack"]["instrumentId"]


def notes(*events):
    return [
        Message("note_on" if v else "note_off", note=k, velocity=v, time=t)
        for t, k, v in events
    ]


def play(rack, events=None, duration=1.5, block=256, plugin=p):
    if plugin is p:
        load(rack)
    if events is None:
        events = notes((0, 57, 106), (0.72, 57, 0))
    x = plugin(events, duration=duration, sample_rate=SR, buffer_size=block)
    assert np.isfinite(x).all() and abs(x).max() < 2
    return x


def route(source, target, depth, direction=0, offset=0):
    return {
        "from": source,
        "to": target,
        "direction": direction,
        "depth": depth,
        "offset": offset,
    }


def frequency(x, start):
    a = x[0, int(start * SR) : int(start * SR) + 3840]
    return np.argmax(abs(np.fft.rfft(a * np.hanning(len(a)), n=SR)))


dry = play({})
# Old snapshots must not re-enable the former clipper. Both the dry fast path
# and an active rack must pass the same floating-point peaks above full scale.
preset = base["pack"]["presets"][base["preset"]]
preset["outputGainDb"] = 24
for rack in ({}, {"protect": True, "enabled": {"eq": True}}):
    load(rack)
    loud = p(notes((0, 57, 106), (0.72, 57, 0)), duration=1.5, sample_rate=SR, buffer_size=256)
    assert abs(loud).max() > 1 and np.allclose(loud, dry * 10 ** (24 / 20), atol=2e-6)
preset["outputGainDb"] = 0
assert np.array_equal(dry, play({"enabled": {"delay": False}}))
flat = {"enabled": {"eq": True}}
assert np.array_equal(dry, play(flat))
for key, cutoff, endpoint in [("eq1Freq", 1000, 20), ("eq6Freq", 150, 20000)]:
    cut = play(dict(flat, params={key: cutoff}))
    assert abs(dry - cut).max() > 0.01
    assert np.array_equal(dry, play(dict(flat, params={key: endpoint})))
effects = ["drive", "chorus", "eq", "delay", "reverb"]
assert np.array_equal(dry, play({"order": effects[::-1]}))
effects.insert(2, "decimate")
for fx in effects:
    wet = play({"enabled": {fx: True}, "params": {"eq3Gain": 10}})
    print(fx, "peak", abs(wet).max(), "difference", abs(wet - dry).max())
    assert abs(wet - dry).max() > 0.001
    if fx in ("delay", "reverb"):
        assert abs(wet[:, -4800:]).max() > 0.00001

decimate = {"enabled": {"decimate": True}}
assert np.array_equal(dry, play(dict(decimate, params={"decimateMix": 0})))
held = play(dict(decimate, params={"decimateHz": 6000}), block=127)
expected = np.zeros_like(dry)
expected[:, 7:] = np.repeat(dry[:, 7::8], 8, axis=1)[:, :dry.shape[1] - 7]
assert np.array_equal(held, expected)
half = play(dict(decimate, params={"decimateHz": 6000, "decimateMix": 50}))
assert np.allclose(half, (dry + held) / 2, atol=1e-7)
fractional = play(decimate, block=127)
assert np.array_equal(fractional, play(decimate, block=512))
assert not np.array_equal(fractional, held)
assert not np.array_equal(fractional, play(dict(decimate, routes=[route("LFO 1", "decimateHz", .2)])))

for shape in range(6):
    a = play({"enabled": {"drive": True}, "params": {"drive": 24, "shape": shape}})
    b = play(
        {
            "enabled": {"drive": True},
            "params": {"drive": 24, "shape": shape, "lowCut": 2000},
        }
    )
    assert abs(a - b).max() > 0.02

held = notes((0, 57, 110), (0.2, 69, 100), (0.6, 69, 0), (1.0, 57, 0))
glide = play({"params": {"voice": 2, "glide": 200}}, held)
freqs = [frequency(glide, t) for t in (0.1, 0.26, 0.46, 0.66, 0.86)]
print("Legato (Hz)", freqs)
assert np.allclose(freqs, [220, 311, 440, 311, 220], atol=5)
mono = play({"params": {"voice": 1, "glide": 100}}, held)
assert abs(glide - mono).max() > 0.02

# One track drives unrelated destinations, in both directions.
steps = [{"A": 1}, {"on": False}, {"pitch": 12, "velocity": 0.82, "A": 0}]
arp = {
    "params": {"mode": 1, "length": 3, "gate": 65},
    "steps": steps,
    "routes": [route("A", "pan", 0.5, 2), route("A", fm, 0.31)],
}
a = play(arp, block=127)
assert abs(a[0, :5900]).max() == 0 and abs(a[1, :5900]).max() > 0.01
assert abs(a[1, 12100:17500]).max() == 0 and abs(a[0, 12100:17500]).max() > 0.01
assert abs(a[0, 18100:23500]).max() == 0 and abs(a[1, 18100:23500]).max() > 0.01
assert abs(a[:, 11000:12000]).max() < abs(a[:, 1000:2000]).max() * 0.05
assert np.array_equal(a, play(arp, block=512))

for src in ("ENV 1", "ENV 2", "LFO 1", "LFO 2", fm):
    mod = play({"routes": [route(src, "level", 0.5, 1, -0.05)]})
    assert abs(mod - dry).max() > 0.02
for direction, expected in [(0, 0.75), (1, -0.25), (2, 0.25)]:
    x = play(
        {
            "routes": [route("A", "pan", 0.5, direction, 0.125)],
            "steps": [{"A": 0.5}],
            "params": {"mode": 1},
        }
    )
    # Each polarity is checked against a static pan with the same offset.
    y = play({"params": {"mode": 1, "pan": expected * 100}})
    assert np.allclose(x[:, :5000], y[:, :5000], atol=1e-6)

full = dict(
    arp,
    enabled=dict.fromkeys(effects, True),
    order=effects,
    params=arp["params"] | {"eq3Gain": -8, "drive": 16, "level": -6},
    routes=arp["routes"]
    + [route("LFO 1", "drive", 0.2, 2), route("ENV 2", "chMix", 0.3)],
)
chord = notes(
    (0, 57, 105), (0, 64, 104), (0, 69, 103), (2, 57, 0), (2, 64, 0), (2, 69, 0)
)
other = play(dict(full, order=effects[::-1]), chord, 3)
audio = play(full, chord, 3)
assert abs(other - audio).max() > 0.005
q = load_plugin(vst)
q.preset_data = p.preset_data
recalled = play(None, chord, 3, 64, plugin=q)
assert np.array_equal(audio, recalled), abs(audio - recalled).max()
odd = play(None, chord, 3, 127, plugin=q)
assert np.array_equal(audio, odd), abs(audio - odd).max()
print("Arp, modulation, glide, six effects, reorder and VST3 recall passed")
if args.demo:
    import wave

    args.demo.mkdir(parents=True, exist_ok=True)
    for name, data in [("Legato", glide), ("Rack", audio)]:
        with wave.open(str(args.demo / (name + ".wav")), "wb") as f:
            f.setparams((2, 2, SR, 0, "NONE", ""))
            f.writeframes((data.T * (24000 / abs(data).max())).astype("<i2").tobytes())
    bank = read_bank(p.preset_data[52:-48])
    bank["presets"] = bank["presets"][:1]
    bank["presets"][0].update(name="Glass • Three steps", rack=full)
    bank["presets"][0]["values"]["decay"] = 5000
    file = args.demo / "Glass Rack.kotone"
    write_bank(bank, file)
    demo = read_bank(file, hex_strings=True)
    assert demo["modules"] == base["pack"]["modules"]
    load(full, dict(base, pack=demo))
    assert np.array_equal(audio, p(chord, duration=3, sample_rate=SR, buffer_size=127))

# When running against an unpacked release, also exercise the supplied engines
# (including native-only ones) with the same signal path and note offsets.
for path in args.vst.parent.glob("Instruments/*/*.kotone"):
    bank = read_bank(path, hex_strings=True)
    idx = next(
        i for i, row in enumerate(bank["presets"]) if row["id"] == bank["defaultPreset"]
    )
    active = [c for c in bank["controls"] if not c.get("retired")]

    def select(index):
        vals = [0.0] * 256
        for i, control in enumerate(active):
            real = bank["presets"][index]["values"][control["id"]]
            lo, hi = control["min"], control["max"]
            vals[i] = (
                np.log(real / lo) / np.log(hi / lo)
                if control["curve"] == "log"
                else (real - lo) / (hi - lo)
            )
        return {"pack": bank, "values": vals, "slots": [""] * 128, "preset": index}

    state = select(idx)
    for index, preset in enumerate(bank["presets"]):
        if index == idx and preset.get("rack"):
            continue
        load(None, select(index))
        sample = p(chord, duration=1.25, sample_rate=SR, buffer_size=256)
        assert np.isfinite(sample).all() and 1e-7 < abs(sample).max() < 2, (
            path,
            preset["id"],
        )
    factory = bank["presets"][idx].get("rack", {})
    if factory:
        load(None, state)
        sound = p(chord, duration=2.4, sample_rate=SR, buffer_size=127)
        q.preset_data = p.preset_data
        recalled = q(chord, duration=2.4, sample_rate=SR, buffer_size=256)
        assert np.allclose(sound, recalled, atol=2e-5), (
            path,
            abs(sound - recalled).max(),
        )
        assert np.isfinite(sound).all() and 1e-5 < abs(sound).max() < 2, path
        load({}, state)
        raw = p(chord, duration=2.4, sample_rate=SR, buffer_size=127)
        if any(factory.get("enabled", {}).values()):
            assert abs(raw - sound).max() > 1e-6, path
    load(full, state)
    x = p(chord, duration=2.4, sample_rate=SR, buffer_size=127)
    peak = abs(x).max()
    print(path.name, "rack peak", peak, flush=True)
    assert np.isfinite(x).all() and 1e-5 < peak < 2, path
