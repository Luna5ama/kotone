"""Calibrate the radiation and two-stage energy losses via the actual VST3.

This command only opens the training velocities, never intermediate tests or
musical examples. It produces scalar parameters, not an audio resource.
"""

import argparse
import sys
from pathlib import Path

import numpy as np
from f308_damper import measure
from fit_f308 import RATE, ROOT, source

sys.path.insert(0, str(ROOT / "tests"))
from f308 import VST, make, render, single


def db(x):
    return 20 * np.log10(np.maximum(x, 1.0e-13))


def rms(x):
    return np.sqrt(np.mean(x * x) + 1.0e-26)


def observe(x):
    def section(t, d):
        return x[:, round(RATE * t) : round(RATE * (t + d))]

    def level(t, d):
        return db(rms(section(t, d)))

    window = section(0.02, 0.16)
    ref = db(rms(window))
    side = db(rms(window[0] - window[1])) - db(rms(window[0] + window[1]))
    pan = db(rms(window[1])) - db(rms(window[0]))
    onset = (
        np.argmax(np.max(abs(x[:, :3000]), axis=0) > 0.035 * np.max(abs(x[:, :24000])))
        / RATE
    )
    stages = [
        level(t, d) - ref
        for t, d in (
            (0.005, 0.015),
            (0.18, 0.22),
            (0.42, 0.22),
            (0.9, 0.28),
            (1.42, 0.38),
            (1.92, 0.41),
            (2.73, 0.65),
        )
    ]
    return np.array([ref, pan, side, onset, *stages])


def solve(key, delta, measured):
    # The two fitted extra losses apply up to 1.05 and 2.95 seconds.
    # Damping beyond those transition times is intrinsic to each pole.
    scale = np.log(10) / 20
    db_level, pan, side, onset, impact, _bloom, half, second, mid, late, tail = delta.T

    # Retain stable per-velocity trends where a single layer has a
    # particularly deep beat null at the measurement window.
    def regularize(v, w=0.25):
        return (1 - w) * v + w * np.median(v)

    # Above 2 kHz the acoustic floor can dominate very late measurements.
    confidence = np.clip((measured[:, 7] + measured[:, 0] + 100) / 20, 0.05, 1)
    first = regularize(
        (0.68 * second + 0.20 * half / 0.46 + 0.12 * mid / 1.53) * confidence
    )
    late_weight = np.clip((measured[:, 10] + measured[:, 0] + 104) / 20, 0, 1)
    last = 0.60 * tail * late_weight + 0.28 * late + 0.12 * mid
    second_stage = (
        regularize(
            (last - first) / (1.87 * late_weight + 0.12 * (1 - late_weight) + 0.04)
        )
        * late_weight
    )
    first = np.clip(first * scale / 0.95, -0.60, 0.50)
    second_stage = np.clip(second_stage * scale, -0.30, 0.46)
    # Compensate the energy already lost at 100 ms. Small, regularized
    # stereo corrections preserve the differences between adjacent keys.
    level = np.clip(-regularize(db_level, 0.1) * scale + 0.10 * first, -0.19, 0.21)
    pan = np.clip(-regularize(pan, 0.2) * scale * 0.41, -0.16, 0.16)
    width = np.clip(-regularize(side, 0.35) * scale * 0.85, -0.30, 0.30)
    early = np.clip(-regularize(impact, 0.28) * scale * 0.7, -0.38, 0.45)
    flight = np.clip(-regularize(onset, 0.5) * 0.58, -0.0018, 0.0030)
    return np.column_stack([level, pan, width, first, second_stage, early, flight])


def late_loss(reference, model, adjustment):
    """One small loss correction from the freely vibrating, long-held key."""
    times = np.arange(3.25, 9.36, 0.75)

    def levels(x):
        return np.array(
            [
                db(rms(x[:, round((t - 0.30) * RATE) : round((t + 0.30) * RATE)]))
                for t in times
            ]
        )

    target = levels(reference)
    offset = adjustment[0] - 1.05 * adjustment[3] - 1.90 * adjustment[4]
    residual = (levels(model) - target) * np.log(10) / 20 + offset
    confidence = np.clip((target + 94) / 24, 0, 1)
    dt = times - 2.95
    loss = (confidence * dt) @ residual / (16 + (confidence * dt) @ dt)
    return np.clip(loss, -0.105, 0.25)


def calibrate(
    fit, reference, extra, output, instrument, vst, mechanics=None, *, dry=False
):
    output.mkdir(parents=True, exist_ok=True)
    plugin = make(instrument, vst=vst, overrides={"board": 0.0} if dry else None)
    damp = measure(mechanics) if mechanics is not None else None
    for k in range(21, 109):
        data = dict(np.load(fit / f"key-{k}.npz"))
        if "adjust" in data:
            raise ValueError("Use an uncorrected fit")
        actual = []
        target = []
        for v in data["vel"]:
            name = f"ref-{k}-{v}.npy"
            path = source(reference, extra, mechanics, v)
            x = np.load(path / name, mmap_mode="r")
            y = render(plugin, single(int(k), int(v), 3.55))
            target.append(observe(x))
            actual.append(observe(y))
        target = np.array(target)
        delta = np.array(actual) - target
        adjust = solve(k, delta, target)
        if not np.all(np.isfinite(adjust)):
            raise ValueError(f"Bad correction for {k}")
        if mechanics is not None:
            data["damping"] = damp[k - 21]
            x = np.load(mechanics / f"free-{k}.npy", mmap_mode="r")
            y = render(plugin, single(k, 86, duration=10.0, held=10.0))
            data["late_loss"] = late_loss(x, y, adjust[list(data["vel"]).index(86)])
        data["adjust"] = adjust
        data["diagnostic"] = delta
        np.savez(output / f"key-{k}.npz", **data)
        print(k, np.round(np.median(adjust, axis=0), 4), flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("instrument", type=Path)
    parser.add_argument("reference", type=Path)
    parser.add_argument("--extra", type=Path)
    parser.add_argument("--mechanics", type=Path)
    parser.add_argument("--fit", type=Path, default=ROOT / "build/f308")
    parser.add_argument("--out", type=Path, default=ROOT / "build/f308-corrected")
    parser.add_argument("--vst", type=Path, default=VST)
    parser.add_argument(
        "--dry",
        action="store_true",
        help="Disable the model room for close-mic calibration",
    )
    args = parser.parse_args()
    calibrate(
        args.fit,
        args.reference,
        args.extra,
        args.out,
        args.instrument,
        args.vst,
        args.mechanics,
        dry=args.dry,
    )
