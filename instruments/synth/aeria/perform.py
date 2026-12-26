"""Audition Aeria in Kotone VST3 and write an editable 128 BPM performance."""

import argparse
import json
import subprocess
import sys
from pathlib import Path
from tempfile import TemporaryDirectory

import numpy as np
from mido import Message, MetaMessage, MidiFile, MidiTrack

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tools"))
from bank import read_bank

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "tests"))
import f308
import f308_bench as bench
import f308_music as music
from loudness import measure

BEAT = 60 / 128
RATE = 48000


def passage():
    """Original eight-bar phrase. Beats, duration, voicing, attack velocity."""
    events = []
    for start, length, keys, v in [
        (0, 3, (66,), 103),
        (4, 3.8, (59, 66, 73), 83),
        (8, 4.1, (57, 64, 71), 81),
        (12, 4.25, (55, 62, 69), 86),
        (16, 7.6, (52, 59, 67, 74), 77),
        (20, 3.6, (71,), 80),
        (24, 3.75, (54, 61, 69), 84),
        (28, 3.75, (50, 57, 66, 76), 79),
    ]:
        for j, k in enumerate(keys):
            music.note(events, start * BEAT, k, v + j * 3, length * BEAT)
    # One long sung vowel opens gently on the modulation wheel and returns.
    for i in range(129):
        value = round(77 * np.sin(np.pi * i / 128) ** 2)
        events.append(
            Message("control_change", control=1, value=value, time=(16 + i / 16) * BEAT)
        )
    return music.sort(events), 32 * BEAT


def write_midi(dest):
    events, length = passage()
    midi = MidiFile(type=0, ticks_per_beat=480)
    track = MidiTrack()
    midi.tracks.append(track)
    track.extend(
        [
            MetaMessage("track_name", name="Aeria - First Light"),
            MetaMessage("time_signature", numerator=4, denominator=4),
            MetaMessage("set_tempo", tempo=468750),
        ]
    )
    last = 0
    for e in events:
        tick = round(e.time * 480 / BEAT)
        track.append(e.copy(time=tick - last))
        last = tick
    track.append(MetaMessage("end_of_track", time=round(length * 480 / BEAT) - last))
    midi.save(dest)
    t = 0
    readback = []
    for e in MidiFile(dest):
        t += e.time
        if not e.is_meta:
            readback.append(e.copy(time=t))
    assert abs(t - length) < 1e-7
    assert all(
        a.bytes() == b.bytes() and abs(a.time - b.time) < 1e-7
        for a, b in zip(events, readback, strict=True)
    )
    return readback, length + 2.5


def export(path, x, gain):
    y = np.ascontiguousarray((gain * x).T, dtype="<f4")
    assert np.isfinite(y).all() and abs(y).max() < 1
    subprocess.run(
        [
            "ffmpeg",
            "-v",
            "error",
            "-y",
            "-f",
            "f32le",
            "-ar",
            str(RATE),
            "-ac",
            "2",
            "-i",
            "-",
            "-c:a",
            "pcm_s24le",
            path,
        ],
        input=y.tobytes(),
        check=True,
    )


def demo(args, tmp):
    out = args.out.resolve()
    out.mkdir(parents=True, exist_ok=True)
    bank = read_bank(args.package)
    report = {}

    def play(index, score, tag):
        voice = f308.make(args.package, index, vst=args.vst)
        bench.prepare(tmp / "demo.state", voice)
        dst = tmp / "demo.f32"
        _, x = bench.run(
            args.host, args.vst, tmp / "demo.state", dst, score, RATE, 128, 1
        )
        stats = measure(dst)
        report[tag] = stats
        print(tag, stats, flush=True)
        x[:, -2400:] *= np.linspace(1, 0, 2400)
        return x

    phrase = play(0, write_midi(out / "First Light.mid"), "phrase")
    phrase_gain = min(-1.8 - report["phrase"]["dbtp"], -17 - report["phrase"]["lufs"])
    export(out / "First Light.wav", phrase, 10 ** (phrase_gain / 20))
    clips = []
    for i, preset in enumerate(bank["presets"]):
        # The same long note demonstrates where auto-stop differs from sustain.
        clips.append(play(i, f308.single(66, 100, 4, 2.45), preset["id"]))
    peak = max(report[p["id"]]["dbtp"] for p in bank["presets"])
    bank_gain = min(-1.8 - peak, -17 - report["veil"]["lufs"])
    gain = 10 ** (bank_gain / 20)
    export(out / "Presets.wav", np.hstack(clips), gain)
    export(out / "Intro U.wav", clips[0], gain)
    export(out / "One Shot.wav", clips[1][:, : 3 * RATE], gain)
    report["preview_gain_db"] = {"presets": bank_gain, "phrase": phrase_gain}
    (out / "Levels.json").write_text(json.dumps(report, indent=2), encoding="utf8")


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("package", type=Path)
    cli.add_argument("--out", type=Path, required=True)
    cli.add_argument("--vst", type=Path, default=f308.VST)
    cli.add_argument("--host", type=Path, default=bench.HOST)
    with TemporaryDirectory() as tmp:
        demo(cli.parse_args(), Path(tmp))
