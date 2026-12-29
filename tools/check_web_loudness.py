"""Measure the dry Wasm player independently of the desktop effects rack."""

import argparse
import json
import subprocess
from pathlib import Path
from tempfile import TemporaryDirectory

import numpy as np
import pyloudnorm
from bank import read_bank
from check_loudness import TARGET_LUFS
from release import CATEGORIES

here = Path(__file__).parent
table = here / "web_levels.json"


def measure(folder, levels):
    meter = pyloudnorm.Meter(48000)
    with TemporaryDirectory() as tmp:
        jobs = [
            dict(path=str(path), key=36 if CATEGORIES.get(path.stem) == "Bass" else 60,
                 output=str(Path(tmp) / f"{i}-"))
            for i, path in enumerate(sorted(folder.rglob("*.kotone")))
            if read_bank(path)["formatVersion"] == 2
        ]
        if not jobs:
            raise ValueError("No Wasm banks found")
        if levels is not None:
            for job in jobs:
                bank = read_bank(Path(job["path"]))
                job["levels"] = levels[bank["instrumentId"]]
        subprocess.run(["node", here / "render_web.mjs"], check=True,
                       input=json.dumps(jobs).encode())
        for job in jobs:
            path = Path(job["path"])
            bank = read_bank(path)
            ident = bank["instrumentId"]
            for i, preset in enumerate(bank["presets"]):
                pid = preset["id"]
                audio = np.fromfile(job["output"] + str(i), dtype=np.float32).reshape(144000, 2)
                trimmed = audio.astype(float)
                if levels is None:
                    # A very short strike can hit the ceiling even on one note.
                    # Keep 1.2 dB of single-note headroom independent of the master ceiling.
                    gain = TARGET_LUFS - meter.integrated_loudness(trimmed)
                    peak = 20 * np.log10(abs(trimmed).max()) + gain
                    gain = round(gain - np.clip(peak + 1.2, 0, 1.5), 3)
                    trimmed *= 10 ** (gain / 20)
                else:
                    gain = levels[ident][pid]
                loudness = meter.integrated_loudness(trimmed)
                peak = 20 * np.log10(abs(trimmed).max())
                print(path.stem, pid, round(loudness, 3), round(peak, 3), gain)
                yield ident, pid, gain, loudness, peak


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("library", type=Path)
    parser.add_argument("--write", action="store_true", help="Update measured presets")
    args = parser.parse_args()
    levels = json.loads(table.read_text()) if table.exists() else {}
    changes = list(measure(args.library, None if args.write else levels))
    if args.write:
        for ident, pid, gain, *_ in changes:
            levels.setdefault(ident, {})[pid] = gain
        table.write_text(json.dumps(levels, indent=2, allow_nan=False) + "\n")
        changes = list(measure(args.library, levels))
    if any(not abs(lufs - TARGET_LUFS) <= 2 or not peak <= 0 for *_, lufs, peak in changes):
        raise SystemExit(1)
