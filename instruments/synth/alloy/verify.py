"""Alloy listening-range, control, recall and backend checks in the actual VST3."""

import argparse
import json
import sys
from pathlib import Path
from tempfile import TemporaryDirectory
from types import SimpleNamespace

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


def level(x):
    return round(float(f308.db(f308.rms(x))), 3)


def score(notes, end, extra=()):
    events = list(extra)
    for n in notes:
        music.note(events, *n)
    return music.sort(events), end


def exercise():
    # Independent test fixture. Vary roots, interval, velocity and articulation.
    step = 60 / 128 / 2
    pairs = [
        (r, r + d)
        for r, d in [
            (42, 7),
            (42, 7),
            (39, 12),
            (46, 8),
            (44, 7),
            (40, 7),
            (47, 7),
            (45, 12),
            (41, 7),
            (36, 12),
            (43, 7),
            (43, 7),
        ]
    ]
    notes = [
        (0.013 + i * step, k, 48 if j else 100, step - 0.009)
        for i, pair in enumerate(pairs)
        for j, k in enumerate(pair)
    ]
    notes += [(3.03, 38, 106, 0.94), (3.03, 45, 94, 0.94)]
    return score(notes, 4.6)


def stress():
    return score(
        [
            (i * 0.057, k + i % 5, 127, 0.37)
            for i in range(34)
            for k in (29, 36, 41, 47)
        ],
        4,
    )


def bands(x, sr=SR):
    f = np.fft.rfftfreq(x.shape[1], 1 / sr)
    stereo = np.abs(np.fft.rfft(x, axis=-1)) ** 2
    ms = np.abs(np.fft.rfft(np.array([x[0] + x[1], x[0] - x[1]]) / 2, axis=-1)) ** 2

    def power(lo, hi, spec=stereo):
        return float(spec[..., (f >= lo) & (f < hi)].sum())

    def ratio(a, b):
        return round(float(10 * np.log10(max(1.0e-15, a / b))), 2)

    mid = power(400, 1800)
    return {
        "sub": ratio(power(0, 120), mid),
        "low": ratio(power(200, 400), mid),
        "edge": ratio(power(1800, 4000), mid),
        "sheen": ratio(power(4000, 8000), mid),
        "top": ratio(power(8000, 14000), mid),
        "side_low": ratio(power(180, 380, ms[1]), power(180, 380, ms[0])),
        "fold": ratio(ms[0].sum(), ms.sum()),
    }


def automation(args, folder):
    """Send parameter changes through the actual VST3 input queues."""
    state = folder / "live.state"
    bench.prepare(state, f308.make(args.package, vst=args.vst))
    boundary = 24576

    def take(changes):
        perf = score([(0, 38, 98, 1.7)], 2.2, changes)
        return bench.run(
            args.host, args.vst, state, folder / "live.f32", perf, SR, 128, 1
        )[1]

    unchanged = take([])
    result = {}
    for index, name in enumerate(("piano", "harmonics", "wobble", "rate", "shape"), 13):
        msg = SimpleNamespace(
            type="automation", time=boundary / SR, slot=index, value=0
        )
        delta = take([msg]) - unchanged
        assert not delta[:, :boundary].any(), name
        step = float(abs(delta[:, boundary]).max())
        audible = level(delta[:, boundary:]) - level(unchanged[:, boundary:])
        assert step < 0.002 and audible > -50, (name, step, audible)
        result[name] = dict(edge=step, change_db=round(audible, 2))
    return result


