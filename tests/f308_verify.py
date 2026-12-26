"""Exercise the packaged instrument without any reference library or DAW.

For sample-offset CC tests, pass --native pointing to the host built by
f308_bench.py. All tests use the real VST3 component.
"""

import argparse
import json
import sys
from pathlib import Path
from types import SimpleNamespace

import f308_music as music
import numpy as np
from f308 import SR, VST, db, make, render, rms, single
from f308_bench import prepare, run
from mido import Message
from pedalboard import load_plugin

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from bank import read_bank

def require(ok, message):
    if not ok:
        raise AssertionError(message)


def segment(x, t0, t1, sr=SR):
    return x[:, round(t0 * sr) : round(t1 * sr)]


def loudness(x):
    return float(db(rms(x)))


def onset(x, sr):
    return float(1000 * np.argmax(np.max(abs(x), axis=0) > 0.035 * np.max(abs(x))) / sr)


def keyboard(p):
    levels = []
    for k in range(21, 109):
        values = []
        for v in (4, 64, 127):
            x = render(p, single(k, v, duration=0.195))
            values.append(loudness(segment(x, 0.02, 0.18)))
        require(values[0] < values[1] < values[2], f"Non-responsive key {k}: {values}")
        levels.append(values)
    spans = np.ptp(levels, axis=1)
    return {
        "keys": len(levels),
        "min_range_db": float(spans.min()),
        "median_range_db": float(np.median(spans)),
    }


def check_presets(path, vst, pack):
    shots = {}
    output = {}
    for idx, preset in enumerate(pack["presets"]):
        name = preset["name"]
        p = make(path, idx, vst=vst)
        test = single(60, 98, 0.75)
        original = render(p, test)
        restored = load_plugin(str(vst.resolve()))
        restored.preset_data = p.preset_data
        copy = render(restored, test)
        require(np.array_equal(original, copy), f"Preset {name} did not round-trip")
        require(
            all(not np.array_equal(original, x) for x in shots.values()),
            "Duplicate preset",
        )
        if "fourth" in preset["values"]:
            # Enter each slot with Concert's panel values. Preset index must
            # never secretly change the strings or load another instrument.
            defaults = pack["presets"][0]["values"]
            reference = render(make(path, idx, defaults, vst), test)
            require(
                np.array_equal(reference, shots.get("Concert", original)),
                f"Preset {name} uses a different model",
            )
        shots[name] = original
        output[name] = {"onset_ms": onset(original, SR), "level_db": loudness(original)}
    require(
        output["Stage"]["onset_ms"] + 2 < output["Concert"]["onset_ms"], "Stage travel"
    )
    return output


def sympathetic(make_with):
    dry = make_with(resonance=0)
    wet = make_with(resonance=1)
    result = {}
    for struck, held in [
        (48, None),
        (48, 60),
        (48, 61),
        (60, 48),
        (60, 49),
        (67, 48),
        (67, 49),
    ]:
        events = []
        if held:
            music.note(events, 0.08, held, 1, 2.65)
        music.note(events, 0.40, struck, 107, 0.19)
        a, b = [render(p, (music.sort(events), 3.2)) for p in (dry, wet)]
        if not held:
            require(
                np.max(abs(b - a)) < 1.0e-6, "A key excited its own secondary resonance"
            )
            continue
        delta = segment(b - a, 1.0, 2.2)
        spec = (
            abs(np.fft.rfft(delta * np.hanning(delta.shape[1]), n=4 * SR)) ** 2
        ).sum(0)
        result[f"{struck}-{held}"] = {
            "level_db": loudness(delta),
            "peak_hz": float(spec.argmax() / 4),
        }
    for struck, held, frequency in [(48, 60, 262), (60, 48, 262), (67, 48, 393)]:
        matching = result[f"{struck}-{held}"]
        adjacent = result[f"{struck}-{held + 1}"]
        require(abs(matching["peak_hz"] - frequency) < 2, "Incorrect resonant pitch")
        require(
            matching["level_db"] > adjacent["level_db"] + 8, "No selective resonance"
        )
    return result


