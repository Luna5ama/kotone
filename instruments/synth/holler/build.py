"""Build Holler, a pitched vocal call for the Kotone v2 runtime."""

import argparse
import ctypes
import os
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parents[2] / "tools"))
from factory_rack import configure
from pack import cpp_module, pack

PANEL = [
    ("scoop", "上挑  Scoop", "每次开口从下方起音，再向上挑。归零可以按键定音。"),
    (
        "speed",
        "发音时长  Length",
        "拉伸或缩短整个呼喊动作，按住会保留一点尾音。下次触键生效。",
    ),
    ("vowel", "口型  Vowel", "从收圆的「呜」过渡到张口的「呃、啊」。改变前两处共振。"),
    ("push", "发力  Push", "声门闭合的力度与高次谐波。调制轮可再推亮。"),
    ("air", "气声  Air", "随气流和开口变化的呼吸声。"),
    ("crowd", "叠唱  Crowd", "增加三条起音、音高与口型各自变化的伴唱。"),
    ("drift", "颤动  Drift", "增加声带细微的不规则起伏和松弛感。"),
    ("release", "收音  Release", "松键后气流停止的速度。延音踏板可延迟收音。"),
    ("space", "回响  Space", "柔和的早期反射与扩散混响。归零关闭。"),
    ("tail", "余响  Tail", "空间的衰减时间。"),
    ("width", "宽度  Width", "左右声部与反射的分离程度。归零为单声道。"),
    ("level", "音量  Level", "输出增益。50 为基准，100 增加约 12 dB。"),
    (
        "echo",
        "回声  Echo",
        "居中的单次回声，按触键时的工程速度延迟一个附点八分音符。归零关闭。",
    ),
]

# Scoop, length, vowel, push, air, crowd, drift, release, space, tail, width, level, echo
INTRO = (68, 50, 39, 52, 33, 66, 36, 54, 88, 76, 70, 50)
BANK = [
    ("call", "远呼  ·  Distant Call", (*INTRO, 0)),
    ("close", "近声  ·  Dry Call", (68, 50, 39, 52, 33, 66, 36, 54, 0, 53, 70, 50, 0)),
    ("short", "短喊  ·  Uh", (48, 24, 67, 68, 41, 51, 43, 23, 27, 30, 59, 47, 0)),
    ("round", "圆口  ·  Woo", (80, 61, 21, 43, 21, 34, 44, 55, 55, 60, 71, 51, 0)),
    ("choir", "齐呼  ·  Gallery", (50, 82, 53, 47, 45, 95, 68, 68, 81, 72, 92, 46, 0)),
    (
        "straight",
        "直音  ·  Open Voice",
        (0, 77, 58, 61, 30, 26, 19, 42, 33, 44, 55, 49, 0),
    ),
    ("reply", "回声  ·  Soft Echo", (*INTRO, 56)),
]


def manifest():
    ids = [x[0] for x in PANEL]
    return {
        "formatVersion": 2,
        "name": "呼声  Holler • Vocal Call",
        "instrumentId": "music.holler.vocal-call.20261225",
        "dsp": {"abiVersion": 1, "stateVersion": 1, "portableEntry": True},
        "controls": [
            {
                "id": k,
                "name": n,
                "description": d,
                "type": "knob",
                "min": 0,
                "max": 100,
                "unit": "%",
                "default": v,
                "curve": "linear",
                "automatable": True,
            }
            for (k, n, d), v in zip(PANEL, BANK[0][2], strict=True)
        ],
        "structures": [{"id": "holler"}],
        "defaultPreset": BANK[0][0],
        "presets": [
            {
                "id": k,
                "name": n,
                "structure": "holler",
                "values": dict(zip(ids, v, strict=True)),
            }
            for k, n, v in BANK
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
        Path("holler.cpp"),
        dest,
        "holler",
        ["-Wall", "-Wextra", "-Werror", "-fno-math-errno", "-fdebug-compilation-dir=."],
        native=os.name == "nt" and not args.wasm_only,
    )
    pack(configure(manifest(), "Holler"), {"holler": module}, dest / "Holler.kotone")
    print(dest / "Holler.kotone", len(module[0]), list(module[1]))


if __name__ == "__main__":
    main()
