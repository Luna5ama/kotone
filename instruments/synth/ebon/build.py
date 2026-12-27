"""Build Ebon with the Kotone v2 packer. No recordings or fitted files required."""

import argparse
import ctypes
import os
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent

PANEL = [
    (
        "weight",
        "低频  Weight",
        "控制 100 Hz 以下的基音强度。",
    ),
    ("body", "琴身  Body", "200–500 Hz 的厚度。太薄就加，和和弦打架就减。"),
    (
        "focus",
        "共鸣  Focus",
        "控制 330–1500 Hz 的四处共鸣，增强中频的存在感。",
    ),
    (
        "keys",
        "琴弦  Keys",
        "从平稳的合成音过渡到钢琴低音弦。击弦点、弦的硬度与高音衰减一起变化。下次触键生效。",
    ),
    ("hammer", "槌头  Hammer", "触键的敲击声和音头亮度。"),
    ("tone", "明暗  Tone", "2 kHz 以上泛音的上限。CC1 可再推亮。"),
    ("decay", "余振  Decay", "按住时声音维持多久。下次触键生效。"),
    ("release", "止音  Release", "松键后的收尾时间。延音踏板可保持。"),
    ("drive", "饱和  Drive", "压实琴音并增加谐波。"),
    (
        "unison",
        "叠弦  Unison",
        "中央弦两侧四根微失谐弦的多少，声音随之变厚、变宽。",
    ),
    ("width", "展宽  Width", "左右声像。300 Hz 以下逐渐收回中央。"),
    ("case", "箱体  Case", "琴箱里很短的反射，给短音体积和尾巴。"),
    (
        "glide",
        "滑音  Glide",
        "重叠的音符滑到新音高，同时按下的八度会一起滑。零为普通复音。",
    ),
    ("level", "音量  Level", "整体输出增益。50 为出厂电平，向上还有 12 dB。"),
]
# weight body focus keys hammer tone decay release drive unison width case glide level
BANK = [
    (
        "full",
        "饱满  ·  Full Body",
        (0, 48, 44, 48, 52, 64, 60, 24, 60, 74, 74, 36, 0, 50),
    ),
    (
        "wall",
        "巨墙  ·  Wide Wall",
        (0, 62, 46, 44, 46, 72, 66, 28, 62, 100, 88, 58, 0, 45),
    ),
    (
        "velvet",
        "丝绒  ·  Velvet Glide",
        (0, 68, 24, 30, 24, 46, 70, 28, 38, 60, 60, 42, 110, 52),
    ),
    (
        "struck",
        "琴槌  ·  Struck Keys",
        (0, 46, 32, 92, 74, 72, 58, 34, 26, 42, 60, 48, 0, 49),
    ),
    (
        "stab",
        "切分  ·  Short Stab",
        (0, 48, 50, 60, 66, 74, 16, 12, 60, 62, 74, 22, 0, 54),
    ),
    (
        "whole",
        "全频  ·  With Low End",
        (62, 50, 44, 48, 52, 64, 60, 24, 58, 74, 74, 32, 0, 45),
    ),
    (
        "driven",
        "过载  ·  Driven",
        (0, 50, 54, 36, 46, 80, 62, 22, 94, 72, 76, 30, 0, 47),
    ),
]


def manifest():
    return {
        "formatVersion": 2,
        "name": "沉键  Ebon • Piano Midbass",
        "instrumentId": "music.ebon.piano-midbass.20261224",
        "dsp": {"abiVersion": 1, "stateVersion": 1, "portableEntry": True},
        "controls": [
            {
                "id": k,
                "name": n,
                "description": d,
                "type": "knob",
                "unit": "ms" if k == "glide" else "%",
                "min": 0,
                "max": 400 if k == "glide" else 100,
                "default": v,
                "curve": "linear",
                "automatable": True,
            }
            for (k, n, d), v in zip(PANEL, BANK[0][2], strict=True)
        ],
        "structures": [{"id": "ebon"}],
        "defaultPreset": BANK[0][0],
        "presets": [
            {
                "id": k,
                "name": n,
                "structure": "ebon",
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
        Path("ebon.cpp"),
        dest,
        "ebon",
        flags,
        native=os.name == "nt" and not args.wasm_only,
    )
    pack(configure(manifest(), "Ebon"), {"ebon": module}, dest / "Ebon.kotone")
    print(dest / "Ebon.kotone", len(module[0]), list(module[1]))


if __name__ == "__main__":
    main()
