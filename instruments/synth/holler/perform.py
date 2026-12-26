"""Export an editable single-key exercise and audition the actual VST3."""

import argparse
import subprocess
import sys
from pathlib import Path
from tempfile import TemporaryDirectory

import numpy as np
from mido import MetaMessage, MidiFile, MidiTrack

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tools"))
from bank import read_bank

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "tests"))
import f308
import f308_bench as bench
import f308_music as music
from loudness import measure


def save(path, data, gain):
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


def run(args, tmp):
    args.out.mkdir(parents=True, exist_ok=True)
    perf = test_keys(args.out / "Holler - Three Calls.mid")
    bank = read_bank(args.package)
    state, raw = tmp / "voice.state", tmp / "render.f32"

    def render(index, score):
        # This host has no transport. Holler's fallback matches the 128 BPM MIDI.
        bench.prepare(state, f308.make(args.package, index, {}, args.vst))
        _, x = bench.run(args.host, args.vst, state, raw, score, 48000, 128, 1)
        x[:, -4800:] *= np.linspace(1, 0, 4800)
        return x

    calls = render(0, perf)
    save(args.out / "Holler - Three Calls.wav", calls, 0.72 / np.max(abs(calls)))
    comparison = []
    for start, key in ((0.15, 76), (2.15, 69)):
        music.note(comparison, start, key, 100, 0.375)
    pair = []
    indices = {p["id"]: i for i, p in enumerate(bank["presets"])}
    for name in ("call", "reply"):
        x = render(indices[name], (comparison, 4))
        pair.append(x * 10 ** ((-18.5 - measure(raw)["lufs"]) / 20))
    assert np.max(np.abs(pair)) < 0.98
    save(args.out / "Holler - Echo AB.wav", np.hstack(pair), 1)
    notes = []
    for t, k, v, d in [
        (0, 76, 100, 0.375),
        (0.95, 71, 83, 0.16),
        (1.43, 74, 109, 0.31),
    ]:
        music.note(notes, t, k, v, d)
    clips = []
    for i, preset in enumerate(bank["presets"]):
        x = render(i, (notes, 4))
        clips.append(x)
        print(4 * i, preset["id"], float(np.max(abs(x))), flush=True)
    tour = np.hstack(clips)
    save(args.out / "Holler - Presets.wav", tour, 0.78 / np.max(abs(tour)))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("package", type=Path)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--vst", type=Path, default=f308.VST)
    parser.add_argument("--host", type=Path, default=bench.HOST)
    with TemporaryDirectory() as work:
        run(parser.parse_args(), Path(work))