def verify(args, folder):
    bank = read_bank(args.package)
    assert bank["instrumentId"] == "music.alloy.drop-midbass.20261225"
    assert [p["id"] for p in bank["presets"]] == [
        "drop",
        "burn",
        "glass",
        "punch",
        "hold",
        "insert",
    ]
    assert [c["id"] for c in bank["controls"]] == [
        "body",
        "stack",
        "bite",
        "drive",
        "silk",
        "air",
        "grain",
        "strike",
        "hold",
        "release",
        "motion",
        "width",
        "level",
        "piano",
        "harmonics",
        "wobble",
        "rate",
        "shape",
    ]
    assert bank["presets"][0]["id"] == bank["defaultPreset"]
    assert bank["presets"][0]["values"] == {
        c["id"]: c["default"] for c in bank["controls"]
    }

    def make(i=0, **params):
        return f308.make(args.package, i, params, args.vst)

    def render(performance=None, i=0, **params):
        return f308.render(make(i, **params), performance or exercise(), SR, 128)

    report = {"presets": {}, "drive": {}, "changes": {}, "callbacks": []}
    restored = load_plugin(str(args.vst.resolve()))
    presets = []
    for i, preset in enumerate(bank["presets"]):
        p = make(i)
        restored.preset_data = p.preset_data
        x = f308.render(p, exercise(), SR, 128)
        y = f308.render(restored, exercise(), SR, 128)
        assert np.max(abs(x - y)) < 1.0e-6
        assert np.max(abs(x[:, -2400:])) < 1.0e-5
        assert np.max(abs(x)) < 0.931
        assert all(level(x - old) > level(x) - 28 for old in presets)
        presets.append(x)
        stats = bands(x)
        report["presets"][preset["id"]] = dict(
            rms=level(x), peak=float(np.max(abs(x))), **stats
        )
        print(preset["id"], report["presets"][preset["id"]], flush=True)
        assert stats["sub"] < -26
        assert -19 < stats["low"] < -3
        assert -21 < stats["sheen"] < -5
        assert stats["fold"] > -3.6
    plain = presets[0]
    assert bands(plain)["side_low"] < -25
    assert not make()([], duration=0.2, sample_rate=SR).any()
    assert not make(level=0)(exercise()[0], duration=1, sample_rate=SR).any()
    mono = render(width=0)
    assert np.array_equal(*mono)

    # Relative loudness, overload and sound change across the full sweep.
    drive = []
    for n in (0, 15, 32, 50, 65, 80, 100):
        x = render(drive=n)
        report["drive"][n] = dict(rms=level(x), **bands(x))
        drive.append(x)
    values = list(report["drive"].values())
    print("drive", report["drive"], flush=True)
    assert np.ptp([v["rms"] for v in values]) < 1.65
    assert np.ptp([v["low"] for v in values]) < 2.5
    assert all(v["edge"] < -3.2 and v["top"] < -10 for v in values)
    assert level(drive[2] - drive[0]) - level(drive[0]) > -20
    assert level(drive[-1] - drive[0]) - level(drive[0]) > -12
    for k, v in {
        "body": 90,
        "stack": 0,
        "bite": 95,
        "silk": 92,
        "air": 10,
        "grain": 0,
        "strike": 0,
        "hold": 3,
        "release": 75,
        "motion": 0,
        "width": 0,
        "level": 36,
        "piano": 0,
        "harmonics": 0,
        "wobble": 0,
        "rate": 3,
        "shape": 95,
    }.items():
        x = mono if k == "width" else render(**{k: v})
        change = round(level(plain - x) - level(plain), 2)
        report["changes"][k] = change
        assert change > -38, (k, change)
        if k == "silk":
            assert bands(x)["edge"] < bands(plain)["edge"] - 1
        elif k == "air":
            assert bands(x)["sheen"] < bands(plain)["sheen"] - 2

    # Test harmonic reinforcement after the initial strike. A louder broadband
    # treble band cannot pass the harmonic concentration check on its own.
    roots = (33, 38, 41, 30)
    long_notes = score([(i * 1.2, k, 98, 1.13) for i, k in enumerate(roots)], 5.25)
    legacy = dict(piano=0, harmonics=0, wobble=0)

    def pitched(x):
        freq = np.fft.rfftfreq(32768, 1 / SR)
        band = (freq >= 500) & (freq < 2000)
        low = (freq >= 200) & (freq < 500)
        shares, presence = [], []
        for i, key in enumerate(roots):
            start = round((1.2 * i + 0.2) * SR)
            part = x[:, start : start + round(0.29 * SR)]
            sp = np.fft.rfft(part * np.hanning(part.shape[1]), 32768)
            power = (abs(sp) ** 2).sum(0)
            root = 440 * 2 ** ((key - 69) / 12)
            gap = abs(freq - np.rint(freq / root) * root)
            near = gap <= np.maximum(7, freq * 0.0045)
            shares.append(power[band & near].sum() / power[band].sum())
            presence.append(10 * np.log10(power[band].sum() / power[low].sum()))
        return dict(
            share=round(float(np.mean(shares)), 4),
            presence_db=round(float(np.mean(presence)), 2),
        )

    before = pitched(render(long_notes, **legacy))
    after = pitched(render(long_notes))
    print("pitched", before, after, flush=True)
    report["pitched"] = [before, after]
    assert after["share"] > before["share"] + 0.04
    assert after["presence_db"] > before["presence_db"] + 0.5

    # Damped strings remain audible between the short synth cutoff and silence.
    det = score([(0, 38, 100, 0.23)], 1)

    def damper(piano):
        x = render(det, wobble=0, piano=piano)
        return round(level(x[:, 13920:15840]) - level(x[:, 1920:7200]), 2)

    report["damper_db"] = [damper(0), damper(90)]
    assert report["damper_db"][1] > report["damper_db"][0] + 15
    assert -52 < report["damper_db"][1] < -10

    # The modulation is note-triggered. Its rate follows a ratio and it
    # stays out of the audio path when the depth is zero.
    sustained = score([(0, 37, 100, 3.6)], 4)

    def movement(rate, depth, lo=17, hi=42):
        x = render(sustained, wobble=depth, rate=rate)
        x = x[:, 9600:163200].reshape(2, -1, 480)
        sp = np.fft.rfft(x * np.hanning(480))[:, :, lo:hi]
        db = 10 * np.log10((abs(sp) ** 2).sum(axis=(0, 2)) + 1e-20)
        t = np.arange(db.size)
        db -= np.polyval(np.polyfit(t, db, 1), t)
        window = np.hanning(len(db))
        peaks = abs(np.fft.rfft(db * window, 4096)) * 2 / window.sum()
        k = 80 + int(peaks[80:620].argmax())
        return round(k * 100 / 4096, 2), round(float(peaks[k]), 2)

    slow, fast, off = movement(3, 90), movement(5, 90), movement(5, 0)
    report["pulse_hz_db"] = [slow, fast, off]
    print("pulse", slow, fast, off, flush=True)
    assert abs(fast[0] - 2 * slow[0]) < 0.15
    assert min(slow[1], fast[1]) > off[1] + 3
    assert np.array_equal(
        render(det, wobble=0, rate=0, shape=0), render(det, wobble=0, rate=7, shape=100)
    )

    # The same sustained key has stable harmonics around 247 and 330 Hz.
    # Positive Body must lift the latter without bringing up the former.
    test_note = score([(0, 40, 105, 1.5)], 1.75)

    def body_levels(setting):
        x = render(test_note, body=setting).mean(axis=0)[SR // 4 : 5 * SR // 4]
        spectrum = abs(np.fft.rfft(x * np.hanning(len(x))))
        return 20 * np.log10(spectrum[[247, 330]])

    gains = body_levels(90) - body_levels(52)
    report["body_boost_db"] = dict(
        zip(("247Hz", "330Hz"), gains.round(2).tolist(), strict=True)
    )
    print("Body 52 to 90", report["body_boost_db"], flush=True)
    assert abs(gains[0]) < 0.3 and gains[1] > 4, gains

    # Every bass key must speak with and without the light upper voice.
    response = []
    for interval in (0, 7, 12):
        keys = list(range(30, 50))
        line = [(i * 0.32, k, 100, 0.245) for i, k in enumerate(keys)]
        if interval:
            line += [(t, k + interval, 48, length) for t, k, v, length in line]
        x = render(score(line, len(keys) * 0.32))
        for note, sound in zip(keys, np.split(x, len(keys), axis=1)):
            row = dict(key=note, interval=interval, rms=level(sound), **bands(sound))
            response.append(row)
            assert row["sub"] < -28 and row["fold"] > -4, row
            assert -20 < row["sheen"] < -5, row
    report["scan"] = response
    print(
        "key scan",
        min(v["rms"] for v in response),
        max(v["rms"] for v in response),
        flush=True,
    )
    assert np.ptp([v["rms"] for v in response]) < 4.0
    values = (1, 32, 64, 96, 127)
    rising = score([(i * 0.5, 43, v, 0.25) for i, v in enumerate(values)], 2.5)
    report["velocity"] = [level(a) for a in np.split(render(rising), 5, axis=1)]
    assert min(np.diff(report["velocity"])) > 1

    short = [(0, 43, 102, 0.11)]
    cc = lambda t, k, v: Message("control_change", time=t, control=k, value=v)
    natural = render(score(short, 1))
    held = render(score(short, 1, [cc(0, 64, 127), cc(0.65, 64, 0)]))
    assert level(held[:, 16000:26000]) > level(natural[:, 16000:26000]) + 40
    assert np.max(abs(held[:, -2000:])) < 1.0e-5
    mod = render(score(short, 1, [cc(0, 1, 127)]))
    assert bands(mod)["top"] > bands(natural)["top"] + 1.5
    bend = [Message("pitchwheel", time=0, pitch=8191)]
    bent = render(score([(0, 43, 105, 0.9)], 1, bend), motion=0, width=0, grain=0)
    # The played fundamental is intentionally absent. Measure its third harmonic.
    y = bent[0, 9600:40000]
    spectrum = np.abs(np.fft.rfft(y * np.hanning(y.size), 131072))
    hz = np.fft.rfftfreq(131072, 1 / SR)
    zone = (hz > 302) & (hz < 360)
    report["bend_hz"] = float(hz[zone][np.argmax(spectrum[zone])])
    assert abs(report["bend_hz"] - 330) < 0.65
    maximum = {k["id"]: k["max"] for k in bank["controls"]}
    stress_keys = score([(n * 0.017, n, 127, 0.36) for n in range(128)], 5)
    hot = render(stress_keys, **maximum)
    report["stress_peak"] = float(np.max(abs(hot)))
    assert report["stress_peak"] < 0.931 and abs(hot[:, -2400:]).max() < 1.0e-5

    report["automation"] = automation(args, folder)

    # Use the same VST process API with and without the native module.
    bank["modules"]["alloy"]["bitcode"] = {}
    wasm = folder / "Wasm.kotone"
    write_bank(bank, wasm)
    references = {}
    for path in (args.package, wasm):
        state = folder / "test.state"
        bench.prepare(state, f308.make(path, vst=args.vst))
        for rate, block, dense in [
            (48000, 128, False),
            (48000, 75, False),
            (44100, 256, False),
            (96000, 256, False),
            (48000, 128, True),
        ]:
            stats, audio = bench.run(
                args.host,
                args.vst,
                state,
                folder / "out.f32",
                stress() if dense else exercise(),
                rate,
                block,
                2,
            )
            reference = references.setdefault((rate, dense), audio)
            diff = level(audio - reference) - level(reference)
            stats.update(wasm=path == wasm, dense=dense, diff_db=round(diff, 2))
            print(stats, flush=True)
            report["callbacks"].append(stats)
            assert diff < -55
    return report


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("package", type=Path)
    cli.add_argument("--vst", type=Path, default=f308.VST)
    cli.add_argument("--host", type=Path, default=bench.HOST)
    cli.add_argument("--report", type=Path, required=True)
    args = cli.parse_args()
    with TemporaryDirectory() as tmp:
        report = verify(args, Path(tmp))
    args.report.write_text(json.dumps(report, indent=2), encoding="utf-8")
    print("Passed", args.report)


if __name__ == "__main__":
    main()
