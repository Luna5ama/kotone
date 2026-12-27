"""Measure factory presets through Kotone VST3. Requires pedalboard, mido, numpy, pyloudnorm."""

import argparse
import json
import struct
from pathlib import Path

import numpy as np
import pyloudnorm
from bank import read_bank, read_state
from mido import Message
from pedalboard import load_plugin

CHANNEL_DB = -5.2
TARGET_LUFS = -18.0


def select(plugin, bank, index):
    preset = bank["presets"][index]
    values = [0.0] * 256
    active = (c for c in bank["controls"] if not c.get("retired"))
    slot = 0
    for i, c in enumerate(active):
        x = preset["values"][c["id"]]
        lo, hi = c["min"], c["max"]
        index_in_state = slot if c.get("automatable", True) else 128 + i
        slot += int(c.get("automatable", True))
        values[index_in_state] = (
            np.log(x / lo) / np.log(hi / lo)
            if c["curve"] == "log"
            else (x - lo) / (hi - lo)
        )
    data = json.dumps(
        {"pack": bank, "preset": index, "slots": [""] * 128, "values": values}
    ).encode()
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
    assert saved["preset"] == index and saved["rack"] == preset.get("rack", {})


def measure(vst, library):
    plugin = load_plugin(str(vst.resolve()))
    meter = pyloudnorm.Meter(48000)
    for path in sorted(library.rglob("*.kotone")):
        bank = read_bank(path, hex_strings=True)
        key = 36 if path.parent.name.lower() == "bass" else 60
        events = [
            Message("note_on", note=key, velocity=100, time=0),
            Message("note_off", note=key, velocity=0, time=2),
        ]
        for i, preset in enumerate(bank["presets"]):
            select(plugin, bank, i)
            audio = plugin(events, duration=3.0, sample_rate=48000, buffer_size=256)
            stereo = audio.T.astype(float)
            raw_lufs = meter.integrated_loudness(stereo)
            loudness = meter.integrated_loudness(stereo * 10 ** (CHANNEL_DB / 20))
            peak = float(20 * np.log10(abs(audio).max()))
            level = preset.get("outputGainDb", 0)
            print(
                path.stem,
                preset["id"],
                key,
                round(loudness, 3),
                round(peak, 3),
                level,
                flush=True,
            )
            yield {
                "bank": path.stem,
                "preset": preset["id"],
                "key": key,
                "plugin_lufs": float(raw_lufs),
                "channel_db": CHANNEL_DB,
                "lufs": float(loudness),
                "peak_dbfs": peak,
                "outputGainDb": level,
            }


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("vst", type=Path)
    parser.add_argument("library", type=Path)
    parser.add_argument("report", type=Path)
    args = parser.parse_args()
    rows = list(measure(args.vst, args.library))
    if not rows:
        parser.error("No banks found")
    args.report.write_text(json.dumps(rows, indent=2, allow_nan=False))
    if any(abs(r["lufs"] - TARGET_LUFS) > 2 or r["peak_dbfs"] >= 0 for r in rows):
        raise SystemExit(1)
