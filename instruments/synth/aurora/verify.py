"""Offline tests on a packed Aurora bank through the installed Kotone VST3."""

import argparse
import json
import sys
from copy import deepcopy
from hashlib import sha256
from math import log2
from pathlib import Path

import numpy as np
from mido import Message
from pedalboard import load_plugin
from perform import KEYS, PARTS, RATE, db, level, render, setup
from scipy.signal import resample_poly
from voicings import PRESETS

from plucks import PATCHES

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tools"))
from bank import read_bank, read_state
from check_loudness import CHANNEL_DB, TARGET_LUFS


def require(ok, description):
    if not ok:
        raise RuntimeError(description)


def note(key, start, length, velocity=100):
    return [
        Message("note_on", note=key, velocity=velocity, time=start),
        Message("note_off", note=key, velocity=0, time=start + length),
    ]


def ordered(events):
    return sorted(events, key=lambda e: (e.time, e.type == "note_on"))


def rms(y):
    return np.sqrt(np.mean(y.astype(float) ** 2))


def relative(y, ref):
    return db(rms(y) / max(1.0e-14, rms(ref)))


def gain(y, decibels):
    return y.astype(float) * 10 ** (decibels / 20)


def peak(y):
    return db(np.max(np.abs(y)))


def true_peak(y):
    # Fourfold windowed-sinc estimate, prior to any DAW output attenuation.
    return peak(resample_poly(y, 4, 1, axis=0, window=("kaiser", 9)))


def zone(y, a, b):
    return y[round(RATE * a) : round(RATE * b)]


def detuning(y, key):
    z = y.mean(1)
    f = 440 * 2 ** ((key - 69) / 12)
    mag = np.abs(np.fft.rfft(np.hanning(len(z)) * z, n=131072))
    grid = np.fft.rfftfreq(131072, 1 / RATE)
    index = np.argmax(mag * (grid > f * 0.82) * (grid < f * 1.22))
    require(index > 0 and mag[index] > 0.1, "Pitch probe is silent")
    return 1200 * log2(grid[index] / f)


def isolate(bank, index, **values):
    # Low-level, polyphonic signal path to measure the oscillator groups alone.
    cfg = deepcopy(bank)
    p = cfg["presets"][index]
    p["rack"] = {"enabled": {}, "routes": [], "params": {"voice": 0}}
    p["outputGainDb"] = -17.0
    p["values"].update(values)
    return cfg


def levels(host, bank, index, direct):
    y = render(host, bank, index, note(60, 0, 2), 3.0)
    metrics = {
        "plugin_lufs": level(y),
        "channel_lufs": level(gain(y, CHANNEL_DB)),
        "peak_dbfs": peak(y),
        "true_peak_dbtp": true_peak(y),
    }
    err = (
        metrics["plugin_lufs"] + 20 if direct else metrics["channel_lufs"] - TARGET_LUFS
    )
    limit = 1 if direct else 2
    require(
        abs(err) <= limit and metrics["true_peak_dbtp"] + (0 if direct else CHANNEL_DB) < 0,
        f"Level {index + 1} {metrics}",
    )
    return metrics


def recall(host, other, bank, index):
    # A held-out short accent, a connected interval and a detached answer.
    key = KEYS[index]
    phrase = ordered(
        note(key - 4, 0.075, 0.149, 82)
        + note(key + 1, 0.291, 0.224, 111)
        + note(key, 0.478, 0.178, 92)
        + note(key + 3, 0.855, 0.273, 74)
    )
    y = render(host, bank, index, phrase, 2.0, block=128)
    state = host.preset_data
    other.preset_data = state
    restored = read_state(other.preset_data[52:-48])
    require(
        restored["preset"] == index
        and restored["pack"]["instrumentId"] == bank["instrumentId"],
        f"Wrong restored preset {index + 1}",
    )
    z = other(phrase, duration=2.0, sample_rate=RATE, buffer_size=128).T.copy()
    error = relative(y - z, y)
    require(error < -85 and rms(z) > 0.0001, f"Recall {index + 1}: {error}")
    return {
        "recall_dbr": error,
        "phrase_true_peak_dbtp": true_peak(z),
        "mono_db": relative(z.mean(1), z),
    }


def space(host, bank, index):
    seq = note(KEYS[index], 0, 0.228)
    errors = []
    tails = []
    for amount in (0, 100):
        y = render(host, setup(bank, index, space=amount), index, seq, 2.0)
        tails.append(relative(zone(y, 0.71, 1.87), zone(y, 0.0, 0.21)))
        cfg = deepcopy(bank)
        rack = cfg["presets"][index]["rack"]
        if not amount:
            rack["enabled"].update(delay=False, reverb=False)
            route = next(r for r in rack["routes"] if r["to"] == "level")
            rack["params"]["level"] = route["offset"] * 72
        rack["routes"] = []
        z = render(host, cfg, index, seq, 2.0)
        errors.append(relative(y - z, z))
    require(max(errors) < -80, f"Space routing {index + 1}: {errors}")
    require(tails[0] < -64 and tails[1] > -58, f"Space tail {index + 1}: {tails}")
    return {"space_error_dbr": errors, "dry_wet_tail_dbr": tails}


