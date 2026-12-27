"""Exercise the packaged instrument, including native and Wasm VST3 paths."""

import argparse
import json
import sys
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
from loudness import measure


def phrase(notes, seconds, extra=()):
    events = list(extra)
    for t, k, v, length in notes:
        music.note(events, t, k, v, length)
    return music.sort(events), seconds


def check_space(plugin, limits):
    """Check stereo stability and the chosen room's early decay."""
    keys = [76, 69, 72, 79, 64, 76]
    seq = phrase([(0.06 + 2 * i, k, 100, 0.435) for i, k in enumerate(keys)], 12.5)
    audio = f308.render(plugin, seq, 48000, 128)
    notes = audio[:, : len(keys) * 96000].reshape(2, len(keys), 96000)[:, :, 2880:]
    # Per-note spread of the L/R level difference over ten 25 ms windows.
    onset = notes[:, :, 1440:13440].reshape(2, len(keys), 10, 1200)
    left, right = f308.db(f308.rms(onset, axis=-1))
    wobble = float(np.std(left - right, axis=-1).mean())
    attack = f308.rms(notes[:, :, 1440:12480])
    late = f308.rms(notes[:, :, 18240:27840])
    decay = float(f308.db(late / attack))
    assert wobble < 2.0, wobble
    assert limits[0] < decay < limits[1], decay
    return {"onset_lr_std_db": wobble, "late_to_attack_db": decay}


def check_echo(args, tmp, make):
    """The native test host supplies no transport. Check the 120 BPM rack fallback."""
    rate = 48000
    note = phrase([(0, 76, 100, 0.10)], 1.5)
    state = tmp / "mono.state"

    def render(echo):
        bench.prepare(state, make(space=0, echo=echo, release=0, width=0))
        return bench.run(
            args.host, args.vst, state, tmp / "mono.f32", note, rate, 128, 1
        )[1]

    voice = render(0)
    # Subtract the dry path, allowing for rounded dB trim.
    wet = render(100)
    scale = np.sum(wet[:, :4096] * voice[:, :4096]) / np.sum(voice[:, :4096] ** 2)
    repeat = wet - scale * voice
    delay = round(rate * 45 / 120)
    assert np.max(abs(repeat[:, :delay])) < 1e-6
    assert np.max(abs(repeat[:, delay : delay + 480])) > 1e-5
    assert np.max(abs(repeat[0] - repeat[1])) < 1e-6
    assert np.max(abs(repeat[:, 2 * delay :])) < 1e-6
    return delay