def controls(make_with, p, pack):
    events = []
    music.note(events, 0.06, 60, 102, 0.46)
    note = events, 1.96
    normal = render(p, note)
    centered = render(make_with(width=0), note)
    require(np.array_equal(centered[0], centered[1]), "Width 0 should output mono")
    soft = render(make_with(soft=1), note)
    cc = Message("control_change", control=1, value=127, time=0)
    wheel = render(p, ([cc, *events], note[1]))
    require(np.max(abs(wheel - soft)) < 1.0e-6, "CC1 should operate the shift pedal")
    require(
        loudness(soft) < loudness(normal) - 1, "Shift pedal did not soften the strike"
    )
    levels = []
    for pedal in (0, 0.5, 1):
        x = render(make_with(pedal=pedal), note)
        levels.append(loudness(segment(x, 1.16, 1.44)))
    require(
        levels[0] + 3 < levels[1] < levels[2] - 3,
        "Half pedal should partially damp the tail",
    )
    for extreme in ("min", "max"):
        knobs = {c["id"]: c[extreme] for c in pack["controls"]}
        q = make_with(**knobs)
        # Use a full keyboard burst to exercise the output safety margin.
        for sr in (44100, 96000):
            x = render(q, music.burst(), sr=sr, block=128)
            require(np.max(abs(x)) <= 1.000001, "Output ceiling")
    # Same-key attacks may overlap, but all share one damper.
    overlap = []
    for i in range(16):
        music.note(overlap, 0.14 + i * 0.115, 49, 73 + (i % 4) * 10, 0.172)
    x = render(p, (music.sort(overlap), 8.0))
    residual = loudness(x[:, -SR:])
    require(residual < -105, "A released unison was left ringing")
    return {
        "pedal_levels_db": levels,
        "soft_change_db": loudness(soft) - loudness(normal),
        "last_second_db": residual,
    }


def close_controls(make_with, p, pack):
    """Check strike-only voicing, room separation and pedal independence."""
    values = pack["presets"][0]["values"]
    require(values["board"] == 0 and values["perspective"] == 1, "Wet Concert")
    require(
        [p["id"] for p in pack["presets"]] == ["0", "1", "2", "3", "classic"],
        "Factory slots changed",
    )
    require(
        all(p["values"]["board"] == 0 for p in pack["presets"]),
        "Wet factory preset",
    )

    def shot(host, key=60, velocity=86):
        return render(host, single(key, velocity, duration=1.34, held=0.56))

    def treble(x, a, b):
        y = segment(x, a, b)
        w = np.hanning(y.shape[1])
        spectrum = abs(np.fft.rfft(y * w)) ** 2
        hz = np.fft.rfftfreq(len(w), 1 / SR)
        return float(10 * np.log10(spectrum[:, (hz >= 2500) & (hz < 8500)].sum()))

    direct = shot(p)
    # Perspective shapes radiation continuously. The centre used to be
    # a hard switch between two incompatible banks.
    before = shot(make_with(perspective=0.499))
    after = shot(make_with(perspective=0.501))
    jump = loudness(after - before) - loudness(direct)
    require(jump < -55, "Perspective switches instruments")
    off_axis = shot(make_with(perspective=0))
    tilt = treble(direct, 0.07, 0.21) - treble(off_axis, 0.07, 0.21)
    require(1.0 < tilt < 6.5, "Directional radiation out of range")
    room = shot(make_with(board=0.45))
    tail = loudness(segment(direct, 1.01, 1.21))
    decay = tail - loudness(segment(direct, 0.47, 0.55))
    returned = loudness(segment(room, 1.01, 1.21)) - tail
    require(decay < -35 and returned > 6, "Room and damper tails not separated")
    require(np.array_equal(direct[:, :480], room[:, :480]), "Premature room return")

    shorter = shot(make_with(fourth=1))
    level = loudness(segment(shorter, 0.03, 0.18)) - loudness(
        segment(direct, 0.03, 0.18)
    )
    colour = treble(shorter, 0.03, 0.18) - treble(direct, 0.03, 0.18) - level
    require(-6.5 < level < -3.5 and abs(colour) < 1, "Fourth pedal changed the voicing")
    require(
        onset(shorter, SR) < onset(direct, SR), "Fourth pedal did not shorten travel"
    )

    uncoupled = make_with(axial=0)
    require(np.array_equal(direct, shot(uncoupled)), "Bass coupling spilled into tenor")
    low = shot(p, 33, 120)
    line = segment(low - shot(uncoupled, 33, 120), 0.08, 0.51)
    axial = loudness(line) - loudness(segment(low, 0.08, 0.51))
    require(-40 < axial < -12, "Low string pair excitation missing or excessive")

    exposed = make_with(forte=0)
    require(
        np.array_equal(shot(p, 64, 52), shot(exposed, 64, 52)), "Forte changed piano"
    )
    attack = treble(shot(p, 64, 121), 0.005, 0.027) - treble(
        shot(exposed, 64, 121), 0.005, 0.027
    )
    require(attack < -0.25, "Forte control did not cushion a hard strike")
    subdued = shot(make_with(clarity=0))
    gloss = treble(direct, 0.005, 0.027) - treble(subdued, 0.005, 0.027)
    steady = treble(direct, 0.11, 0.21) - treble(subdued, 0.11, 0.21)
    require(gloss > steady + 0.5, "Brilliance must favour the attack")
    return {
        "perspective_jump_db": jump,
        "perspective_tilt_db": tilt,
        "release_db": decay,
        "room_change_db": returned,
        "fourth_db": level,
        "fourth_colour_db": colour,
        "axial_db": axial,
        "forte_db": attack,
        "brilliance_db": [gloss, steady],
    }


