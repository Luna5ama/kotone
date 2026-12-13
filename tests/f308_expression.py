"""Check releases, held keys, repedalling and repetitions in the VST3."""

import argparse
import json
from pathlib import Path

import f308_music as music
import numpy as np
from f308 import SR, VST, db, make, render, rms

SUSTAIN_KEYS = (
    24,
    33,
    40,
    48,
    52,
    60,
    63,
    67,
    72,
    78,
    83,
    87,
    89,
    92,
    96,
    100,
    105,
    108,
)
REPEAT_KEYS = (24, 36, 48, 60, 69, 76, 84, 90, 96, 104)


def gestures():
    """Names are also valid file stems for locally recorded references."""
    for k in SUSTAIN_KEYS:
        for held in (0.065, 0.21, 0.74, 1.5):
            e = []
            music.note(e, 0, k, 90, held)
            yield "short", f"short-{k}-{held}", (e, held + 1.5), held
        for depth in (48, 83, 127):
            e = []
            music.pedal(e, 0.03, depth)
            music.note(e, 0.12, k, 90, 0.33)
            music.pedal(e, 1.91, 0)
            yield (
                "pedal",
                f"pedal-{k}-{depth}",
                (e, 3.3),
                (0.45 if depth < 64 else 1.91),
            )
        e = []
        music.note(e, 0, k, 98, 9.8)
        yield "long", f"long-{k}", (e, 11.6), None
    for k in REPEAT_KEYS:
        for variant in ("stacc", "connect", "resound", "half"):
            e = []
            if variant in ("resound", "half"):
                music.pedal(e, 0.02, 55 if variant == "half" else 127)
            for j, v in enumerate((90, 80, 74, 102, 94, 105, 64, 59)):
                music.note(
                    e, 0.1 + j * 0.21, k, v, 0.25 if variant == "connect" else 0.13
                )
            if variant in ("resound", "half"):
                music.pedal(e, 2.9, 0)
            yield variant, f"gesture-{k}-{variant}", (music.sort(e), 4.6), None


def level(x, start, duration):
    i = round(start * SR)
    return float(db(rms(x[:, i : i + round(duration * SR)])))


def compare(plugin, reference):
    results = {}
    for group, name, score, release in gestures():
        x = np.load(reference / (name + ".npy"), mmap_mode="r")
        y = render(plugin, score)
        if release is not None:
            windows = [
                (release + 0.10, 0.06),
                (release + 0.38, 0.10),
                (release + 0.60, 0.16),
            ]
        elif group == "long":
            windows = [(i, 0.65) for i in range(3, 10)]
        else:
            windows = [(0.05 * i, 0.05) for i in range(3, 36)]
        rows = results.setdefault(group, [])
        values = []
        for start, duration in windows:
            a = level(x, start, duration)
            b = level(y, start, duration)
            values.append([a, b])
        rows.append(values)
    report = {}
    for group, values in results.items():
        a, b = np.array(values).transpose(2, 0, 1)
        absolute = np.abs(b - a)
        # At high keys the long held reference reaches digital silence.
        # Only compare late 650 ms windows still above -80 dBFS.
        if group == "long":
            selected = absolute[a > -80]
            report[group] = {
                "notes": len(a),
                "windows": len(selected),
                "median_db": float(np.median(selected)),
            }
        elif group in ("short", "pedal"):
            report[group] = {
                "notes": len(a),
                "median_db": np.median(absolute, axis=0).tolist(),
            }
        else:
            report[group] = {
                "notes": len(a),
                "median_db": float(np.median(np.median(absolute, axis=1))),
            }
    return report


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("instrument", type=Path)
    parser.add_argument("reference", type=Path)
    parser.add_argument("--vst", type=Path, default=VST)
    parser.add_argument("--save", type=Path, required=True)
    args = parser.parse_args()
    result = compare(make(args.instrument, vst=args.vst), args.reference)
    print(json.dumps(result, indent=2))
    args.save.write_text(json.dumps(result, indent=2))
