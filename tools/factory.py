"""Apply the factory voicings and measured levels without altering compiled modules."""

import argparse
import json
from pathlib import Path

from pack import pack, root

# Baseline output settings for the original banks and the two native-only
# instruments. The five revised defaults below are measured independently.
# Glass, Piano and Wire have no output control and are trimmed in their DSP.
LEVELS = {
    "dev.luna5ama.piano": ("F308 Model", "trim", "dB", 2.9),
    "org.kotone.study.steinway.d274.resonance.202612": ("D274", "trim", "dB", 3.4),
    "org.kotone.violin.arco.luce.v1": ("Luce-Violin", "gain", "%", 47.5),
    "music.lumereed.kotone.20261213.a71c5b": ("LumeReed", "level", "%", 32.0),
    "music.lumegrove.kotone.20261213.e6b802": ("LumeGrove", "level", "%", 26.7),
    "dev.luna5ama.frisbee": ("Ricochet", "9", "", 0.42129),
    "dev.luna5ama.frontline": ("Edge", "gain", "", 0.17637),
}
LEGACY = {"dev.luna5ama.frisbee", "dev.luna5ama.frontline"}

# Preserve the Recital calibration when importing the 27-control D274.
D274_20261213 = {
    "felt": 1.0,
    "stretch": 1.115,
    "unison": 0.965,
    "board": 0.405,
    "catch": 43,
    "resonance": 0.36,
    "plate": 1.21,
    "duplex": 1.19,
    "bass": -1.15,
    "rt": 1.32,
    "focus": 4.2,
    "knock": 1.235,
    "core": 2.88,
    "case": 1.425,
    "lid": 0.59,
    "memory": 0.94,
    "trim": 2.31,
}

# Early single-microphone instruments retain their original calibration.
F308_ROOM = {
    "felt": 1.035,
    "stretch": 0.86,
    "decay": 0.865,
    "unison": 0.855,
    "board": 0.22,
    "release": 1.075,
    "action": 0.855,
    "catch": 8.5,
    "travel": 0.64,
    "resonance": 0.138,
    "trim": 3.72,
}

# The grand, its scale and unison tuning stay the same across the bank.
# Only performance and radiation settings differ from Concert.
F308_VARIANTS = {
    "1": {
        "felt": 0.78,
        "decay": 0.92,
        "width": 0.90,
        "release": 0.94,
        "trim": 5.35,
        "action": 0.84,
        "catch": 15.0,
        "travel": 0.81,
        "resonance": 0.111,
        "soft": 0.085,
        "half": 0.65,
        "partials": 1.27,
        "wood": 0.78,
        "crown": 0.91,
        "forte": 0.68,
        "perspective": 0.45,
        "axial": 0.74,
        "clarity": 0.56,
    },
    "2": {
        "felt": 1.12,
        "decay": 1.08,
        "width": 1.12,
        "release": 1.04,
        "trim": 2.85,
        "action": 0.95,
        "catch": 14.0,
        "travel": 0.73,
        "resonance": 0.165,
        "half": 0.45,
        "partials": 1.12,
        "wood": 0.75,
        "crown": 0.40,
        "forte": 0.40,
        "axial": 0.88,
        "clarity": 1.67,
    },
    "3": {
        "felt": 1.095,
        "decay": 0.95,
        "width": 0.825,
        "release": 0.87,
        "trim": 4.05,
        "action": 0.76,
        "catch": 8.0,
        "travel": 0.267,
        "resonance": 0.085,
        "partials": 1.34,
        "wood": 0.52,
        "crown": 0.49,
        "forte": 0.48,
        "perspective": 0.91,
        "axial": 0.69,
        "clarity": 1.46,
    },
    "classic": {
        "felt": 0.985,
        "decay": 1.035,
        "width": 0.965,
        "release": 1.0,
        "trim": 2.9,
        "action": 0.91,
        "catch": 12.0,
        "travel": 0.85,
        "resonance": 0.144,
        "partials": 1.48,
        "wood": 0.77,
        "crown": 0.56,
        "forte": 0.49,
        "perspective": 0.78,
        "axial": 0.82,
        "clarity": 0.97,
    },
}

# Values are in panel units. Adjust the instrument's direct sound separately
# from its room. Keep the original preset at a stable ID for A/B or recall.
STUDIO = {
    "F308 Model": {
        "felt": 1.064,
        "stretch": 0.99,
        "decay": 1.0,
        "unison": 0.974,
        "board": 0.0,
        "pedal": 0,
        "width": 1.025,
        "release": 1.0,
        "touch": 1.0,
        "trim": 3.55,
        "action": 0.925,
        "catch": 11.0,
        "travel": 0.725,
        "resonance": 0.129,
        "soft": 0.0,
        "half": 0.0,
        "partials": 1.02,
        "wood": 0.68,
        "crown": 0.47,
        "forte": 0.36,
        "perspective": 1,
        "axial": 0.81,
        "clarity": 1.22,
        "fourth": 0,
    },
    "D274": {
        "felt": 1.0,
        "stretch": 1.0,
        "unison": 1.0,
        "board": 0.315,
        "catch": 43,
        "resonance": 0.36,
        "plate": 1.04,
        "duplex": 1.0,
        "bass": -2.35,
        "rt": 1.29,
        "focus": 2.55,
        "knock": 1.235,
        "core": 2.24,
        "case": 1.24,
        "lid": 0.43,
        "memory": 0.94,
        "trim": 1.86,
        "voicing": 1.0,
        "seat": 0.0,
        "field": 1.0,
        "axial": 1.0,
    },
    "Luce-Violin": {
        "pressure": 80,
        "point": 32,
        "vibrato": 48,
        "grain": 20,
        "tail": 74,
        "space": 41,
        "join": 43,
        "wood": 84,
        "harmonics": 71,
        "ensemble": 54,
        "gain": 45.29,
    },
    "LumeReed": {
        "glow": 82,
        "touch": 60,
        "ring": 49,
        "drift": 58,
        "wood": 78,
        "lift": 50,
        "room": 13,
        "harmonics": 69,
        "ensemble": 48,
        "level": 29.04,
    },
    "LumeGrove": {
        "choir": 65,
        "root": 68,
        "stroke": 59,
        "bow": 68,
        "ring": 66,
        "lift": 55,
        "room": 17,
        "harmonics": 76,
        "ensemble": 40,
        "level": 32.526,
    },
}


