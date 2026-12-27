"""Exercise a .kotone package through the installed VST3 audio and state APIs."""

import argparse
import json
import struct
import sys
from pathlib import Path

import f308_music as music
import numpy as np
from pedalboard import load_plugin

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from bank import read_bank, read_state
from factory_rack import configure

ROOT = Path(__file__).resolve().parents[1]
VST = ROOT / "build/dist/Kotone.vst3"
SR = 48000


def make(path, preset=0, overrides=None, vst=VST):
    """Send the same state structure that Kotone stores inside a project."""
    p = load_plugin(str(vst.resolve()))
    pack = read_bank(path, hex_strings=True)
    knobs = pack["presets"][preset]["values"] | (overrides or {})
    if set(knobs) != {c["id"] for c in pack["controls"]}:
        raise ValueError("Unknown or missing instrument control")
    # Legacy performance tests also vary the original send values.
    if overrides and "factoryRack" in pack["dsp"]:
        pack["presets"][preset]["values"] = knobs
        configure(pack, pack["dsp"]["factoryRack"])
    v = [0.0] * 256
    active = [c for c in pack["controls"] if not c.get("retired")]
    for j, c in enumerate(active):
        x = knobs[c["id"]]
        if c["curve"] != "linear" or not c["min"] <= x <= c["max"]:
            raise ValueError(f"Unsupported value for {c['id']}")
        v[j] = (x - c["min"]) / (c["max"] - c["min"])
    data = json.dumps(
        {"pack": pack, "preset": preset, "slots": [""] * 128, "values": v}
    ).encode()
    b = struct.pack("<I", len(data)) + data
    size = 48 + len(b)
    p.preset_data = (
        p.preset_data[:40]
        + struct.pack("<Q", size)
        + b
        + struct.pack("<4sI4sQQ4sQQ", b"List", 2, b"Comp", 48, len(b), b"Cont", size, 0)
    )
    readback = read_state(p.preset_data[52:-48])
    if readback["pack"]["modules"] != pack["modules"]:
        raise ValueError("VST3 did not accept the instrument")
    if readback["preset"] != preset or not np.allclose(
        readback["values"][: len(knobs)], v[: len(knobs)]
    ):
        raise ValueError("VST3 did not restore preset settings")
    return p


def render(plugin, performance, sr=SR, block=256):
    events, duration = performance
    x = plugin(events, duration=duration, sample_rate=sr, buffer_size=block)
    if not np.isfinite(x).all() or np.max(abs(x)) < 1.0e-7:
        raise ValueError("Invalid render")
    return x


def single(k, v, duration=4.4, held=3.6):
    events = []
    music.note(events, 0, k, v, held)
    return events, duration


def db(x):
    return 20 * np.log10(np.maximum(x, 1.0e-12))


def rms(x, axis=None):
    return np.sqrt(np.mean(x**2, axis=axis) + 1.0e-25)


def run(args):
    out = args.out
    out.mkdir(exist_ok=True, parents=True)
    p = make(args.instrument, args.preset, json.loads(args.knobs), args.vst)
    if args.phrases:
        for name in args.phrases:
            seq = getattr(music, name)()
            x = render(p, seq, block=args.block)
            np.save(out / (name + ".npy"), x)
            print(name, x.shape, float(np.max(abs(x))), float(db(rms(x))), flush=True)
    if args.reference:
        files = []
        for pattern in args.patterns:
            files.extend(sorted(args.reference.glob(pattern)))
        for i, fp in enumerate(files):
            _, k, v = fp.stem.split("-")
            x = render(p, single(int(k), int(v)), block=args.block)
            np.save(out / fp.name, x)
            if i % 25 == 0:
                print(i, fp.name, float(np.max(abs(x))), flush=True)
        print("notes", len(files))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("instrument", type=Path)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--vst", type=Path, default=VST)
    parser.add_argument("--preset", type=int, default=0)
    parser.add_argument("--knobs", default="{}")
    parser.add_argument("--block", type=int, default=256)
    parser.add_argument("--phrases", nargs="+")
    parser.add_argument("--reference", type=Path)
    parser.add_argument(
        "--patterns", nargs="+", default=["ref-*-78.npy", "ref-*-110.npy"]
    )
    run(parser.parse_args())