def repedal(host, vst, root, make_with):
    """A tiny difference in pedal travel must not flip a settled latch."""
    state = root / "partial.state"
    prepare(state, make_with(half=0.64))
    changes = []
    for key in (32, 48, 67, 81):
        caught = []
        for cc in (22, 23):
            events = []
            music.pedal(events, 0, cc)
            music.note(events, 0.02, key, 90, 0.36)
            music.pedal(events, 0.396, 127)
            x = run(
                host,
                vst,
                state,
                root / "repedal.f32",
                (music.sort(events), 1.2),
                SR,
                128,
                1,
            )[1]
            caught.append(
                loudness(segment(x, 0.89, 1.118)) - loudness(segment(x, 0.29, 0.38))
            )
        changes.append(caught[1] - caught[0])
    require(
        max(map(abs, changes)) < 1, "Partial pedal introduced a discontinuous catch"
    )
    return {"cc22_23_db": changes}


def grid_score(sr):
    # In Pedalboard's JUCE wrapper a mapped CC point may be moved to its
    # block start and its value rounded down. Use endpoints on the grid for
    # this cross-host check. Exercise arbitrary CCs separately in VST3.
    original, time = music.study()
    events = []
    for e in original:
        frame = round(e.time * sr)
        if e.type == "control_change":
            frame = round(frame / 512) * 512
            e = e.copy(value=127 if e.value else 0)
        events.append(e.copy(time=(frame + 0.25) / sr))
    return music.sort(events), (round(time * sr / 256) * 256 + 0.25) / sr


