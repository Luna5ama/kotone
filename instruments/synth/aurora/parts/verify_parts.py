"""Measure each standalone part with a real Kotone VST3 in an offline host."""

import argparse
from copy import deepcopy
from hashlib import sha256
import json
from pathlib import Path
import sys

import numpy as np
from pedalboard import load_plugin

from catalog import BY_CODE, PARTS

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import perform as pe
import verify as ve
from bank import read_bank, read_state
from check_loudness import CHANNEL_DB, TARGET_LUFS
from verify import note, ordered, require


def locate(folder, part):
    choices = [folder / part.file, folder / part.folder / part.file]
    paths = [p for p in choices if p.is_file()]
    require(len(paths) == 1, f"Expected one {part.file}, found {paths}")
    return paths[0]


def play(host, bank, events, duration, *, rate=pe.RATE, block=256, **knobs):
    if knobs:
        bank = deepcopy(bank)
        values = bank["presets"][0]["values"]
        require(knobs.keys() <= values.keys(), f"Unknown settings {knobs.keys() - values.keys()}")
        values.update(knobs)
    return pe.render(host, bank, 0, events, duration, rate=rate, block=block)


def gesture(key):
    return ordered(
        note(key, .031, .182, 104)
        + note(key + 2, .27, .239, 81)
        + note(key, .55, .478, 113)
    )


def config(part, bank):
    key = part.role.lower()
    require(bank["instrumentId"] == part.ident, f"ID {part.code}")
    require(len(bank["presets"]) == len(bank["structures"]) == 1, part.code)
    require(bank["defaultPreset"] == bank["presets"][0]["id"] == key, part.code)
    require(list(bank["modules"]) == [key], part.code)
    knobs = bank["presets"][0]["values"]
    require(("stack" in knobs) == part.can_stack and not knobs.get("stack"), part.code)
    require("wave" not in knobs and "lower" not in knobs, part.code)
    require(("pluckDecay" in knobs) == (part.role == "Pluck"), part.code)
    require("upper" not in knobs or "upper" in part.oscillators, part.code)
    require("protect" not in bank["presets"][0]["rack"], part.code)
    for knob in bank["controls"]:
        v = knobs[knob["id"]]
        require(knob["min"] <= v <= knob["max"] and knob["default"] == v,
                f"{part.code} {knob['id']} {v}")
    return key


def dynamics(host, bank, part):
    key = pe.KEYS[part.source - 1]
    y = [play(host, bank, note(key, 0, .38, v), .9) for v in (62, 100, 124)]
    levels = [pe.level(x) + CHANNEL_DB for x in y]
    require(np.all(np.diff(levels) > .15), f"Velocity {part.code} {levels}")
    peak = ve.true_peak(y[-1])
    require(peak < 0, f"Strong note {part.code} {peak} dBTP")
    return {"velocity_lufs": levels, "hard_dbtp": peak}


def route(host, bank, part, trim):
    if not part.can_stack:
        return {}
    seq = gesture(pe.KEYS[part.source - 1])
    ref = deepcopy(bank)
    rack = ref["presets"][0]["rack"]
    require(rack["routes"][-1]["to"] == "level", part.code)
    rack["routes"].pop()
    rack["params"]["level"] = trim
    errors = []
    for space in (0, 100):
        a = play(host, bank, seq, 1.375, stack=1, space=space)
        b = play(host, ref, seq, 1.375, space=space)
        errors.append(ve.relative(a - b, b))
    require(max(errors) < -75, f"Mix routing {part.code} {errors}")
    return {"stack_db": trim, "stack_error_dbr": errors}


def portability(host, bank, part):
    key = pe.KEYS[part.source - 1]
    seq = gesture(key)
    pure = deepcopy(bank)
    module = next(iter(pure["modules"].values()))
    module["bitcode"] = {}
    x, y = [play(host, b, seq, 1.375, block=128) for b in (bank, pure)]
    error = ve.relative(x - y, x)
    require(ve.rms(y) > .001 and error < -78, f"Portable {part.code} {error}")
    other = []
    for rate in (44100, 96000):
        z = play(host, bank, seq, 1.5, rate=rate, block=512)
        other.append(ve.peak(z))
        require(ve.rms(z) > .001, f"Silent at {rate} Hz {part.code}")
    return {"portable_error_dbr": error, "rate_peaks_dbfs": other}


def knobs(host, bank, part):
    probe = gesture(pe.KEYS[part.source - 1])
    ref = play(host, bank, probe, 1.375)
    changed = {}
    for c in bank["controls"]:
        name = c["id"]
        bound = c["max"] if c["default"] < .5 * (c["min"] + c["max"]) else c["min"]
        y = play(host, bank, probe, 1.375, **{name: bound})
        changed[name] = ve.relative(y - ref, ref)
        require(changed[name] > -80, f"Inactive control {part.code} {name}")
    return {"control_delta_dbr": changed}


def test(host, other, path, part, levels, *, full):
    bank = read_bank(path, hex_strings=True)
    config(part, bank)
    require(abs(levels["solo"] - bank["presets"][0]["outputGainDb"]) < .0001, part.code)
    data = {"sha256": sha256(path.read_bytes()).hexdigest(), "gain_db": levels["solo"]}
    data.update(ve.levels(host, bank, 0, False))
    data["channel_peak_dbfs"] = data["peak_dbfs"] + CHANNEL_DB
    data["channel_true_peak_dbtp"] = data["true_peak_dbtp"] + CHANNEL_DB
    data.update(ve.recall(host, other, bank, 0))
    require(data["phrase_true_peak_dbtp"] < 0, f"Phrase peak {part.code}")
    if full:
        data.update(dynamics(host, bank, part))
        data.update(route(host, bank, part, levels["stack"]))
        data.update(ve.space(host, bank, 0))
        data.update(portability(host, bank, part))
        data.update(knobs(host, bank, part))
    return data


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("--vst", type=Path, required=True)
    cli.add_argument("--banks", type=Path, required=True)
    cli.add_argument("--report", type=Path)
    cli.add_argument("--levels", type=Path, default=HERE / "levels.json")
    cli.add_argument("--only", nargs="+", choices=BY_CODE)
    cli.add_argument("--full", action="store_true")
    args = cli.parse_args()
    parts = [BY_CODE[k] for k in args.only] if args.only else PARTS
    levels = json.loads(args.levels.read_text("utf8"))
    host, other = (load_plugin(str(args.vst.resolve())) for _ in range(2))
    report = {"vst_sha256": sha256(args.vst.read_bytes()).hexdigest(),
              "channel_db": CHANNEL_DB, "target_lufs": TARGET_LUFS, "parts": {}}
    for part in parts:
        path = locate(args.banks, part)
        row = test(host, other, path, part, levels[part.code], full=args.full)
        report["parts"][part.code] = row
        print(f"{part.code} {row['channel_lufs']:.3f} LUFS-I / "
              f"{row['channel_true_peak_dbtp']:.2f} dBTP", flush=True)
        if args.report:
            args.report.parent.mkdir(exist_ok=True, parents=True)
            args.report.write_text(json.dumps(report, allow_nan=False, indent=2) + "\n", "utf8")


if __name__ == "__main__":
    main()
