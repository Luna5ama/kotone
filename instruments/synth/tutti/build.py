"""Build Tutti with the Kotone v2 packer. No recordings or fitted files required."""

import argparse
import ctypes
import os
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent

PANEL = [
    ("mass", "低弦  Bass", "低音弦组和低八度管声的重量。下次触键生效。"),
    ("brass", "铜管  Brass", "铜管齐奏与高音管口的穿透力。下次触键生效。"),
    ("strings", "弦群  Strings", "中高弦组、弓擦和音头之后展开的泛音。下次触键生效。"),
    ("drum", "鼓击  Impact", "低鼓膜与鼓腔的瞬间冲击。下次触键生效。"),
    ("metal", "钹片  Crash", "吊钹、金属共振与高频碎响。下次触键生效。"),
    (
        "span",
        "时值  Span",
        "控制齐奏的持续时间和振动损耗。默认一击完整发声，按住不会循环。下次触键生效。",
    ),
    ("gate", "止音  Gate", "调高后松键可截短余音，踏板可保持。零为完整单击。"),
    (
        "tracking",
        "跟键  Tracking",
        "调高时，随音高改变敲击频率和时值，接近老式变速采样器。中音区外限制变化。下次触键生效。",
    ),
    ("width", "声场  Width", "从单声道展开各组座位。低音留在中央。"),
    ("hall", "厅堂  Hall", "控制早期反射和扩散尾音。调至零关闭房间。"),
    ("level", "音量  Level", "整体输出增益。"),
]
BANK = [
    ("tutti", "齐奏  ·  Grand Hit", (82, 75, 78, 69, 61, 54, 0, 35, 63, 39, 72)),
    ("disc", "原色  ·  Vintage Hit", (70, 74, 68, 73, 73, 50, 0, 100, 16, 24, 81)),
    ("cut", "切分  ·  Short Hits", (77, 82, 61, 85, 65, 30, 88, 72, 48, 14, 81)),
    ("stage", "巨幕  ·  Wide Stage", (88, 65, 91, 62, 54, 78, 0, 14, 90, 70, 54)),
    ("pit", "乐池  ·  No Drums", (84, 77, 87, 0, 0, 58, 55, 27, 59, 30, 86)),
]


def manifest():
    return {
        "formatVersion": 2,
        "name": "齐奏  Tutti • Orchestra Hit",
        "instrumentId": "music.tutti.orchestra-hit.20261213",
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
        "structures": [{"id": "tutti"}],
        "defaultPreset": BANK[0][0],
        "presets": [
            {
                "id": k,
                "name": n,
                "structure": "tutti",
                "values": dict(zip([x[0] for x in PANEL], p, strict=True)),
            }
            for k, n, p in BANK
        ],
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--root", type=Path, default=HERE.parents[2])
    parser.add_argument("--wasm-only", action="store_true")
    args = parser.parse_args()
    if os.name == "nt":
        ctypes.windll.kernel32.SetPriorityClass(
            ctypes.windll.kernel32.GetCurrentProcess(), 0x40
        )
    sys.path.insert(0, str(args.root.resolve() / "tools"))
    from factory_rack import configure
    from pack import cpp_module, pack

    dest = args.out.resolve()
    os.chdir(HERE)
    flags = [
        "-Wall",
        "-Wextra",
        "-Werror",
        "-fno-math-errno",
        "-fdebug-compilation-dir=.",
    ]
    module = cpp_module(
        Path("tutti.cpp"),
        dest,
        "tutti",
        flags,
        native=os.name == "nt" and not args.wasm_only,
    )
    pack(configure(manifest(), "Tutti"), {"tutti": module}, dest / "Tutti.kotone")
    print(dest / "Tutti.kotone", len(module[0]), list(module[1]))


if __name__ == "__main__":
    main()
