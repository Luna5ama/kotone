"""Exercise the packaged banks through a rack-capable Kotone VST3."""

import argparse
import json
import struct
import sys
import wave
from pathlib import Path

import numpy as np
from mido import Message, MetaMessage, MidiFile, MidiTrack
from pedalboard import load_plugin

from build import BANKS

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tools"))
from bank import read_bank, read_state


def load(plugin, path, index=0, *, rack=None, **controls):
    bank = read_bank(path, hex_strings=True)
    selected = bank["presets"][index]
    if rack is None:
        rack = selected["rack"]
    values = [0.0] * 256
    for i, c in enumerate(bank["controls"]):
        x = controls.pop(c["id"], selected["values"][c["id"]])
        lo, hi = c["min"], c["max"]
        values[i] = (
            np.log(x / lo) / np.log(hi / lo)
            if c["curve"] == "log"
            else (x - lo) / (hi - lo)
        )
    assert not controls
    state = {
        "pack": bank,
        "preset": index,
        "slots": [""] * 128,
        "values": values,
        "rack": rack,
    }
    data = json.dumps(state).encode()
    chunk = struct.pack("<I", len(data)) + data
    size = 48 + len(chunk)
    plugin.preset_data = (
        plugin.preset_data[:40]
        + struct.pack("<Q", size)
        + chunk
        + struct.pack(
            "<4sI4sQQ4sQQ", b"List", 2, b"Comp", 48, len(chunk), b"Cont", size, 0
        )
    )
    saved = read_state(plugin.preset_data[52:-48])
    assert saved["pack"]["instrumentId"] == bank["instrumentId"]
    assert saved["rack"] == rack and saved["preset"] == index
    return saved


def events(name):
    # Identical articulation across leads, plus held chords and bass roots.
    groups = [
        (0, 0.42, [60], 105),
        (0.5, 1.3, [60], 100),
        (1, 1.65, [67], 98),
        (1.75, 1.89, [65], 78),
        (2, 2.68, [62], 112),
    ]
    if name == "Halo":
        groups = [(0, 1.37, [45, 52, 60, 64], 95), (1.5, 2.87, [43, 50, 59, 62], 98)]
    if name in ("Flux", "Trench"):
        groups = [(0, 0.98, [45], 108), (1, 1.98, [48], 96), (2, 2.98, [43], 112)]
    ticks = sorted(
        (t, key, vel)
        for start, end, keys, v in groups
        for key in keys
        for t, vel in [(start, v), (end, 0)]
    )
    return [
        Message("note_on" if vel else "note_off", note=k, velocity=vel, time=t)
        for t, k, vel in ticks
    ]


def save_midi(dest, notes):
    midi = MidiFile(ticks_per_beat=480)
    track = MidiTrack([MetaMessage("set_tempo", tempo=500000)])
    midi.tracks.append(track)
    previous = 0
    for msg in notes:
        tick = round(msg.time * 960)
        track.append(msg.copy(time=tick - previous))
        previous = tick
    midi.save(dest)


def render(plugin, notes, rate=48000, block=128, seconds=4):
    audio = plugin(notes, duration=seconds, sample_rate=rate, buffer_size=block)
    assert np.isfinite(audio).all()
    return audio


def write(path, x):
    with wave.open(str(path), "wb") as audio:
        audio.setparams((2, 2, 48000, 0, "NONE", "NONE"))
        audio.writeframes(np.rint(x.T * 32767).astype("<i2").tobytes())


def peak_at(x, frequency):
    """Magnitude near a partial of the opening note, with room for detune."""
    window = x[:, 960:18240]
    spectrum = np.fft.rfft(window * np.hanning(window.shape[1]), n=48000)
    center = round(frequency)
    return np.linalg.norm(spectrum[:, center - 14 : center + 15])