def layers(host, bank, index):
    tones = note(KEYS[index], 0.021, 0.186, 108) + note(
        KEYS[index] - 2, 0.232, 0.188, 84
    )
    muted = dict.fromkeys(PARTS, 0)
    active = {k: max(30, bank["presets"][index]["values"][k]) for k in PARTS}

    def synth(values):
        return render(host, isolate(bank, index, **values), index, tones, 0.688).astype(
            float
        )

    total = synth(active)
    mix = np.zeros_like(total)
    for key in PARTS:
        stem = synth(muted | {key: active[key]})
        require(rms(stem) > 1.0e-7, f"Silent layer {index + 1} {key}")
        mix += stem
    null = relative(mix - total, total)
    folded = synth(dict(active, width=0))
    require(null < -93, f"Layers {index + 1}: {null}")
    require(
        peak(synth(muted)) < -120 and peak(folded[:, 0] - folded[:, 1]) < -120,
        f"Layer mute or Width {index + 1}",
    )
    return null


def string_response(host, bank, index):
    """Force an isolated note even when the pluck is optional in this preset."""
    opts = dict.fromkeys(PARTS, 0)
    opts.update(
        pluck=100,
        pluckDecay=100,
        pluckBend=0,
        pluckRise=2,
        pluckTone=0,
        motion=0,
        kick=0,
        width=100,
    )
    seq = note(69, 0, 0.73)

    def pluck(**changes):
        return render(host, isolate(bank, index, **(opts | changes)), index, seq, 1.0)

    y = pluck()
    early = zone(y, 0.005, 0.034)
    body = zone(y, 0.047, 0.091)
    tail = zone(y, 0.26, 0.32)
    drop = relative(tail, early)
    held = relative(body, early)
    require(
        -44 < drop < -14 and -19 < held < 0, f"Pluck decay {index + 1}: {drop}, {held}"
    )
    longer = pluck(pluckDecay=210)
    require(relative(zone(longer, 0.26, 0.32), tail) > 8, "Pluck decay knob")
    muted = pluck(pluck=0)
    require(peak(muted) < -120, "Pluck mute")
    for setting in (
        {"pluckTone": -13},
        {"pluckBend": 1.5},
        {"pluckRise": 13},
        {"pluckWidth": 0},
    ):
        altered = pluck(**setting)
        require(
            relative(zone(altered - y, 0, 0.040), early) > -31,
            f"Pluck knob {index + 1}: {setting}",
        )
    return {"pluck_body_dbr": held, "pluck_tail_dbr": drop}


def velocity(host, bank, index):
    # Compare notes starting with the same oscillator phases.
    levels = []
    for value in (45, 100, 124):
        x = render(host, bank, index, note(KEYS[index], 0, 0.41, value), 0.625)
        levels.append(level(x))
    require(
        levels[0] + 3.0 < levels[1] and levels[1] + 0.3 < levels[2],
        f"Velocity curve {index + 1}: {levels}",
    )
    return levels


def control_tests(host, bank):
    muted = dict.fromkeys(PARTS, 0)
    test = muted | {"core": 100, "kick": 0, "fade": 65, "detune": 0, "motion": 0}
    clean = isolate(bank, 0, **test)
    seq = note(69, 0.0625, 1.14)
    bend = ordered(
        seq
        + [
            Message("pitchwheel", pitch=8191, time=0.31),
            Message("pitchwheel", pitch=-8192, time=0.727),
        ]
    )
    x = render(host, clean, 0, bend, 1.5, block=64)
    cents = [
        detuning(zone(x, a, b), 69)
        for a, b in ((0.105, 0.289), (0.39, 0.635), (0.815, 1.08))
    ]
    require(max(abs(np.asarray(cents) - [0, 200, -200])) < 6, f"Pitch bend {cents}")
    cc = Message("control_change", control=1, value=127, time=0.406)
    v = render(host, clean, 0, ordered(seq + [cc]), 1.5, block=64)
    plain = render(host, clean, 0, seq, 1.5, block=64)
    delta = relative(zone(v - plain, 0.54, 1.1), zone(plain, 0.54, 1.1))
    require(
        delta > -20 and peak(zone(v - plain, 0.062, 0.39)) < -88, f"Mod wheel {delta}"
    )
    sustained = []
    for index in (0, 2):
        cfg = deepcopy(bank)
        p = cfg["presets"][index]
        p["rack"].update(enabled={}, routes=[])
        p["values"].update(fade=71)
        pedal = [
            Message("control_change", control=64, value=value, time=t)
            for t, value in ((0.154, 127), (0.85, 0))
        ]
        y = render(
            host, cfg, index, ordered(note(69, 0.052, 0.19) + pedal), 1.35, block=64
        )
        held = relative(zone(y, 0.48, 0.799), zone(y, 0.1, 0.225))
        require(held > -22 and peak(y[-7200:]) < -84, f"Pedal on {index + 1}: {held}")
        sustained.append(held)
    return {"pitch_cents": cents, "wheel_delta_dbr": delta, "pedal_dbr": sustained}


