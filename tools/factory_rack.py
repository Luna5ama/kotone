"""Convert the voicing tables of freshly built dry instruments to desktop racks.

Keep the original control order for ABI v1, including unused positions. Never
apply this to imported binaries that can still contain their own effects.
"""

import math

from arp import IDS

# Additive return, decay (s), pre-delay (ms), stereo return width (%).
# Leave the close microphones and the legacy board/rt slots untouched.
GRAND_ROOMS = {
    "F308 Model": {
        "0": (0.21, 1.75, 9, 116),  # Concert
        "1": (0.16, 1.50, 6, 110),  # Felt
        "2": (0.24, 1.90, 10, 120),  # Open lid
        "3": (0.10, 1.10, 5, 100),  # Stage
        "classic": (0.18, 1.60, 8, 112),
    },
    "D274": {
        "studio": (0.20, 1.60, 8, 120),
        "0": (0.25, 1.85, 11, 124),  # Recital
        "pianist": (0.18, 1.45, 6, 114),
    },
}


def configure(data, name):
    data["dsp"]["factoryRack"] = name
    retired = set()
    for preset in data["presets"]:
        values = preset["values"]
        params, enabled = {}, {}
        rack = {"params": params, "enabled": enabled}
        gain = 1.0

        def take(key):
            retired.add(key)
            return values[key]

        def mix(effect, key, wet, dry=1):
            # The old sends were additive. Match the dry/wet ratio with
            # a crossfade and compensate the input level of linear stages.
            nonlocal gain
            enabled[effect] = wet > 0
            if wet > 0:  # A bypassed slot still needs a usable mix when enabled.
                params[key] = round(100 * wet / (dry + wet), 4)
            gain *= dry + wet

        def room(wet, tail, size, pre, low, damp, dry=1):
            mix("reverb", "verbMix", wet, dry)
            params.update(
                tail=round(tail, 4), room=size, pre=pre, verbLow=low, damp=damp
            )

        def delay(wet, division, feedback, low, high):
            mix("delay", "echoMix", wet)
            params.update(
                division=division,
                feedback=feedback,
                ping=0,
                echoLow=low,
                echoHigh=high,
                wow=0,
            )

        if name == "Scatter":
            params.update({key: take(key) for key in IDS})
            chorus, fat, curve, cutoff = map(take, ("chorus", "fat", "curve", "cutoff"))
            rack["order"] = ["chorus", "drive", "eq", "delay", "reverb"]
            enabled.update(
                chorus=bool(chorus), drive=bool(fat), eq=bool(curve) or cutoff < 20000
            )
            params.update(
                chRate=0.608,
                chDelay=5.1,
                depth=1.7,
                width=90,
                voices=2,
                chFeed=0,
                chMix=round(200 * chorus / (100 + chorus), 4),
                shape=5,
                drive=round(0.9 + 0.39 * fat, 3),
                # Chord mode sums the held keys before the shared shaper.
                trim=-20.25 if params["mode"] == 7 else -17,
                lowCut=64,
                highCut=20000,
                tone=20000,
                dirtMix=100,
                eq1Freq=310.8 if curve else 20,
                eq1Q=1.136,
                eq2Freq=1493.9,
                eq2Gain=2.13 * curve / 100,
                eq2Q=1.099,
                eq3Freq=3596.7,
                eq3Gain=-3.12 * curve / 100,
                eq3Q=1,
                eq4Freq=16846,
                eq4Gain=0.35 * curve / 100,
                eq4Q=1,
                eq6Freq=cutoff,
            )
            gain = (1 + 0.01 * chorus) * (1 if fat else 1.25)
        elif name == "Edge":
            delay(take("echo"), 7, 27, 35, 20000)
        elif name == "Ricochet":
            params.update(voice=2 if take("10") else 0, glide=take("11"))
            delay(take("8"), 6, 34, 140, 5800)
            room(0.48 * take("7"), 1.65, 72, 8, 200, 6200)
        elif name in ("LumeGrove", "LumeReed", "Luce-Violin"):
            rate, tail, size = {
                "LumeGrove": (0.29, 2.1, 84),
                "LumeReed": (0.47, 1.65, 63),
                "Luce-Violin": (0.38, 1.23, 88),
            }[name]
            mix("chorus", "chMix", 0.003 * take("ensemble"))
            params.update(
                chRate=rate, chDelay=10, depth=2, width=115, voices=3, chFeed=0
            )
            space = take("space" if name == "Luce-Violin" else "room")
            mix_scale = 0.006 if name == "LumeReed" else 0.0044
            room(mix_scale * space, tail, size, 5, 190, 5900)
        elif name == "Holler":
            delay(0.0082 * take("echo"), 7, 0, 210, 1880)
            params["verbWidth"] = 48
            wet = 0.01 * take("space")
            # Match the old call after narrowing the stereo return.
            gain *= 1 + 0.2 * wet
            room(
                0.85 * wet,
                0.52 + 0.0401 * take("tail"),
                97,
                14,
                175,
                5200,
                1 - 0.16 * wet,
            )
        elif name == "Aeria":
            room(0.007 * take("space"), 3.2, 98, 16, 185, 5700)
        elif name == "Tutti":
            room(0.005 * take("hall"), 1.22, 82, 8, 145, 6300)
        elif name == "Ebon":
            room(0.003 * take("case"), 0.24, 32, 0, 310, 4400)
        elif name in GRAND_ROOMS:
            wet = 0.5 * take("board")
            tail = take("rt") if name == "D274" else 1.1
            # Keep the original send for single-mic measurement builds.
            if "perspective" in values or data["defaultPreset"] == "studio":
                wet, tail, pre, width = GRAND_ROOMS[name][preset["id"]]
                params["verbWidth"] = width
                room(wet, tail, 86, pre, 135, 5100)
            else:
                room(wet, tail, 86, 0, 65, 5100)
        else:
            raise ValueError(name)
        if gain != 1:
            params["level"] = round(20 * math.log10(gain), 4)
        preset["rack"] = rack

    for control in data["controls"]:
        if control["id"] in retired:
            control["retired"] = True
    return data