def check(args, tmp):
    bank = read_bank(args.package)
    assert bank["defaultPreset"] == bank["presets"][0]["id"] == "call"
    defaults = {c["id"]: c["default"] for c in bank["controls"]}
    assert defaults == bank["presets"][0]["values"]
    assert (defaults["space"], defaults["tail"], defaults["echo"]) == (88, 76, 0)
    reply = next(i for i, p in enumerate(bank["presets"]) if p["id"] == "reply")
    assert bank["presets"][reply]["values"] == defaults | {"echo": 56}
    output = {}

    def make(index=0, **changes):
        return f308.make(args.package, index, changes, args.vst)

    def play(perf, index=0, **changes):
        return f308.render(make(index, **changes), perf, 48000, 128)

    # A new line, including overlapped different notes, a quick same-key
    # retrigger, a very soft attack and a long release.
    line = phrase(
        [
            (0, 71, 81, 0.173),
            (0.34, 80, 101, 0.32),
            (0.51, 65, 89, 0.2),
            (0.96, 74, 119, 0.126),
            (1.1, 74, 105, 0.29),
            (1.72, 83, 52, 0.46),
        ],
        9,
    )
    output["space"] = check_space(make(), (-5, -3))
    output["previous_space"] = check_space(make(space=65, tail=53), (-15, -4))
    output["echo_space"] = check_space(make(reply), (-4, -1.5))
    output["echo_delay_frames_48k"] = check_echo(args, tmp, make)
    restored = load_plugin(str(args.vst.resolve()))
    presets = {}
    for i, item in enumerate(bank["presets"]):
        plug = make(i)
        restored.preset_data = plug.preset_data
        x = f308.render(plug, line)
        y = f308.render(restored, line)
        diff = float(np.max(abs(x - y)))
        peak = float(np.max(abs(x)))
        tail = float(np.max(abs(x[:, -4800:])))
        assert diff < 2e-6 and 0.001 < peak < 0.96 and tail < 1e-4, (
            item["id"],
            diff,
            peak,
            tail,
        )
        assert all(f308.rms(x - z) > 0.001 * f308.rms(x) for z in presets.values())
        presets[item["id"]] = x
        output[item["id"]] = {"peak": peak, "tail": tail, "recall": diff}
    assert not make()([], duration=0.32, sample_rate=48000).any()
    assert not make(level=0)(line[0], duration=2, sample_rate=48000).any()
    single = phrase([(0, 76, 101, 0.167)], 1.6)
    # Width controls the source. The rack return has independent stereo width.
    mono = play(single, width=0, space=0)
    assert np.array_equal(mono[0], mono[1])
    dry = play(single, 1)
    assert np.max(abs(dry[:, -4800:])) < 1e-6
    assert np.max(abs(play(single)[:, -4800:])) > 0.0001
    changes = {}
    base = play(single)
    for c in bank["controls"]:
        name = c["id"]
        if name == "level":
            continue
        test = play(single, **{name: 0 if c["default"] else 100})
        changes[name] = float(f308.rms(test - base) / f308.rms(base))
        assert changes[name] > 0.0001, name
    output["control_delta"] = changes
    velocities = [
        float(f308.db(f308.rms(play(phrase([(0, 79, v, 0.3)], 0.8)))))
        for v in (1, 32, 64, 96, 127)
    ]
    assert np.all(np.diff(velocities) > 0.5)
    output["velocity_db"] = velocities
    for control in (1, 64):
        cc = Message("control_change", control=control, value=127, time=0.015)
        off = cc.copy(value=0, time=0.42)
        mod = play((music.sort(single[0] + [cc, off]), single[1]))
        assert f308.rms(mod - base) > 0.0001, control
    bend = Message("pitchwheel", pitch=6500, time=0.08)
    assert f308.rms(play((music.sort(single[0] + [bend]), single[1])) - base) > 0.0001
    stress = phrase(
        [
            (0.049 * i, (i * 7 + j * 11) % 128, 127, 0.68)
            for i in range(44)
            for j in range(5)
        ],
        11,
    )
    for n in (0, 100):
        settings = {c["id"]: n for c in bank["controls"]} | {"level": 100}
        x = play(stress, **settings)
        assert np.max(abs(x)) < 0.95 and np.max(abs(x[:, -2400:])) < 0.0001
        output[f"full_range_{n}"] = float(np.max(abs(x)))

    # Strip native code from a temporary test fixture, leaving exactly the
    # Wasm module shipped with the instrument.
    for m in bank["modules"].values():
        m["bitcode"] = {}
    wasm = tmp / "portable.kotone"
    write_bank(bank, wasm)
    for index in (0, reply):
        name = bank["presets"][index]["id"]
        y = f308.render(f308.make(wasm, index, {}, args.vst), line)
        error = float(f308.rms(y - presets[name]) / f308.rms(presets[name]))
        output["wasm_relative_rms" if index == 0 else "wasm_reply_relative_rms"] = error
        assert error < 0.02, error
    bench.prepare(tmp / "voice.state", make())
    results = []
    for rate in (44100, 48000, 96000):
        previous = None
        for block in (64, 256):
            timing, audio = bench.run(
                args.host,
                args.vst,
                tmp / "voice.state",
                tmp / "probe.f32",
                line,
                rate,
                block,
                1,
            )
            if previous is not None:
                assert float(np.max(abs(audio - previous))) < 1e-5
            previous = audio
            if rate == 48000 and block == 256:
                output["probe_48k"] = measure(tmp / "probe.f32")
            results.append(timing)
    output["callbacks"] = results

    return output


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("package", type=Path)
    parser.add_argument("--vst", type=Path, default=f308.VST)
    parser.add_argument("--host", type=Path, default=bench.HOST)
    parser.add_argument("--out", type=Path)
    args = parser.parse_args()
    with TemporaryDirectory() as work:
        result = json.dumps(check(args, Path(work)), indent=2)
        print(result)
        if args.out:
            args.out.write_text(result + "\n", encoding="utf8")
