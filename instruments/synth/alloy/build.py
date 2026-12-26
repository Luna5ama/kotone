"""Package Alloy, a self-contained Kotone bass."""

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
    ("bite", "咬合  Bite", "突出 700 Hz–1.8 kHz 的泛音，让音高轮廓更清晰。"),
    ("drive", "失真  Drive", "每个音单独过载，平行补入中高频的颗粒。原声一直保留。"),
    ("silk", "柔化  Silk", "收住 2–5 kHz 的硬边，保留更上方的亮度。"),
    ("air", "光泽  Air", "增加高次泛音的亮度，调制轮可进一步提亮。"),
    ("grain", "颗粒  Grain", "让高次泛音略微散开，减弱持续音里固定的蜂鸣感。"),
    ("strike", "触键  Strike", "音头的力度和短促的亮度，按住后回到主体音色。"),
    ("hold", "延续  Hold", "控制起音后持续部分的厚度。"),
    ("release", "收尾  Release", "控制松键后声音衰减的时长。"),
    ("motion", "流动  Motion", "上方两条声部的失谐和起伏。低中频保持锁定。"),
    ("width", "宽度  Width", "上方声部的立体声展开程度。零为单声道。"),
    ("level", "音量  Level", "失真之后的总输出，50 为标称电平，向上还有 21 dB。"),
    (
        "piano",
        "钢琴  Piano",
        "让独立的低音琴弦和高八度共鸣在槌击之后展开。止音独立于切波。",
    ),
    (
        "harmonics",
        "泛音  Harmonics",
        "加强随根音移动的中高次泛音，主要作用于 500 Hz 到 2 kHz。",
    ),
    (
        "wobble",
        "切波  Wobble",
        "按键重启的谐波扫频和过载起伏。零关闭。钢琴和低中频保持连贯。",
    ),
    ("rate", "节奏  Rate", "跟随宿主速度。单次只开合一回，D 表示附点，T 表示三连音。"),
    ("shape", "形状  Shape", "切波每一拍的开合曲线。向左柔和，向右更短、更利落。"),
]
RATES = ["单次", "1/4", "1/8 D", "1/8", "1/8 T", "1/16", "1/16 T", "1/32"]

# Body, Stack, Bite, Drive, Silk, Air, Grain, Strike, Hold, Release, Motion, Width, Level,
# Piano, Harmonics, Wobble, Rate, Shape
PRESETS = [
    (
        "drop",
        "合金  ·  Full Body",
        (48, 60, 52, 54, 47, 59, 60, 55, 84, 12, 57, 72, 50, 80, 76, 56, 5, 55),
    ),
    (
        "burn",
        "熔流  ·  Hot Current",
        (46, 88, 60, 89, 62, 63, 73, 32, 94, 9, 62, 66, 50, 48, 84, 84, 5, 72),
    ),
    (
        "glass",
        "透光  ·  Open Top",
        (40, 31, 44, 34, 48, 78, 51, 64, 73, 14, 64, 79, 49, 56, 73, 42, 3, 32),
    ),
    (
        "punch",
        "短击  ·  Hard Keys",
        (54, 12, 49, 25, 38, 43, 19, 91, 24, 5, 35, 52, 52, 99, 33, 20, 0, 32),
    ),
    (
        "hold",
        "长铺  ·  Sustain",
        (56, 74, 46, 62, 59, 49, 71, 18, 99, 24, 70, 75, 51, 67, 61, 61, 3, 40),
    ),
    (
        "insert",
        "厚声  ·  High Gain",
        (58, 77, 48, 58, 58, 58, 65, 44, 91, 8, 54, 70, 82, 82, 77, 55, 5, 53),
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
    rate = next(c for c in controls if c["id"] == "rate")
    rate.update(type="steps", unit="", max=len(RATES) - 1, steps=RATES)
    keys = [c["id"] for c in controls]
    return {
        "formatVersion": 2,
        "name": "合金  Alloy • Bass",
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
