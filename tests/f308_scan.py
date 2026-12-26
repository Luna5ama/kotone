"""Measure every key and velocity using the real VST3 on isolated strikes."""

import argparse
from pathlib import Path
from tempfile import TemporaryDirectory

import numpy as np
from f308 import SR, VST, db, make, render, rms, single
from f308_bench import HOST, prepare, run
from mido import Message


def measure(vst, host, root, state, plugin, rate):
    # Reactivate the component every 18 ten-millisecond blocks. Keep the
    # observation in seconds identical across sample rates.
    if rate % 100 or not 22050 <= rate <= 192000:
        raise ValueError("Use a sample rate with integer 10 ms blocks")
    block = rate // 100
    length = 18 * block
    levels = []
    peaks = []
    for start in range(21, 109, 8):
        events = []
        for k in range(start, start + 8):
            for v in range(1, 128):
                events.append(
                    Message(
                        "note_on", note=k, velocity=v, time=len(events) * length / rate
                    )
                )
        _, x = run(
            host,
            vst,
            state,
            root / "scan.f32",
            (events, len(events) * length / rate),
            rate,
            block,
            1,
            reset=length,
        )
        x = x.reshape(2, 8, 127, length)
        # Check the reset itself against a separate host and instance.
        test = render(plugin, single(start + 5, 79, 0.18), sr=rate, block=block)
        if not np.allclose(x[:, 5, 78], test, atol=2.0e-6, rtol=1.0e-5):
            raise RuntimeError(f"Scan isolation failure near {start + 5} at {rate} Hz")
        levels.append(db(rms(x[..., 2 * block :], axis=(0, 3))))
        peaks.append(np.max(np.abs(x), axis=(0, 3)))
        print(rate, start + 7, flush=True)
    levels = np.concatenate(levels)
    peaks = np.concatenate(peaks)
    if not np.all(np.isfinite(levels)) or np.min(peaks) < 1.0e-7:
        raise RuntimeError("Invalid or missing key")
    increments = np.diff(levels, axis=1)
    k, v = np.unravel_index(increments.argmin(), increments.shape)
    print(
        rate,
        "strikes",
        levels.size,
        "smallest step dB",
        round(float(increments[k, v]), 4),
        "key",
        k + 21,
        "from",
        v + 1,
        "to",
        v + 2,
        "reversals or ties",
        int(np.sum(increments <= 0)),
        "drops > 0.1 dB",
        int(np.sum(increments < -0.1)),
        "drops > 0.5 dB",
        int(np.sum(increments < -0.5)),
        flush=True,
    )
    return levels, peaks


def scan(path, output, vst, host, rates=(SR,), preset=0):
    output.mkdir(exist_ok=True, parents=True)
    with TemporaryDirectory(dir=output) as temp:
        root = Path(temp)
        state = root / "scan.state"
        plugin = make(path, preset=preset, vst=vst)
        prepare(state, plugin)
        runs = [measure(vst, host, root, state, plugin, rate) for rate in rates]
    # Preserve the original 88 x 127 arrays for single-rate callers.
    levels, peaks = runs[0] if len(runs) == 1 else map(np.stack, zip(*runs))
    np.savez(output / "velocities.npz", levels=levels, peaks=peaks, rates=rates)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("instrument", type=Path)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--vst", type=Path, default=VST)
    parser.add_argument("--host", type=Path, default=HOST)
    parser.add_argument("--rates", type=int, nargs="+", default=[SR])
    parser.add_argument("--preset", type=int, default=0, help="Zero-based factory slot")
    args = parser.parse_args()
    scan(args.instrument, args.out, args.vst, args.host, args.rates, args.preset)
