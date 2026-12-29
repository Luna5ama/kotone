"""Build the Windows x64 VST3 and every instrument under instruments/."""

import argparse
import ctypes
import json
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path
from tempfile import TemporaryDirectory
from zipfile import ZIP_DEFLATED, ZipFile

from bank import read_bank, write_bank
from factory import LEVELS, calibrate
from factory_rack import configure
from factory_levels import apply_levels
from pack import WINDOWS, builtin, cpp_module, encode_module, pack, root

BUILD = root / "build"
HOST = BUILD / "host"
VERSION = re.search(
    r'^#define KOTONE_VERSION "(\d+\.\d+\.\d+)"',
    (root / "src/Version.h").read_text(encoding="utf8"),
    re.MULTILINE,
)[1]
DEFAULT_ZIP = BUILD / f"Kotone-v{VERSION}-Win64.zip"


def discover(folder):
    """One build entry per instrument or bank. Ignore caches and local inputs."""
    for path in sorted(folder.rglob("*")):
        parts = path.relative_to(folder).parts
        if any(p.startswith(".") or p in {"build", "__pycache__"} for p in parts):
            continue
        if path.is_file() and (
            path.name == "build.py"
            or path.match("build_*.py")
            or path.name.endswith(".instrument.json")
            or path.suffix.lower() == ".kotone"
        ):
            yield path


def compile_manifest(entry, out):
    data = json.loads(entry.read_text(encoding="utf-8-sig"))
    version = data["formatVersion"]
    if version not in (1, 2):
        raise ValueError(f"Unknown manifest version in {entry}")
    if data["instrumentId"] in LEVELS:
        configure(data, calibrate(data))
    apply_levels(data)
    modules = {}
    for struct in data["structures"]:
        key = struct["id"]
        if not re.fullmatch(r"[a-zA-Z0-9_-]+", key) or key in modules:
            raise ValueError(f"Invalid structure {key} in {entry}")
        src = entry.with_name(key + ".cpp")
        flags = ["-I" + str(entry.parent / ".local")]
        if version == 2:
            modules[key] = cpp_module(src, out, key, flags)
        else:
            # Keep the v1 native-only ABI and the original control layout.
            code = out / (key + ".bc")
            subprocess.run(
                [
                    "clang++",
                    "-std=c++20",
                    "-O3",
                    "-ffp-contract=off",
                    "--target=" + WINDOWS,
                    *flags,
                    "-emit-llvm",
                    "-c",
                    src,
                    "-o",
                    code,
                ],
                check=True,
            )
            modules[key] = code.read_bytes()
    name = entry.name.removesuffix(".instrument.json")
    dest = out / (name + ".kotone")
    if version == 2:
        pack(data, modules, dest)
    else:
        data["modules"] = modules
        write_bank(data, dest)


def check_bank(path):
    data = read_bank(path)
    version = data["formatVersion"]
    key = data["instrumentId"]
    bank = data["presets"]
    ids = {p["id"] for p in bank}
    structures = {s["id"] for s in data["structures"]}
    controls = data["controls"]
    if (
        not isinstance(key, str)
        or not key.strip()
        or version not in (1, 2)
        or data["dsp"]["abiVersion"] != 1
        or data["defaultPreset"] not in ids
        or len(ids) != len(bank)
        or len({c["id"] for c in controls}) != len(controls)
        or len(controls) > 128
        or len(structures) != len(data["structures"])
        or structures != set(data["modules"])
        or any(c["max"] <= c["min"] for c in controls)
    ):
        raise ValueError(f"Invalid instrument or default preset in {path}")
    for preset in bank:
        if preset["structure"] not in structures or any(
            not c["min"] <= preset["values"][c["id"]] <= c["max"] for c in controls
        ):
            raise ValueError(f"Invalid preset {preset['id']} in {path}")
    for m in data["modules"].values():
        if version == 1:
            if not m.startswith(b"BC\xc0\xde"):
                raise ValueError(f"Invalid native module in {path}")
        else:
            encode_module(m["wasm"], m.get("bitcode", {}))
    return key, len(bank)


