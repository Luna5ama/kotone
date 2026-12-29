"""Compare stopped and held notes through the same piano, without room returns."""

import argparse
import sys
from pathlib import Path
from tempfile import TemporaryDirectory

import numpy as np
from mido import Message
from pedalboard import load_plugin

from f308_bench import HOST, prepare, run

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from bank import read_bank
from check_loudness import select

RATE = 48000
KEYS = (25, 36, 48, 60, 72)
VELOCITIES = (60, 120)


def check(vst, path, folder):
    bank = read_bank(path, hex_strings=True)
    plugin = load_plugin(str(vst.resolve()))
    index = next(i for i, p in enumerate(bank["presets"]) if p["id"] == bank["defaultPreset"])
    bank["presets"][index]["rack"] = {}
    select(plugin, bank, index)
    state = folder / "piano.state"
    prepare(state, plugin)
    events = []
    count = 0
    for velocity in VELOCITIES:
        for key in KEYS:
            # Reset between strikes to eliminate beating with the previous note.
            for hold, pedal in ((0.95, 0), (0.12, 0), (0.12, 127)):
                events.extend([
                    Message("control_change", time=count, control=64, value=pedal),
                    Message("note_on", time=count + 0.01, note=key, velocity=velocity),
                    Message("note_off", time=count + 0.01 + hold, note=key, velocity=0),
                ])
                count += 1
    _, x = run(HOST, vst, state, folder / "piano.f32", (events, count), RATE, 480, 1, reset=RATE)
    x = x.reshape(2, len(VELOCITIES), len(KEYS), 3, RATE).astype(float)
    off = round(0.13 * RATE)
    np.testing.assert_array_equal(x[..., 0, :off], x[..., 1, :off])

    def levels(start, end):
        samples = x[..., off + round(start * RATE):off + round(end * RATE)]
        return 10 * np.log10(np.mean(samples**2, axis=(0, -1)) + 1e-20)

    # The felt should catch a heavy strike without killing a light one.
    # Compare the same time window so that free decay cancels out.
    early = levels(0, 0.06)
    body = levels(0.14, 0.24)
    loss = body[..., 0] - body[..., 1]
    print(path.name, "release loss in dB", np.round(loss, 2))
    assert np.all(early[..., 0] - early[..., 1] < 4)
    assert np.all((loss > 5.5) & (loss < 14))
    assert np.all(body[..., 2] - body[..., 1] > 4)
    assert np.all(body[1, :, 1] > body[0, :, 1])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("vst", type=Path)
    parser.add_argument("pianos", type=Path)
    args = parser.parse_args()
    with TemporaryDirectory() as folder:
        for name in ("F308 Model", "D274"):
            check(args.vst, args.pianos / (name + ".kotone"), Path(folder))
