"""Package Alloy, a self-contained Kotone drop midbass."""

import argparse
import ctypes
import os
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent

PANEL = [
    ("body", "厚度  Body", "向上着重补 300–400 Hz 的厚度，向下更宽地清理低中频。"),
    (
        "stack",
        "叠层  Stack",
        "用低八度调制上方泛音和失真，不直接加入低音。单音也能有叠层的厚度。",
    ),
    ("bite", "咬合  Bite", "让 700 Hz–1.8 kHz 的音高轮廓在主奏下面更清楚。"),
    ("drive", "失真  Drive", "每个音单独过载，平行补入中高频的颗粒。原声一直保留。"),
    ("silk", "柔化  Silk", "收住 2–5 kHz 的硬边，保留更上方的亮度。"),
    ("air", "光泽  Air", "控制高次泛音。需要更亮时先调这里，调制轮可临时推亮。"),
    ("grain", "颗粒  Grain", "让高次泛音略微散开，减弱持续音里固定的蜂鸣感。"),
    ("strike", "触键  Strike", "音头的力度和短促的亮度，按住后回到主体音色。"),
    ("hold", "延续  Hold", "按住时保留的厚度。短音可调低，长音铺底可调高。"),
    ("release", "收尾  Release", "松键后的尾音长度。密集八分音符建议 5–20。"),
    ("motion", "流动  Motion", "上方两条声部的失谐和起伏。低中频保持锁定。"),
    ("width", "宽度  Width", "上方声部的立体声展开程度。零为单声道。"),
    ("level", "音量  Level", "失真之后的总输出，50 为标称电平，向上还有 21 dB。"),
]

# Body, Stack, Bite, Drive, Silk, Air, Grain, Strike, Hold, Release, Motion, Width, Level
PRESETS = [
    (
        "drop",
        "合金  ·  Full Drop",
        (48, 60, 52, 54, 47, 59, 60, 55, 84, 12, 57, 72, 50),
    ),
    (
        "burn",
        "熔流  ·  Hot Current",
        (46, 88, 60, 89, 62, 63, 73, 32, 94, 9, 62, 66, 50),
    ),
    (
        "glass",
        "透光  ·  Open Top",
        (40, 31, 44, 34, 48, 78, 51, 64, 73, 14, 64, 79, 49),
    ),
    (
        "punch",
        "短击  ·  Hard Keys",
        (54, 12, 49, 25, 38, 43, 19, 91, 24, 5, 35, 52, 52),
    ),
    ("hold", "长铺  ·  Sustain", (56, 74, 46, 62, 59, 49, 71, 18, 99, 24, 70, 75, 51)),
    (
        "insert",
        "接管  ·  Insert 43  (+13.5 dB)",
        (58, 77, 48, 58, 58, 58, 65, 44, 91, 8, 54, 70, 82),
    ),
]


def manifest():
    controls = [
        {
            "id": key,
            "name": title,
            "description": hint,
            "type": "knob",
            "unit": "%",
            "min": 0,
            "max": 100,
            "default": value,
            "curve": "linear",
            "automatable": True,
        }
        for (key, title, hint), value in zip(PANEL, PRESETS[0][2], strict=True)
    ]
    keys = [c["id"] for c in controls]
    return {
        "formatVersion": 2,
        "name": "合金  Alloy • Drop Midbass",
        "instrumentId": "music.alloy.drop-midbass.20261225",
        "dsp": {"abiVersion": 1, "stateVersion": 1, "portableEntry": True},
        "controls": controls,
        "structures": [{"id": "alloy"}],
        "defaultPreset": PRESETS[0][0],
        "presets": [
            {
                "id": key,
                "name": title,
                "structure": "alloy",
                "values": dict(zip(keys, values, strict=True)),
            }
            for key, title, values in PRESETS
        ],
    }


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("--out", type=Path, required=True)
    cli.add_argument("--wasm-only", action="store_true")
    args = cli.parse_args()
    if os.name == "nt":
        ctypes.windll.kernel32.SetPriorityClass(
            ctypes.windll.kernel32.GetCurrentProcess(), 0x40
        )
    sys.path.insert(0, str(HERE.parents[2] / "tools"))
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
        Path("alloy.cpp"),
        dest,
        "alloy",
        flags,
        native=os.name == "nt" and not args.wasm_only,
    )
    output = dest / "Alloy.kotone"
    pack(manifest(), {"alloy": module}, output)
    print(output, output.stat().st_size, list(module[1]))


if __name__ == "__main__":
    main()
