"""Measure 88 x 127 isolated strikes using one VST3 instance per batch."""

import argparse
from pathlib import Path
from tempfile import TemporaryDirectory

import numpy as np
from f308 import SR, VST, db, make, render, rms, single
from f308_bench import HOST, prepare, run
from mido import Message


def scan(path, output, vst, host):
    output.mkdir(exist_ok=True, parents=True)
    with TemporaryDirectory(dir=output) as temp:
        root = Path(temp)
        state = root / "scan.state"
        plugin = make(path, vst=vst)
        prepare(state, plugin)
        # Use 18 x 480-sample process calls. The host stops, deactivates and
        # reactivates the VST between strikes so there is no accumulated tail.
        length = 8640
        levels = []
        peaks = []
        for start in range(21, 109, 8):
            events = []
            for k in range(start, start + 8):
                for v in range(1, 128):
                    events.append(
                        Message(
                            "note_on",
                            note=k,
                            velocity=v,
                            time=len(events) * length / SR,
                        )
                    )
            _, x = run(
                host,
                vst,
                state,
                root / "scan.f32",
                (events, len(events) * length / SR),
                SR,
                480,
                1,
                reset=length,
            )
            x = x.reshape(2, 8, 127, length)
            # Check the reset itself against a separate host and instance.
            test = render(plugin, single(start + 5, 79, 0.18), block=480)
            if not np.allclose(x[:, 5, 78], test, atol=2.0e-6, rtol=1.0e-5):
                raise RuntimeError(f"Scan isolation failure near {start + 5}")
            levels.append(db(rms(x[..., 960:], axis=(0, 3))))
            peaks.append(np.max(np.abs(x), axis=(0, 3)))
            print(start + 7, flush=True)
    levels = np.concatenate(levels)
    peaks = np.concatenate(peaks)
    if not np.all(np.isfinite(levels)) or np.min(peaks) < 1.0e-7:
        raise RuntimeError("Invalid or missing key")
    np.savez(output / "velocities.npz", levels=levels, peaks=peaks)
    increments = np.diff(levels, axis=1)
    k, v = np.unravel_index(increments.argmin(), increments.shape)
    print(
        "strikes",
        levels.size,
        "smallest step dB",
        round(float(increments[k, v]), 3),
        "key",
        k + 21,
        "from",
        v + 1,
        "to",
        v + 2,
        "drops > 0.1 dB",
        int(np.sum(increments < -0.1)),
        "drops > 0.5 dB",
        int(np.sum(increments < -0.5)),
    )


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("instrument", type=Path)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--vst", type=Path, default=VST)
    parser.add_argument("--host", type=Path, default=HOST)
    args = parser.parse_args()
    scan(args.instrument, args.out, args.vst, args.host)
