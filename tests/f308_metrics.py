"""Reference comparisons for F308 VST3 renders. No audio is put in reports."""

import argparse
import json
from functools import lru_cache
from pathlib import Path

import numpy as np
from scipy import fft

SR = 48000


def db(x):
    return 20 * np.log10(np.maximum(x, 1e-13))


def rms(x, axis=None):
    return np.sqrt((x * x).mean(axis=axis) + 1.0e-28)


def features(x):
    # Preserve tests/measure.py's three original single-note definitions.
    early = x[:, 960:8640]
    level = rms(early)
    late = rms(x[:, 45000:55000])
    spectrum = (np.abs(fft.rfft(x[:, :16800] * np.hanning(16800))) ** 2).sum(0)
    centroid = np.average(np.arange(len(spectrum)) * SR / 16800, weights=spectrum)

    def rel(a, b):
        return db(rms(x[:, int(a * SR) : int(b * SR)]) / level)

    def side(x):
        return db(rms(x[0] - x[1]) / rms(x[0] + x[1]))

    def pan(x):
        return db(rms(x[1]) / rms(x[0]))

    onset = np.argmax(np.max(abs(x), axis=0) > 0.035 * np.max(abs(x[:, :24000]))) / 48
    return {
        "attack": db(level),
        "loss": db(late / level),
        "centroid": np.log2(centroid),
        "onset_ms": onset,
        "impact": rel(0.005, 0.020),
        "bloom": rel(0.18, 0.38),
        "at_half": rel(0.46, 0.6),
        "at_two": rel(1.85, 2.15),
        "at_three": rel(2.83, 3.25),
        "side": side(early),
        "pan": pan(early),
        "tail_side": side(x[:, 18000:30000]),
        "release": rel(3.70, 3.82) - rel(3.46, 3.6),
    }


@lru_cache
def bins(n):
    freq = fft.rfftfreq(n, 1 / SR)
    # Triangular bands with a fine linear spacing in the bass, widening
    # continuously towards the upper treble.
    pos = 21 * np.log2(1 + freq / 370)
    grid = np.linspace(0, 21 * np.log2(1 + 15000 / 370), 82)
    weights = np.maximum(0, 1 - np.abs((grid[:, None] - pos[None, :]) / grid[1]))
    return np.hanning(n).astype("f"), weights.astype("f")


def bands(x, n):
    window, weights = bins(n)
    y = np.lib.stride_tricks.sliding_window_view(x, n, axis=1)[:, :: n // 2]
    power = (np.abs(fft.rfft(y * window)) ** 2).sum(0)
    return np.sqrt(power @ weights.T) / (n * 0.8660254)


def compare_bands(a, b, n=4096, trim=False):
    x, y = bands(a, n), bands(b, n)
    norm = np.sqrt(np.sum(x * x, axis=1)).max()
    # 60 dB below the reference peak. Compare on matching time positions
    # without allowing a shift, a time warp or a gain change.
    A, B = np.log1p(x * 1000 / norm), np.log1p(y * 1000 / norm)
    d = ((A - B) ** 2).mean(axis=1)
    if trim:
        return np.sqrt(np.mean(d))
    return (
        np.sqrt(np.mean(d)),
        np.linalg.norm(x - y) / np.linalg.norm(x),
        np.corrcoef(A.ravel(), B.ravel())[0, 1],
    )


def scores(x, y):
    d = features(x)
    e = features(y)
    diff = {k: float(e[k] - d[k]) for k in d}
    diff["spectral"] = float(compare_bands(x[:, :60000], y[:, :60000], 4096, True))
    diff["transient"] = float(compare_bands(x[:, :8640], y[:, :8640], 1024, True))
    return diff


def compare_notes(ref, path, patterns):
    rows = []
    for pattern in patterns:
        for fp in sorted(ref.glob(pattern)):
            _, k, v = fp.stem.split("-")
            y = np.load(path / fp.name)
            x = np.load(fp, mmap_mode="r")[:, : y.shape[1]]
            rows.append(dict(key=int(k), velocity=int(v), **scores(x, y)))
    if not rows:
        raise ValueError("No note comparisons")
    return rows


def summary(rows):
    return {
        k: round(float(np.median([abs(row[k]) for row in rows])), 4)
        for k in rows[0]
        if k not in ("key", "velocity")
    }


def phrases(ref, path):
    result = {}
    for name in [
        "study",
        "nocturne",
        "touches",
        "clarity",
        "repedal",
        "stress",
        "shift",
    ]:
        if not (path / (name + ".npy")).exists():
            continue
        y = np.load(path / (name + ".npy"))
        x = np.load(ref / ("phrase-" + name + ".npy"))[:, : y.shape[1]]
        d, linear, corr = compare_bands(x, y)
        xw = x[:, : x.shape[1] // 2400 * 2400].reshape(2, -1, 2400)
        yw = y[:, : y.shape[1] // 2400 * 2400].reshape(2, -1, 2400)
        sel = db(rms(xw, (0, 2))) > -70
        delta = db(rms(yw, (0, 2))) - db(rms(xw, (0, 2)))
        result[name] = {
            "log_spectrum": float(d),
            "linear_spectrum": float(linear),
            "correlation": float(corr),
            "envelope": float(np.median(np.abs(delta[sel]))),
            "energy": float(db(rms(y) / rms(x))),
            "lr": float(np.corrcoef(y)[0, 1]),
            "target_lr": float(np.corrcoef(x)[0, 1]),
        }
    return result


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("render", type=Path)
    parser.add_argument("--ref", type=Path, default=Path("build"))
    parser.add_argument(
        "--patterns", nargs="+", default=["ref-*-78.npy", "ref-*-110.npy"]
    )
    parser.add_argument("--phrases", type=Path)
    parser.add_argument("--save", type=Path)
    args = parser.parse_args()
    rows = compare_notes(args.ref, args.render, args.patterns)
    test = [r for r in rows if r["velocity"] in [78, 110]]
    rest = [r for r in rows if r["velocity"] not in [78, 110]]
    for group in (test, rest):
        if group:
            print(len(group), summary(group), flush=True)
    report = {"notes": rows}
    if args.phrases:
        report["phrases"] = phrases(args.phrases, args.render)
        for name, result in report["phrases"].items():
            print(name, {k: round(v, 4) for k, v in result.items()})
    if args.save:
        args.save.write_text(json.dumps(report, indent=2))
