"""Original register, articulation and room tests, rendered by Kotone VST3."""

import argparse
import json
import math
import sys
import wave
from copy import deepcopy
from pathlib import Path

import mido
import numpy as np
import pyloudnorm
from pedalboard import load_plugin

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parents[2] / "tools"))
from bank import read_bank
from check_loudness import select

RATE = 48000
PPQ = 960
METER = pyloudnorm.Meter(RATE)
KEYS = (73, 75, 78, 75, 73, 65, 77, 67, 71, 76, 67, 70, 76)
TEMPOS = (128, 128, 98, 110, 127, 128, 128, 128, 128, 128, 175, 128, 175)
PARTS = ("core", "unison", "upper", "lower", "strike", "noise", "pluck")
BEATS = (0, 0.125, 1 / 6, 0.25, 0.375, 1 / 3, 0.5, 0.75, 1, 1.5, 2, 4)


def midi_clip(label, key, tempo, rows):
    """Use integer ticks on disk and replay exactly those ticks for audio."""
    events = []
    for start, stop, offset, velocity in rows:
        for when, value, kind in ((start, velocity, "note_on"), (stop, 0, "note_off")):
            frame = round(when * PPQ)
            events.append((frame, kind, key + offset, value))
    midi = mido.MidiFile(type=0, ticks_per_beat=PPQ)
    track = midi.add_track(label)
    track.append(mido.MetaMessage("set_tempo", tempo=mido.bpm2tempo(tempo)))
    track.append(mido.MetaMessage("time_signature", numerator=4, denominator=4))
    now = 0
    for tick, kind, number, value in sorted(events):
        track.append(mido.Message(kind, note=number, velocity=value, time=tick - now))
        now = tick
    track.append(mido.MetaMessage("end_of_track", time=max(0, 8 * PPQ - now)))
    return midi


def seconds(midi):
    now = 0.0
    seq = []
    for event in midi:
        now += event.time
        if not event.is_meta:
            seq.append(event.copy(time=now))
    return seq


def quick(i):
    # Same independent five-note touch test, transposed into each playing range.
    if i == 12:
        return [
            (0, 0.34, 0, 104),
            (0.68, 1.07, -3, 87),
            (1.24, 1.79, 2, 101),
            (1.72, 2.28, 0, 93),
            (2.91, 3.35, 0, 107),
        ]
    if i == 13:
        return [
            (0, 0.31, 0, 105),
            (0.74, 1.08, -2, 96),
            (1.25, 1.57, 3, 110),
            (1.85, 2.2, 5, 90),
            (2.74, 3.34, 0, 105),
        ]
    return [
        (0, 0.52, 0, 106),
        (0.76, 1.08, -2, 85),
        (1.24, 1.75 if i in (1, 6, 8) else 1.94, 3, 105),
        (1.87, 2.34, 5, 99),
        (2.75, 3.93, 0, 103),
    ]


def study(i):
    # Two bars. Detached accents, a connected interval, a release and a hold.
    # Nothing is read from a recording, DAW project or transcription.
    if i == 8:
        shapes = [
            (0, 0.64, (-7, -3, 0)),
            (0.91, 1.29, (-7, -3, 0)),
            (1.66, 2.6, (-5, -2, 2)),
            (3.25, 3.76, (-4, 0, 3)),
            (4.13, 4.58, (-7, -3, 0)),
            (4.83, 5.51, (-3, 0, 5)),
            (5.85, 7.58, (-5, -2, 2)),
        ]
        return [
            (a, b, k, v) for a, b, shape in shapes for k, v in zip(shape, (64, 72, 99))
        ]
    if i == 12:
        return [
            (0, 0.32, 0, 106),
            (0.87, 1.33, -2, 94),
            (1.26, 1.73, 0, 104),
            (2.38, 2.81, 3, 87),
            (3.26, 3.85, 1, 96),
            (4.2, 4.47, -2, 93),
            (4.86, 5.55, 0, 112),
            (5.45, 6.16, 3, 96),
            (6.9, 7.33, 0, 90),
        ]
    if i == 13:
        return [
            (0, 0.44, 0, 110),
            (0.83, 1.25, -2, 95),
            (1.61, 2.05, 3, 87),
            (2.75, 3.27, 5, 106),
            (4.24, 4.66, 0, 84),
            (5.06, 5.56, 3, 112),
            (5.75, 6.14, 0, 103),
            (6.83, 7.45, -2, 101),
        ]
    if i in (7, 9, 11):
        return [
            (0, 0.44, 0, 99),
            (0.66, 0.94, 0, 76),
            (1.31, 1.74, 5, 107),
            (1.97, 2.45, 3, 91),
            (2.4, 2.87, 2, 106),
            (3.33, 3.61, -2, 114),
            (4.11, 4.46, 0, 94),
            (4.91, 5.39, -2, 99),
            (5.34, 5.89, 2, 109),
            (6.35, 7.68, 5, 105),
        ]
    if i == 10:
        return [
            (0, 0.88, -2, 101),
            (0.75, 1.46, 1, 98),
            (1.33, 1.87, 3, 103),
            (2.27, 2.62, 0, 111),
            (3.03, 3.8, -4, 85),
            (3.7, 4.48, 1, 108),
            (5.19, 5.53, 5, 101),
            (5.92, 6.6, 3, 91),
            (6.47, 7.74, 0, 103),
        ]
    poly = i in (1, 6)
    rows = [
        (0, 0.44, 0, 80),
        (0.79, 1.41, 0, 110),
        (1.68, 2.28, 5, 93),
        (2.51, 2.94, -2, 102),
        (3.24, 3.82, 2, 87),
        (4.21, 4.77, 5, 112),
        (4.86, 5.29 if poly else 5.47, 3, 96),
        (5.42, 5.86, 1, 95),
        (6.23, 7.72, 0, 102),
    ]
    if poly:
        rows.extend([(2.51, 2.94, -5, 68), (4.21, 4.77, 0, 65), (6.23, 7.72, -7, 63)])
    return rows


