"""End-to-end checks of a Lume Grove file, including real VST3 process callbacks."""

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
    # Independent 7/8 passage with unequal accents, half pedal and pedal overlap.
    beat = 60 / 85
    e = []
    bars = [
        (34, [50, 53, 60], [(0.1, 69, 43, 1.84), (2.61, 72, 88, 0.62)]),
        (
            31,
            [50, 55, 58],
            [(0.09, 74, 91, 0.66), (0.88, 69, 55, 0.32), (1.41, 72, 75, 1.63)],
        ),
        (
            39,
            [48, 53, 56],
            [(0.51, 67, 46, 0.49), (1.38, 67, 88, 0.37), (2.12, 70, 85, 1.06)],
        ),
        (
            36,
            [48, 55, 58],
            [(0.01, 69, 71, 0.77), (1.52, 66, 53, 0.29), (2.18, 64, 69, 0.96)],
        ),
        (
            41,
            [51, 55, 60],
            [(0.16, 70, 65, 0.60), (0.96, 69, 76, 0.33), (1.43, 72, 95, 1.32)],
        ),
        (34, [50, 53, 60], [(0.23, 67, 42, 2.89)]),
    ]
    for i, (bass, chord, motif) in enumerate(bars):
        start = 0.13 + 3.5 * beat * i
        note(e, start, bass, [61, 64, 66, 84, 73, 54][i], 2.43 * beat)
        for j, k in enumerate(chord):
            note(
                e, start + (0.57 + j * 0.29) * beat, k, 44 + 5 * j + 3 * i, 1.53 * beat
            )
        for t, k, v, d in motif:
            note(e, start + t * beat, k, v, d * beat)
        cc(e, start + 0.08, 64, [0, 35, 127, 71, 127, 95][i])
        cc(e, start + beat * 3.37, 64, 0)
    for j in range(23):
        cc(e, 4.08 + j * 0.34, 1, round(112 * np.sin(j * np.pi / 22)))
    return sorted(e, key=lambda m: m.time), 19.2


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
    rng = Random(13120602)
    ev = []
    for i in range(64):
        k = rng.choice(
            [21, 33, 39, 43, 47, 52, 58, 60, 65, 69, 72, 79, 84, 88, 95, 101, 108]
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
        plug = au.make(args.instrument, i, {"ring": 17.75, "bow": 86.25, "lift": 33.5})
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
        s, _ = run("holdout_recheck", unseen(), 96000, 64, 5)
        doc["timings"].append(dict(piece="holdout_recheck", **s))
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
