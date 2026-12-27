"""Build Scatter with the Kotone v2 packer. No recordings or fitted files required."""

import argparse
import ctypes
import os
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parents[2] / "tools"))
import arp
from factory_rack import configure
from pack import cpp_module, pack

# id, name, description, unit, min, max, curve
PANEL = [
    (
        "detune",
        "失谐  Detune",
        "32 个锯齿波之间的音高差。小则干净，大则厚而散。",
        "%",
        0,
        300,
        "linear",
    ),
    ("upper", "高八度  Upper", "上方八度那一层的多少。", "%", 0, 100, "linear"),
    (
        "snap",
        "音头  Snap",
        "每个音开头从低处弹上来的幅度，约 15 毫秒到位。",
        "st",
        0,
        24,
        "linear",
    ),
    (
        "release",
        "收尾  Release",
        "音长结束以后声音消失要多久。",
        "ms",
        20,
        3000,
        "log",
    ),
    ("chorus", "合唱  Chorus", "两声部合唱的干湿比。", "%", 0, 100, "linear"),
    (
        "fat",
        "肥厚  Fatness",
        "压缩加削波的失真，响度自动补平。0 完全关闭，方便在 Mixer 上另挂效果。",
        "%",
        0,
        100,
        "linear",
    ),
    (
        "curve",
        "均衡  EQ",
        "低切 310 Hz、提 1.5 kHz、减 3.6 kHz，并收窄 600 Hz 以下。0 完全关闭。",
        "%",
        0,
        100,
        "linear",
    ),
    (
        "cutoff",
        "滤波  Cutoff",
        "失真之后的低通。全开时不经过滤波，做起伏就给它画自动化。",
        "Hz",
        150,
        20000,
        "log",
    ),
    ("level", "音量  Level", "整体输出增益。50 为出厂电平，向上还有 24 dB。", "%", 0, 100, "linear"),
]  # fmt: skip

DEFAULT = dict(
    rate="1/16",
    feel="直拍",
    gate=50,
    mode="上行",
    octaves="1",
    swing=0,
    spread=65,
    detune=100,
    upper=100,
    snap=7,
    release=215,
    chorus=64,
    fat=48,
    curve=100,
    cutoff=20000,
    level=50,
)
# Each preset lists what differs from the first one.
BANK = [
    ("drop", "碎步  ·  Saw Arp", {}),
    ("centre", "居中  ·  Centred", dict(spread=0)),
    ("pong", "乒乓  ·  Ping Pong", dict(spread=100, gate=40, release=150)),
    (
        "climb",
        "攀升  ·  Two Octaves",
        dict(mode="上下", octaves="2", spread=80, gate=60),
    ),
    (
        "triplet",
        "三连  ·  Triplet Roll",
        dict(rate="1/8", feel="三连", gate=70, spread=70, release=320),
    ),
    (
        "rush",
        "冲刺  ·  Riser",
        dict(rate="1/32", octaves="3", gate=80, spread=80, snap=3, cutoff=2400),
    ),
    (
        "pulse",
        "脉冲  ·  Chord Pulse",
        dict(mode="和弦", gate=45, spread=50, snap=4, upper=70),
    ),
    (
        "clean",
        "素胚  ·  Raw",
        dict(fat=0, curve=0),
    ),
]


def manifest():
    controls = arp.controls(**{k: DEFAULT[k] for k in arp.IDS})
    controls += [
        {
            "id": key,
            "name": name,
            "description": text,
            "type": "knob",
            "unit": unit,
            "min": low,
            "max": high,
            "default": DEFAULT[key],
            "curve": curve,
            "automatable": True,
        }
        for key, name, text, unit, low, high, curve in PANEL
    ]
    return {
        "formatVersion": 2,
        "name": "碎步  Scatter • Supersaw Arp",
        "instrumentId": "music.scatter.supersaw-arp.20261225",
        "dsp": {"abiVersion": 1, "stateVersion": 1, "portableEntry": True},
        "controls": controls,
        "structures": [{"id": "scatter"}],
        "defaultPreset": BANK[0][0],
        "presets": [
            {
                "id": key,
                "name": name,
                "structure": "scatter",
                "values": {
                    k: arp.value(k, v) if k in arp.IDS else v
                    for k, v in (DEFAULT | changes).items()
                },
            }
            for key, name, changes in BANK
        ],
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--wasm-only", action="store_true")
    args = parser.parse_args()
    if os.name == "nt":
        ctypes.windll.kernel32.SetPriorityClass(
            ctypes.windll.kernel32.GetCurrentProcess(), 0x40
        )
    dest = args.out.resolve()
    os.chdir(HERE)
    module = cpp_module(
        Path("scatter.cpp"),
        dest,
        "scatter",
        ["-Wall", "-Wextra", "-Werror", "-fno-math-errno", "-fdebug-compilation-dir=."],
        native=os.name == "nt" and not args.wasm_only,
    )
    pack(configure(manifest(), "Scatter"), {"scatter": module}, dest / "Scatter.kotone")
    print(dest / "Scatter.kotone", len(module[0]), list(module[1]))


if __name__ == "__main__":
    main()
