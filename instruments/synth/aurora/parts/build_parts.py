"""Build one self-contained instrument per performance part.

The classic Aurora bank has its own unmodified entry point a directory up.
"""
import argparse
import json
import sys
from concurrent.futures import ThreadPoolExecutor
from dataclasses import replace
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
from catalog import BY_CODE, PARTS

sys.path.insert(0, str(HERE.parent))
import build as engine
from voicings import PICKS, PRESETS
from pack import cpp_module, pack

GROUPS = ("core", "unison", "upper", "lower", "strike", "noise", "pluck")
# Panel order is intentionally independent of the shared synthesis ABI.
CUSTOM = {
    "Pluck": ("pluckRise", "pluckDecay", "damping", "pluckTone", "pluckBend", "pluckWidth"),
    "Low": ("rise", "air", "detune", "width", "motion"),
    "High": ("rise", "kick", "air", "detune", "width", "motion"),
}
MAIN = ("rise", "kick", "strike", "core", "unison", "upper", "noise",
        "air", "detune", "width", "motion")
TAIL = ("fade", "space", "output")
STACK = "music.aurora.parts.balance.v1"


def read_json(file):
    return json.loads((HERE / file).read_text(encoding="utf-8"))


def timbre(part, profile):
    """Apply voicing changes without mutating the legacy instrument."""
    original = PRESETS[part.source - 1]
    patch = profile["timbre"].get(original.ident, {})
    effect = profile["parts"][part.code]

    def fields(data):
        return {k: tuple(v) if isinstance(v, list) else v for k, v in data.items()}

    colour = fields(patch.get("tone", {})) | fields(effect.get("tone", {}))
    voice = replace(original, tone=replace(original.tone, **colour),
                    **fields(effect.get("effects", {})))
    pick = replace(PICKS[original.ident], **fields(patch.get("string", {})))
    values = engine.manifest()["presets"][part.source - 1]["values"]
    values.update(wave=1, damping=100)
    values.update(patch.get("keys", {}))
    values.update(effect["keys"])
    for name in GROUPS:
        if name not in part.oscillators:
            values[name] = 0
    return voice, pick, values


def knob_list(part, controls, values, trim):
    panel = []
    if part.can_stack:
        action = ("使用独立的重音 MIDI。" if part.role == "Accent"
                  else "和同编号的其他层弹同一份 MIDI。")
        panel.append(dict(engine.control(
            "stack", "配平  Mix",
            f"单弹为独立校准。合奏自动调整 {trim:+.2f} dB。{action}",
            0, 0, 1, "", steps=["单弹", "合奏"]
        ), semantic=STACK))
    layout = CUSTOM.get(part.role, MAIN) + TAIL
    for key in layout:
        if key in GROUPS and key not in part.oscillators:
            continue
        item = dict(controls[key], default=values[key])
        if key == "output":
            item["description"] = "效果前的音量。100 为校准值。"
        if key == "strike":
            item["description"] = "主音的短触键和气声。独立拨音由另一件乐器演奏。"
        if key == "rise":
            item["description"] = "从触键到这个声部完全打开的毫秒数。"
        if key == "pluckWidth":
            item["description"] = "只改变拨音振荡器左右两侧的音量。"
        if key == "fade":
            item["description"] = "松键后直达声衰减 60 dB 的时间。效果页另调混响。"
        panel.append(item)
    return panel


def gain_route(rack, trim):
    # The desktop and Web engines apply normalized routes before the effect chain.
    source = "@" + json.dumps([STACK, 0.0, 1.0, "", False], separators=(",", ":"))
    if abs(trim) > 54:
        raise ValueError(f"Excessive stack gain {trim}")
    rack["routes"].append({
        "from": source, "to": "level", "direction": 1 if trim < 0 else 0,
        "depth": abs(trim) / 72, "offset": 0,
    })


