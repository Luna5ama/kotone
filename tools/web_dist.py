"""Prepare the UI-free browser runtime and explicitly selected Wasm instruments."""

import argparse
import json
import shutil
from pathlib import Path

from pack import pack, root


def export(source, folder):
    data = json.loads(source.read_bytes())
    if data.get("formatVersion") != 2:
        raise ValueError(f"Rebuild {source} from source with Wasm first")
    modules = data.pop("modules")
    portable = {key: (bytes.fromhex(m["wasm"]), {}) for key, m in modules.items()}
    target = folder / source.name
    if target.resolve() == source.resolve():
        raise ValueError("Choose a separate web output folder")
    pack(data, portable, target)
    print(target)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("instruments", type=Path, nargs="+")
    parser.add_argument("--out", type=Path, default=root / "build/web")
    args = parser.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)
    for name in ("kotone.js", "processor.js"):
        shutil.copyfile(root / "src/web" / name, args.out / name)
    for source in args.instruments:
        export(source, args.out)
