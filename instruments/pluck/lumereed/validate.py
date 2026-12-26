"""End-to-end checks of a Lume Reed file, including real VST3 process callbacks."""

import hashlib
import json
from argparse import ArgumentParser
import sys
from pathlib import Path
from random import Random
from types import SimpleNamespace

import audition as au
import numpy as np
from mido import Message
from pedalboard import load_plugin
from score import read

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tools"))
from bank import read_bank, read_state

def note(ev, t, k, v, d):
    ev.append(Message("note_on", note=k, velocity=v, time=t))
    ev.append(Message("note_off", note=k, velocity=0, time=t + d))


def cc(ev, t, n, v):
    ev.append(Message("control_change", control=n, value=v, time=t))


def unseen():
    # 5/4, written separately from the demo. First two bars left dry of CC1.
    e = []
    bpm = 103
    beat = 60 / bpm
    bars = [
        (
            34,
            [49, 53, 60],
            [
                (0.04, 68, 37, 0.69),
                (0.91, 72, 68, 0.39),
                (1.55, 77, 91, 0.57),
                (2.93, 75, 69, 1.70),
            ],
        ),
        (
            39,
            [51, 56, 63],
            [
                (0.15, 70, 59, 2.37),
                (2.88, 68, 45, 0.26),
                (3.42, 70, 81, 0.22),
                (3.82, 75, 65, 0.74),
            ],
        ),
        (
            37,
            [53, 56, 63],
            [
                (0.12, 77, 85, 1.63),
                (2.13, 80, 102, 0.23),
                (2.52, 80, 92, 0.25),
                (2.98, 82, 105, 1.36),
            ],
        ),
        (
            41,
            [51, 57, 63],
            [
                (0.23, 75, 61, 0.40),
                (0.81, 72, 72, 0.36),
                (1.48, 69, 86, 1.27),
                (3.11, 65, 33, 0.78),
            ],
        ),
        (
            34,
            [53, 60, 65],
            [(0.09, 70, 60, 2.32), (2.81, 72, 44, 0.39), (3.58, 77, 36, 1.97)],
        ),
    ]
    for i, (root, chord, motif) in enumerate(bars):
        start = 0.17 + i * 5 * beat
        note(e, start, root, 53 + 4 * i, beat * 2.61)
        for j, k in enumerate(chord):
            note(e, start + beat * (0.41 + j * 0.47), k, 39 + 5 * i + j * 4, 1.12)
        for when, k, v, d in motif:
            note(e, start + when * beat, k, v, d * beat)
        cc(e, start + 0.092, 64, [0, 40, 127, 85, 114][i])
        cc(e, start + 4.77 * beat, 64, 0)
    for j in range(19):
        cc(e, 6.09 + 0.25 * j, 1, round(101 * np.sin(j / 18 * np.pi)))
    return sorted(e, key=lambda m: m.time), 19.8


def pressure():
    # Force stealing, held pedal, wheel, same-key re-strikes, all ten slots.
    e = []
    cc(e, 0, 64, 127)
    for j in range(5):
        for offset in range(54):
            key = (offset * 11 + j * 7) % 87 + 21
            note(e, 0.04 + j * 0.72 + offset * 0.0013, key, 127 if j < 2 else 97, 0.55)
        cc(e, 0.34 + j * 0.72, 1, [20, 100, 127, 32, 0][j])
        for s in range(10):
            e.append(
                SimpleNamespace(
                    time=0.15 + j * 0.72 + s * 0.031,
                    type="automation",
                    slot=s,
                    value=127 if (s + j) % 2 else (68 if s == 7 else 0),
                )
            )
    cc(e, 4.08, 64, 0)
    return sorted(e, key=lambda m: m.time), 9.2


def random_strikes():
    rng = Random(13250673)
    ev = []
    for i in range(64):
        k = rng.choice(
            [26, 32, 37, 41, 46, 52, 57, 59, 63, 68, 73, 77, 82, 86, 92, 99, 104]
        )
        v = rng.choice([4, 19, 38, 52, 66, 73, 89, 99, 114, 122, 126])
        note(ev, i * 0.4 + 0.01, k, v, rng.uniform(0.07, 0.312))
    return ev, 25.6