def stress(host, bank):
    seq = []
    for n in range(85):
        seq += note(26 + (n * 31) % 82, 0.05 + 0.018 * n, 0.395, 57 + (41 * n) % 68)
    # Exceed the 16 voices and the oscillator key cache, then play after
    # every earlier note has finished. No release may remain stuck.
    seq = ordered(seq + note(63, 2.28, 0.175, 95))
    cfg = isolate(bank, 0, width=165, fade=97, lower=115, noise=55)
    y = render(host, cfg, 0, seq, 3.0, block=127)
    require(
        rms(zone(y, 2.31, 2.42)) > 0.001 and peak(zone(y, 2.82, 3.0)) < -105,
        "Voice stealing",
    )
    extremes = isolate(
        bank,
        0,
        air=12,
        detune=180,
        width=165,
        kick=6,
        noise=100,
        motion=240,
        lower=160,
        upper=160,
        rise=0.4,
        pluck=160,
        pluckTone=12,
        pluckBend=4,
        pluckDecay=360,
        pluckWidth=160,
        pluckRise=0.3,
    )
    high = ordered(
        [Message("pitchwheel", pitch=8191, time=0.025)]
        + note(127, 0.1, 0.09, 127)
        + note(112, 0.24, 0.15, 127)
        + note(65, 0.61, 0.22, 112)
    )
    checks = []
    for sr, block in ((22050, 64), (44100, 127), (48000, 128), (96000, 256)):
        z = render(host, extremes, 0, high, 1.5, rate=sr, block=block)
        require(
            rms(z[int(0.68 * sr) : int(0.78 * sr)]) > 0.001, f"Stopped rendering {sr}"
        )
        checks.append({"sample_rate": sr, "block": block, "peak_dbfs": peak(z)})
    return {"release_dbfs": peak(zone(y, 2.82, 3.0)), "extremes": checks}


def verify(vst, file, full):
    bank = read_bank(file, hex_strings=True)
    host = load_plugin(str(vst.resolve()))
    other = load_plugin(str(vst.resolve()))
    direct = bank["instrumentId"].endswith(".direct")
    kit = bank["instrumentId"].endswith(".plucks")
    ids = [p[1] for p in PATCHES] if kit else [p.ident for p in PRESETS]
    require([p["id"] for p in bank["presets"]] == ids, "Preset IDs")
    require(bank["defaultPreset"] == ids[0], "Default preset")
    report = {
        "sha256": sha256(file.read_bytes()).hexdigest(),
        "instrument": bank["instrumentId"],
        "rate": RATE,
        "velocity": 100,
        "key": 60,
        "hold": 2,
        "tail": 1,
        "channel_gain_db": CHANNEL_DB,
        "presets": [],
    }
    for i, p in enumerate(bank["presets"]):
        row = {"id": p["id"], "gain_db": p["outputGainDb"]}
        row.update(levels(host, bank, i, direct))
        row.update(recall(host, other, bank, i))
        if kit:
            require(row["phrase_true_peak_dbtp"] < 0, f"Pluck phrase peak {i + 1}")
        if full:
            row.update(space(host, bank, i))
            row.update(string_response(host, bank, i))
            row.update(
                layers_dbr=layers(host, bank, i), velocity_lufs=velocity(host, bank, i)
            )
        print(
            p["id"],
            round(row["plugin_lufs"], 3),
            round(row["true_peak_dbtp"], 2),
            flush=True,
        )
        report["presets"].append(row)
    if full:
        if not kit:
            report.update(controls=control_tests(host, bank))
        report.update(stress=stress(host, bank))
    return report


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("vst", type=Path)
    parser.add_argument("bank", type=Path)
    parser.add_argument("report", type=Path)
    parser.add_argument("--full", action="store_true")
    args = parser.parse_args()
    result = verify(args.vst, args.bank, args.full)
    args.report.parent.mkdir(parents=True, exist_ok=True)
    args.report.write_text(
        json.dumps(result, ensure_ascii=False, indent=2, allow_nan=False) + "\n",
        encoding="utf8",
    )
