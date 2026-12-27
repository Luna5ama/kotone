"""Compare factory defaults through Kotone VST3 using the player's MIDI timing.

Needs the f308_bench host, Node + src/web dependencies and ffmpeg with ebur128.
The host renders the unscaled stereo output, without a player master volume.
"""

import argparse
import json
import math
import re
import statistics
import struct
import subprocess
from concurrent.futures import ThreadPoolExecutor
import sys
from pathlib import Path
from tempfile import TemporaryDirectory

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from bank import read_bank

ROOT = Path(__file__).resolve().parents[1]
RATE = 48000


def scores(folder, seconds):
    script = """
      import {readFileSync} from 'node:fs';
      import {library, readMidi, timeline} from './src/web/midi.js';
      // Keep the full-length calibration set stable when adding listening excerpts.
      const tracks = library.filter(meta => !meta.excerptOf).map(meta => {
        const song = readMidi(readFileSync('src/web/midi/' + meta.id + '.mid'), meta);
        const {events, duration} = timeline(song);
        return {id:meta.id, events, duration};
      });
      console.log(JSON.stringify(tracks));
    """
    data = subprocess.check_output(
        ["node", "--input-type=module", "-e", script], cwd=ROOT
    )
    result = []
    for piece in json.loads(data):
        end = piece["duration"] + 2
        frames = round((min(end, seconds) if seconds else end) * RATE)
        lines = [str(frames)]
        for e in piece["events"]:
            frame = round(e["sec"] * RATE)
            if frame >= frames:
                break
            kind = e["type"]
            if kind in ("on", "off"):
                key = e["key"]
            elif kind in ("sustain", "modulation"):
                key = -5 if kind == "sustain" else -2
            elif kind == "tempo":
                continue  # Already applied to event times.
            else:
                raise ValueError(f"Unsupported score event {kind}")
            lines.append(f"{frame} {key} {round(e.get('value', 0) * 127)}")
        path = folder / (piece["id"] + ".events")
        path.write_text("\n".join(lines) + "\n", encoding="ascii")
        result.append(path)
    return result


def state(path, package):
    data = read_bank(package, hex_strings=True)
    presets = data["presets"]
    i = next(i for i, p in enumerate(presets) if p["id"] == data["defaultPreset"])
    values = [0.0] * 256
    active = [c for c in data["controls"] if not c.get("retired")]
    for j, c in enumerate(active):
        x = presets[i]["values"][c["id"]]
        lo, hi = c["min"], c["max"]
        if not c.get("automatable", True) or not lo <= x <= hi:
            raise ValueError(f"Invalid factory control {c['id']}")
        values[j] = (
            math.log(x / lo) / math.log(hi / lo)
            if c["curve"] == "log"
            else (x - lo) / (hi - lo)
        )
    payload = json.dumps(
        {"pack": data, "preset": i, "slots": [""] * 128, "values": values}
    ).encode()
    path.write_bytes(struct.pack("<I", len(payload)) + payload)


def measure(path):
    proc = subprocess.run(
        [
            "ffmpeg",
            "-nostdin",
            "-hide_banner",
            "-nostats",
            "-f",
            "f32le",
            "-ar",
            str(RATE),
            "-ac",
            "2",
            "-i",
            path,
            "-af",
            "ebur128=peak=true:framelog=verbose",
            "-f",
            "null",
            "-",
        ],
        stderr=subprocess.PIPE,
        check=True,
    )
    log = proc.stderr.decode(errors="replace").split("Summary:")[-1]
    loudness = float(re.search(r"I:\s+(-?[\d.]+) LUFS", log)[1])
    peak = float(re.search(r"Peak:\s+(-?[\d.]+) dBFS", log)[1])
    if loudness <= -70:
        raise ValueError(f"Silent render: {path}")
    return {"lufs": loudness, "dbtp": peak}


def main(args):
    with TemporaryDirectory(dir=ROOT / "build") as tmp:
        folder = Path(tmp)
        tracks = scores(folder, args.seconds)
        jobs = []
        report = {}
        for i, instrument in enumerate(args.instruments):
            chunk = folder / f"{i}.state"
            state(chunk, instrument)
            report[instrument.stem] = {}
            for track in tracks:
                jobs.append((instrument.stem, chunk, track))

        def render(job):
            name, chunk, track = job
            raw = chunk.with_suffix("." + track.stem + ".f32")
            subprocess.run(
                [
                    args.host,
                    args.vst.resolve(),
                    chunk,
                    track,
                    str(RATE),
                    "128",
                    "1",
                    raw,
                ],
                stdout=subprocess.DEVNULL,
                check=True,
            )
            stats = measure(raw)
            raw.unlink()
            print(name, track.stem, stats, flush=True)
            return name, track.stem, stats

        with ThreadPoolExecutor(max_workers=args.jobs) as pool:
            for name, piece, stats in pool.map(render, jobs):
                report[name][piece] = stats

    for name, pieces in report.items():
        mean = statistics.mean(p["lufs"] for p in pieces.values())
        peak = max(p["dbtp"] for p in pieces.values())
        print(f"{name:16} {mean:6.1f} mean LUFS {peak:6.1f} max dBTP")
    args.out.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("instruments", nargs="+", type=Path)
    parser.add_argument("--vst", type=Path, default=ROOT / "build/dist/Kotone.vst3")
    parser.add_argument(
        "--host", type=Path, default=ROOT / "build/f308-bench/f308_bench.exe"
    )
    parser.add_argument("--out", type=Path, default=ROOT / "build/loudness.json")
    parser.add_argument(
        "--seconds", type=float, help="Check just the opening of each piece"
    )
    parser.add_argument("--jobs", type=int, default=2)
    main(parser.parse_args())
