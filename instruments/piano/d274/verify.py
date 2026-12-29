"""D274 regressions through Kotone's SDK check host, including restored state."""

import argparse
import json
import sys
from itertools import product
from pathlib import Path
from tempfile import TemporaryDirectory

import numpy as np
from mido import Message

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tools"))
from bank import read_bank

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tests"))
from f308 import VST, make
from f308_bench import HOST, prepare, run


def attack_checks(render, preset, rate, full):
    # At B1 the contact used to depend on the device rate. In the treble,
    # interpolating the player's stereo transfer could invert a velocity step.
    keys = range(21, 109) if full else (21, 35, 60, 93, 104, 106, 108)
    velocities = (
        range(1, 128)
        if full
        else (1, *range(37, 45), *range(92, 95), *range(119, 123), 127)
    )
    frames = round(rate * 0.19)
    count = 0
    smallest, worst_mono = np.inf, 0
    # Keep each host output under 100 MB, including at 96 kHz.
    for start in range(0, len(keys), 5):
        group = keys[start : start + 5]
        events = []
        for key in group:
            for v in velocities:
                events.append(
                    Message(
                        "note_on",
                        time=len(events) * frames / rate,
                        note=key,
                        velocity=v,
                    )
                )
        x = render(
            preset, (events, len(events) * frames / rate), rate, rate // 100, frames
        )
        x = x.reshape(2, len(group), len(velocities), frames)
        if np.abs(x).max() >= 1:
            raise ValueError(f"Peak at or above full scale for {group}, {rate} Hz")
        body = x[..., round(rate * 0.020) : round(rate * 0.180)].astype(float)
        power = np.mean(body**2, axis=(0, -1))
        mono = np.mean(body.mean(0) ** 2, axis=-1)
        if power.min() < 1e-11 or mono.min() <= 0:
            raise ValueError(f"Silent attack for {group}, {rate} Hz")
        steps = 10 * np.log10(power[:, 1:] / power[:, :-1])
        if steps.min() <= 0:
            i, j = np.unravel_index(steps.argmin(), steps.shape)
            raise ValueError(
                f"Reversal at {rate} Hz, preset {preset}, key {group[i]}, "
                f"velocities {velocities[j]} to {velocities[j + 1]} ({steps[i, j]:.4f} dB)"
            )
        smallest = min(smallest, steps.min())
        worst_mono = max(worst_mono, (10 * np.log10(power / mono)).max())
        count += len(events)
    print(
        f"Preset {preset}, {rate} Hz, {count} attacks, minimum step {smallest:.4f} dB, "
        f"largest mono loss {worst_mono:.3f} dB",
        flush=True,
    )
    if worst_mono > 6:
        raise ValueError("Folding to mono loses more than 6 dB on an isolated attack")


def phrase(depth):
    events = [Message("control_change", time=0.01, control=64, value=depth)]
    for t, key, velocity in [
        (0.04, 35, 99),
        (0.11, 59, 78),
        (0.17, 66, 54),
        (0.21, 74, 61),
    ]:
        events.append(Message("note_on", time=t, note=key, velocity=velocity))
        events.append(Message("note_off", time=t + 0.18, note=key, velocity=0))
    events.append(Message("control_change", time=1.6, control=64, value=0))
    return sorted(events, key=lambda e: e.time), 2.4


