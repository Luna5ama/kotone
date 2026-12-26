"""Compile example DSPs, or assemble a v2 instrument from prebuilt modules."""

import argparse
import hashlib
import json
import os
import re
import subprocess
import tarfile
import urllib.request
from pathlib import Path

root = Path(__file__).resolve().parents[1]
out = root / "build/dist"
WINDOWS = "x86_64-pc-windows-msvc"
SYSROOT = "wasi-sysroot-35.0+m"
SHA256 = "44eae14c5093874a6f1166107a78ee07422dfd054ba9be3d13763852eab2b3e5"


def sysroot():
    if "WASI_SYSROOT" in os.environ:
        return Path(os.environ["WASI_SYSROOT"])
    build = root / "build"
    path = build / SYSROOT
    if not (path / "lib/wasm32-wasip1/libc.a").exists():
        build.mkdir(exist_ok=True)
        archive = build / "sysroot.tar.gz"
        url = "https://github.com/WebAssembly/wasi-sdk/releases/download/wasi-sdk-35/wasi-sysroot-35.0%2Bm.tar.gz"
        urllib.request.urlretrieve(url, archive)
        with archive.open("rb") as f:
            if hashlib.file_digest(f, "sha256").hexdigest() != SHA256:
                raise ValueError("WASI sysroot checksum mismatch")
        with tarfile.open(archive) as tar:
            tar.extractall(build, filter="data")
    return path


def encode_module(wasm, bitcode):
    # Validate without instantiating or executing instrument code.
    subprocess.run(["node", root / "tools/validate.mjs"], input=wasm, check=True)
    for triple, bc in bitcode.items():
        if not re.fullmatch(r"[A-Za-z0-9_.+-]+", triple) or not bc.startswith(
            b"BC\xc0\xde"
        ):
            raise ValueError(f"Invalid bitcode for {triple}")
    return {"wasm": wasm.hex(), "bitcode": {k: b.hex() for k, b in bitcode.items()}}


def cpp_module(source, build, key, flags=(), native=None):
    build.mkdir(parents=True, exist_ok=True)
    wasm = build / (key + ".wasm")
    common = ["clang++", "-std=c++20", "-O3", "-ffp-contract=off", *flags, source]
    subprocess.run(
        [
            *common,
            "--target=wasm32-wasip1",
            f"--sysroot={sysroot()}",
            "-msimd128",
            "-mbulk-memory",
            "-nostdlib",
            "-lc",
            "-Wl,--no-entry,--export=kotone_v1,--export=__heap_base,--export-memory",
            "-o",
            wasm,
        ],
        check=True,
    )
    targets = {}
    if native is None:
        native = os.name == "nt"
    if native:
        bc = build / (key + ".bc")
        subprocess.run(
            [*common, "--target=" + WINDOWS, "-emit-llvm", "-c", "-o", bc], check=True
        )
        targets[WINDOWS] = bc.read_bytes()
    return wasm.read_bytes(), targets


def rust_module(build, native):
    common = [
        "rustc",
        "--edition=2024",
        "-Cpanic=abort",
        "-Copt-level=3",
        "-Ccodegen-units=1",
        root / "instruments/pluck/reed.rs",
    ]
    wasm = build / "strings.wasm"
    subprocess.run(
        [
            *common,
            "--target=wasm32-unknown-unknown",
            "--crate-type=cdylib",
            "-Clink-arg=--export=__heap_base",
            "-o",
            wasm,
        ],
        check=True,
    )
    targets = {}
    if native:
        bc = build / "strings.bc"
        subprocess.run(
            [
                *common,
                "--target=" + WINDOWS,
                "--crate-type=lib",
                "--emit=llvm-bc",
                "-o",
                bc,
            ],
            check=True,
        )
        targets[WINDOWS] = bc.read_bytes()
    return wasm.read_bytes(), targets