def definition(part, profile, table):
    voice, pick, values = timbre(part, profile)
    specs = {c["id"]: c for c in engine.controls()}
    specs["damping"] = engine.control(
        "damping", "亮尾  Ring", "高次泛音的衰减时间，相对于基音。往左拨音变圆。",
        100, 30, 220, "%", "log"
    )
    row = table[part.code]
    panel = knob_list(part, specs, values, row["stack"])
    rack = engine.rack(voice)
    if part.can_stack:
        gain_route(rack, row["stack"])
    key = part.role.lower()
    name = f"{part.label}  {part.role}"
    desc = {
        "formatVersion": 2, "instrumentId": part.ident,
        "name": name,
        "dsp": {"abiVersion": 1, "stateVersion": 1, "portableEntry": True},
        "structures": [{"id": key}],
        "controls": panel, "defaultPreset": key,
        "presets": [{
            "id": key, "name": name, "structure": key, "rack": rack,
            "outputGainDb": row["solo"],
            "values": {c["id"]: c["default"] for c in panel},
        }],
    }
    return desc, voice, pick, list(specs), values


def header(path, part, controls, order, initial, profile):
    """The module only accepts knobs which belong to the current part."""
    indices = {c["id"]: j for j, c in enumerate(controls)}
    slots = ", ".join(str(indices.get(name, -1)) for name in order)
    constants = engine.literals(tuple(initial[name] for name in order))
    mask = {"Main": "core", "Upper": "upper", "Lower": "lower", "Pick": "pluck"}
    enabled = "".join(
        f"constexpr bool has{name} = {str(key in part.oscillators).lower()};\n"
        for name, key in mask.items()
    )
    # Offset the initial phases of octave partners independently. The serial
    # still changes on each note, so repeated hits have a moving stereo image.
    offset = profile.get("seed", part.source - 1 if part.role != "Accent" else 32)
    if type(offset) is not int or not 0 <= offset < 65536:
        raise ValueError(f"Invalid phase sequence for {part.code}")
    twist, spread, weight = profile.get("resonance", (0, 0, 0))
    path.write_text(
        enabled + f"constexpr unsigned seedOffset = {offset};\n"
        f"constexpr float dispersion = {twist:.8e}f;\n"
        f"constexpr float scatter = {spread:.8e}f;\n"
        f"constexpr float bloomGain = {weight:.8e}f;\n"
        f"constexpr int inputs[] = {{{slots}}};\n"
        f"constexpr float fixed[] = {constants};\n"
        "static_assert(sizeof(inputs) / sizeof(*inputs) == Count);\n"
        "static_assert(sizeof(fixed) / sizeof(*fixed) == Count);\n",
        encoding="ascii",
    )


def build_one(part, out, profile, table, wasm_only):
    definition0, voice, pick, order, initial = definition(part, profile, table)
    obj = out / "obj" / part.code
    obj.mkdir(exist_ok=True, parents=True)
    engine.write_header(obj / "Voicing.h", (voice,), {voice.ident: pick})
    header(obj / "Part.h", part, definition0["controls"], order, initial,
           profile["parts"][part.code])
    name = definition0["defaultPreset"]
    module = cpp_module(
        HERE.parent / "aurora.cpp", obj, name,
        ["-I" + str(obj.resolve()), "-DAURORA_PART=1", "-Wall", "-Wextra"],
        False if wasm_only else None,
    )
    pack(definition0, {name: module}, out / part.file)
    print(part.file, flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", required=True, type=Path)
    parser.add_argument("--wasm-only", action="store_true")
    parser.add_argument("--jobs", default=3, type=int)
    parser.add_argument("--only", nargs="+", choices=BY_CODE)
    args = parser.parse_args()
    parts = [BY_CODE[k] for k in dict.fromkeys(args.only)] if args.only else PARTS
    profile = read_json("profiles.json")
    table = read_json("levels.json")
    if set(profile["parts"]) != set(table) or set(BY_CODE) != set(table):
        raise ValueError("Every part needs both a voicing and a factory level")
    with ThreadPoolExecutor(max_workers=args.jobs) as pool:
        jobs = [pool.submit(build_one, part, args.out, profile, table, args.wasm_only)
                for part in parts]
        for job in jobs:
            job.result()


if __name__ == "__main__":
    main()
