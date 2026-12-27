"""Exercise the supplied Aeria bank through Kotone VST3 and its portable module."""

import argparse
import json
import subprocess
import sys
from pathlib import Path
from tempfile import TemporaryDirectory

import numpy as np
from mido import Message
from pedalboard import load_plugin
from perform import bench, export, f308, measure, music

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tools"))
from bank import read_bank, write_bank

def level(x):
    return round(float(f308.db(f308.rms(x))), 3)


def performance(dense=False):
    ev = []
    if dense:
        for i in range(7):
            for key in (42, 49, 54, 57, 61, 66):
                music.note(ev, 0.134 * i, key + i, 122, 1.68)
        return music.sort(ev), 7.0
    for onset, key, vel, dur in [
        (0.011, 63, 93, 2.36),
        (0.224, 70, 69, 1.88),
        (0.67, 75, 85, 1.14),
        (1.112, 58, 76, 1.66),
        (1.784, 75, 107, 0.6),
        (2.065, 65, 71, 1.04),
    ]:
        music.note(ev, onset, key, vel, dur)
    music.pedal(ev, 1.675, 127)
    music.pedal(ev, 2.937, 0)
    ev.append(Message("control_change", control=1, value=90, time=1.397))
    ev.append(Message("control_change", control=1, value=0, time=2.049))
    return music.sort(ev), 8.0


def tests(args, tmp):
    out = args.out.resolve()
    out.mkdir(exist_ok=True, parents=True)
    pack = read_bank(args.package)
    assert pack["defaultPreset"] == "veil" and len(pack["presets"]) == 5
    assert all(
        c["default"] == pack["presets"][0]["values"][c["id"]] for c in pack["controls"]
    )
    result = {}

    def load(i=0, **knobs):
        return f308.make(args.package, i, knobs, args.vst)

    def note(i=0, vel=91, key=68, hold=1.83, **knobs):
        return f308.render(
            load(i, **knobs), f308.single(key, vel, 3.2, hold), block=128
        )

    restored = load_plugin(str(args.vst.resolve()))
    played = []
    for i in range(5):
        p = load(i)
        restored.preset_data = p.preset_data
        a = f308.render(p, performance())
        z = f308.render(restored, performance())
        assert np.max(abs(a - z)) < 1.0e-6
        assert abs(z[:, -4800:]).max() < 1.0e-5 and abs(z).max() < 0.945
        assert all(level(a - old) > -64 for old in played)
        played.append(a)
    result["restored_preset_dbfs"] = [level(x) for x in played]
    other = load(3, vowel=69, width=29, release=810, sync=2)
    restored.preset_data = other.preset_data
    assert (
        np.max(
            abs(
                f308.render(other, performance()) - f308.render(restored, performance())
            )
        )
        < 1.0e-6
    )
    assert not load()([], duration=0.4, sample_rate=48000).any()
    assert not load(level=0)(performance()[0], duration=3.3, sample_rate=48000).any()
    # Width controls the source. The rack return has independent stereo width.
    mono = note(width=0, space=0)
    assert np.array_equal(*mono)
    assert np.array_equal(note(1, hold=0.06), note(1, hold=2.76))
    assert level(note(hold=0.06, space=0)[:, 48000:]) < -100
    assert level(note(1, hold=0.06, space=0)[:, 48000:62000]) > -51
    x = note()
    deltas = {}
    for name, value in {
        "air": 0,
        "motion": 0,
        "space": 0,
        "vibrato": 77,
        "swell": 0,
        "level": 40,
        "width": 0,
        "release": 180,
        "vowel": 96,
    }.items():
        deltas[name] = level(x - note(**{name: value}))
        assert deltas[name] > -70, (name, deltas[name])
    result["control_delta_dbfs"] = deltas
    levels = [level(note(vel=v)) for v in (1, 30, 60, 90, 127)]
    assert np.all(np.diff(levels) > 0)
    result["velocity_dbfs"] = levels

    # Compare the resolved energy of the front-vowel second formant.
    def projection(x):
        a = x[:, 48000:81600]
        f = np.fft.rfftfreq(a.shape[1], 1 / 48000)
        p = (abs(np.fft.rfft(a * np.hanning(a.shape[1]))) ** 2).sum(0)
        return round(
            float(
                10
                * np.log10(
                    p[(f > 2100) & (f < 3550)].sum() / p[(f > 340) & (f < 490)].sum()
                )
            ),
            2,
        )

    u, e = projection(note(vowel=0)), projection(note(vowel=100))
    assert e > u + 6, (u, e)
    result["upper_to_root_db"] = [u, e]
    ev = []
    for k in range(128):
        music.note(ev, k * 0.013, k, 127, 0.39)
    knobs = {c["id"]: c["max"] for c in pack["controls"]}
    knobs.update(sync=0, rise=45, release=310, stop=0)
    extreme = f308.render(load(**knobs), (music.sort(ev), 7.1), block=128)
    assert abs(extreme).max() < 0.945 and abs(extreme[:, -4800:]).max() < 1e-5
    result["extreme_peak"] = float(abs(extreme).max())
    print("Controls / recall", result, flush=True)
    # Use one loaded instance to switch to another library instrument and back.
    if args.peer:
        scores = performance()
        peer = read_bank(args.peer)
        idx = next(
            i for i, p in enumerate(peer["presets"]) if p["id"] == peer["defaultPreset"]
        )
        seq = []
        for pg in (f308.make(args.peer, idx, vst=args.vst), load()):
            restored.preset_data = pg.preset_data
            a = f308.render(restored, scores)
            a.T.astype("<f4").tofile(tmp / "level.f32")
            seq.append((a, measure(tmp / "level.f32")))
        assert np.max(abs(played[0] - seq[1][0])) < 1e-6
        result["switch"] = {args.peer.stem: seq[0][1], "Aeria": seq[1][1]}
        gain = 10 ** ((-2 - max(z["dbtp"] for _, z in seq)) / 20)
        export(out / "Library switch.wav", np.hstack([a for a, _ in seq]), gain)
    pack["modules"]["aeria"]["bitcode"] = {}
    portable = tmp / "wasm.kotone"
    write_bank(pack, portable)
    timings = []
    ref = {}
    for package in (args.package, portable):
        state = tmp / "aeria.state"
        bench.prepare(state, f308.make(package, vst=args.vst))
        for rate, block, dense in [
            (44100, 128, False),
            (48000, 128, False),
            (48000, 75, False),
            (96000, 256, False),
            (48000, 128, True),
        ]:
            time, x = bench.run(
                args.host,
                args.vst,
                state,
                tmp / "test.f32",
                performance(dense),
                rate,
                block,
                2,
            )
            baseline = ref.setdefault((rate, dense), x)
            assert level(x - baseline) < level(baseline) - 60, (
                time,
                level(x - baseline),
            )
            assert abs(x).max() < 0.945 and abs(x[:, -4800:]).max() < 1e-5
            time.update(
                dense=dense,
                portable=package == portable,
                difference_dbfs=level(x - baseline),
            )
            print(time, flush=True)
            timings.append(time)
    result["callbacks"] = timings
    result["direct_wasm"] = json.loads(
        subprocess.check_output(
            ["node", Path(__file__).with_name("sync.mjs"), args.package]
        )
    )
    (out / "Checks.json").write_text(json.dumps(result, indent=2), encoding="utf8")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("package", type=Path)
    parser.add_argument("--vst", type=Path, default=f308.VST)
    parser.add_argument("--host", type=Path, default=bench.HOST)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--peer", type=Path)
    with TemporaryDirectory() as directory:
        tests(parser.parse_args(), Path(directory))
