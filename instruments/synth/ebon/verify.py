"""End-to-end checks for Ebon in Kotone VST3, native and WebAssembly."""

import argparse
import json
import sys
from itertools import pairwise
from pathlib import Path
from tempfile import TemporaryDirectory

import numpy as np
from mido import Message
from pedalboard import load_plugin

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tools"))
from bank import read_bank, write_bank

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "tests"))
import f308
import f308_bench as bench
import f308_music as music

SR = 48000


def db(x):
    return round(float(f308.db(f308.rms(x))), 2)


def score(notes, duration, extra=()):
    events = list(extra)
    for t, key, velocity, length in notes:
        music.note(events, t, key, velocity, length)
    return music.sort(events), duration


def line():
    """Octave eighths at 128 BPM with a held, off-grid ending."""
    step = 60 / 128 / 2
    notes = []
    for i, key in enumerate([38, 38, 38, 38, 31, 31, 35, 35, 33, 33, 33, 45]):
        for octave in (0, 12):
            notes.append((0.013 + i * step, key + octave, 92 + 5 * (i % 4), 0.223))
    return score([*notes, (3.017, 28, 118, 0.8), (3.317, 40, 74, 0.5)], 8)


def stress():
    return score(
        [
            (i * 0.061, key + i % 5, 127, 0.4)
            for i in range(48)
            for key in (28, 35, 40, 47)
        ],
        6,
    )


def pitch(x, low=30, high=90):
    """Fundamental, from the strongest line of the low register."""
    spectrum = abs(np.fft.rfft(x.mean(0) * np.hanning(x.shape[1]), 1 << 18))
    a, b = (int(f * (1 << 18) / SR) for f in (low, high))
    return (a + int(np.argmax(spectrum[a:b]))) * SR / (1 << 18)


