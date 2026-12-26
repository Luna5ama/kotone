"""Rebuild the complete F308 instrument from local calibration performances.

Keep generated material in a private build directory. This command neither
installs the plug-in nor updates the instruments in build/dist.
"""

import argparse
import os
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
NAME = "F308 Model.kotone"


def main(args):
    if not args.host.is_file() or not args.vst.is_file():
        raise FileNotFoundError(
            "Build the VST3 and the f308_bench host before calibration"
        )
    env = os.environ | {
        "OPENBLAS_NUM_THREADS": "1",
        "OMP_NUM_THREADS": "1",
        "MKL_NUM_THREADS": "1",
    }

    def call(script, *options):
        print(script, flush=True)
        subprocess.run(
            [sys.executable, "-u", ROOT / script, *map(str, options)],
            check=True,
            env=env,
        )

    root = args.work

    def calibrate(folder, reference, extra, mechanics, dry):
        raw = folder / "raw"
        corrected = folder / "corrected"
        probe = folder / "probe"
        sources = (reference, "--extra", extra, "--mechanics", mechanics)
        call("tools/fit_f308.py", *sources, "--out", raw, "--jobs", args.jobs)
        call("tools/build_f308.py", "--fit", raw, "--out", probe, "--reference-level")
        call(
            "tools/calibrate_f308.py",
            probe / NAME,
            *sources,
            "--fit",
            raw,
            "--out",
            corrected,
            "--vst",
            args.vst,
            *(("--dry",) if dry else ()),
        )
        return corrected

    initial = root / "initial"
    sweep = root / "scan"
    final = root / "final"
    options = ()
    rates = ()
    if args.close_mics:
        from voice_f308 import MICS

        options = ("--direct",)
        rates = ("--rates", 44100, 48000, 96000)
        inputs = []
        for mic, reference in zip(MICS, args.close_mics, strict=True):
            measurements = calibrate(root / mic, reference, reference, reference, True)
            inputs.extend(["--" + mic, measurements])
        corrected = root / "close"
        call(
            "tools/voice_f308.py",
            *inputs,
            "--recordings",
            *args.close_mics,
            "--out",
            corrected,
        )
    else:
        corrected = calibrate(root, args.reference, args.extra, args.mechanics, False)
    call("tools/build_f308.py", *options, "--fit", corrected, "--out", initial)
    call(
        "tests/f308_scan.py",
        initial / NAME,
        "--out",
        sweep,
        "--vst",
        args.vst,
        "--host",
        args.host,
        *rates,
    )
    call(
        "tools/build_f308.py",
        *options,
        "--fit",
        corrected,
        "--scan",
        sweep / "velocities.npz",
        "--out",
        final,
    )
    print(final / NAME)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("reference", type=Path, nargs="?")
    parser.add_argument("--extra", type=Path)
    parser.add_argument("--mechanics", type=Path)
    parser.add_argument(
        "--close-mics",
        nargs=3,
        type=Path,
        metavar=("RIBBON", "TUBE", "CONDENSER"),
        help="Each input directory contains all dry reference, extra, free and damp recordings",
    )
    parser.add_argument("--work", type=Path, default=ROOT / "build/f308-rebuild")
    parser.add_argument("--vst", type=Path, default=ROOT / "build/dist/Kotone.vst3")
    parser.add_argument(
        "--host", type=Path, default=ROOT / "build/f308-bench/f308_bench.exe"
    )
    parser.add_argument("--jobs", type=int, default=4)
    args = parser.parse_args()
    single = (args.reference, args.extra, args.mechanics)
    if args.close_mics and any(single):
        parser.error("Use either --close-mics or single-microphone input directories")
    if not args.close_mics and not all(single):
        parser.error("Supply --close-mics or reference, --extra and --mechanics")
    main(args)