def render(plugin, bank, index, events, duration, *, rate=RATE, block=256):
    select(plugin, bank, index)
    y = plugin(events, duration=duration, sample_rate=rate, buffer_size=block).T.copy()
    if y.shape != (round(rate * duration), 2) or not np.isfinite(y).all():
        raise RuntimeError(f"Bad render for preset {index + 1}")
    return y


def setup(bank, index, *, space=100, tempo=None):
    copy = deepcopy(bank)
    item = copy["presets"][index]
    item["values"]["space"] = space
    if tempo is not None:
        # The offline MIDI host does not send a transport tempo. Translate the
        # synced time to the equivalent millisecond value in this render only.
        params = item["rack"]["params"]
        div = params["division"]
        if div:
            params.update(division=0, time=60000 * BEATS[div] / tempo)
    return copy


def finish(y, ms=52):
    z = y.astype(float).copy()
    n = min(len(z), round(RATE * ms * 0.001))
    z[-n:] *= (0.5 + 0.5 * np.cos(np.linspace(0, math.pi, n)))[:, None]
    return z


def db(x):
    return 20 * math.log10(max(1.0e-12, abs(float(x))))


def level(x):
    return float(METER.integrated_loudness(x.astype(float)))


def match(x, target=-19.5):
    gain = min(target - level(x), -2.5 - db(np.max(abs(x))))
    return x * 10 ** (gain / 20)


def write_wav(path, audio):
    if not np.isfinite(audio).all() or abs(audio).max() >= 1:
        raise ValueError(f"Overload or invalid audio in {path}")
    path.parent.mkdir(parents=True, exist_ok=True)
    raw = np.rint(audio * (2**23 - 1)).astype("<i4").view("u1").reshape(-1, 4)[:, :3]
    with wave.open(str(path), "wb") as stream:
        stream.setparams((2, 3, RATE, 0, "NONE", "not compressed"))
        stream.writeframes(raw.tobytes())


def duets(host, bank, out):
    """Two original call-and-response studies, one MIDI channel per instrument."""
    chord_cells = [
        (0, 0.73, (58, 62, 65)),
        (1.44, 1.98, (58, 62, 65)),
        (2.33, 3.15, (60, 65, 69)),
        (3.42, 3.86, (60, 65, 69)),
        (4.28, 4.94, (62, 65, 69)),
        (5.63, 6.24, (58, 62, 67)),
        (6.74, 7.55, (60, 63, 67)),
    ]
    chords = [
        (a, b, k, v)
        for a, b, notes in chord_cells
        for k, v in zip(notes, (62, 69, 89), strict=True)
    ]
    vowel = [
        (0.82, 1.15, 70, 108),
        (1.29, 1.53, 69, 86),
        (2.04, 2.39, 67, 100),
        (3.03, 3.39, 69, 104),
        (3.34, 3.75, 72, 103),
        (4.99, 5.28, 69, 109),
        (5.34, 5.63, 67, 98),
        (6.39, 6.68, 65, 95),
        (7.38, 7.81, 67, 98),
    ]
    short = [
        (0, 0.58, 67, 99),
        (0.77, 1.14, 69, 95),
        (1.08, 1.42, 70, 93),
        (2.03, 2.37, 65, 96),
        (2.52, 2.96, 69, 102),
        (3.64, 4.25, 67, 102),
        (4.4, 4.91, 65, 84),
        (5.49, 5.95, 62, 98),
        (6.24, 6.72, 65, 98),
        (6.66, 7.01, 67, 107),
        (7.38, 7.78, 67, 87),
    ]
    lift = [
        (0.53, 1.02, 74, 105),
        (1.51, 1.97, 77, 119),
        (2.92, 3.4, 81, 116),
        (3.39, 3.72, 79, 94),
        (4.98, 5.53, 77, 111),
        (5.95, 6.31, 74, 106),
        (7.01, 7.5, 72, 118),
    ]
    records = []
    for a, b, main, reply, answer_db in (
        (8, 12, chords, vowel, 2.0),
        (11, 13, short, lift, 3.5),
    ):
        tempo = TEMPOS[a - 1]
        dest = out / f"{a:02d} + {b:02d}"
        dest.mkdir(parents=True, exist_ok=True)
        combined = mido.MidiFile(type=1, ticks_per_beat=PPQ)
        duration = math.ceil(8 * 60 / tempo + 3.5)
        channels = []
        for channel, (number, events, trim) in enumerate(
            ((a, main, 0.0), (b, reply, answer_db))
        ):
            clip = midi_clip(bank["presets"][number - 1]["name"], 0, tempo, events)
            track = mido.MidiTrack()
            for e in clip.tracks[0]:
                if channel and e.type in ("set_tempo", "time_signature"):
                    continue
                track.append(e.copy() if e.is_meta else e.copy(channel=channel))
            combined.tracks.append(track)
            # Individual MIDI works even in a DAW that merges MIDI channels.
            clip.save(dest / f"{number:02d}.mid")
            bpm = mido.tempo2bpm(mido.bpm2tempo(tempo))
            state = setup(bank, number - 1, tempo=bpm)
            y = finish(render(host, state, number - 1, seconds(clip), duration))
            channels.append(y * 10 ** (trim / 20))
        combined.save(dest / "Duo.mid")
        source = mido.MidiFile(dest / "Duo.mid")
        for channel, number in enumerate((a, b)):
            part = seconds(mido.MidiFile(dest / f"{number:02d}.mid"))
            actual = [e for e in seconds(source) if e.channel == channel]
            require_match = all(
                m.bytes() == n.copy(channel=0).bytes() and abs(m.time - n.time) < 1.0e-6
                for m, n in zip(part, actual, strict=True)
            )
            if not require_match:
                raise RuntimeError(f"Incorrect MIDI alignment for {dest.name}")
        signal = np.add(*channels)
        trim = min(-19.5 - level(signal), -2.5 - db(abs(signal).max()))
        stems = [s * 10 ** (trim / 20) for s in channels]
        for part, y in zip((a, b), stems, strict=True):
            write_wav(dest / f"{part:02d}.wav", y)
        write_wav(dest / "Duo.wav", np.add(*stems))
        records.append(
            {
                "pair": dest.name,
                "tempo": tempo,
                "main_db": trim,
                "reply_db": trim + answer_db,
            }
        )
    (out / "Duos.json").write_text(json.dumps(records, indent=2), encoding="utf8")


