"""Build Aeria, a sample-free vowel pad, with the Kotone v2 packer."""

import argparse
import ctypes
import os
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent

# Keep in the same order as Control in aeria.cpp.
PANEL = [
    (
        "vowel",
        "元音  U → E",
        "从圆润的呜到靠前的咿。调制轮也能在长音中打开元音。",
        "%",
        0,
        100,
    ),
    (
        "swell",
        "倒吸感  Swell",
        "增大时，泛音、气流和空间感集中在渐强后段。零为柔和的正向起音。",
        "%",
        0,
        100,
    ),
    (
        "sync",
        "渐强拍数  Sync",
        "选择到达最强点的拍数，四分音符为一拍。选 ms 时使用下方时间。下次按键生效。",
        "",
        0,
        7,
    ),
    ("rise", "自由起音  Rise", "渐强拍数选 ms 时生效。下次按键生效。", "ms", 12, 4000),
    (
        "stop",
        "到点后  End",
        "保持可继续长按。收音会在渐强顶点自动收住，点一下也会完整播放。下次按键生效。",
        "",
        0,
        1,
    ),
    (
        "release",
        "松键  Release",
        "保持模式下，松键后声源衰减约 60 dB 的时间。混响单独延续。",
        "ms",
        40,
        5000,
    ),
    (
        "air",
        "气声  Air",
        "带有口腔共振的气流，以及在渐强末端浮起的高频气息。",
        "%",
        0,
        100,
    ),
    (
        "motion",
        "流动  Motion",
        "控制音高起伏和各次泛音的散开程度。小值更像独唱。",
        "%",
        0,
        100,
    ),
    ("vibrato", "揉音  Vibrato", "长音的轻微揉音深度，起音后逐渐加入。", "%", 0, 100),
    ("width", "宽度  Width", "从单声道到宽立体声。收窄时保留中央声部。", "%", 0, 100),
    ("space", "混响  Space", "扩散的厅堂尾音。归零关闭。", "%", 0, 100),
    ("level", "音量  Level", "输出电平。零为静音。", "%", 0, 100),
]
STEPS = {"sync": ["ms", "½", "1", "2", "3", "4", "6", "8"], "stop": ["保持", "收音"]}

# Vowel, swell, sync, rise, end, release, air, motion, vibrato, width, space, level
BANK = [
    ("veil", "浮声  ·  Soft U", (5, 91, 4, 1406, 0, 760, 54, 74, 12, 82, 32, 70)),
    ("inhale", "倒吸  ·  One Shot", (5, 98, 4, 1406, 1, 180, 62, 78, 8, 87, 13, 70)),
    ("halo", "轻咿  ·  Open E", (92, 76, 4, 1406, 0, 1220, 53, 63, 17, 75, 43, 64)),
    ("still", "长音  ·  Soft Pad", (12, 16, 0, 248, 0, 1750, 39, 58, 20, 70, 52, 65)),
    ("close", "近声  ·  Dry Voice", (22, 0, 0, 94, 0, 525, 42, 26, 29, 30, 0, 71)),
]


def manifest():
    controls = []
    for (key, name, desc, unit, lo, hi), value in zip(PANEL, BANK[0][2], strict=True):
        c = {
            "id": key,
            "name": name,
            "description": desc,
            "type": "knob",
            "unit": unit,
            "min": lo,
            "max": hi,
            "default": value,
            "curve": "linear",
            "automatable": True,
        }
        if key in STEPS:
            c.update(type="steps", steps=STEPS[key])
        controls.append(c)
    keys = [c["id"] for c in controls]
    return {
        "formatVersion": 2,
        "name": "浮声  Aeria • Vocal Pad",
        "instrumentId": "music.aeria.vocal-pad.20261225",
        "dsp": {"abiVersion": 1, "stateVersion": 1, "portableEntry": True},
        "structures": [{"id": "aeria"}],
        "controls": controls,
        "defaultPreset": BANK[0][0],
        "presets": [
            {
                "id": k,
                "name": n,
                "structure": "aeria",
                "values": dict(zip(keys, values, strict=True)),
            }
            for k, n, values in BANK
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
    from factory_rack import configure
    from pack import cpp_module, pack

    out = args.out.resolve()
    os.chdir(HERE)
    flags = [
        "-Wall",
        "-Wextra",
        "-Werror",
        "-fno-math-errno",
        "-fdebug-compilation-dir=.",
    ]
    module = cpp_module(
        Path("aeria.cpp"),
        out,
        "aeria",
        flags,
        native=os.name == "nt" and not args.wasm_only,
    )
    pack(configure(manifest(), "Aeria"), {"aeria": module}, out / "Aeria.kotone")
    print(out / "Aeria.kotone", len(module[0]), list(module[1]))


if __name__ == "__main__":
    main()
