"""Render the piano demo or a supplied piano package and verify VST3 recall."""

import argparse
import subprocess
from pathlib import Path

import numpy as np
from f308 import ROOT, VST, make
from mido import Message
from pedalboard import load_plugin


def audition(path, notes, duration, vst):
    notes.sort(key=lambda x: x.time)
    p = make(path, vst=vst)
    name = path.stem
    folder = path.parent
    a = p(notes, duration=duration, sample_rate=48000, buffer_size=64)
    q = load_plugin(str(vst.resolve()))
    q.preset_data = p.preset_data
    b = q(notes, duration=duration, sample_rate=48000, buffer_size=256)
    print(name, abs(a).max(), abs(a - b).max(), flush=True)
    assert np.isfinite(a).all() and 0.005 < abs(a).max() < 2 and np.array_equal(a, b)
    a[:, -12000:] *= np.linspace(1, 0, 12000)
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
            str(folder / (name + ".mp3")),
        ],
        input=(0.86 * a / abs(a).max()).T.astype("<f4").tobytes(),
        check=True,
    )


def note(t, k, v, d):
    notes.extend(
        [
            Message("note_on", note=k, velocity=v, time=t),
            Message("note_off", note=k, time=t + d),
        ]
    )


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "path", nargs="?", type=Path, default=ROOT / "build/dist/Piano.kotone"
    )
    parser.add_argument("--vst", type=Path, default=VST)
    args = parser.parse_args()
    notes = []
    for t, chord in enumerate(
        [
            (36, 55, 60, 64, 71),
            (33, 52, 57, 60, 67),
            (29, 48, 55, 57, 64),
            (31, 50, 55, 59, 62),
            (36, 52, 55, 60, 64, 72),
        ]
    ):
        for j, k in enumerate(chord):
            note(t * 1.85 + j * 0.115, k, 64 + 6 * j + 5 * t, 1.75 - j * 0.1)
        if t < 4:
            for j, k in enumerate((chord[-1] + 5, chord[-1] + 2)):
                note(t * 1.85 + 0.95 + j * 0.37, k, 77 + j * 10, 0.46)
    audition(args.path, notes, 12.0, args.vst)
