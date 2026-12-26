"""Export an editable single-key exercise and audition the actual VST3."""

import argparse
import json
import subprocess
import sys
from pathlib import Path

import numpy as np
from mido import MetaMessage, MidiFile, MidiTrack

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "tests"))
import f308
import f308_music as music


def save(path, audio, gain):
    data = audio.copy()
    data[:, -4800:] *= np.linspace(1.0, 0.0, 4800)
    subprocess.run(
        [
            "ffmpeg",
            "-y",
            "-v",
            "error",
            "-f",
            "f32le",
            "-ar",
            "48000",
            "-ac",
            "2",
            "-i",
            "-",
            "-c:a",
            "pcm_s24le",
            path,
        ],
        input=(gain * data.T).astype("<f4").tobytes(),
        check=True,
    )


def test_keys(path):
    # Three independent presses; each key creates its own vocal gesture.
    events = []
    for i in range(3):
        music.note(events, i * 1.875, 76, 100, 0.375)
    midi = MidiFile(type=0, ticks_per_beat=480)
    tr = MidiTrack()
    midi.tracks.append(tr)
    tr.append(MetaMessage("track_name", name="Holler - Three Calls"))
    tr.append(MetaMessage("time_signature", numerator=4, denominator=4))
    tr.append(MetaMessage("set_tempo", tempo=468750))
    prev = 0
    for event in events:
        tick = round(event.time * 1024)
        tr.append(event.copy(time=tick - prev))
        prev = tick
    tr.append(MetaMessage("end_of_track", time=5760 - prev))
    midi.save(path)
    t = 0
    score = []
    for msg in MidiFile(path):
        t += msg.time
        if not msg.is_meta:
            score.append(msg.copy(time=t))
    assert t == 5.625 and score == events
    return score, 6.5


def run(args):
    args.out.mkdir(parents=True, exist_ok=True)
    perf = test_keys(args.out / "Holler - Three Calls.mid")
    bank = json.loads(args.package.read_bytes())
    calls = f308.render(f308.make(args.package, 0, {}, args.vst), perf, 48000, 64)
    save(args.out / "Holler - Three Calls.wav", calls, 0.72 / np.max(abs(calls)))
    notes = []
    for t, k, v, d in [
        (0, 76, 100, 0.375),
        (0.95, 71, 83, 0.16),
        (1.43, 74, 109, 0.31),
    ]:
        music.note(notes, t, k, v, d)
    clips = []
    for i, preset in enumerate(bank["presets"]):
        x = f308.render(
            f308.make(args.package, i, {}, args.vst), (notes, 4), 48000, 128
        )
        x[:, -4800:] *= np.linspace(1, 0, 4800)
        clips.append(x)
        print(4 * i, preset["id"], float(np.max(abs(x))), flush=True)
    tour = np.hstack(clips)
    save(args.out / "Holler - Presets.wav", tour, 0.78 / np.max(abs(tour)))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("package", type=Path)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--vst", type=Path, default=f308.VST)
    run(parser.parse_args())
