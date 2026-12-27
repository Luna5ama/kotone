"""Build only Arco, never the shared demo instruments."""

import argparse
import sys
from contextlib import chdir
from pathlib import Path

HERE = Path(__file__).resolve().parent
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument(
    "--root", type=Path, default=HERE.parents[1], help="Kotone source checkout"
)
parser.add_argument("--out", type=Path, required=True)
parser.add_argument("--wasm-only", action="store_true")
args = parser.parse_args()
args.root = args.root.resolve()
args.out = args.out.resolve()
sys.path.insert(0, str(args.root / "tools"))
from factory import add_ensemble, calibrate
from factory_rack import configure
from pack import cpp_module, pack

knobs = [
    ("pressure", "Bow pressure", "弓压，改变粘滑接触和上方泛音。"),
    ("point", "Near bridge", "弓点靠近琴桥，后续起音更明亮。"),
    ("vibrato", "Vibrato", "持音揉弦深度，短音自动保持清楚。"),
    ("grain", "Rosin", "松香与弓毛摩擦的沙感。"),
    ("tail", "Release", "离弦后的衰减时间。"),
    ("space", "Room", "短室内反射与扩散尾音。"),
    ("gain", "Output", "总输出电平。"),
    ("join", "Legato", "相邻音沿用弓速、揉弦和换指过渡的程度。零值独立起弓。"),
    ("wood", "Body", "琴体木质共振和弦的横向耦合量。"),
]
settings = [
    ("arco", "Arco • Clear", [45, 42, 45, 42, 53, 46, 100, 93, 77]),
    ("cantabile", "Cantabile • Solo", [49, 44, 59, 45, 64, 51, 98, 100, 86]),
    ("silk", "Silk • Chamber", [32, 25, 31, 29, 47, 26, 101, 73, 57]),
]
key = "arco"
manifest = {
    "instrumentId": "org.kotone.violin.arco.luce.v1",
    "name": "弦歌  Luce II • Arco Violin",
    "dsp": {"abiVersion": 1, "stateVersion": 1, "portableEntry": True},
    "structures": [{"id": key}],
    "controls": [
        {
            "id": k,
            "name": n,
            "description": d,
            "type": "knob",
            "unit": "%",
            "min": 0,
            "max": 150 if k == "gain" else 100,
            "default": settings[0][2][i],
            "curve": "linear",
            "automatable": True,
        }
        for i, (k, n, d) in enumerate(knobs)
    ],
    "defaultPreset": settings[0][0],
    "presets": [
        {
            "id": i,
            "name": n,
            "structure": key,
            "values": {k[0]: x for k, x in zip(knobs, values)},
        }
        for i, n, values in settings
    ],
}
# Use a stable source path in LLVM metadata as well as the Wasm module.
with chdir(HERE):
    module = cpp_module(
        Path("arco.cpp"),
        args.out,
        key,
        ["-fno-math-errno", "-fdebug-compilation-dir=."],
        native=False if args.wasm_only else None,
    )
dest = args.out / "Luce-Violin.kotone"
add_ensemble(manifest)
calibrate(manifest)
pack(configure(manifest, "Luce-Violin"), {key: module}, dest)
print(dest, dest.stat().st_size)
