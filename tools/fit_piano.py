"""Build the piano demo, optionally fitting 48 kHz stereo keyboard recordings."""

import argparse
from pathlib import Path

import numpy as np
from pack import out, root

from instruments import control, piano

keys = range(21, 109)
N = 36
sr = 48000
faxis = np.arange(48001) * 0.5


def spectrum(x, t, length):
    a = int(t * sr)
    w = np.hanning(int(length * sr))
    return (
        np.sqrt(np.mean(abs(np.fft.rfft(x[:, a : a + len(w)] * w, 96000)) ** 2, axis=0))
        * 2
        / w.sum()
    )


def estimate(x, k):
    f = 440 * 2 ** ((k - 69) / 12)
    n = np.arange(1, N + 1)
    y = spectrum(x, 0, 0.52 if k < 76 else 0.19)
    # Fit the stretched tuning and stiffness against the harmonic comb.
    B = np.geomspace(0.000015, 0.03, 95)[:, None, None]
    base = 2 ** (np.arange(-38, 51, 1)[None, :, None] / 1200)
    freq = f * n * base * np.sqrt((1 + B * n * n) / (1 + B))
    peak = np.interp(freq, faxis, y, right=0)
    score = (np.log1p(peak / (y.max() * 0.025)) / n**0.3).sum(-1)
    i, j = np.unravel_index(score.argmax(), score.shape)
    return base[0, j, 0], B[i, 0, 0], freq[i, j]


def band(x, freq, f):
    # Integrate a narrow band around each mode, including the unison group.
    out = []
    for t, d in [(0.006, 0.12), (0.18, 0.27), (0.62, 0.45), (1.36, 0.64), (2.5, 0.8)]:
        y = spectrum(x, t, d)
        amps = []
        for h in freq:
            width = min(0.43 * f, max(1.35 / d, 0.004 * h))
            band = y[(faxis > h - width) & (faxis < h + width)]
            amps.append(np.linalg.norm(band) / np.sqrt(3 / d) if h < 15500 else 0)
        out.append(amps)
    return np.array(out)


def fmt(y):
    return "{" + ",".join(f"{a:.8e}F" for a in y) + "}"


def model(k):
    """Analytic demo parameters. Higher velocities excite more upper partials."""
    n = np.arange(1, N + 1)
    f = 440 * 2 ** ((k - 69) / 12)
    stiffness = 0.00008 + 0.00015 * (f / 1000) ** 2
    partial = f * n * np.sqrt((1 + stiffness * n**2) / (1 + stiffness))
    # A strike one eighth of the way along a string barely excites every eighth mode.
    shape = np.abs(np.sin(np.pi * n / 8)) / n**1.35
    levels = np.array([45, 98, 120])[:, None] / 127
    amps = 0.22 * levels**1.7 * shape * np.exp(-partial / (1800 + 6500 * levels))
    amps[amps < 1e-9] = 0
    late = 0.48 + 0.00068 * partial
    return 1.0, stiffness, amps, 2.8 * late, late


def fit(folder, k):
    xs = [np.load(folder / f"ref-{k}-{v}.npy") for v in (45, 98, 120)]
    ratio, B, freq = estimate(xs[1], k)
    f = 440 * 2 ** ((k - 69) / 12)
    curves = np.array([band(x, freq, f) for x in xs])
    a = curves[:, 0]
    energy = np.sqrt((curves**2).mean(0)) + 1e-10
    early = np.clip(np.log(energy[0] / energy[1]) / 0.25, 0.2, 28)
    late = np.clip(np.log(energy[1] / energy[3]) / 1.36, 0.24, 13)
    tail = np.clip(np.log(energy[2] / energy[4]) / 2, 0.23, 10)
    late = np.maximum(late, 0.65 * tail)
    if k >= 79:
        late = np.maximum(late, 1.8)
    print(
        k,
        round(1200 * np.log2(ratio), 2),
        round(B, 7),
        np.round(np.linalg.norm(a, axis=1), 4),
    )
    return ratio, B, a, early, late


def header(folder, build):
    rows = []
    for k in keys:
        ratio, B, a, early, late = fit(folder, k) if folder else model(k)
        rows.append(
            f"{{{k},{ratio:.9e}f,{B:.9e}f,{{{','.join(map(fmt, a))}}},{fmt(early)},{fmt(late)}}}"
        )
    (build / "PianoModes.h").write_text(
        "static constexpr Anchor anchors[]={" + ",\n".join(rows) + "};"
    )


def package(build, dest, reference=None, wasm_only=False):
    build.mkdir(parents=True, exist_ok=True)
    dest.parent.mkdir(parents=True, exist_ok=True)
    header(reference, build)
    controls = [
        control(
            "felt",
            "Hammer hardness",
            "击弦时毛毡压缩的硬度，影响接触时间与高频。",
            0.4,
            1.8,
            1,
        ),
        control(
            "stretch",
            "String stiffness",
            "决定高阶分音偏离整数倍频率的程度。",
            0.25,
            1.75,
            1,
        ),
        control("decay", "Sustain", "琴弦自由振动的衰减时长。", 0.4, 2, 1),
        control("unison", "Unison", "同音弦之间的细微音差和拍频。", 0, 2, 1),
        control("board", "Soundboard", "共享共鸣板响应与左右扩散。", 0, 1, 0.35),
        control("pedal", "Damper pedal", "超过一半时保持制音器抬起。", 0, 1, 0),
        control("width", "Width", "演奏者视角的左右声像宽度。", 0, 1.5, 0.9),
    ]
    piano(
        controls,
        [
            ("Concert", [1, 1, 1, 1, 0.35, 0, 0.9]),
            ("Felt", [0.55, 1, 0.84, 0.75, 0.24, 0, 0.72]),
            ("Open lid", [1.4, 1, 1.2, 1.22, 0.51, 0, 1.1]),
        ],
        build,
        dest,
        wasm_only=wasm_only,
    )


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "reference", nargs="?", type=Path, help="ref-KEY-VELOCITY.npy folder"
    )
    parser.add_argument("--out", type=Path, default=out / "Piano.kotone")
    parser.add_argument(
        "--wasm-only", action="store_true", help="Omit optional native bitcode"
    )
    args = parser.parse_args()
    folder = root / "build" / ("piano-fit" if args.reference else "piano-demo")
    package(folder, args.out, args.reference, args.wasm_only)
