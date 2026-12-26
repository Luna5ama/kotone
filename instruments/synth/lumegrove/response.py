"""Paired physical parameter and pedal probes using the Kotone VST3 output."""

import json
from argparse import ArgumentParser
from pathlib import Path

import audition as au
import numpy as np
from mido import Message

SR = 48000


def window(x, a, b):
    return x[:, round(SR * a) : round(SR * b)]


def top(x):
    # Power fraction above 3.54 times C4's fundamental, both channels.
    y = x * np.hanning(x.shape[1])
    power = np.sum(abs(np.fft.rfft(y, axis=1)) ** 2, axis=0)
    freq = np.fft.rfftfreq(x.shape[1], 1 / SR)
    return round(
        float(10 * np.log10(power[freq >= 3.54 * 261.625565].sum() / power.sum())), 3
    )


def main():
    cli = ArgumentParser(description=__doc__)
    cli.add_argument("instrument", type=Path)
    cli.add_argument("--root", type=Path, default=Path(__file__).resolve().parents[3])
    cli.add_argument("--out", type=Path, required=True)
    args = cli.parse_args()
    au.setup(args.root)
    d = args.out.resolve()
    doc = {}
    for k in (
        "choir",
        "root",
        "stroke",
        "bow",
        "ring",
        "lift",
        "room",
        "level",
        "harmonics",
        "ensemble",
    ):
        sounds = []
        for n in [0, 100]:
            knobs = {"room": 0, k: n}
            p = au.make(args.instrument, overrides=knobs)
            e = [
                Message("note_on", note=60, velocity=72, time=0),
                Message("note_off", note=60, velocity=0, time=1.5),
            ]
            # Use a block-aligned release so Pedalboard's boundary is exact.
            x = p(e, duration=2.5, sample_rate=SR, buffer_size=64)
            assert np.isfinite(x).all() and np.max(abs(x)) < 1
            sounds.append(x)
        a, b = sounds

        def metrics(x):
            if not np.any(x):
                return {"silent": True}
            return {
                "attack_upper_db": top(window(x, 0, 0.067)),
                "body_upper_db": top(window(x, 0.66, 0.86)),
                "body_rms_dbfs": au.db(au.rms(window(x, 0.66, 0.86))),
                "release_rms_dbfs": au.db(au.rms(window(x, 1.61, 1.72))),
            }

        doc[k] = {
            "zero": metrics(a),
            "full": metrics(b),
            "delta_rms_dbfs": au.db(au.rms(a - b)),
        }
        assert doc[k]["delta_rms_dbfs"] > -70
    # Ring varies the loss rate of both the modal strings and the bow.
    # Subtract the two late windows in dB, at a fixed key and touch.
    late = []
    for n in (0, 100):
        p = au.make(args.instrument, overrides={"room": 0, "ring": n})
        held = [Message("note_on", note=60, velocity=72, time=0)]
        x = p(held, duration=4, sample_rate=SR, buffer_size=64)
        late.append(au.db(au.rms(window(x, 3.4, 3.9))))
    doc["late_ring_dbfs"] = late
    assert late[1] > late[0] + 20
    assert doc["level"]["zero"]["silent"]
    # A separate host for exact CC64 timestamps. Reset DSP before each pair.
    d.mkdir(exist_ok=True, parents=True)
    p = au.make(args.instrument)
    state = d / "controls.state"
    au.prepare(state, p)
    e = []
    for i, delay in enumerate([None, 0.084, 0.030]):
        t = i * 2
        e.extend(
            [
                Message("control_change", control=64, value=127, time=t + 0.01),
                Message("note_on", note=55, velocity=90, time=t + 0.05),
                Message("note_off", note=55, velocity=0, time=t + 0.29),
                Message("control_change", control=64, value=0, time=t + 0.57),
            ]
        )
        if delay:
            e.append(
                Message("control_change", control=64, value=127, time=t + 0.57 + delay)
            )
        e.append(Message("control_change", control=64, value=0, time=t + 1.67))
    _, x = au.run(
        au.HOST, au.VST, state, d / "pedal.f32", (e, 6), SR, 128, 1, reset=SR * 2
    )
    doc["repedal_dbfs"] = {
        k: au.db(au.rms(window(x, 2 * i + 0.85, 2 * i + 1.11)))
        for i, k in enumerate(("off", "84ms", "30ms"))
    }
    assert (
        doc["repedal_dbfs"]["30ms"]
        > doc["repedal_dbfs"]["84ms"]
        > doc["repedal_dbfs"]["off"]
    )
    text = json.dumps(doc, indent=2)
    (d / "response.json").write_text(text, encoding="utf8")
    print(text)


if __name__ == "__main__":
    main()
