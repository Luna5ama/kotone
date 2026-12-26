"""Original 128 BPM midbass phrase for Ebon, through the VST3."""

import argparse
import subprocess
import sys
from pathlib import Path

import numpy as np
from mido import Message, MetaMessage, MidiFile, MidiTrack

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tools"))
from bank import read_bank

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "tests"))
import f308
import f308_music as music

BEAT = 60 / 128
# Four beats each, in octave eighths.
ROOTS = [35, 31, 38, 33]
# Long overlapping notes for the gliding preset: beat, key, length.
SLIDES = [
    (0, 35, 3.6),
    (3.5, 30, 0.6),
    (4, 31, 3.1),
    (7, 35, 1.05),
    (8, 38, 3.6),
    (11.5, 37, 0.6),
    (12, 33, 3.9),
]


def eighths():
    events = []
    for bar, root in enumerate(ROOTS):
        for i in range(8):
            key = root + (7 if bar == 3 and i == 7 else 0)
            for octave in (0, 12):
                music.note(
                    events,
                    (bar * 4 + i / 2) * BEAT,
                    key + octave,
                    108 if i % 2 else 96,
                    0.48 * BEAT,
                )
    return music.sort(events), 16 * BEAT + 0.5


def slides():
    events = []
    for beat, key, length in SLIDES:
        for octave in (0, 12):
            music.note(events, beat * BEAT, key + octave, 100, length * BEAT)
    return music.sort(events), 16 * BEAT + 0.5


def write_midi(path, events):
    midi = MidiFile(type=0, ticks_per_beat=480)
    track = MidiTrack()
    midi.tracks.append(track)
    track.append(MetaMessage("track_name", name=path.stem))
    track.append(MetaMessage("set_tempo", tempo=468750))
    last = 0
    for event in events:
        tick = round(event.time / BEAT * 480)
        track.append(event.copy(time=tick - last))
        last = tick
    midi.save(path)
    # Read it back on the absolute clock used for rendering.
    at, seen = 0, []
    for message in MidiFile(path):
        at += message.time
        if isinstance(message, Message):
            seen.append(at)
    assert np.allclose(seen, [e.time for e in events], atol=2e-3)


def write_wav(path, audio, gain):
    data = np.ascontiguousarray((audio * gain).T, dtype="<f4")
    assert np.max(np.abs(data)) < 1
    command = "ffmpeg -loglevel error -y -f f32le -ar 48000 -ac 2 -i - -c:a pcm_s24le"
    subprocess.run([*command.split(), path], input=data.tobytes(), check=True)


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("package", type=Path)
    cli.add_argument("--out", type=Path, required=True)
    cli.add_argument("--vst", type=Path, default=f308.VST)
    args = cli.parse_args()
    args.out.mkdir(exist_ok=True, parents=True)
    phrases = {"Eighths": eighths(), "Slides": slides()}
    for name, (events, _) in phrases.items():
        write_midi(args.out / (name + ".mid"), events)
    takes = []
    presets = read_bank(args.package)["presets"]
    for i, preset in enumerate(presets):
        phrase = phrases["Slides" if preset["values"]["glide"] else "Eighths"]
        takes.append(f308.render(f308.make(args.package, i, vst=args.vst), phrase))
        start = sum(t.shape[1] for t in takes[:-1]) / 48000
        print(f"{start:5.1f} s  {preset['name']}", flush=True)
    audio = np.hstack(takes)
    write_wav(args.out / "Presets.wav", audio, 0.84 / np.max(abs(audio)))


if __name__ == "__main__":
    main()
