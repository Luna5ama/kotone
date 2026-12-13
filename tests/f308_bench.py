"""Time real VST3 process callbacks and compare identical MIDI across blocks."""

import argparse
import json
import os
import subprocess
from pathlib import Path

import f308_music as music
import numpy as np
from f308 import ROOT, VST, make

HOST = ROOT / "build/f308-bench/f308_bench.exe"


def compile_host(sdk, base, exe):
    """Use the VST3 SDK and the base library built for Kotone's check host."""
    exe.parent.mkdir(exist_ok=True, parents=True)
    hosting = sdk / "public.sdk/source/vst/hosting"
    files = ("eventlist", "parameterchanges", "pluginterfacesupport", "hostclasses")
    command = [
        "clang++",
        "-std=c++20",
        "-O2",
        "-Wno-pragma-pack",
        "-DRELEASE=1",
        "-DNDEBUG",
        "-D_CRT_SECURE_NO_WARNINGS",
        "-fms-runtime-lib=static",
        "-I" + str(sdk),
        ROOT / "tests/f308_bench.cpp",
        *[hosting / (f + ".cpp") for f in files],
        base,
        "-luser32",
        "-lole32",
        "-luuid",
        "-ladvapi32",
        "-lshell32",
        "-o",
        exe,
    ]
    subprocess.run(
        command,
        check=True,
        creationflags=subprocess.IDLE_PRIORITY_CLASS if os.name == "nt" else 0,
    )


def write_score(path, performance, rate):
    events, duration = performance
    frames = round(duration * rate)
    lines = [str(frames)]
    for e in music.sort(events):
        frame = round(e.time * rate)
        if e.type == "automation":
            key = -100 - e.slot
            value = e.value
        elif e.type == "control_change":
            key = {1: -2, 64: -5}[e.control]
            value = e.value
        elif e.type in ("note_on", "note_off"):
            key = e.note
            value = e.velocity if e.type == "note_on" else 0
        else:
            raise ValueError(f"Unsupported event {e}")
        if not 0 <= frame < frames:
            raise ValueError(f"Out-of-range time {e}")
        lines.append(f"{frame} {key} {value}")
    path.write_text("\n".join(lines) + "\n", encoding="ascii")
    return frames


def prepare(path, plugin):
    # The component chunk of a VST3 preset is prefixed by a 48 byte
    # header and followed by a chunk directory in this host.
    state = plugin.preset_data
    if state[:4] != b"VST3" or state[-48:-44] != b"List":
        raise ValueError("Unexpected VST3 preset layout")
    path.write_bytes(state[48:-48])


def run(host, vst, state, output, performance, rate, block, repeats, reset=0):
    score = output.with_suffix(".events")
    frames = write_score(score, performance, rate)
    args = [
        host.resolve(),
        vst.resolve(),
        state,
        score,
        str(rate),
        str(block),
        str(repeats),
        output,
    ]
    if reset:
        args.append(str(reset))
    proc = subprocess.run(args, check=True, stdout=subprocess.PIPE, text=True)
    timing = json.loads(proc.stdout.splitlines()[-1])
    audio = np.fromfile(output, dtype="<f4").reshape(-1, 2).T
    if audio.shape != (2, frames) or not np.all(np.isfinite(audio)):
        raise ValueError("Invalid stereo output")
    return timing, audio


def main(args):
    if args.sdk:
        compile_host(args.sdk, args.base, args.host)
    if not args.host.is_file():
        raise FileNotFoundError("Use --sdk to build the VST3 benchmark host first")
    out = args.out
    out.mkdir(exist_ok=True, parents=True)
    state = out / "preset.state"
    plugin = make(args.instrument, args.preset, json.loads(args.knobs), args.vst)
    prepare(state, plugin)
    results = []
    for rate in args.rates:
        for name in args.pieces:
            piece = getattr(music, name)()
            original = None
            for block in args.blocks:
                path = out / f"{name}-{rate}-{block}.f32"
                timing, x = run(
                    args.host, args.vst, state, path, piece, rate, block, args.repeats
                )
                if original is None:
                    original = x
                peak_diff = float(np.max(np.abs(x - original)))
                timing.update(piece=name, diff=peak_diff)
                print(json.dumps(timing), flush=True)
                results.append(timing)
    (out / "timing.json").write_text(json.dumps(results, indent=2))
    if max(r["diff"] for r in results) > 1.0e-5:
        raise RuntimeError("Block size changed the audio by > 1e-5")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("instrument", type=Path)
    parser.add_argument("--vst", type=Path, default=VST)
    parser.add_argument("--sdk", type=Path)
    parser.add_argument(
        "--base", type=Path, default=ROOT / "build/host/Release/base-sdk-vst3.lib"
    )
    parser.add_argument("--host", type=Path, default=HOST)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--rates", nargs="+", type=int, default=[48000])
    parser.add_argument("--blocks", nargs="+", type=int, default=[64, 256])
    parser.add_argument("--repeats", type=int, default=2)
    parser.add_argument("--pieces", nargs="+", default=["study", "stress"])
    parser.add_argument("--preset", type=int, default=0)
    parser.add_argument("--knobs", default="{}")
    main(parser.parse_args())
