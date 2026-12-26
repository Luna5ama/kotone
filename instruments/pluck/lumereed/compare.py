"""Audible ablation, matched over the whole excerpt using only constant gain."""

import argparse
import json
import subprocess
from pathlib import Path

import audition as au
import numpy as np
from score import read


def loudness(x):
    out = subprocess.run(
        [
            "ffmpeg",
            "-hide_banner",
            "-nostdin",
            "-nostats",
            "-f",
            "f32le",
            "-ar",
            "48000",
            "-ac",
            "2",
            "-i",
            "-",
            "-af",
            "loudnorm=I=-21:TP=-2:LRA=12:print_format=json",
            "-f",
            "null",
            "-",
        ],
        input=np.ascontiguousarray(x.T, dtype="<f4").tobytes(),
        stdout=subprocess.DEVNULL,
        stderr=subprocess.PIPE,
        check=True,
    ).stderr.decode(errors="replace")
    r = json.loads(out[out.rfind("{") : out.rfind("}") + 1])
    return (float(r["input_i"]), float(r["input_tp"]))


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("instrument", type=Path)
    cli.add_argument("--root", type=Path, default=Path(__file__).resolve().parents[3])
    cli.add_argument("--cache", type=Path, required=True)
    a = cli.parse_args()
    au.setup(a.root)
    home = a.instrument.parent.resolve()
    ev, _ = read(home / "TideLights.mid")
    # At 84 BPM there is a breath after the second pedal lift at 5.754 s.
    cut = [m for m in ev if m.time < 5.79]
    pedal = [m.value for m in cut if m.type == "control_change" and m.control == 64]
    assert pedal[-1] == 0 and cut[-1].type == "note_off"
    assert (
        sum(1 if m.type == "note_on" else -1 for m in cut if m.type.startswith("note_"))
        == 0
    )
    ab = []
    for name, controls in [("a", {"glow": 0}), ("b", {})]:
        _, x = au.play(
            a.instrument, (cut, 8.0), a.cache.resolve(), name, knobs=controls
        )
        ab.append(x)
    meters = list(map(loudness, ab))
    target = min(-21.0, *(i - tp - 2.1 for i, tp in meters))
    gains = [round(target - i, 2) for i, tp in meters]
    parts = [x * 10 ** (g / 20) for x, g in zip(ab, gains)]
    actual = list(map(loudness, parts))
    assert abs(actual[0][0] - actual[1][0]) < 0.12
    assert max(z[1] for z in actual) < -2
    au.wav(home / "Glow-AB.wav", np.concatenate(parts, axis=1))
    values = {
        "change_seconds": 8.0,
        "input_lufs_dbtp": meters,
        "gain_db": gains,
        "output_lufs_dbtp": actual,
    }
    print(json.dumps(values))
    (a.cache / "ab.json").write_text(json.dumps(values, indent=2), encoding="utf8")


if __name__ == "__main__":
    main()
