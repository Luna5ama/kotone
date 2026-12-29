"""Prepare the browser runtime alone, or build the self-contained Kotone player."""

import argparse
import json
import shutil
import subprocess
from pathlib import Path
from tempfile import TemporaryDirectory
from zipfile import ZipFile

from bank import read_bank
from pack import pack, root

# The index is part of the player's share URL. Keep optional slots stable when
# building a subset of the library.
CORE = [
    ("F308 Model", "F308", "Concert grand", "三角钢琴"),
    ("Piano", "Piano", "Acoustic piano", "原声钢琴"),
    ("Glass", "Glass FM", "FM synthesis", "FM 合成"),
    ("Wire", "Timber", "Plucked strings", "拨弦乐器"),
]
EXTRAS = [
    ("D274", "D-274", "Resonance grand", "音乐会三角钢琴"),
    ("Luce-Violin", "Luce II", "Arco violin", "弓奏小提琴"),
    ("LumeReed", "Lume Reed", "Reed keys", "萤簧 · 混合键盘"),
    ("LumeGrove", "Lume Grove", "Bowed keys", "绒林 · 混合键盘"),
    ("Aurora", "Aurora", "EDM leads", "极光 · 主奏"),
    ("Prism", "Prism", "Lead synth", "棱光 · 主奏"),
    ("Cirrus", "Cirrus", "Lead synth", "卷云 · 主奏"),
    ("Flint", "Flint", "Lead synth", "燧火 · 主奏"),
    ("Scatter", "Scatter", "Supersaw arp", "碎步 · 爬音"),
    ("Alloy", "Alloy", "Bass synth", "合金 · 贝斯"),
    ("Ebon", "Ebon", "Hammer bass", "沉键 · 贝斯"),
    ("Flux", "Flux", "Bass synth", "涡流 · 贝斯"),
    ("Trench", "Trench", "Sub bass", "深潜 · 低音"),
    ("Halo", "Halo", "Chord pad", "星环 · 铺底"),
    ("Tutti", "Tutti", "Orchestra hit", "齐奏 · 管弦"),
    ("Aeria", "Aeria", "Vocal pad", "浮声 · 人声"),
    ("Holler", "Holler", "Vocal call", "呼声 · 人声"),
]


def catalog(folder):
    return CORE + [
        row if (folder / (row[0] + ".kotone")).is_file() else None for row in EXTRAS
    ]


def extract_catalog(archive, dist):
    # Share links use fixed indices. Require an explicit slot for new Wasm banks.
    required = {name + ".kotone" for name, *_ in CORE + EXTRAS}
    seen = set()
    for entry in archive.infolist():
        path = entry.filename
        if not path.startswith("Kotone/Instruments/") or not path.endswith(".kotone"):
            continue
        filename = Path(path).name
        if filename in seen:
            raise ValueError(f"Duplicate instrument: {filename}")
        seen.add(filename)
        raw = archive.read(entry)
        if filename in required:
            (dist / filename).write_bytes(raw)
            continue
        bank = read_bank(raw)
        # Keep the two leads available for local import only, even in format 2.
        key = bank["instrumentId"]
        if (bank["formatVersion"] == 1 or key.startswith("music.aurora.parts.")
                or key in {"dev.luna5ama.frontline", "dev.luna5ama.frisbee"}):
            continue
        raise ValueError(f"Add {filename} to EXTRAS or explicitly exclude it")
    if missing := required - seen:
        raise ValueError(f"Missing web instruments: {sorted(missing)}")


def export(source, folder):
    data = read_bank(source)
    if data.get("formatVersion") != 2:
        raise ValueError(f"Rebuild {source} from source with Wasm first")
    modules = data.pop("modules")
    portable = {key: (m["wasm"], {}) for key, m in modules.items()}
    target = folder / source.name
    if target.resolve() == source.resolve():
        raise ValueError("Choose a separate web output folder")
    pack(data, portable, target)
    print(target)


def player(folder, instruments):
    source = root / "src/web"
    if folder.resolve().is_relative_to(source):
        raise ValueError("Choose a web output folder outside the sources")
    subprocess.run(
        ["node", "bundle.mjs", str(folder.resolve()), json.dumps(instruments)],
        cwd=source,
        check=True,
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
    parser.add_argument(
        "--release", type=Path,
        help="Build the complete player from a Kotone release ZIP into an empty directory",
    )
    args = parser.parse_args()
    if args.release:
        if args.instruments or (args.out.exists() and any(args.out.iterdir())):
            parser.error("--release requires an empty output and no extra instruments")
        args.player = True
    if not args.player and not args.instruments:
        parser.error("Pass instrument packages or use --player")
    with TemporaryDirectory() as tmp:
        dist = root / "build/dist"
        if args.release:
            # Never copy host files or native-only instruments to the site.
            dist = Path(tmp)
            with ZipFile(args.release) as archive:
                extract_catalog(archive, dist)
        if args.player:
            defaults = catalog(dist)
            args.instruments = [
                dist / (row[0] + ".kotone") for row in defaults if row
            ] + args.instruments
            for source in args.instruments:
                if not source.is_file():
                    parser.error(f"Build the instrument first: {source}")
        args.out.mkdir(parents=True, exist_ok=True)
        if args.player:
            player(args.out, defaults)
        for name in ("kotone.js", "processor.js"):
            shutil.copyfile(root / "src/web" / name, args.out / name)
        for source in args.instruments:
            export(source, args.out)
