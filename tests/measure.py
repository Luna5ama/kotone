import argparse
from pathlib import Path

import numpy as np
from f308 import ROOT, make
from mido import Message


def mag(x):
    return np.maximum(1e-10, np.sqrt((x**2).mean()))


def db(x):
    return 20 * np.log10(x)


def features(x):
    early = mag(x[:, 960:8640])
    late = mag(x[:, 45000:55000])
    m = np.sqrt((abs(np.fft.rfft(x[:, :16800] * np.hanning(16800))) ** 2).sum(0))
    cent = np.average(np.arange(len(m)) * 48000 / 16800, weights=m**2)
    return np.array([db(early), db(late / early), np.log2(cent)])


parser = argparse.ArgumentParser(
    description="Measure a fitted Piano against the original keyboard recordings."
)
parser.add_argument("reference", type=Path)
parser.add_argument("--instrument", type=Path, default=ROOT / "build/dist/Piano.kotone")
parser.add_argument("--fit-loss", action="store_true")
args = parser.parse_args()
q = make(args.instrument)
diffs = []
keys = []
for file in sorted(args.reference.glob("ref-*.npy")):
    _, k, v = file.stem.split("-")
    k = int(k)
    v = int(v)
    x = np.load(file)
    y = q(
        [
            Message("note_on", note=k, velocity=v, time=0),
            Message("note_off", note=k, time=3.6),
        ],
        duration=4.4,
        sample_rate=48000,
        buffer_size=256,
    )
    d = features(y) - features(x)
    diffs.append(d)
    keys.append([k, v])

if not keys:
    parser.error("No ref-KEY-VELOCITY.npy recordings found")
if args.fit_loss:
    output = ROOT / "build/piano-fit/Loss.h"
    corrections = []
    for k in range(21, 109):
        points = [
            d[1] for (key, v), d in zip(keys, diffs) if key == k and v in (45, 98, 120)
        ]
        if len(points) != 3:
            parser.error(f"Missing one or more calibration velocities for key {k}")
        corrections.append(f"{np.clip(np.median(points) / 6.2, -1.1, 3.0):.6f}f")
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text(
        "static constexpr float correction[]={" + ",\n".join(corrections) + "};\n"
    )
for mask in [
    np.isin(np.array(keys)[:, 1], [45, 98, 120]),
    np.isin(np.array(keys)[:, 1], [78, 110]),
]:
    if sum(mask):
        print(sum(mask), np.median(abs(np.array(diffs)[mask]), axis=0))
