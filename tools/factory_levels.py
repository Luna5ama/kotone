"""Final, preset-specific gain for the desktop factory library."""

import json
from pathlib import Path

OUTPUT_DB = json.loads(Path(__file__).with_name("factory_levels.json").read_text())


def apply_levels(bank):
    levels = OUTPUT_DB.get(bank["instrumentId"], {})
    for preset in bank["presets"]:
        if preset["id"] in levels:
            preset["outputGainDb"] = levels[preset["id"]]
        if "rack" in preset:
            preset["rack"].pop("protect", None)
    return bank
