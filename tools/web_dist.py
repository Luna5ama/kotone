"""Prepare the browser runtime alone, or build the self-contained Kotone player."""

import argparse
import json
import shutil
import subprocess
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


def player(folder):
    source = root / "src/web"
    if folder.resolve().is_relative_to(source):
        raise ValueError("Choose a web output folder outside the sources")
    subprocess.run(
        ["node", "bundle.mjs", str(folder.resolve())], cwd=source, check=True
    )
    for name in ("index.html", "player.css"):
        shutil.copyfile(source / name, folder / name)
    shutil.copytree(source / "midi", folder / "midi", dirs_exist_ok=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("instruments", type=Path, nargs="*")
    parser.add_argument(
        "--player",
        action="store_true",
        help="Build UI, MIDI library and default instruments",
    )
    parser.add_argument("--out", type=Path, default=root / "build/web")
    args = parser.parse_args()
    if not args.player and not args.instruments:
        parser.error("Pass instrument packages or use --player")
    if args.player:
        defaults = ["F308 Model", "Piano", "Glass", "Wire"]
        args.instruments = [
            root / "build/dist" / (n + ".kotone") for n in defaults
        ] + args.instruments
        for source in args.instruments:
            if not source.is_file():
                parser.error(f"Build the instrument first: {source}")
    args.out.mkdir(parents=True, exist_ok=True)
    if args.player:
        player(args.out)
    for name in ("kotone.js", "processor.js"):
        shutil.copyfile(root / "src/web" / name, args.out / name)
    for source in args.instruments:
        export(source, args.out)
