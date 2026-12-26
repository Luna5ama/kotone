"""D274 regressions through Kotone's SDK check host, including restored state."""

import argparse
import json
import sys
from pathlib import Path
from tempfile import TemporaryDirectory

import numpy as np
from mido import Message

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


def check(args, folder):
    states = {}

    def render(program, score, rate=48000, block=256, reset=0, bank=args.bank):
        if (bank, program) not in states:
            state = folder / f"program-{len(states)}.state"
            prepare(state, make(bank, program, vst=args.vst))
            states[bank, program] = state
        return run(
            args.host,
            args.vst,
            states[bank, program],
            folder / "audio.f32",
            score,
            rate,
            block,
            1,
            reset=reset,
        )[1]

    data = json.loads(args.bank.read_bytes())
    names = [p["id"] for p in data["presets"]]
    recital, player = names.index("0"), names.index("pianist")
    if data["defaultPreset"] != "0":
        raise ValueError("Recital is no longer the default")
    for program in (recital, player):
        for rate in (44100, 48000, 96000):
            attack_checks(render, program, rate, args.full)

    def tail(program, depth):
        x = render(program, phrase(depth))[:, 48000:72000]
        return 10 * np.log10(np.mean(x.astype(float) ** 2))

    levels = [tail(player, v) for v in (0, 52, 70, 127)]
    if not np.all(np.diff(levels) > 0):
        raise ValueError(f"Pedal depth out of order at the keys {levels}")
    if tail(recital, 64) - tail(recital, 63) < 6:
        raise ValueError("Recital did not sustain at CC64 value 64")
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
    if args.previous:
        old = json.loads(args.previous.read_bytes())
        ids = [c["id"] for c in old["controls"]]
        if len(ids) != 27 or ids != [c["id"] for c in data["controls"][:27]]:
            raise ValueError("Expected the original 27 control slots in order")
        if data["instrumentId"] != old["instrumentId"]:
            raise ValueError("Instrument ID changed")
        for old_id, new_id in (("0", "resonance"), ("classic", "classic")):
            before = [p["id"] for p in old["presets"]].index(old_id)
            for rate in (44100, 48000, 96000):
                a = render(before, phrase(127), rate, bank=args.previous)
                b = render(names.index(new_id), phrase(127), rate)
                np.testing.assert_allclose(a, b, rtol=0, atol=2e-6)
            print("Legacy preset passed", new_id)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("bank", type=Path)
    parser.add_argument("--vst", type=Path, default=VST)
    parser.add_argument("--host", type=Path, default=HOST)
    parser.add_argument("--previous", type=Path, help="2026-12-13 D274.kotone")
    parser.add_argument(
        "--full", action="store_true", help="all 88 keys and 127 velocities"
    )
    options = parser.parse_args()
    with TemporaryDirectory(prefix="kotone-d274-") as tmp:
        check(options, Path(tmp))