def voicing_checks(render, program):
    # Three separated notes in each of the exposed regions. Reset between
    # strikes so that the previous key's tail cannot mask a control failure.
    rate = 48000
    duration = 1.2
    frames = round(rate * duration)

    def strikes(keys, edit=None):
        events = []
        for i, k in enumerate(keys):
            t = duration * i
            events.append(Message("note_on", note=k, velocity=95, time=t))
            events.append(Message("note_off", note=k, time=t + 0.56))
        y = render(program, (events, len(keys) * duration), reset=frames, edit=edit)
        return y.reshape(2, len(keys), frames).astype(float)

    def energy(x, start, end, lo, hi):
        window = x[..., round(start * rate) : round(end * rate)]
        fft = np.fft.rfft(window * np.hanning(window.shape[-1]))
        f = np.fft.rfftfreq(window.shape[-1], 1 / rate)
        power = np.sum(np.abs(fft[..., (f >= lo) & (f < hi)]) ** 2, axis=(0, 2))
        return 10 * np.log10(np.maximum(1e-25, power))

    singing = (60, 67, 72)
    bright = strikes(singing)
    plain = strikes(singing, {"edge": 0})
    delta = energy(bright, 0.003, 0.022, 1600, 3900) - energy(
        plain, 0.003, 0.022, 1600, 3900
    )
    if not np.median(delta) > 0.35:
        raise ValueError(f"Missing pitched attack {delta}")
    # Profile changes should be audible at the strike and then subside.
    # Turning the rail off must neutralize all profiles.
    no_rail = strikes(singing, {"keybed": 0, "attack": 0})
    off = strikes(singing, {"keybed": 0, "attack": 3})
    np.testing.assert_allclose(no_rail, off, rtol=0, atol=2e-6)
    profiles = [strikes(singing, {"attack": n}) for n in (0, 1, 1.5, 2, 3)]
    early = slice(round(0.003 * rate), round(0.034 * rate))
    late = slice(round(0.20 * rate), round(0.48 * rate))
    base = np.linalg.norm(no_rail[..., early])
    distance = [
        np.linalg.norm((a - b)[..., early]) / base
        for a, b in zip(profiles, profiles[1:])
    ]
    diff = profiles[0] - profiles[-1]
    if min(distance) < 0.001 or np.linalg.norm(diff[..., early]) < 0.04 * base:
        raise ValueError(f"Missing keybed response {distance}")
    if np.linalg.norm(diff[..., late]) > 0.1 * np.linalg.norm(diff[..., early]):
        raise ValueError("Keybed projection persists into the held note")
    print("Attack profile differences", np.round(distance, 4))
    muted = strikes(singing, {"bloom": 0})
    window = slice(round(0.23 * rate), round(0.51 * rate))
    residual = np.linalg.norm((bright - muted)[..., window])
    if not residual > 0.01 * np.linalg.norm(bright[..., window]):
        raise ValueError("String bloom has no effect while a note is held")
    bass = (24, 29, 33)
    a = strikes(bass)
    b = strikes(bass, {"cushion": 0})
    stopped = energy(a, 0.64, 0.88, 1850, 5100) - energy(b, 0.64, 0.88, 1850, 5100)
    print("Attack and bass release changes (dB)", np.round(delta, 2), np.round(stopped, 2))
    if not np.median(stopped) < -0.5:
        raise ValueError("Insufficient upper partial loss under the bass damper")


def forte_checks(render, program):
    """Isolate the strike. Compare colour relative to the body, not peak gain."""
    rate = 48000
    frames = rate // 4
    keys = (35, 47, 54, 61, 66, 81, 99)
    velocities = (40, 68, 98, 121, 127)
    events = [
        Message("note_on", note=k, velocity=v, time=i * frames / rate)
        for i, (k, v) in enumerate(product(keys, velocities))
    ]

    def strikes(amount):
        y = render(
            program,
            (events, len(events) * frames / rate),
            rate,
            block=480,
            reset=frames,
            edit={"forte": amount},
        )
        return y.reshape(2, len(keys), len(velocities), frames).astype(float)

    original, middle, soft = (strikes(amount) for amount in (0, 50, 100))
    for x in (middle, soft):
        np.testing.assert_array_equal(x[:, :, :2], original[:, :, :2])

    def upper(x, level, start, end):
        # The band is well above the fundamentals of these five keys.
        y = x[:, :5, -2:, start:end]
        power = abs(np.fft.rfft(y * np.hanning(y.shape[-1]))) ** 2
        f = np.fft.rfftfreq(y.shape[-1], 1 / rate)
        high = power[..., (f >= 2300) & (f < 6000)].sum(axis=(0, -1))
        return 10 * np.log10(high / level[:5, -2:])

    levels, attacks, held = [], [], []
    for x in (original, middle, soft):
        body = x[..., 960:8640]  # 20–180 ms
        level = np.mean(body**2, axis=(0, -1))
        if not np.all(np.diff(level, axis=1) > 0):
            raise ValueError("Forte softness reversed the dynamic response")
        levels.append(10 * np.log10(level))
        attacks.append(upper(x, level, 0, 960))
        held.append(upper(x, level, 3840, 8640))
    change = np.median(np.diff(attacks, axis=0), axis=(1, 2))
    if not np.all(change < -1.0):
        raise ValueError(f"Missing high-velocity colour change {change}")
    # A static treble cut could pass the attack test and dull the entire note.
    ring = np.median(held[2] - held[0])
    if ring < -3 or ring - np.median(attacks[2] - attacks[0]) < 2:
        raise ValueError(f"Lost sustained harmonics at full softness ({ring:.2f} dB)")
    if np.max(np.abs(levels[2][:, -2:] - levels[0][:, -2:])) > 2:
        raise ValueError("Forte softness attenuated too much of the note")
    print(
        "Forte softness, attack steps and held change (dB)",
        np.round(change, 2),
        round(ring, 2),
    )


