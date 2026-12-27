"""End-to-end checks for the delivered instrument in Kotone VST3."""

import argparse
import json
import sys
from pathlib import Path
from tempfile import TemporaryDirectory

import numpy as np
from mido import Message
from pedalboard import load_plugin
from perform import bench, f308, music

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tools"))
from bank import read_bank, write_bank

def line():
    events = []
    for t, key, velocity, length in [
        (0.017, 54, 84, 0.187),
        (0.201, 59, 94, 0.059),
        (0.289, 64, 117, 0.211),
        (0.539, 66, 93, 0.127),
        (0.697, 69, 126, 0.216),
        (1.077, 57, 111, 0.301),
        (1.077, 64, 102, 0.278),
        (1.077, 73, 87, 0.183),
        (1.629, 49, 118, 0.461),
    ]:
        music.note(events, t, key, velocity, length)
    return music.sort(events), 5.5


def stress():
    events = []
    for j in range(18):
        for key in (38, 45, 50, 57, 62, 65):
            music.note(events, j * 0.097, key + (j % 4), 123, 0.070)
    return music.sort(events), 5.25


def db(x):
    return round(float(f308.db(f308.rms(x))), 3)


def tests(args, tmp):
    data = read_bank(args.package)
    assert data["defaultPreset"] == "tutti" and len(data["presets"]) == 5
    result = {}

    def make(index=0, **kwargs):
        return f308.make(args.package, index, kwargs, args.vst)

    def hit(key=60, vel=114, hold=0.075, **kwargs):
        return f308.render(make(**kwargs), f308.single(key, vel, 2.75, hold), block=128)

    # Exercise both host state serialization and real playback.
    presets = []
    restored = load_plugin(str(args.vst.resolve()))
    for i in range(len(data["presets"])):
        plug = make(i)
        restored.preset_data = plug.preset_data
        a = f308.render(plug, line())
        b = f308.render(restored, line())
        assert np.max(abs(a - b)) < 1e-6
        assert np.max(abs(a[:, -4800:])) < 1e-5
        assert all(db(a - old) > -65 for old in presets)
        presets.append(a)
    result["preset_rms_db"] = list(map(db, presets))

    p = make(2, mass=36, width=41, span=77, gate=34)
    restored.preset_data = p.preset_data
    assert np.max(abs(f308.render(p, line()) - f308.render(restored, line()))) < 1e-6
    for knobs in (
        {"level": 0},
        dict.fromkeys(["mass", "brass", "strings", "drum", "metal"], 0),
    ):
        assert not make(**knobs)(line()[0], duration=2.4, sample_rate=48000).any()
    assert not make()([], duration=0.35, sample_rate=48000).any()
    # Width controls the source. The rack return has independent stereo width.
    mono = hit(width=0, hall=0)
    assert np.array_equal(mono[0], mono[1])
    a = hit()
    assert np.array_equal(a, hit(hold=2))
    for layer in ("mass", "brass", "strings", "drum", "metal", "hall", "width"):
        assert db(a - hit(**{layer: 0})) > -69
    assert db(hit(key=48, tracking=0) - hit(key=48, tracking=100)) > -50
    cut = hit(gate=95, hall=0)
    full = hit(gate=0, hall=0)
    assert db(cut[:, 9000:]) < db(full[:, 9000:]) - 45
    assert np.allclose(cut[:, :3000], full[:, :3000])
    short = hit(span=26, hall=0)
    long = hit(span=76, hall=0)
    result["span_350_600ms_db"] = [db(z[:, 16800:28800]) for z in (short, long)]
    assert db(long[:, 16800:28800]) > db(short[:, 16800:28800]) + 8
    levels = [db(hit(vel=v)) for v in (1, 31, 61, 92, 127)]
    assert np.all(np.diff(levels) > 0)
    result["velocity_rms_db"] = levels

    # The pedal must hold the gated stroke, without creating a sustained loop.
    seq, duration = f308.single(61, 107, 2.5, 0.065)
    music.pedal(seq, 0, 127)
    music.pedal(seq, 0.45, 0)
    held = f308.render(make(gate=100, hall=0), (music.sort(seq), duration))
    assert db(held[:, 8000:16000]) > -57 and db(held[:, 31000:]) < -90
    for event in (
        Message("pitchwheel", pitch=7900, time=0.042),
        Message("control_change", control=1, value=121, time=0),
        Message("control_change", control=1, value=121, time=0.087),
    ):
        ev, duration = f308.single(68, 90, 1.75, 0.25)
        plain = f308.render(make(), (ev, duration))
        changed = f308.render(make(), (music.sort([event, *ev]), duration))
        delta = db(plain - changed)
        result[f"{event.type}_{event.time}_change_db"] = delta
        assert delta > -66, (event, delta)

    # Sweep the full MIDI range and force voice stealing.
    events = []
    for k in range(128):
        music.note(events, k * 0.018, k, 127, 0.012)
    controls = {c["id"]: 100 for c in data["controls"]}
    controls["gate"] = 0
    extreme = f308.render(make(**controls), (music.sort(events), 9.0), block=128)
    assert abs(extreme).max() < 0.951 and abs(extreme[:, -4800:]).max() < 1e-5
    result["extreme_peak"] = float(abs(extreme).max())

    # Force the portable module through the same VST3 instead of relying on
    # the host's default backend selection.
    data["modules"]["tutti"]["bitcode"] = {}
    portable = tmp / "Portable.kotone"
    write_bank(data, portable)
    timing = []
    reference = {}
    for pack in (args.package, portable):
        state = tmp / "instrument.state"
        bench.prepare(state, f308.make(pack, vst=args.vst))
        for rate, block, dense in [
            (44100, 128, False),
            (48000, 128, False),
            (48000, 75, False),
            (96000, 256, False),
            (48000, 128, True),
        ]:
            perf = stress() if dense else line()
            time, x = bench.run(
                args.host, args.vst, state, tmp / "out.f32", perf, rate, block, 3
            )
            ref = reference.setdefault((rate, dense), x)
            assert db(x - ref) < db(ref) - 75
            assert abs(x).max() < 0.951 and abs(x[:, -4800:]).max() < 1e-5
            time.update(dense=dense, portable=pack == portable, diff_db=db(x - ref))
            timing.append(time)
            print(time, flush=True)
    result["callbacks"] = timing
    return result


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("package", type=Path)
    cli.add_argument("--vst", type=Path, default=f308.VST)
    cli.add_argument("--host", type=Path, default=bench.HOST)
    cli.add_argument("--report", type=Path, required=True)
    args = cli.parse_args()
    with TemporaryDirectory() as folder:
        result = tests(args, Path(folder))
    args.report.write_text(json.dumps(result, indent=2), encoding="utf8")
    print("Passed", args.report)
