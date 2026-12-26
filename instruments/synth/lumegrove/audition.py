"""Use an actual Kotone VST3 instance and its sample-offset host to play the MIDI."""

import argparse
import hashlib
import json
import subprocess
import sys
from pathlib import Path

import numpy as np
from score import read, write_all

HERE = Path(__file__).resolve().parent


def setup(root):
    sys.path.insert(0, str(root.resolve() / "tests"))
    global make, prepare, run, VST, HOST
    from f308 import VST, make
    from f308_bench import HOST, prepare, run


def rms(x):
    return float(np.sqrt(np.mean(np.square(x, dtype=np.float64))))


def db(x):
    return round(20 * np.log10(max(float(x), 1.0e-12)), 3)


def summary(x, sr=48000):
    assert np.isfinite(x).all() and 1e-6 < abs(x).max() < 1
    return {
        "peak_dbfs": db(np.max(np.abs(x))),
        "rms_dbfs": db(rms(x)),
        "side_mid_db": db(rms(x[0] - x[1]) / rms(x[0] + x[1])),
        "corr": round(float(np.corrcoef(x)[0, 1]), 4),
        "last_250ms": db(rms(x[:, -sr // 4 :])),
        "dc": float(abs(x.mean(axis=1)).max()),
    }


def wav(path, x, rate=48000):
    data = np.ascontiguousarray(x.T, dtype="<f4").tobytes()
    subprocess.run(
        [
            "ffmpeg",
            "-nostdin",
            "-y",
            "-loglevel",
            "error",
            "-f",
            "f32le",
            "-ar",
            str(rate),
            "-ac",
            "2",
            "-i",
            "-",
            "-c:a",
            "pcm_s24le",
            str(path),
        ],
        input=data,
        check=True,
    )


def play(
    pack,
    perf,
    folder,
    name,
    preset=0,
    knobs=None,
    rate=48000,
    block=128,
    vst=None,
    repeat=1,
):
    folder.mkdir(exist_ok=True, parents=True)
    p = make(pack, preset, knobs, vst or VST)
    state = folder / (name + ".state")
    prepare(state, p)
    return run(
        HOST, vst or VST, state, folder / (name + ".f32"), perf, rate, block, repeat
    )


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("instrument", type=Path)
    ap.add_argument("--root", type=Path, default=HERE.parents[2])
    ap.add_argument("--out", type=Path, required=True, help="WAV + MIDI directory")
    ap.add_argument(
        "--cache", type=Path, required=True, help="Host state, events, temporary files"
    )
    ap.add_argument("--preset", type=int, default=0)
    ap.add_argument("--knobs", default="{}")
    ap.add_argument("--only", nargs="+", default=["Canopy", "TideLights", "Touch"])
    args = ap.parse_args()
    setup(args.root)
    dest = args.out.resolve()
    write_all(dest)
    for name in args.only:
        midi = dest / (name + ".mid")
        _stats, x = play(
            args.instrument,
            read(midi),
            args.cache.resolve(),
            name,
            args.preset,
            json.loads(args.knobs),
        )
        wav(dest / (name + ".wav"), x)
        result = summary(x) | {
            "midi_sha256": hashlib.sha256(midi.read_bytes()).hexdigest()
        }
        print(name, result, flush=True)
        (args.cache / (name + ".json")).write_text(
            json.dumps(result, indent=2), encoding="utf8"
        )


if __name__ == "__main__":
    main()
