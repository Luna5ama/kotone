"""Check the revised factory banks, including re-import, using the delivered files."""

import argparse
import sys
from pathlib import Path
from tempfile import TemporaryDirectory

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from bank import read_bank
from factory import F308_ROOM, F308_VARIANTS, LEGACY, LEVELS, STUDIO, prepare


def check(path, folder):
    data = read_bank(path)
    key = data["instrumentId"]
    if key not in LEVELS:
        return False  # These instruments have fixed gain in the DSP.
    name, gain, _, level = LEVELS[key]
    bank = {p["id"]: p["values"] for p in data["presets"]}
    assert len(bank) == len(data["presets"]), name
    default = bank[data["defaultPreset"]]
    controls = data["controls"]
    for c in controls:
        if c["id"] == gain or name in STUDIO:
            assert c["default"] == default[c["id"]], (name, c["id"])
        for values in bank.values():
            assert c["min"] <= values[c["id"]] <= c["max"], (name, c["id"])
    if key in LEGACY:
        assert data["formatVersion"] in (1, 2) and default[gain] == level
    elif name == "D274" and data["defaultPreset"] == "studio":
        assert data["formatVersion"] == 2 and list(bank) == ["studio", "0", "pianist"]
        assert default[gain] == 2.12
        assert bank["0"].items() >= STUDIO[name].items()
        assert list(data["modules"]) == ["resonance_d274"]
        assert all(p["structure"] == "resonance_d274" for p in data["presets"])
        assert all(v["forte"] == 65 and v["attack"] == 1 for v in bank.values())
    else:
        assert data["formatVersion"] == 2 and bank["classic"][gain] == level
        studio = STUDIO[name]
        if name == "F308 Model" and "perspective" not in default:
            studio = F308_ROOM
        if name == "F308 Model" and "perspective" in default:
            assert list(bank) == ["0", "1", "2", "3", "classic"]
            assert len(data["modules"]) == 1
            assert all(p["structure"] == "f308" for p in data["presets"])
            for slot, values in F308_VARIANTS.items():
                assert bank[slot] == default | values, slot
                assert bank[slot]["board"] == 0
                assert bank[slot]["stretch"] == default["stretch"]
                assert bank[slot]["unison"] == default["unison"]
                assert bank[slot]["clarity"] > 0 and bank[slot]["axial"] > 0
        assert default.items() >= studio.items(), name
        if "ensemble" in STUDIO[name]:
            assert [c["id"] for c in controls[-2:]] == ["harmonics", "ensemble"]
            assert bank["classic"]["harmonics"] == bank["classic"]["ensemble"] == 0
            room = "space" if "space" in default else "room"
            assert bank["insert"] == default | {"ensemble": 0, room: 0}
            assert default["harmonics"] > 0 and default["ensemble"] > 0
    if data["dsp"].get("factoryRack") == name and (
        (name == "D274" and data["defaultPreset"] == "studio")
        or (name == "F308 Model" and "perspective" in default)
    ):
        rooms = {}
        for p in data["presets"]:
            rack = p["rack"]
            assert rack["enabled"]["reverb"] and "protect" not in rack
            params = rack["params"]
            assert 0 < params["verbMix"] < 25 and params["pre"] > 0
            # The mix crossfade must not attenuate the direct piano.
            dry = (1 - params["verbMix"] / 100) * 10 ** (params["level"] / 20)
            assert abs(dry - 1) < 1e-5
            rooms[p["id"]] = params["tail"]
        if name == "D274":
            assert rooms["pianist"] < rooms["studio"] < rooms["0"]
        else:
            assert rooms["3"] < rooms["1"] < rooms["classic"] < rooms["0"] < rooms["2"]
    # This also checks every binary, original preset order and control ID.
    assert read_bank(prepare(path, folder)) == data, name
    return True


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("instruments", nargs="+", type=Path)
    args = parser.parse_args()
    with TemporaryDirectory() as tmp:
        count = sum(check(p, Path(tmp)) for p in args.instruments)
        assert count, "No adjustable factory instruments supplied"
        print(f"{count} calibrated banks passed")
