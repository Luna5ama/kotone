"""Render through the VST3 with absolute seconds. Requires pedalboard, numpy, mido, ffmpeg."""

import json, struct, subprocess, sys
from pathlib import Path

import numpy as np
from mido import Message
from pedalboard import load_plugin

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from bank import read_bank, read_state

folder = Path(sys.argv[1] if len(sys.argv) > 1 else "build/dist").resolve()


def load():
    return load_plugin(str(folder / "Kotone.vst3"))


def chunk(state):
    data = json.dumps(state).encode()
    return struct.pack("<I", len(data)) + data


def restore(p, state):
    b = chunk(state)
    header = p.preset_data[:40]
    size = 48 + len(b)
    p.preset_data = (
        header
        + struct.pack("<Q", size)
        + b
        + struct.pack("<4sI4sQQ4sQQ", b"List", 2, b"Comp", 48, len(b), b"Cont", size, 0)
    )


def read(p):
    s = p.preset_data
    return read_state(s[52 : 52 + struct.unpack_from("<I", s, 48)[0]])


notes = []
for j, k in enumerate([60, 67, 72, 75, 74, 67, 63, 70, 67, 62, 60]):
    t = 0.25 * j
    notes.extend(
        [
            Message("note_on", note=k, time=t, velocity=99 + (j % 3) * 9),
            Message("note_off", note=k, time=t + 0.21),
        ]
    )


def render(p, block=64):
    a = p(notes, duration=3.5, sample_rate=48000, buffer_size=block)
    assert np.isfinite(a).all() and 0.01 < abs(a).max() < 1
    assert np.std(a[:, 96000:120000]) > 0.001
    return a


p = load()
assert len([k for k in p.parameters if k.startswith("k")]) == 128
base = read(p)
outs = []
for sound in ("Glass", "Wire"):
    pack = read_bank((folder / (sound + ".kotone")), hex_strings=True)
    for i, preset in enumerate(pack["presets"]):
        # Reconstruct the controller state from the package in a headless host.
        state = dict(base, pack=pack, preset=i, values=[0.0] * 256)
        for c in pack["controls"]:
            slot = {"tone": 0, "index": 1, "decay": 2, "bridge": 3}[c["id"]]
            value = preset["values"][c["id"]]
            lo, hi = c["min"], c["max"]
            state["values"][slot] = float(
                np.log(value / lo) / np.log(hi / lo)
                if c["curve"] == "log"
                else (value - lo) / (hi - lo)
            )
        restore(p, state)
        assert read(p)["pack"]["instrumentId"] == pack["instrumentId"]
        a = render(p)
        saved = p.preset_data
        q = load()
        q.preset_data = saved
        b = render(q, 127)
        print(
            preset["name"],
            float(abs(a).max()),
            "recall",
            float(abs(a - b).max()),
            flush=True,
        )
        assert np.array_equal(a, b)
        assert all(np.std(a - prev) > 0.002 for prev in outs)
        if i == 0:
            key = next(k for k in q.parameters if k.startswith("k002"))
            q.parameters[key].raw_value = 0.9
            changed = render(q)
            assert (np.max(abs(a - changed)) > 0.001) == (sound == "Glass")
        outs.append(a)
y = np.concatenate(outs, axis=1)
for i in range(1, 6):
    y[:, i * 168000 - 4800 : i * 168000] *= np.linspace(1, 0, 4800)
subprocess.run(
    [
        "ffmpeg",
        "-nostdin",
        "-y",
        "-loglevel",
        "error",
        "-f",
        "f32le",
        "-ar",
        "48000",
        "-ac",
        "2",
        "-i",
        "-",
        "-b:a",
        "256k",
        str(folder / "Kotone.mp3"),
    ],
    input=(0.84 * y / abs(y).max()).T.astype("<f4").tobytes(),
    check=True,
)