# Folder names are also the category keys used by the editor.
CATEGORIES = {
    "Piano": "Pianos", "F308 Model": "Pianos", "D274": "Pianos",
    "Luce-Violin": "Strings", "Tutti": "Orchestral",
    "Wire": "Plucks", "Ricochet": "Plucks", "LumeReed": "Plucks",
    "Edge": "Leads", "Ebon": "Bass", "Alloy": "Bass",
    "Prism": "Leads", "Cirrus": "Leads", "Flint": "Leads",
    "Aurora": "Leads",
    "Halo": "Pads", "Flux": "Bass", "Trench": "Bass",
    "Aeria": "Vocals", "Holler": "Vocals", "LumeGrove": "Pads",
    "Glass": "Bells", "Scatter": "Arps",
}


# These three builders depend on private calibration or external source files.
# A fresh checkout can instead reuse their validated banks from a trusted ZIP.
LOCAL_BANKS = {
    "piano/build_concert.py": "dev.luna5ama.piano",
    "piano/d274/D274.instrument.json": "org.kotone.study.steinway.d274.resonance.202612",
    "pluck/ricochet/Ricochet.instrument.json": "dev.luna5ama.frisbee",
}


def reuse_banks(entries, archive, folder):
    folder.mkdir(parents=True)
    result = []
    with ZipFile(archive) as z:
        for entry in entries:
            key = LOCAL_BANKS.get(entry.relative_to(root / "instruments").as_posix())
            if not key:
                result.append(entry)
                continue
            name = LEVELS[key][0] + ".kotone"
            matches = [n for n in z.namelist()
                       if n.startswith("Kotone/Instruments/") and Path(n).name == name]
            # Releases predating the rename used the original preset in the filename.
            if not matches and name == "Ricochet.kotone":
                matches = [n for n in z.namelist()
                           if n.startswith("Kotone/Instruments/") and Path(n).name == "Frisbee Natural.kotone"]
            if len(matches) != 1:
                raise ValueError(f"Expected exactly one {name} in {archive}")
            target = folder / name
            target.write_bytes(z.read(matches[0]))
            if check_bank(target)[0] != key:
                raise ValueError(f"Wrong instrument ID for {name} in {archive}")
            if name == "Ricochet.kotone" and read_bank(target)["formatVersion"] == 1:
                raise ValueError("Ricochet needs a format 2 release with Wasm or a local source build")
            result.append(target)
    return result


def build_banks(entries, work, dest):
    dest.mkdir(parents=True)
    names, ids, catalog = {}, {}, {}
    count = 0
    for index, entry in enumerate(entries):
        print(f"[{index + 1}] {entry}", flush=True)
        out = work / str(index)
        out.mkdir(parents=True)
        if entry.suffix == ".py":
            subprocess.run(
                [sys.executable, "-B", entry, "--out", out], cwd=root, check=True
            )
        elif entry.suffix == ".json":
            compile_manifest(entry, out)
        else:
            shutil.copyfile(entry, out / entry.name)
        files = sorted(out.glob("*.kotone", case_sensitive=False))
        if not files:
            raise ValueError(f"{entry} produced no .kotone files in --out")
        for file in files:
            key, total = check_bank(file)
            for index_map, identity in [(names, file.name.casefold()), (ids, key)]:
                if identity in index_map:
                    raise ValueError(
                        f"Duplicate {identity} in {entry} and {index_map[identity]}"
                    )
                index_map[identity] = entry
            if key.startswith("music.aurora.parts."):
                category = "Plucks" if key.endswith(".pluck") else "Leads"
            else:
                category = CATEGORIES.get(file.stem, "Other")
            folder = dest / category
            folder.mkdir(exist_ok=True)
            bank = read_bank(file)
            write_bank(apply_levels(bank), folder / file.name)
            catalog[file.name] = {"name": bank["name"], "presets": total}
            count += total
    if not names:
        raise ValueError("No instrument build entries found")
    (dest / "library.json").write_text(
        json.dumps(catalog, ensure_ascii=False, indent=2), encoding="utf8"
    )
    print(f"Built {len(names)} instruments with {count} presets.", flush=True)


