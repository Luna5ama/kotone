"""Build only Lume Grove in a caller-selected directory, with the Kotone v2 packer."""

import argparse
import ctypes
import os
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
# This order is part of the DSP ABI. Controls are all linear in the host.
PANEL = [
    ("choir", "雾声  Choir", "较晚浮出的元音与泛音。按住琴键推调制轮，让合声张开。"),
    ("root", "低弦  Root", "让较粗的下方弦列托住中高音。低音区自动减量。"),
    ("stroke", "弦触  Stroke", "控制指面掠过弦时短促的拨弦振动、擦奏与木质共鸣。"),
    ("bow", "绒弓  Bow", "两侧缓缓错开的弓弦音色，调高会让和弦更厚更宽。"),
    ("ring", "延展  Span", "减轻弦的损耗，按住时能量留得更久。下次落键生效。"),
    ("lift", "松键  Lift", "控制松开琴键后弦与合声的收尾。支持半踏板。"),
    ("room", "林间  Space", "木室的早期反射与扩散尾声。调到零，保留近处的乐器。"),
    ("level", "音量  Level", "整体输出音量。多声部重叠时可以向左留出余量。"),
]
BANK = [
    ("grove", "绒林  ·  Lume Grove", (82, 72, 69, 81, 74, 59, 48, 73)),
    ("moss", "苔径  ·  Moss Walk", (29, 58, 92, 34, 34, 30, 29, 75)),
    ("fog", "云海  ·  Cloud Sea", (96, 62, 23, 84, 84, 76, 58, 67)),
    ("cedar", "沉木  ·  Cedar", (31, 97, 56, 96, 64, 47, 19, 72)),
]


def manifest():
    return {
        "formatVersion": 2,
        "name": "绒林  Lume Grove",
        "instrumentId": "music.lumegrove.kotone.20261213.e6b802",
        "dsp": {"abiVersion": 1, "stateVersion": 1, "portableEntry": True},
        "controls": [
            {
                "id": k,
                "name": n,
                "description": d,
                "type": "knob",
                "unit": "%",
                "min": 0,
                "max": 100,
                "default": v,
                "curve": "linear",
                "automatable": True,
            }
            for (k, n, d), v in zip(PANEL, BANK[0][2], strict=True)
        ],
        "structures": [{"id": "lume_grove"}],
        "defaultPreset": BANK[0][0],
        "presets": [
            {
                "id": k,
                "name": n,
                "structure": "lume_grove",
                "values": dict(zip([x[0] for x in PANEL], p, strict=True)),
            }
            for k, n, p in BANK
        ],
    }


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument(
        "--root", type=Path, default=HERE.parents[2], help="Kotone source checkout"
    )
    cli.add_argument("--out", type=Path, required=True)
    cli.add_argument("--wasm-only", action="store_true")
    args = cli.parse_args()
    if os.name == "nt":
        ctypes.windll.kernel32.SetPriorityClass(
            ctypes.windll.kernel32.GetCurrentProcess(), 0x40
        )
    sys.path.insert(0, str(args.root.resolve() / "tools"))
    from factory import add_ensemble, calibrate
    from factory_rack import configure
    from pack import cpp_module, pack

    key = "lume_grove"
    dest = args.out.resolve()
    # Keep both the IR source name and the DIFile directory reproducible.
    from harmonics import make_tables

    dest.mkdir(parents=True, exist_ok=True)
    make_tables(dest / "grove_tables.h")
    os.chdir(HERE)
    module = cpp_module(
        Path("grove.cpp"),
        dest,
        key,
        [
            "-I" + str(dest),
            "-Wall",
            "-Wextra",
            "-Werror",
            "-fno-math-errno",
            "-fdebug-compilation-dir=.",
        ],
        native=os.name == "nt" and not args.wasm_only,
    )
    data = manifest()
    add_ensemble(data)
    calibrate(data)
    pack(configure(data, "LumeGrove"), {key: module}, dest / "LumeGrove.kotone")
    print(
        dest / "LumeGrove.kotone",
        "Wasm bytes",
        len(module[0]),
        "native",
        list(module[1]),
    )


if __name__ == "__main__":
    main()