def repetition_checks(render, program):
    # Sweep the arrival phase. A single inter-onset interval can miss a
    # deep cancellation between the previous course and a fresh strike.
    rate, frames = 48000, 12000
    events, offsets = [], []
    for key, pedal, gap in product(
        (79, 84, 87, 91, 92, 93, 94, 98, 102), (0, 127), np.linspace(.067, .155, 16)
    ):
        t = len(offsets) * frames / rate
        events.extend([
            Message("control_change", time=t, control=64, value=pedal),
            Message("note_on", time=t, note=key, velocity=63),
            Message("note_off", time=t + .86 * gap, note=key, velocity=0),
            Message("note_on", time=t + gap, note=key, velocity=63),
        ])
        offsets.append(round(gap * rate))
    x = render(program, (events, len(offsets) * frames / rate), rate, 480, frames)
    x = x.reshape(2, len(offsets), frames).astype(float)
    first = x[:, :, 240:1680]
    second = np.stack([x[:, j, i + 240:i + 1680] for j, i in enumerate(offsets)], 1)
    delta = 10 * np.log10(
        np.mean(second**2, axis=(0, 2)) / np.mean(first**2, axis=(0, 2))
    )
    if not np.isfinite(delta).all() or delta.min() < -3.0:
        raise ValueError(f"Suppressed repeated treble strike ({delta.min():.2f} dB)")
    print("Repeated treble attacks, minimum second/first (dB)", round(delta.min(), 2))


def release_checks(render, program):
    # Follow the sound after a short unpedalled strike across the damper
    # break. A deep null followed by a swell can sound like a second note.
    keys = range(79, 92)
    events = []
    for i, key in enumerate(keys):
        events.append(Message("note_on", time=i, note=key, velocity=71))
        events.append(Message("note_off", time=i + 0.11, note=key, velocity=0))
    x = render(program, (events, len(keys)), 48000, 480, 48000)
    blocks = x.reshape(2, len(keys), 100, 480).astype(float)
    power = np.mean(blocks**2, axis=(0, 3))
    # Thirty-millisecond power windows, spaced ten milliseconds apart.
    smooth = (power[:, :-2] + power[:, 1:-1] + power[:, 2:]) / 3
    db = 10 * np.log10(smooth + 1e-16)
    tail = db[:, 10:55]
    rise = np.maximum.accumulate(tail[:, ::-1], axis=1)[:, ::-1] - tail
    # Check that a flat, prematurely muted tail cannot pass the swell test.
    level = db[:, 23:33].mean(axis=1) - db[:, :8].mean(axis=1)
    if not np.isfinite(db).all() or rise.max() > 4 or level.min() < -24:
        raise ValueError(f"Uneven treble release, {rise.max():.2f} dB rise, "
                         f"{level.min():.2f} dB minimum level")
    print("Short treble release, maximum recovery (dB)", round(rise.max(), 2))