def perform(vst, file, out, overview=False):
    plugin = load_plugin(str(vst.resolve()))
    bank = read_bank(file, hex_strings=True)
    out.mkdir(exist_ok=True, parents=True)
    clips, pairs, info = [], [], []
    for number, (preset, key, bpm) in enumerate(
        zip(bank["presets"], KEYS, TEMPOS, strict=True), 1
    ):
        index = number - 1
        short = midi_clip(preset["name"], key, 120, quick(number))
        events = seconds(short)
        wet = match(finish(render(plugin, bank, index, events, 4), 148))
        clips.append(wet)
        row = {
            "index": number,
            "name": preset["name"],
            "start": index * 4,
            "key": key,
            "tempo": bpm,
            "short_lufs": level(wet),
            "short_peak": db(abs(wet).max()),
        }
        if not overview:
            demo = out / preset["name"].replace("  ", " ")
            demo.mkdir(exist_ok=True)
            short.save(demo / "Quick.mid")
            dry = match(
                finish(
                    render(plugin, setup(bank, index, space=0), index, events, 4), 148
                )
            )
            pairs.extend((dry, wet))
            midi = midi_clip(preset["name"], key, bpm, study(number))
            midi.save(demo / "Study.mid")
            replay = mido.MidiFile(demo / "Study.mid")
            score = seconds(replay)
            if score != seconds(midi):
                raise RuntimeError("MIDI round trip changed the performance")
            duration = math.ceil(8 * 60 / bpm + 3.5)
            for space, name in [(100, "Wet"), (0, "Dry")]:
                cfg = setup(
                    bank, index, space=space, tempo=mido.tempo2bpm(mido.bpm2tempo(bpm))
                )
                x = finish(render(plugin, cfg, index, score, duration))
                # Same fixed gain for the two detailed passes, preserving the
                # response to velocity and the dry/wet trim in the instrument.
                gain = -5.2 if "direct" not in bank["instrumentId"] else 0.0
                x *= 10 ** (gain / 20)
                write_wav(demo / f"{name}.wav", x)
                row[name] = {
                    "lufs": level(x),
                    "peak": db(abs(x).max()),
                    "seconds": duration,
                    "gain_db": gain,
                }
        info.append(row)
        print(number, preset["name"], round(row["short_lufs"], 2), flush=True)
    write_wav(out / "Aurora - Quick.wav", np.concatenate(clips))
    if pairs:
        write_wav(out / "Aurora - Dry Wet.wav", np.concatenate(pairs))
        duets(plugin, bank, out)
    (out / "Cues.json").write_text(
        json.dumps(info, ensure_ascii=False, indent=2), encoding="utf8"
    )


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("vst", type=Path)
    parser.add_argument("bank", type=Path)
    parser.add_argument("out", type=Path)
    parser.add_argument("--overview", action="store_true")
    args = parser.parse_args()
    perform(args.vst, args.bank, args.out, args.overview)
