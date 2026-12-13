"""Render local listening material through Kotone VST3 and write 24-bit WAV.

Only the two synthesized instruments are used. No reference performances
or recording data are needed here.
"""

import argparse
import json
import re
import subprocess
import wave
from pathlib import Path

import f308_music as music
import numpy as np
from f308 import SR, VST, make
from f308_bench import HOST, prepare, run


def measure(x):
    args = [
        "ffmpeg",
        "-hide_banner",
        "-nostats",
        "-f",
        "f32le",
        "-ar",
        str(SR),
        "-ac",
        "2",
        "-i",
        "pipe:0",
        "-filter:a",
        "ebur128=peak=true:framelog=verbose",
        "-f",
        "null",
        "-",
    ]
    process = subprocess.run(
        args, input=x.T.astype("<f4").tobytes(), stderr=subprocess.PIPE, check=True
    )
    log = process.stderr.decode("utf8", errors="replace")
    level = float(re.findall(r"I:\s+(-?\d+\.\d+) LUFS", log)[-1])
    peak = float(re.findall(r"Peak:\s+(-?\d+\.\d+) dBFS", log)[-1])
    if not (-69 < level < 0):
        raise ValueError("Invalid program loudness")
    return level, peak


def balance(*tracks):
    """One scalar per complete take. No peak limiting or compression."""
    readings = [measure(x) for x in tracks]
    target = min(-19.0, *(level - peak - 1.6 for level, peak in readings))
    tracks = [
        x * 10 ** ((target - level) / 20)
        for x, (level, _) in zip(tracks, readings, strict=True)
    ]
    check = [measure(x) for x in tracks]
    if (
        max(abs(target - level) for level, _ in check) > 0.16
        or max(tp for _, tp in check) > -1.4
    ):
        raise ValueError(f"Loudness matching failed {check}")
    return tracks


def wav(path, x):
    if not np.all(np.isfinite(x)) or np.max(np.abs(x)) >= 1:
        raise ValueError("Clipped audio")
    quantized = np.rint(x.T.astype("d") * 8388607).astype("<i4")
    pcm = quantized.reshape(-1).view("u1").reshape(-1, 4)[:, :3]
    with wave.open(str(path), "wb") as output:
        output.setnchannels(2)
        output.setsampwidth(3)
        output.setframerate(SR)
        output.writeframes(pcm.tobytes())
    with wave.open(str(path), "rb") as check:
        if check.getnframes() != x.shape[1] or check.getsampwidth() != 3:
            raise ValueError(f"Bad WAV file {path}")


def fades(x, seconds=0.14):
    x = x.copy()
    length = round(seconds * SR)
    x[:, -length:] *= np.cos(np.linspace(0, np.pi / 2, length)) ** 2
    return x


def paired(a, b, seconds=0.6):
    return np.concatenate([a, np.zeros((2, round(SR * seconds)), dtype="f"), b], axis=1)


def main(args):
    out = args.out
    out.mkdir(exist_ok=True, parents=True)
    work = args.work
    work.mkdir(exist_ok=True, parents=True)
    report = {}

    def export(name, x):
        wav(out / f"{name}.wav", x)
        level, peak = measure(x)
        report[name] = {"seconds": x.shape[1] / SR, "lufs": level, "true_peak": peak}
        print(name, report[name], flush=True)

    def render(instrument, preset, name, title):
        path = work / title
        state = path.with_suffix(".state")
        p = make(instrument, preset, vst=args.vst)
        prepare(state, p)
        x = run(
            args.host,
            args.vst,
            state,
            path.with_suffix(".f32"),
            getattr(music, name)(),
            SR,
            128,
            1,
        )[1]
        return fades(x)

    a, b = args.original, args.instrument
    for piece in ("study", "nocturne", "shift", "touches"):
        error = music.save_midi(out / (piece + ".mid"), piece)
        print(piece, "MIDI rounding in ms", round(1000 * error, 4), flush=True)
    quick = round(SR * 6.4)
    before, after = balance(
        *[
            fades(render(p, 0, "study", tag)[:, :quick], 0.26)
            for p, tag in ((a, "old-study"), (b, "concert-study"))
        ]
    )
    export("00-Quick-AB", paired(before, after))
    before, after = balance(
        render(a, 0, "nocturne", "old-nocturne"),
        render(b, 0, "nocturne", "concert-nocturne"),
    )
    export("01-Nocturne-Concert", after)
    export("02-Nocturne-Original", before)
    export("03-Study-OpenLid", balance(render(b, 2, "study", "open-study"))[0])
    export("04-Shift-Stage", balance(render(b, 3, "shift", "stage-shift"))[0])
    export("05-Nocturne-Felt", balance(render(b, 1, "nocturne", "felt-nocturne"))[0])
    before, after = balance(
        render(a, 0, "touches", "old-touches"),
        render(b, 0, "touches", "concert-touches"),
    )
    export("06-Touch-AB", paired(before, after))
    (work / "listen.json").write_text(json.dumps(report, indent=2))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("original", type=Path)
    parser.add_argument("instrument", type=Path)
    parser.add_argument("--vst", type=Path, default=VST)
    parser.add_argument("--host", type=Path, default=HOST)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--work", type=Path, required=True)
    main(parser.parse_args())
