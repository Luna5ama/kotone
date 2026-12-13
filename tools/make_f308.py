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
    raw = root / "raw"
    corrected = root / "corrected"
    probe = root / "probe"
    initial = root / "initial"
    sweep = root / "scan"
    final = root / "final"
    sources = (args.reference, "--extra", args.extra, "--mechanics", args.mechanics)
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
    )
    call("tools/build_f308.py", "--fit", corrected, "--out", initial)
    call(
        "tests/f308_scan.py",
        initial / NAME,
        "--out",
        sweep,
        "--vst",
        args.vst,
        "--host",
        args.host,
    )
    call(
        "tools/build_f308.py",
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
    parser.add_argument("reference", type=Path)
    parser.add_argument("--extra", type=Path, required=True)
    parser.add_argument("--mechanics", type=Path, required=True)
    parser.add_argument("--work", type=Path, default=ROOT / "build/f308-rebuild")
    parser.add_argument("--vst", type=Path, default=ROOT / "build/dist/Kotone.vst3")
    parser.add_argument(
        "--host", type=Path, default=ROOT / "build/f308-bench/f308_bench.exe"
    )
    parser.add_argument("--jobs", type=int, default=4)
    main(parser.parse_args())