def native_tests(host, vst, root, p, initial_trim):
    state = root / "verified.state"
    prepare(state, p)

    def play(score, sr=SR, block=64):
        return run(host, vst, state, root / "probe.f32", score, sr, block, 1)[1]

    report = {}
    for sr in (44100, 48000, 96000):
        seq = grid_score(sr)
        a = render(p, seq, sr=sr, block=256)
        b = play(seq, sr, 256)
        require(abs(a.shape[1] - b.shape[1]) <= 1, "Duration changed")
        n = min(a.shape[1], b.shape[1])
        cross = float(np.max(abs(a[:, :n] - b[:, :n])))
        require(cross < 1.0e-5, f"Cross-host note time mismatch at {sr} Hz")
        x = play(music.controllers(), sr, 64)
        error = max(
            float(np.max(abs(x - play(music.controllers(), sr, j)))) for j in (127, 256)
        )
        require(error < 1.0e-6, f"Buffer-dependent output at {sr} Hz")
        report[str(sr)] = {"cross_host_peak_error": cross, "block_peak_error": error}

    def released(cc, delay):
        events = []
        music.note(events, 0.1, 48, 93, 0.3)
        music.pedal(events, 0.4 + delay, cc)
        music.pedal(events, 1.45, 0)
        return loudness(segment(play((music.sort(events), 2.1)), 1.0, 1.3))

    off = released(63, -0.2)
    on = released(64, -0.2)
    early = released(127, 0.003)
    late = released(127, 0.024)
    require(on > off + 12, "CC64 boundary did not lift the dampers")
    require(early > late + 12, "Pedal catch window")
    # Exercise real host parameter queues on a held note, including the
    # transition itself. Width and trim should ramp, then reach their target.
    note = []
    music.note(note, 0.04, 57, 105, 1.18)
    ref = play((note, 1.48))
    start = 12288
    second = 24576
    commands = [
        SimpleNamespace(type="automation", time=start / SR, slot=6, value=0),
        SimpleNamespace(type="automation", time=second / SR, slot=9, value=0),
    ]
    changed = play((music.sort(note + commands), 1.48))
    side = changed[0] - changed[1]
    reference_side = ref[0] - ref[1]
    edge = float(np.max(abs(changed[:, start] - ref[:, start])))
    shift = loudness(side[start + 4800 : second]) - loudness(
        reference_side[start + 4800 : second]
    )
    change = loudness(changed[:, second + 6000 : second + 15000]) - loudness(
        ref.mean(0)[second + 6000 : second + 15000]
    )
    require(
        np.array_equal(changed[:, :start], ref[:, :start]), "Premature parameter change"
    )
    require(edge < 0.001 and shift < -70, "Width automation did not settle smoothly")
    # The host sends slot 9 to its absolute minimum. The reference render
    # already includes the current factory trim, which can be nonzero.
    final_trim = initial_trim + change
    require(
        -18.1 < final_trim < -17.8,
        f"Output automation reached {final_trim:.3f} dB, expected -18 dB",
    )
    report["automation"] = {
        "first_sample_delta": edge,
        "side_change_db": shift,
        "trim_change_db": change,
        "final_trim_db": final_trim,
    }
    report["boundary_db"] = [off, on]
    report["catch_db"] = [early, late]
    return report


def main(args):
    args.out.mkdir(exist_ok=True, parents=True)
    pack = read_bank(args.instrument)

    def with_knobs(**settings):
        return make(args.instrument, overrides=settings, vst=args.vst)

    p = with_knobs()
    results = {}

    def record(name, info):
        print(name, json.dumps(info), flush=True)
        results[name] = info

    record("presets", check_presets(args.instrument, args.vst, pack))
    record("sympathetic", sympathetic(with_knobs))
    record("controls", controls(with_knobs, p, pack))
    near = "fourth" in pack["presets"][0]["values"]
    if near:
        record("close", close_controls(with_knobs, p, pack))
    if args.native:
        if near:
            record("repedal", repedal(args.native, args.vst, args.out, with_knobs))
        initial_trim = pack["presets"][0]["values"]["trim"]
        record("native", native_tests(args.native, args.vst, args.out, p, initial_trim))
    if not args.quick:
        record("keyboard", keyboard(p))
    (args.out / "verification.json").write_text(json.dumps(results, indent=2))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("instrument", type=Path)
    parser.add_argument("--vst", type=Path, default=VST)
    parser.add_argument("--native", type=Path)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument(
        "--quick", action="store_true", help="Skip the per-key dynamics scan."
    )
    main(parser.parse_args())
