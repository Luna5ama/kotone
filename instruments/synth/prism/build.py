"""Build six independent instruments. Sequencing and glide belong to Kotone."""

import argparse
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parents[2] / "tools"))
from pack import cpp_module, pack

# Name, display title, layer labels, dry-to-factory output trim.
BANKS = [
    ("Prism", "棱光  Prism • Lead", ["光晕", "扫频", "中心"], 0.074113),
    ("Cirrus", "卷云  Cirrus • Lead", [], 0.131399),
    ("Flint", "燧火  Flint • Lead", [], 0.374239),
    ("Halo", "星环  Halo • Chords", ["高八度", "原位"], 0.088040),
    ("Flux", "涡流  Flux • Bass", ["元音", "脉冲"], 0.232489),
    ("Trench", "深潜  Trench • Sub", [], 0.110034),
]


def rack(name, rhythmic):
    params = {}
    settings = {"params": params}
    if name in ("Prism", "Flint", "Flux", "Trench"):
        params.update(voice=2, glide=30.72 if name in ("Prism", "Flint") else 93.75)
    if name == "Cirrus":
        # This is the one strip with no processor between chorus and EQ.
        settings["enabled"] = {"chorus": True, "eq": True}
        params.update(
            voice=0,
            glide=21.896,
            chRate=0.608,
            chDelay=7.1,
            depth=1.7,
            width=90,
            voices=2,
            chMix=50,
            chFeed=0,
        )
        for i, (shape, hz, db, q) in enumerate(
            [
                (3, 226, 0, 0.71),
                (0, 425, -4.3, 0.69),
                (0, 1271, -1.8, 0.76),
                (0, 3902, -1.7, 0.67),
                (0, 10797, 0.3, 0.9),
                (4, 15065, 0, 0.71),
            ],
            1,
        ):
            for field, value in zip(("Type", "Freq", "Gain", "Q"), (shape, hz, db, q)):
                params[f"eq{i}{field}"] = value
    if rhythmic:
        params.update(mode=7, rate=4, gate=50 if name == "Flux" else 75, length=4)
        if name == "Flux":
            settings["steps"] = [{}, {}, {"pitch": 12}, {"pitch": 12}]
    return settings


def control(key, title, hint, default=100, high=150):
    return {
        "id": key,
        "name": title,
        "description": hint,
        "type": "knob",
        "unit": "%",
        "min": 0,
        "max": high,
        "default": default,
        "curve": "linear",
        "automatable": True,
    }


def manifest(name, title, layers):
    key = name.lower()
    controls = [
        control(
            f"mix{i}",
            f"{label}  Mix {i}",
            "单层效果之后的音量。100 保留原比例，0 静音。",
        )
        for i, label in enumerate(layers, 1)
    ]
    if name == "Trench":
        controls.append(
            control(
                "duck",
                "避让  Duck",
                "随速度每拍压低前半拍。默认关闭，调到 100 恢复完整避让。",
                0,
                100,
            )
        )
    controls.append(
        control("output", "音量  Level", "整体输出，100 为出厂电平。", 100, 200)
    )
    presets = []
    for pulse in [True, False] if name in ("Halo", "Flux", "Trench") else [False]:
        presets.append(
            {
                "id": "pulse" if pulse else "held",
                "name": "节奏  •  Pulse" if pulse else "长按  •  Held",
                "structure": key,
                "rack": rack(name, pulse),
                "values": {c["id"]: c["default"] for c in controls},
            }
        )
    return {
        "formatVersion": 2,
        "name": title,
        "instrumentId": f"music.prism.{key}.20261226",
        "dsp": {"abiVersion": 1, "stateVersion": 1, "portableEntry": True},
        "controls": controls,
        "structures": [{"id": key}],
        "defaultPreset": presets[0]["id"],
        "presets": presets,
    }


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("--out", type=Path, required=True)
    cli.add_argument("--wasm-only", action="store_true")
    args = cli.parse_args()
    for index, (name, title, labels, trim) in enumerate(BANKS):
        key = name.lower()
        module = cpp_module(
            HERE / "prism.cpp",
            args.out,
            key,
            [f"-DPATCH={index}", f"-DTRIM={trim}f", "-Wall", "-Wextra"],
            False if args.wasm_only else None,
        )
        pack(
            manifest(name, title, labels), {key: module}, args.out / (name + ".kotone")
        )
