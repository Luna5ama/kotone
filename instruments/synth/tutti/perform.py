"""Original 150 BPM MIDI and VST3 performances for Tutti."""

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

# Onsets and lengths in sixteenths. A single key already contains octaves.
BARS = [
    [(0, 60, 114, 6)],
    [
        (0, 60, 115, 2),
        (3, 60, 96, 1),
        (6, 67, 109, 2),
        (10, 63, 113, 2),
        (14, 62, 88, 1),
    ],
    [
        (0, 58, 119, 4),
        (7, 55, 94, 1),
        (8, 58, 108, 2),
        (11, 62, 110, 2),
        (14, 65, 117, 1.5),
    ],
    [
        (0, 63, 120, 3),
        (4, 60, 98, 1),
        (6, 63, 105, 1.5),
        (9, 67, 116, 2),
        (12, 70, 110, 2),
    ],
    [
        (0, 55, 119, 4),
        (0, 67, 94, 4),
        (10, 55, 78, 1),
        (12, 58, 93, 1),
        (14, 59, 101, 1),
    ],
    [
        (0, 60, 120, 2),
        (3, 60, 99, 1),
        (6, 67, 115, 2),
        (10, 63, 110, 2),
        (13, 65, 92, 1),
        (14, 67, 109, 1),
    ],
    [
        (0, 68, 120, 3),
        (6, 63, 103, 1.5),
        (8, 58, 112, 2),
        (11, 65, 104, 1.5),
        (14, 67, 119, 1.5),
    ],
    [(0, 60, 122, 5), (0, 72, 89, 4)],
]


def score(bars):
    events = []
    for i, bar in enumerate(bars):
        for step, key, velocity, length in bar:
            music.note(events, (i * 16 + step) / 10, key, velocity, length / 10)
    return music.sort(events), len(bars) * 1.6


def write_midi(path, performance):
    events, duration = performance
    midi = MidiFile(type=0, ticks_per_beat=480)
    track = MidiTrack()
    midi.tracks.append(track)
    track.append(MetaMessage("track_name", name="Tutti - Upstroke"))
    track.append(MetaMessage("time_signature", numerator=4, denominator=4))
    track.append(MetaMessage("key_signature", key="Cm"))
    track.append(MetaMessage("set_tempo", tempo=400000))
    last = 0
    for event in events:
        tick = round(event.time * 1200)
        track.append(event.copy(time=tick - last))
        last = tick
    track.append(MetaMessage("end_of_track", time=round(duration * 1200) - last))
    midi.save(path)
    at, out = 0, []
    for message in MidiFile(path):
        at += message.time
        if not message.is_meta:
            out.append(message.copy(time=at))
    assert abs(at - duration) < 1e-7 and len(out) == len(events)
    for a, b in zip(out, events):
        assert a.bytes() == b.bytes() and abs(a.time - b.time) < 1e-7
    return out, duration


def render(pack, preset, vst, host, perf, tmp):
    plugin = f308.make(pack, preset, vst=vst)
    path = tmp / "demo.f32"
    state = tmp / "demo.state"
    bench.prepare(state, plugin)
    _, audio = bench.run(host, vst, state, path, perf, 48000, 128, 1)
    return audio, measure(path)


def write_wav(path, audio, gain):
    data = np.ascontiguousarray((audio * gain).T, dtype="<f4")
    assert np.max(np.abs(data)) < 1
    subprocess.run(
        [
            "ffmpeg",
            "-loglevel",
            "error",
            "-y",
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
        input=data.tobytes(),
        check=True,
    )


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("package", type=Path)
    cli.add_argument("--out", type=Path, required=True)
    cli.add_argument("--vst", type=Path, default=f308.VST)
    cli.add_argument("--host", type=Path, default=bench.HOST)
    args = cli.parse_args()
    out = args.out.resolve()
    out.mkdir(exist_ok=True, parents=True)
    riff = write_midi(out / "Upstroke.mid", score(BARS))
    test = score([BARS[0], BARS[1], [(0, 55, 119, 4)]])
    with TemporaryDirectory() as folder:

        def play(index, perf):
            return render(args.package, index, args.vst, args.host, perf, Path(folder))

        audio, stats = play(0, riff)
        print("Upstroke", stats)
        write_wav(out / "Upstroke.wav", audio, 10 ** ((-1.6 - stats["dbtp"]) / 20))
        samples = []
        bank = read_bank(args.package)
        peak = -100
        for i, preset in enumerate(bank["presets"]):
            audio, stats = play(i, test)
            print(preset["id"], stats)
            peak = max(peak, stats["dbtp"])
            audio[:, -2400:] *= np.linspace(1, 0, 2400)
            samples.append(audio)
        write_wav(out / "Presets.wav", np.hstack(samples), 10 ** ((-1.6 - peak) / 20))


if __name__ == "__main__":
    main()
