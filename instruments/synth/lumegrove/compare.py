"""Audible ablation, matched over the whole excerpt using only constant gain."""

import argparse
import hashlib
import json
import subprocess
from pathlib import Path

import audition as au
import numpy as np
from score import TPQ, Score, lantern, read


def loudness(x):
    out = subprocess.run(
        [
            "ffmpeg",
            "-hide_banner",
            "-nostdin",
            "-nostats",
            "-f",
            "f32le",
            "-ar",
            "48000",
            "-ac",
            "2",
            "-i",
            "-",
            "-af",
            "loudnorm=I=-21:TP=-2:LRA=12:print_format=json",
            "-f",
            "null",
            "-",
        ],
        input=np.ascontiguousarray(x.T, dtype="<f4").tobytes(),
        stdout=subprocess.DEVNULL,
        stderr=subprocess.PIPE,
        check=True,
    ).stderr.decode(errors="replace")
    r = json.loads(out[out.rfind("{") : out.rfind("}") + 1])
    return (float(r["input_i"]), float(r["input_tp"]))


def common(path):
    # The opening of Tide Lights, with an exposed C4 one measure earlier.
    old = lantern()
    s = Score("C4 - Tide Lights / shared excerpt", 84)
    s.note(0.14, 60, 68, 2.95)
    for e in old.events:
        if e.time / TPQ * old.tempo / 1e6 < 5.79:
            s.put(e.time / TPQ + 4, e)
    s.write(path)
    ev, _ = read(path)
    assert [m.value for m in ev if m.type == "control_change" and m.control == 64][
        -1
    ] == 0
    return ev, 11.0


def layers(path):
    s = Score("Four voices / one gesture", 90)
    s.note(0.09, 63, 79, 2.51)
    s.rake(3.11, [36, 51, 55, 62, 67, 70], [55, 47, 58, 61, 63, 68], 3.12, 0.043)
    s.write(path)
    return read(path)[0], 6.5


def spectrum(x):
    # Fixed windows inside the first C4, summing left and right powers.
    hz = 261.625565
    result = []
    for i, j in [(0, 0.077), (0.12, 0.32), (0.55, 0.92), (1.42, 1.96)]:
        q = x[:, round((i + 0.10) * 48000) : round((j + 0.10) * 48000)]
        v = (abs(np.fft.rfft(q * np.hanning(q.shape[1]))) ** 2).sum(axis=0)
        v /= max(1.0e-20, v.sum())
        h = np.fft.rfftfreq(q.shape[1], 1 / 48000)
        band = [
            round(float(100 * v[(h > l * hz) & (h <= r * hz)].sum()), 1)
            for l, r in [(0, 0.8), (0.8, 1.31), (1.31, 3.55), (3.55, 8.5), (8.5, 100)]
        ]
        result.append(
            {
                "seconds": [i, j],
                "power_percent": band,
                "centroid_hz": round(float((h * v).sum()), 1),
            }
        )
    return result


def matched(dest, parts):
    meters = list(map(loudness, parts))
    target = min(-21.0, *(i - tp - 2.1 for i, tp in meters))
    gains = [round(target - i, 2) for i, tp in meters]
    out = [x * 10 ** (g / 20) for x, g in zip(parts, gains, strict=True)]
    actual = list(map(loudness, out))
    spread = np.ptp([v[0] for v in actual])
    assert spread < 0.13 and max(z[1] for z in actual) < -2
    assert all(au.db(au.rms(x[:, -480:])) < -61 for x in out)
    au.wav(dest, np.concatenate(out, axis=1))
    return {"input_lufs_dbtp": meters, "gain_db": gains, "output_lufs_dbtp": actual}


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("instrument", type=Path)
    cli.add_argument("--root", type=Path, default=Path(__file__).resolve().parents[3])
    cli.add_argument("--cache", type=Path, required=True)
    cli.add_argument("--previous", type=Path, required=True)
    a = cli.parse_args()
    au.setup(a.root)
    h = a.instrument.parent.resolve()
    ab = common(h / "BeforeAfter.mid")
    layers_perf = layers(h / "Layers.mid")
    info = {}
    parts = []
    for tag, file in [("reed", a.previous), ("grove", a.instrument)]:
        _, x = au.play(file, ab, a.cache.resolve(), tag)
        parts.append(x)
        info[tag] = dict(
            sha256=hashlib.sha256(file.read_bytes()).hexdigest(),
            c4=spectrum(x),
            **au.summary(x),
        )
    info["comparison"] = dict(
        pass_duration_seconds=ab[1], **matched(h / "BeforeAfter.wav", parts)
    )
    del parts
    stack = {
        "stroke": {"root": 0, "bow": 0, "choir": 0, "room": 0},
        "strings": {"choir": 0, "room": 0},
        "grove_full": {},
    }
    layers_audio = [
        au.play(a.instrument, layers_perf, a.cache.resolve(), tag, knobs=p)[1]
        for tag, p in stack.items()
    ]
    info["layers"] = dict(
        pass_duration_seconds=layers_perf[1],
        controls=stack,
        **matched(h / "Layers.wav", layers_audio),
    )
    print(info["comparison"], info["layers"], flush=True)
    (a.cache / "comparison.json").write_text(
        json.dumps(info, indent=2), encoding="utf8"
    )


if __name__ == "__main__":
    main()