def pack(manifest, modules, dest):
    ids = [s["id"] for s in manifest["structures"]]
    if not ids or len(set(ids)) != len(ids) or set(ids) != set(modules):
        raise ValueError("Supply exactly one module per structure")
    if manifest["dsp"]["abiVersion"] != 1 or any(
        p["structure"] not in modules for p in manifest["presets"]
    ):
        raise ValueError("Unsupported ABI or unknown structure")
    dsp = dict(manifest["dsp"])
    dsp.pop("targets", None)
    presets = manifest["presets"]
    if not any(p["id"] == manifest["defaultPreset"] for p in presets):
        raise ValueError("Unknown default preset")
    controls = manifest["controls"]
    if len(controls) > 128 or len({c["id"] for c in controls}) != len(controls):
        raise ValueError("Expected at most 128 distinct controls")
    for c in controls:
        if not c["min"] < c["max"] or (c["curve"] == "log" and c["min"] <= 0):
            raise ValueError(f"Invalid range for {c['id']}")
        if "steps" in c:
            # One label for each whole number from min to max.
            whole = all(v == int(v) for v in (c["min"], c["max"]))
            if (
                c["curve"] != "linear"
                or not whole
                or len(c["steps"]) != c["max"] - c["min"] + 1
                or any(p["values"][c["id"]] % 1 for p in presets)
            ):
                raise ValueError(f"Invalid steps for {c['id']}")
        if any(not c["min"] <= p["values"][c["id"]] <= c["max"] for p in presets):
            raise ValueError(f"Invalid preset value for {c['id']}")
    data = dict(
        manifest,
        formatVersion=2,
        dsp=dsp,
        modules={k: encode_module(*modules[k]) for k in ids},
    )
    dest.parent.mkdir(exist_ok=True, parents=True)
    tmp = dest.with_suffix(".tmp")
    tmp.write_text(
        json.dumps(data, ensure_ascii=False, allow_nan=False), encoding="utf8"
    )
    tmp.replace(dest)


def assemble(src, dest, wasm_only):
    manifest = json.loads(src.read_text(encoding="utf8"))
    modules = {}
    for structure in manifest["structures"]:
        key = structure["id"]
        if not re.fullmatch(r"[A-Za-z0-9_-]+", key):
            raise ValueError("Expected a simple structure ID")
        targets = {}
        if not wasm_only:
            for file in sorted(src.parent.glob(key + ".*.bc")):
                targets[file.name[len(key) + 1 : -3]] = file.read_bytes()
        modules[key] = (src.parent / (key + ".wasm")).read_bytes(), targets
    pack(manifest, modules, dest)


def glass(build, dest, native):
    m = json.loads((root / "docs/example.instrument.json").read_text(encoding="utf8"))
    modules = {
        name: cpp_module(
            root / "instruments/synth/glass.cpp",
            build,
            name,
            ["-DTWIN"] if name == "twin" else [],
            native,
        )
        for name in ("pair", "twin")
    }
    pack(m, modules, dest)


def wire(build, dest, native):
    build.mkdir(parents=True, exist_ok=True)
    m = json.loads((root / "docs/example.instrument.json").read_text(encoding="utf8"))
    m.update(
        name="木鸣  Timber",
        instrumentId="org.example.kotone.wire",
        defaultPreset="wood",
        controls=[
            {
                "id": "bridge",
                "name": "Coupling",
                "description": "琴弦经共鸣板传递给其他琴弦的振动量。",
                "type": "knob",
                "unit": "",
                "min": 0,
                "max": 1,
                "default": 0.6,
                "curve": "linear",
                "automatable": True,
            },
            m["controls"][0],
        ],
        structures=[{"id": "strings"}],
        presets=[
            {
                "id": "wood",
                "name": "Wood",
                "structure": "strings",
                "values": {"bridge": 0.8, "tone": 22},
            },
            {
                "id": "wire",
                "name": "Wire",
                "structure": "strings",
                "values": {"bridge": 0.2, "tone": 95},
            },
        ],
    )
    m["controls"][1]["description"] = "向右转会减轻琴弦高频阻尼，让拨弦更清亮。"
    pack(m, {"strings": rust_module(build, native)}, dest)


def builtin(source, host):
    host.mkdir(exist_ok=True, parents=True)
    header = host / "default.h"
    text = (
        'static const char initial[]=R"kt('
        + source.read_text(encoding="utf8")
        + ')kt";'
    )
    if not header.is_file() or header.read_text(encoding="utf8") != text:
        header.write_text(text, encoding="utf8")


def examples(native):
    build = root / "build"
    glass(build, out / "Glass.kotone", native)
    wire(build, out / "Wire.kotone", native)
    builtin(out / "Glass.kotone", build / "host")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--wasm-only", action="store_true")
    parser.add_argument("files", nargs="*", type=Path)
    args = parser.parse_args()
    if not args.files:
        examples(os.name == "nt" and not args.wasm_only)
    elif len(args.files) == 2:
        assemble(*args.files, args.wasm_only)
    else:
        parser.error("expected manifest.json and output.kotone")