def check(vst, folder, dest):
    p, q = load_plugin(str(vst)), load_plugin(str(vst))
    dest.mkdir(parents=True, exist_ok=True)
    demo = []
    for name, _, labels, _ in BANKS:
        (path,) = folder.rglob(name + ".kotone")
        notes = events(name)
        state = load(p, path)
        q.preset_data = p.preset_data
        x = render(p, notes)
        assert 0.001 < abs(x).max() < 1
        assert np.allclose(x, render(q, notes, block=127), atol=2e-6), name
        y = render(p, notes, rate=44100, block=64, seconds=7)
        assert abs(y[:, -4410:]).max() < 0.0001 and 0.001 < abs(y).max() < 1
        print(name, "peak", float(abs(x).max()), "rms", float(np.std(x)), flush=True)
        save_midi(dest / (name + ".mid"), notes)
        demo.append(x)
        write(dest / (name + ".wav"), x)
        if labels:
            muted = {f"mix{i + 1}": 0 for i in range(len(labels))}
            load(p, path, **muted)
            assert abs(render(p, notes)).max() == 0
            # The calibrated release applies nonlinear peak protection to
            # the sum. Verify additivity below its knee, after testing full level.
            load(p, path, output=25)
            combined = render(p, notes)
            stems = []
            for key in muted:
                load(p, path, output=25, **(muted | {key: 100}))
                layer = render(p, notes)
                assert np.std(layer) > 0.0001
                stems.append(layer)
            assert np.allclose(sum(stems), combined, atol=2e-6), name
            if name == "Prism":
                # FL root 48 on layers 2 and 3. An octave error introduces
                # strong odd harmonics from the octave below.
                assert peak_at(stems[1], 1047) > 3 * peak_at(stems[1], 785)
                assert peak_at(stems[2], 262) > 3 * peak_at(stems[2], 131)
        if name == "Flint":
            # The direct insert has a 5383 Hz sample-and-hold. Its fourth
            # folded partial on C4 is almost as loud as the first image.
            main = peak_at(x, 1047)
            assert peak_at(x, 523) < 0.05 * main
            for image in (1197, 4336, 6430):
                assert 0.14 * main < peak_at(x, image) < 0.55 * main
            # The overlapping G in events() must move the saws while
            # leaving the decimator clock fixed after the glide.
            slide = x[:, 52800:]
            assert peak_at(slide, 5383 - 1568) > 0.2 * peak_at(slide, 1568)
            for key in (68, 79):
                tone = render(
                    p, [Message("note_on", note=key, velocity=100)], seconds=1
                )
                hz = 1760 * 2 ** ((key - 69) / 12)
                fundamental = peak_at(tone, hz)
                image = peak_at(tone, 5383 - hz)
                if key == 68:
                    assert 0.2 * fundamental < image < fundamental
                    assert peak_at(tone, 5383 - 3 * hz) > 0.2 * fundamental
                else:
                    # Above Nyquist the original's first image dominates.
                    assert image > fundamental
            rack = state["rack"]
            assert rack["enabled"]["decimate"]
            assert rack["params"]["decimateHz"] == 5383
            assert rack["params"]["decimateMix"] == 100
            load(p, path, rack=dict(rack, enabled={}))
            dry = render(p, notes)
            assert peak_at(dry, 4336) < .1 * peak_at(x, 4336)
            params = rack["params"]
            load(p, path, rack=dict(rack, params=dict(params, decimateMix=0)))
            assert np.array_equal(dry, render(p, notes))
            load(p, path, rack=dict(rack, params=dict(params, decimateHz=7000)))
            shifted = render(p, notes)
            assert peak_at(shifted, 7000 - 1047) > 5 * peak_at(x, 7000 - 1047)
            # Place a flat EQ before the insert. It must now hold the dry
            # stereo output once, with no residual in-voice decimation.
            moved = dict(rack, params=dict(params, decimateHz=6000),
                         order=["eq", "decimate", "drive", "chorus", "delay", "reverb"],
                         enabled={"eq": True, "decimate": True})
            load(p, path, rack=moved)
            wet = render(p, notes)
            assert np.array_equal(wet[:, 7:], np.repeat(dry[:, 7::8], 8, axis=1)[:, :-7])
        if len(state["pack"]["presets"]) > 1:
            load(p, path, 1)
            held = render(p, notes)
            assert 0.001 < abs(held).max() < 1 and np.std(x - held) > 0.001
        if name in ("Trench", "Flux"):
            # From 36 to 43, the lower saw crosses the 38 Hz high-pass.
            # On Flux, only the first layer closes almost fully during Held.
            load(p, path, 1, **({"mix2": 0} if name == "Flux" else {}))
            slide = render(
                p,
                [
                    Message("note_on", note=36, velocity=100),
                    Message("note_on", note=43, velocity=100, time=0.5),
                ],
                seconds=1.5,
            )
            if name == "Trench":
                settled = slide[:, 36000:]
                assert peak_at(settled, 49) > 0.8 * peak_at(settled, 98)
            else:
                assert 0 < np.std(slide[:, 24000:]) < 0.01 * np.std(slide[:, :4000])
        if name == "Trench":
            assert np.array_equal(x[0], x[1])
            for index, default in enumerate((x, held)):
                load(p, path, index, octaveMix=50)
                assert np.allclose(render(p, notes), default, atol=2e-6)
                # MIDI 45 gives 55 and 110 Hz. The stepper resets phase,
                # so compare bands rather than individual FFT bins.
                for mix, dominant, other in ((0, 55, 110), (100, 110, 55)):
                    load(p, path, index, octaveMix=mix)
                    solo = render(p, notes, seconds=1)
                    assert np.array_equal(solo[0], solo[1])
                    assert 0.001 < abs(solo).max() < 1
                    assert peak_at(solo, dominant) > 2 * peak_at(solo, other)
            plain = x
            load(p, path, duck=100)
            x = render(p, notes)
            assert np.std(x[:, :3500]) < np.std(plain[:, :3500]) * 0.05
            # The rack cuts follow Duck and retain a short filter tail after
            # gain reaches unity. Bound the residual against the open signal.
            opened = slice(14000, 20000)
            assert np.std(x[:, opened] - plain[:, opened]) < 0.02 * np.std(
                plain[:, opened]
            )
            # After a legato switch, the next full beat must still duck.
            overlap = [
                Message("note_on", note=45, velocity=100, time=0),
                Message("note_on", note=52, velocity=100, time=1),
                Message("note_off", note=45, time=1.05),
                Message("note_off", note=52, time=2),
            ]
            load(p, path, duck=100)
            ducked = render(p, overlap, seconds=2)
            load(p, path, duck=0)
            flat = render(p, overlap, seconds=2)
            quiet = slice(74400, 76800)
            assert np.std(ducked[:, quiet]) < 0.03 * np.std(flat[:, quiet])
    write(dest / "Prism-6.wav", np.concatenate(demo, axis=1))


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("vst", type=Path)
    cli.add_argument("folder", type=Path)
    cli.add_argument("dest", type=Path)
    args = cli.parse_args()
    check(args.vst.resolve(), args.folder, args.dest)
