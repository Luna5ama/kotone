"""Optional short, pitched voices. Reuse the Aurora DSP, with only Pluck open."""

from copy import deepcopy
from dataclasses import replace

from voicings import PRESETS

# Wave, ID, name, Decay ms, Tone dB, Spread %, Scoop st, Pick ms, release ms,
# delay mix, reverb mix and wet/dry gain difference.
# fmt: off
PATCHES = (
    ( 7, "dew",    "晨露  Dew",    197, -0.8, 108,  0.84, 2.6, 345, 16, 27, 2.9),
    (10, "reed",   "空竹  Reed",   184, -1.9,  76, -0.64, 5.1, 308, 13, 24, 2.6),
    ( 9, "amber",  "琥珀  Amber",  208, -3.8,  89,  0.42, 4.7, 331, 12, 20, 2.4),
    (11, "spark",  "银星  Spark",  175, -3.7,  89,  1.10, 3.1, 256, 10, 19, 2.0),
    ( 4, "chime",  "风铃  Chime",  207,  0.5, 122,  0.22, 3.1, 441, 18, 29, 3.2),
    ( 3, "velvet", "丝雨  Velvet", 224, -4.1, 103, -0.27, 4.1, 519, 17, 32, 3.3),
)
# fmt: on


def separate(bank, rack):
    originals = bank["presets"]
    bank["instrumentId"] += ".plucks"
    bank["name"] = "极光  Aurora • Plucks"
    bank["defaultPreset"] = PATCHES[0][1]
    bank["presets"] = []
    for index, patch in enumerate(PATCHES, 1):
        wave, key, label, decay, tone, width, bend, rise, fade, echo, room, trim = patch
        preset = deepcopy(originals[wave - 1])
        preset.pop("outputGainDb", None)
        preset.update(id=key, name=f"{index:02d}  {label}")
        preset["values"].update(
            core=0,
            unison=0,
            upper=0,
            lower=0,
            strike=0,
            noise=0,
            width=100,
            fade=fade,
            kick=0,
            motion=0,
            air=0,
            pluck=100,
            pluckDecay=decay,
            pluckTone=tone,
            pluckWidth=width,
            pluckBend=bend,
            pluckRise=rise,
        )
        lead = PRESETS[wave - 1]
        space = replace(
            lead,
            voice=(0, 0, 0),
            drive=(),
            echo=(lead.echo[0], echo, *lead.echo[2:]),
            room=(room, *lead.room[1:]),
            space_trim=trim,
        )
        preset["rack"] = rack(space)
        bank["presets"].append(preset)
    return bank