def build_plugin(stage):
    # Glass is the component's embedded startup sound, also used by tools/pack.py.
    builtin(stage / "Instruments" / CATEGORIES["Glass"] / "Glass.kotone", HOST)
    config = root / "kotone.local.json"
    local = (
        json.loads(config.read_text(encoding="utf-8-sig")) if config.exists() else {}
    )
    cmake = os.getenv("CMAKE") or shutil.which("cmake") or local.get("cmake")
    sdks = os.getenv("KOTONE_SDKS") or local.get("sdks")
    cache = HOST / "CMakeCache.txt"
    if cache.is_file():
        for line in cache.read_text(encoding="utf8").splitlines():
            if line.startswith("CMAKE_COMMAND:"):
                cmake = cmake or line.partition("=")[2]
            elif line.startswith("SDKS:"):
                sdks = sdks or line.partition("=")[2]
    if not cmake or not sdks:
        raise RuntimeError(
            "Set CMAKE and KOTONE_SDKS or provide kotone.local.json (docs/build.md)"
        )
    subprocess.run(
        [cmake, "-S", root, "-B", HOST, "-A", "x64", f"-DSDKS={sdks}"], check=True
    )
    subprocess.run(
        [
            cmake,
            "--build",
            HOST,
            "--config",
            "Release",
            "--target",
            "Kotone_vst3",
            "--parallel",
            "4",
        ],
        check=True,
    )
    clang = shutil.which("clang++")
    if not clang:
        raise RuntimeError("clang++ and LLVM-C.dll must be available together")
    llvm = Path(clang).with_name("LLVM-C.dll")
    shutil.copyfile(HOST / "Release/Kotone.vst3", stage / "Kotone.vst3")
    shutil.copyfile(llvm, stage / llvm.name)
    license_files = [
        root / "LICENSE",
        HOST / "miniz-3.1.0/LICENSE",
        root / "docs/THIRD-PARTY-NOTICES.txt",
        root / "instruments/CREDITS.txt",
    ]
    (stage / "LICENSE.txt").write_text(
        "\n\n".join(p.read_text(encoding="utf-8-sig").rstrip() for p in license_files)
        + "\n",
        encoding="utf8",
    )


def archive(stage, output):
    output.parent.mkdir(parents=True, exist_ok=True)
    # Publish only after a successful build and a complete archive readback.
    with TemporaryDirectory(dir=output.parent) as tmp:
        candidate = Path(tmp) / "Kotone.zip"
        with ZipFile(candidate, "w", compression=ZIP_DEFLATED, compresslevel=6) as z:
            for path in sorted(stage.rglob("*")):
                if path.is_file():
                    z.write(path, path.relative_to(stage.parent).as_posix())
        with ZipFile(candidate) as z:
            if bad := z.testzip():
                raise ValueError(f"ZIP checksum failure in {bad}")
        candidate.replace(output)
    print(f"Ready: {output}")


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument(
        "--list", action="store_true", help="Show discovered build entries"
    )
    cli.add_argument("--reuse-banks", type=Path, metavar="ZIP",
                     help="Use F308, D274 and Ricochet from a trusted Kotone release")
    cli.add_argument("--out", type=Path, default=DEFAULT_ZIP)
    args = cli.parse_args()
    entries = list(discover(root / "instruments"))
    if args.list:
        for path in entries:
            print(path.relative_to(root))
        return
    if os.name != "nt":
        cli.error("The VST3 release requires Windows x64.")
    if args.out.suffix.lower() != ".zip":
        cli.error("Choose a .zip output path.")
    kernel = ctypes.windll.kernel32
    kernel.SetPriorityClass(kernel.GetCurrentProcess(), 0x40)  # IDLE_PRIORITY_CLASS
    BUILD.mkdir(exist_ok=True)
    with TemporaryDirectory(dir=BUILD, prefix="release-") as tmp:
        work = Path(tmp)
        if args.reuse_banks:
            entries = reuse_banks(entries, args.reuse_banks, work / "reused")
        stage = work / "Kotone"
        build_banks(entries, work / "jobs", stage / "Instruments")
        build_plugin(stage)
        archive(stage, args.out.resolve())


if __name__ == "__main__":
    main()
