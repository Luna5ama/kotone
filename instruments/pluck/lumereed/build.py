"""Build only Lume Reed in a caller-selected directory, with the Kotone v2 packer."""

import argparse
import ctypes
import os
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
# This order is part of the DSP ABI. Controls are all linear in the host.
PANEL = [
    ("glow", "萤光  Glow", "按住琴键，听簧片带出的合成泛音。调制轮可以继续推亮。"),
    (
        "touch",
        "槌尖  Tip",
        "向右让槌尖变硬，接触变短，敲出的高音和颗粒感更明显。下次触键生效。",
    ),
    (
        "ring",
        "余振  Ring",
        "向右减轻簧片的内部损耗，按住琴键时余音更长。下次触键生效。",
    ),
    ("drift", "浮动  Drift", "改变合成泛音的明暗起伏和左右漂移。调制轮会加强浮动。"),
    ("wood", "木腔  Wood", "调节木质底座的敲击共鸣、槌面摩擦和抬键声。"),
    ("lift", "松键  Lift", "向右减慢松键时的制音速度。延音踏板支持中间深度。"),
    ("room", "小厅  Room", "加入短促的房间反射，归零关闭。"),
    ("level", "音量  Level", "输出电平。重叠弹奏很多音时，可向左留出更多余量。"),
]
BANK = [
    ("lantern", "萤簧  ·  Lume Reed", (61, 43, 57, 55, 49, 48, 35, 76)),
    ("hush", "灯下  ·  By the Lamp", (19, 12, 51, 21, 37, 35, 19, 80)),
    ("tide", "潮汐  ·  Moon Tide", (94, 26, 79, 88, 19, 70, 55, 68)),
    ("pebble", "雨石  ·  Skipping Stones", (34, 88, 14, 44, 83, 12, 25, 74)),
]


def manifest():
    return {
        "formatVersion": 2,
        "name": "萤簧  Lume Reed",
        "instrumentId": "music.lumereed.kotone.20261213.a71c5b",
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
        "structures": [{"id": "lume_reed"}],
        "defaultPreset": BANK[0][0],
        "presets": [
            {
                "id": k,
                "name": n,
                "structure": "lume_reed",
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

    key = "lume_reed"
    dest = args.out.resolve()
    # Keep both the IR source name and the DIFile directory reproducible.
    os.chdir(HERE)
    module = cpp_module(
        Path("lumereed.cpp"),
        dest,
        key,
        ["-Wall", "-Wextra", "-Werror", "-fno-math-errno", "-fdebug-compilation-dir=."],
        native=os.name == "nt" and not args.wasm_only,
    )
    data = manifest()
    add_ensemble(data)
    calibrate(data)
    pack(configure(data, "LumeReed"), {key: module}, dest / "LumeReed.kotone")
    print(
        dest / "LumeReed.kotone",
        "Wasm bytes",
        len(module[0]),
        "native",
        list(module[1]),
    )


if __name__ == "__main__":
    main()