def report_state(args, pack, p):
    short = [
        Message("note_on", note=56, velocity=89, time=0),
        Message("note_off", note=56, velocity=0, time=0.5),
    ]
    result = {}
    for i in range(len(pack["presets"])):
        plug = au.make(
            args.instrument, i, {"wood": 17.75, "drift": 86.25, "lift": 33.5}
        )
        raw = plug.preset_data
        q = load_plugin(str(au.VST.resolve()))
        q.preset_data = raw
        back = read_state(q.preset_data[52:-48])
        assert back["preset"] == i and back["pack"] == pack
        assert np.allclose(np.array(back["values"])[[3, 4, 5]], [0.8625, 0.1775, 0.335])
        x = plug(short, duration=1.75, sample_rate=48000, buffer_size=64)
        y = q(short, duration=1.75, sample_rate=48000, buffer_size=256)
        assert np.isfinite(x).all() and abs(x).max() > 0.012
        err = float(np.max(abs(x - y)))
        assert err < 1.0e-6
        result[pack["presets"][i]["id"]] = {
            "recall_error": err,
            "peak": float(np.max(abs(x))),
        }
    z = p([], duration=0.5, sample_rate=48000, buffer_size=128)
    assert not np.any(z)
    return result


def main():
    cli = ArgumentParser(description=__doc__)
    cli.add_argument("instrument", type=Path)
    cli.add_argument("--root", type=Path, default=Path(__file__).resolve().parents[3])
    cli.add_argument("--out", type=Path, required=True)
    cli.add_argument(
        "--fallback", type=Path, help="Kotone.vst3 copy without LLVM-C.dll beside it"
    )
    cli.add_argument("--bench", action="store_true")
    cli.add_argument("--dev", action="store_true", help="Use only development music")
    a = cli.parse_args()
    au.setup(a.root)
    out = a.out.resolve()
    out.mkdir(exist_ok=True, parents=True)
    p = au.make(a.instrument)
    pack = read_bank(a.instrument, hex_strings=True)
    state = out / "reopened.state"
    au.prepare(state, p)
    doc = {"sha256": hashlib.sha256(a.instrument.read_bytes()).hexdigest()}

    def run(name, perf, sr, bs, repeats=1, vst=None, reset=0):
        stats, x = au.run(
            au.HOST,
            vst or au.VST,
            state,
            out / f"{name}-{sr}-{bs}.f32",
            perf,
            sr,
            bs,
            repeats,
            reset,
        )
        print(
            name,
            sr,
            bs,
            stats["p99_us"],
            stats["max_us"],
            stats["overruns"],
            stats["peak"],
            flush=True,
        )
        return stats | au.summary(x, sr), x

    if a.bench:
        tests = [
            ("music", read(a.instrument.parent / "TideLights.mid")),
            ("stress", pressure()),
        ]
        doc["timings"] = []
        for name, perf in tests:
            for rate, bs in [
                (48000, 64),
                (48000, 128),
                (48000, 256),
                (96000, 64),
                (96000, 256),
            ]:
                s, x = run(name, perf, rate, bs, 2)
                assert s["last_250ms"] < -85
                doc["timings"].append(dict(piece=name, **s))
        # Repeat the exact short-buffer case independently of the offline pass.
        s, _ = run("five_recheck", unseen(), 96000, 64, 5)
        doc["timings"].append(dict(piece="five_recheck", **s))
        (out / "bench.json").write_text(json.dumps(doc, indent=2), encoding="utf8")
        return
    doc["presets"] = report_state(a, pack, p)
    perf = read(a.instrument.parent / "Touch.mid") if a.dev else unseen()
    doc["holdout"] = not a.dev
    doc["sample_rates"] = []
    for sr in (44100, 48000, 96000):
        s, x = run("keys", perf, sr, 64)
        _, y = run("keys", perf, sr, 256)
        err = float(np.max(np.abs(x - y)))
        s["block_max_diff"] = err
        assert err < 1.0e-5 and s["last_250ms"] < -75
        if sr == 48000:
            au.wav(out / "check.wav", x)
            if a.fallback:
                _t, z = run("wasm", perf, sr, 128, vst=a.fallback)
                s["wasm_peak_diff"] = float(np.max(np.abs(x - z)))
                s["wasm_difference_db"] = float(au.db(au.rms(x - z) / au.rms(x)))
                assert s["wasm_difference_db"] < -43
        doc["sample_rates"].append(s)
    if not a.dev:
        _, strikes = run("random", random_strikes(), 48000, 128, reset=19200)
        levels = np.max(np.abs(strikes.reshape(2, 64, 19200)), axis=(0, 2))
        assert levels.min() > 1.0e-4 and levels.max() < 1
        doc["strikes"] = {
            "count": len(levels),
            "min_peak": float(levels.min()),
            "max_peak": float(levels.max()),
        }
    print(doc["presets"], flush=True)
    (out / "results.json").write_text(json.dumps(doc, indent=2), encoding="utf8")


if __name__ == "__main__":
    main()
