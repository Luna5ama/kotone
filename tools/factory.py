"""Set the factory output level in a released instrument without altering its modules."""

import argparse
import json
from pathlib import Path

from pack import pack, root

# Absolute output settings, measured with tests/loudness.py on the seven player
# scores. Applying the recipe again must not accumulate another gain adjustment.
# Glass, Piano and Wire have no output control and are trimmed in their DSP.
LEVELS = {
    "dev.luna5ama.piano": ("F308 Model", "trim", "dB", 2.9),
    "org.kotone.study.steinway.d274.resonance.202612": ("D274", "trim", "dB", 3.4),
    "org.kotone.violin.arco.luce.v1": ("Luce-Violin", "gain", "%", 47.5),
    "music.lumereed.kotone.20261213.a71c5b": ("LumeReed", "level", "%", 32.0),
    "music.lumegrove.kotone.20261213.e6b802": ("LumeGrove", "level", "%", 26.7),
}


def calibrate(data):
    name, key, unit, target = LEVELS[data["instrumentId"]]
    control = next(c for c in data["controls"] if c["id"] == key)
    default = next(p for p in data["presets"] if p["id"] == data["defaultPreset"])
    old = default["values"][key]
    if control["unit"] != unit or (unit == "%" and old <= 0):
        raise ValueError(f"Unexpected output control in {name}")
    for preset in data["presets"]:
        value = preset["values"][key]
        # Preserve relative levels between presets, including a muted preset.
        shifted = value + (target - old) if unit == "dB" else value * target / old
        preset["values"][key] = round(shifted, 5)
    control["default"] = target
    return name


def prepare(source, folder):
    data = json.loads(source.read_bytes())
    if data.get("formatVersion") != 2 or data.get("instrumentId") not in LEVELS:
        raise ValueError(f"Unknown factory instrument: {source}")
    name = calibrate(data)
    modules = {
        key: (
            bytes.fromhex(module["wasm"]),
            {t: bytes.fromhex(bc) for t, bc in module.get("bitcode", {}).items()},
        )
        for key, module in data.pop("modules").items()
    }
    dest = folder / (name + ".kotone")
    pack(data, modules, dest)
    return dest


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("instruments", nargs="+", type=Path)
    parser.add_argument("--out", type=Path, default=root / "build/dist")
    args = parser.parse_args()
    for path in args.instruments:
        print(prepare(path, args.out))