def check(args, folder):
    states = {}

    def render(program, score, rate=48000, block=256, reset=0, bank=args.bank, edit=None):
        key = bank, program, tuple(sorted((edit or {}).items()))
        if key not in states:
            state = folder / f"program-{len(states)}.state"
            prepare(state, make(bank, program, overrides=edit, vst=args.vst))
            states[key] = state
        return run(
            args.host,
            args.vst,
            states[key],
            folder / "audio.f32",
            score,
            rate,
            block,
            1,
            reset=reset,
        )[1]

    data = read_bank(args.bank)
    names = [p["id"] for p in data["presets"]]
    if names != ["studio", "0", "pianist"] or data["defaultPreset"] != "studio":
        raise ValueError("Expected Studio, Recital and At the keys, in that order")
    studio, recital, player = range(len(names))
    retired = json.loads(Path(__file__).with_name("retired-presets.json").read_bytes())
    programs = data["presets"] + retired
    recall = {p["id"]: {"definition": 0} | p["values"] for p in programs}
    if len(recall) != len(programs) or len(retired) != 11:
        raise ValueError("Missing or duplicate D274 settings")
    if list(data["modules"]) != ["resonance_d274"] or any(
        p["structure"] != "resonance_d274" for p in programs
    ):
        raise ValueError("D274 presets must use the same instrument")
    if {c["id"]: c["default"] for c in data["controls"]} != recall["studio"]:
        raise ValueError("Panel defaults do not match Studio")
    for program in (studio, recital, player):
        for rate in (44100, 48000, 96000):
            attack_checks(render, program, rate, args.full)

    def tail(program, depth):
        x = render(program, phrase(depth))[:, 48000:72000]
        return 10 * np.log10(np.mean(x.astype(float) ** 2))

    levels = [tail(player, v) for v in (0, 52, 70, 127)]
    if not np.all(np.diff(levels) > 0):
        raise ValueError(f"Pedal depth out of order at the keys {levels}")
    for program in (studio, recital):
        if tail(program, 64) - tail(program, 63) < 6:
            raise ValueError(f"Preset {program} did not sustain at CC64 value 64")
    print("Continuous pedal tail (dBFS)", np.round(levels, 2))
    # The first fractional lift should not clear the felt's contact history.
    # CC64 at 34 and 35 straddles the lower edge of Half pedal = 0.46.
    edge = []
    for depth in (34, 35, 36):
        events = [
            Message("note_on", time=0.03708333, note=60, velocity=80),
            Message("control_change", time=0.23841667, control=64, value=depth),
            Message("note_off", time=0.35341667, note=60, velocity=0),
        ]
        x = render(player, (events, 1.4))
        y = x[:, 32640:43680]  # 680 to 910 ms at 48 kHz.
        edge.append(10 * np.log10(np.mean(y.astype(float) ** 2)))
    print("First partial pedal steps (dBFS)", np.round(edge, 2))
    if not np.all(np.diff(edge) > 0):
        raise ValueError(f"Discontinuity at the start of half pedaling {edge}")
    controls = [c["id"] for c in data["controls"]]
    if controls[31:34] != ["edge", "bloom", "cushion"]:
        raise ValueError("Unexpected D274 control order")
    if controls[34:36] != ["keybed", "attack"]:
        raise ValueError("Unexpected keybed control order")
    if controls[36:] != ["forte", "definition"]:
        raise ValueError("Unexpected forte or articulation control order")
    common = {"keybed": 1, "attack": 1, "forte": 65, "definition": 100}
    for i, preset in enumerate(data["presets"]):
        if not common.items() <= preset["values"].items():
            raise ValueError(f"Unexpected hammer settings for {preset['name']}")
        # The program selector must do only what setting the controls does.
        if i != studio:
            np.testing.assert_array_equal(
                render(i, phrase(127)), render(studio, phrase(127), edit=preset["values"])
            )
        forte_checks(render, i)
        repetition_checks(render, i)
        release_checks(render, i)
    if any(p["values"]["forte"] != 0 for p in retired):
        raise ValueError("Retired settings must retain their original attacks")
    neutral = dict.fromkeys(controls[31:], 0.0)
    for preset, archived in (
        (recital, "stage-20261225"),
        (player, "keys-20261225"),
    ):
        x = render(
            preset, phrase(127), edit=neutral | {"width": recall[archived]["width"]}
        )
        y = render(studio, phrase(127), edit=recall[archived])
        np.testing.assert_allclose(x, y, rtol=0, atol=2e-6)
    voicing_checks(render, recital)
    if args.previous:
        old = read_bank(args.previous)
        ids = [c["id"] for c in old["controls"]]
        if len(ids) not in (27, 31, 34, 36, 37) or ids != controls[: len(ids)]:
            raise ValueError("Unexpected legacy D274 control order")
        if data["instrumentId"] != old["instrumentId"]:
            raise ValueError("Instrument ID changed")
        archived = (
            {"0": "resonance"}
            if len(ids) == 27
            else (
                {"0": "stage-20261225", "pianist": "keys-20261225"}
                if len(ids) == 31
                else {"0": "0", "pianist": "pianist"}
            )
        )
        for before, preset in enumerate(old["presets"]):
            new_id = archived.get(preset["id"], preset["id"])
            values = recall[new_id]
            # Recall the previous listening position and attack profile.
            if new_id in names:
                old_width = {"studio": 0.97, "0": 0.914, "pianist": 0.945}
                values = values | {"width": old_width[new_id], "attack": 2.0}
            if not preset["values"].items() <= values.items():
                raise ValueError(f"Changed legacy settings for {new_id}")
            if preset["id"] not in (*archived, "classic", "studio") and not args.full:
                continue
            for rate in (44100, 48000, 96000):
                a = render(before, phrase(127), rate, bank=args.previous)
                # Character presets 1..7 use the 31-slot voicing. Recreating
                # older states requires neutral values for all subsequent slots.
                overrides = dict.fromkeys(controls[len(ids):], 0.0)
                b = render(studio, phrase(127), rate, edit=values | overrides)
                np.testing.assert_allclose(a, b, rtol=0, atol=2e-6)
            print("Legacy preset passed", new_id)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("bank", type=Path)
    parser.add_argument("--vst", type=Path, default=VST)
    parser.add_argument("--host", type=Path, default=HOST)
    parser.add_argument(
        "--previous", type=Path, help="27-, 31-, 34-, 36- or 37-control D274.kotone"
    )
    parser.add_argument(
        "--full", action="store_true", help="all 88 keys and 127 velocities"
    )
    options = parser.parse_args()
    with TemporaryDirectory(prefix="kotone-d274-") as tmp:
        check(options, Path(tmp))