def tests(args, tmp):
    data = read_bank(args.package)
    result = {}

    def make(index=0, **knobs):
        return f308.make(args.package, index, knobs, args.vst)

    def play(notes, duration, extra=(), index=0, **knobs):
        return f308.render(make(index, **knobs), score(notes, duration, extra), SR, 128)

    # Presets must differ, survive a saved project and come to rest.
    restored = load_plugin(str(args.vst.resolve()))
    presets = []
    for i, preset in enumerate(data["presets"]):
        plugin = make(i)
        restored.preset_data = plugin.preset_data
        a = f308.render(plugin, line())
        assert np.max(abs(a - f308.render(restored, line()))) < 1e-6
        assert np.max(abs(a[:, -2400:])) < 1e-5, preset["id"]
        assert all(db(a - old) > db(a) - 25 for old in presets)
        presets.append(a)
        result[preset["id"]] = db(a[:, : 3 * SR])
    assert not make()([], duration=0.3, sample_rate=SR).any()
    assert not make(level=0)(line()[0], duration=2, sample_rate=SR).any()

    # This is a midbass. Its energy belongs between 300 Hz and 2 kHz, with
    # audible partials above, and the register of the sub stays free.
    for name, x in zip([p["id"] for p in data["presets"]], presets):
        power = (abs(np.fft.rfft(x)) ** 2).sum(0)
        hz = np.fft.rfftfreq(x.shape[1], 1 / SR)
        share = [
            float(power[(hz >= a) & (hz < b)].sum() / power.sum())
            for a, b in [(0, 120), (300, 2000), (2000, 20000)]
        ]
        result[name + "_low_mid_high_share"] = [round(v, 4) for v in share]
        if name != "whole":
            assert share[0] < 0.02 and share[1] > 0.60 and share[2] > 0.01, name

    # Full means no hole: with an octave played, every octave between 200 Hz and
    # 4 kHz carries its part, on each root of the usual range.
    bands = [200, 450, 900, 1800, 4000]
    worst = {}
    for key in range(28, 46):
        notes = [(i * 0.234, key + o, 100, 0.225) for i in range(4) for o in (0, 12)]
        power = (abs(np.fft.rfft(play(notes, 1.5))) ** 2).sum(0)
        hz = np.fft.rfftfreq(int(1.5 * SR), 1 / SR)
        level = [
            10 * np.log10(power[(hz >= a) & (hz < b)].sum() / power.sum())
            for a, b in pairwise(bands)
        ]
        worst[key] = round(float(min(level)), 1)
    result["weakest_band_db"] = worst
    print(worst)
    assert min(worst.values()) > -12

    # The low register is mono whatever Width is.
    mono = play([(0, 38, 100, 0.4)], 1, width=0)
    assert np.array_equal(mono[0], mono[1])
    wide = play([(0, 38, 100, 0.4)], 1, width=100, weight=70)
    side = wide[0] - wide[1]
    spectrum = abs(np.fft.rfft(np.stack([side, wide.sum(0)]), axis=1)) ** 2
    hz = np.fft.rfftfreq(side.size, 1 / SR)
    result["side_to_mid_below_160_db"] = round(
        float(10 * np.log10(spectrum[0, hz < 160].sum() / spectrum[1, hz < 160].sum())),
        1,
    )
    assert result["side_to_mid_below_160_db"] < -25
    assert db(side) > db(mono) - 40

    # Each knob is audible, louder playing is louder.
    plain = play([(0, 38, 100, 0.4)], 1.5)
    for name, value in {
        "weight": 60,
        "body": 90,
        "focus": 95,
        "keys": 90,
        "hammer": 90,
        "tone": 15,
        "decay": 5,
        "release": 90,
        "drive": 95,
        "unison": 0,
        "width": 10,
        "case": 90,
        "level": 80,
    }.items():
        change = db(plain - play([(0, 38, 100, 0.4)], 1.5, **{name: value})) - db(plain)
        result["change_" + name] = round(change, 1)
        assert change > -45, name
    levels = [db(play([(0, 38, v, 0.4)], 1)) for v in (1, 32, 64, 96, 127)]
    assert np.all(np.diff(levels) > 1)

    # Glide moves a held chord as one hand, keeps separate notes separate.
    slide = [
        (0, 38, 100, 0.55),
        (0, 50, 100, 0.55),
        (0.5, 33, 100, 0.8),
        (0.5, 45, 100, 0.8),
    ]
    x = play(slide, 2, glide=100, weight=80)
    before, after = (
        pitch(x[:, int(a * SR) : int((a + 0.35) * SR)]) for a in (0.1, 0.75)
    )
    result["glide_hz"] = [round(before, 2), round(after, 2)]
    assert abs(before - 73.42) < 0.4 and abs(after - 55) < 0.4
    for t in (0.45, 0.62, 1.2):
        assert db(x[:, int(t * SR) : int((t + 0.03) * SR)]) > -45
    assert np.max(abs(x[:, int(1.9 * SR) :])) < 1e-4  # no stuck key
    apart = [(0, 38, 100, 0.2), (0.4, 33, 100, 0.2)]
    assert np.allclose(play(apart, 1.2, glide=100), play(apart, 1.2), atol=1e-6)

    # A long legato line keeps its level.
    legato = [(i * 0.5, 33 + 5 * (i % 2), 100, 0.55) for i in range(16)]
    x = play(legato, 9, glide=60)
    result["legato_db"] = [db(x[:, i * SR : (i + 1) * SR]) for i in (0, 3, 7)]
    assert max(result["legato_db"]) - min(result["legato_db"]) < 2

    held = play(
        [(0, 38, 100, 0.1)],
        1.2,
        [Message("control_change", control=64, value=127, time=0)],
    )
    assert (
        db(held[:, 24000:28800])
        > db(play([(0, 38, 100, 0.1)], 1.2)[:, 24000:28800]) + 30
    )
    bent = play(
        [(0, 38, 100, 1)], 1.2, [Message("pitchwheel", pitch=8191, time=0)], weight=80
    )
    result["bend_hz"] = round(pitch(bent[:, 9600:43200]), 2)
    assert abs(result["bend_hz"] - 82.41) < 0.5
    bright = play(
        [(0, 38, 100, 0.4)],
        1.5,
        [Message("control_change", control=1, value=127, time=0)],
    )
    assert db(bright - plain) > db(plain) - 45

    # Repeated keys must not click: compare the top octaves at the restrike
    # with those of the first strike.
    again = play([(0, 38, 100, 0.2343), (0.2344, 38, 100, 0.2)], 1, hammer=0, drive=0)
    top = np.fft.rfft(again.mean(0))
    top[: int(9000 * again.shape[1] / SR)] = 0
    top = np.fft.irfft(top)
    result["restrike_top_db"] = [db(top[:960]), db(top[11060:12020])]
    assert result["restrike_top_db"][1] < result["restrike_top_db"][0] + 3

    extreme = dict.fromkeys(
        [
            "weight",
            "body",
            "focus",
            "keys",
            "hammer",
            "tone",
            "decay",
            "drive",
            "unison",
            "width",
            "case",
            "level",
        ],
        100,
    )
    x = f308.render(
        make(**extreme),
        score([(k * 0.02, k, 127, 0.3) for k in range(128)], 14),
        block=128,
    )
    result["extreme_peak"] = float(abs(x).max())
    assert result["extreme_peak"] < 0.951 and abs(x[:, -2400:]).max() < 1e-4

    # Native code, WebAssembly and different host blocks agree.
    data["modules"]["ebon"]["bitcode"] = {}
    portable = tmp / "Portable.kotone"
    write_bank(data, portable)
    reference, result["callbacks"] = {}, []
    for package in (args.package, portable):
        state = tmp / "instrument.state"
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
                tmp / "out.f32",
                stress() if dense else line(),
                rate,
                block,
                3,
            )
            ref = reference.setdefault((rate, dense), x)
            time.update(
                dense=dense, wasm=package == portable, diff_db=db(x - ref) - db(ref)
            )
            print(time, flush=True)
            assert time["diff_db"] < -60
            result["callbacks"].append(time)
    return result


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("package", type=Path)
    cli.add_argument("--vst", type=Path, default=f308.VST)
    cli.add_argument("--host", type=Path, default=bench.HOST)
    cli.add_argument("--report", type=Path, required=True)
    args = cli.parse_args()
    with TemporaryDirectory() as folder:
        report = tests(args, Path(folder))
    args.report.write_text(json.dumps(report, indent=2), encoding="utf8")
    print("Passed", args.report)