def add_ensemble(data):
    # The corresponding DSPs read these after all original parameters.
    for key, title, desc in [
        (
            "harmonics",
            "泛音  Harmonics",
            "增强每个音的中低阶泛音。小提琴在下一次起弓生效。",
        ),
        ("ensemble", "合唱  Ensemble", "短时差的多路微动。已有外接合唱时可回到零。"),
    ]:
        data["controls"].append(
            {
                "id": key,
                "name": title,
                "description": desc,
                "type": "knob",
                "min": 0,
                "max": 100,
                "default": 0,
                "unit": "%",
                "curve": "linear",
                "automatable": True,
            }
        )
        for preset in data["presets"]:
            preset["values"][key] = 0


def voice(data, name):
    settings = STUDIO[name]
    controls = {c["id"] for c in data["controls"]}
    if name == "F308 Model" and "perspective" not in controls:
        settings = F308_ROOM
    if name == "D274" and "voicing" not in controls:
        settings = D274_20261213
    if not settings.keys() <= controls:
        return  # Earlier instruments lack the new DSP controls.
    bank = data["presets"]
    default = next(p for p in bank if p["id"] == data["defaultPreset"])
    if not any(p["id"] == "classic" for p in bank):
        bank.append(
            dict(default, id="classic", name="Classic", values=default["values"].copy())
        )
    default["values"].update(settings)
    if name == "F308 Model" and "perspective" in controls:
        for preset in bank:
            if preset["id"] in F308_VARIANTS:
                preset["values"] = default["values"] | F308_VARIANTS[preset["id"]]
    if "ensemble" in settings:
        insert = default["values"] | {
            "ensemble": 0,
            "space" if name == "Luce-Violin" else "room": 0,
        }
        bank[:] = [p for p in bank if p["id"] != "insert"]
        bank.append(
            dict(default, id="insert", name="Insert • External FX", values=insert)
        )
    for c in data["controls"]:
        c["default"] = default["values"][c["id"]]


def calibrate(data):
    name, key, unit, target = LEVELS[data["instrumentId"]]
    control = next(c for c in data["controls"] if c["id"] == key)
    default = next(p for p in data["presets"] if p["id"] == data["defaultPreset"])
    # Studio uses the measured levels in this bank. Running the legacy
    # voicing pass would replace its settings and append Classic again.
    studio_grand = name == "D274" and default["id"] == "studio"
    if studio_grand:
        target = 2.12
    classic = next((p for p in data["presets"] if p["id"] == "classic"), default)
    old = classic["values"][key]
    if control.get("unit", "") != unit or (unit != "dB" and old <= 0):
        raise ValueError(f"Unexpected output control in {name}")
    for preset in data["presets"]:
        value = preset["values"][key]
        # Preserve relative levels between presets, including a muted preset.
        shifted = value + (target - old) if unit == "dB" else value * target / old
        if not control["min"] <= shifted <= control["max"]:
            raise ValueError(f"Output out of range in {name} preset {preset['id']}")
        preset["values"][key] = round(shifted, 5)
    control["default"] = target
    if studio_grand:
        for c in data["controls"]:
            c["default"] = default["values"][c["id"]]
    elif name in STUDIO:
        voice(data, name)
    return name


def prepare(source, folder):
    data = json.loads(source.read_bytes())
    key = data.get("instrumentId")
    version = 1 if key in LEGACY else 2
    if key not in LEVELS or data.get("formatVersion") != version:
        raise ValueError(f"Unknown factory instrument: {source}")
    name = calibrate(data)
    dest = folder / (name + ".kotone")
    if version == 1:
        # The original native modules have no WASM representation. Keep
        # them opaque and change only the existing output parameters.
        folder.mkdir(parents=True, exist_ok=True)
        tmp = dest.with_suffix(".kotone.tmp")
        tmp.write_text(
            json.dumps(
                data, ensure_ascii=False, allow_nan=False, separators=(",", ":")
            ),
            encoding="utf-8",
        )
        tmp.replace(dest)
        return dest
    modules = {
        key: (
            bytes.fromhex(module["wasm"]),
            {t: bytes.fromhex(bc) for t, bc in module.get("bitcode", {}).items()},
        )
        for key, module in data.pop("modules").items()
    }
    pack(data, modules, dest)
    return dest


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("instruments", nargs="+", type=Path)
    parser.add_argument("--out", type=Path, default=root / "build/dist")
    args = parser.parse_args()
    for path in args.instruments:
        print(prepare(path, args.out))
