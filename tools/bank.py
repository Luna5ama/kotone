"""Kotone ZIP container. Module values in memory are bytes, never disk paths."""

import json
import re
from io import BytesIO
from tempfile import NamedTemporaryFile
from pathlib import Path
from zipfile import ZIP_DEFLATED, ZIP_STORED, ZipFile, ZipInfo

LIMIT = 64 * 1024 * 1024


def transform(data, convert):
    modules = {}
    for key, m in data["modules"].items():
        if data["formatVersion"] == 1:
            modules[key] = convert(m)
        else:
            modules[key] = {
                "wasm": convert(m["wasm"]),
                "bitcode": {t: convert(v) for t, v in m.get("bitcode", {}).items()},
            }
    return dict(data, modules=modules)


def read_bank(source, *, hex_strings=False):
    raw = source if isinstance(source, bytes) else source.read_bytes()
    if not raw.startswith(b"PK"):
        data = json.loads(raw)
        return data if hex_strings else transform(data, bytes.fromhex)
    if len(raw) > LIMIT:
        raise ValueError("Oversized Kotone archive")
    with ZipFile(BytesIO(raw)) as archive:
        entries = archive.infolist()
        if (
            len(entries) > 4096
            or len(set(archive.namelist())) != len(entries)
            or sum(e.file_size for e in entries) > LIMIT
            or any(e.compress_type not in (ZIP_STORED, ZIP_DEFLATED) for e in entries)
        ):
            raise ValueError("Invalid Kotone directory")
        data = json.loads(archive.read("manifest.json"))
        if data.pop("containerVersion") != 1:
            raise ValueError("Unsupported Kotone container")
        seen = set()

        def read(name):
            if name in seen or not name.startswith("modules/"):
                raise ValueError("Invalid module reference")
            seen.add(name)
            value = archive.read(name)
            return value.hex() if hex_strings else value

        return transform(data, read)


def write_bank(data, dest):
    entries = {}
    modules = {}
    for i, (key, m) in enumerate(data["modules"].items()):
        base = f"modules/{i}/"
        if data["formatVersion"] == 1:
            modules[key] = base + "native.bc"
            entries[modules[key]] = m
            continue
        entries[base + "portable.wasm"] = m["wasm"]
        targets = {}
        for triple, bc in m.get("bitcode", {}).items():
            if not re.fullmatch(r"[A-Za-z0-9_.+-]+", triple):
                raise ValueError("Invalid target")
            targets[triple] = base + triple + ".bc"
            entries[targets[triple]] = bc
        modules[key] = {"wasm": base + "portable.wasm", "bitcode": targets}
    manifest = dict(data, modules=modules, containerVersion=1)
    entries["manifest.json"] = json.dumps(
        manifest, ensure_ascii=False, allow_nan=False, separators=(",", ":")
    ).encode()
    if len(entries) > 4096 or sum(map(len, entries.values())) > LIMIT:
        raise ValueError("Oversized Kotone bank")
    dest.parent.mkdir(exist_ok=True, parents=True)
    with NamedTemporaryFile(dir=dest.parent, delete=False) as tmp:
        path = Path(tmp.name)
    try:
        with ZipFile(path, "w") as archive:
            for name, value in entries.items():
                archive.writestr(ZipInfo(name), value, compress_type=ZIP_DEFLATED)
        if path.stat().st_size > LIMIT:
            raise ValueError("Oversized Kotone archive")
        path.replace(dest)
    finally:
        path.unlink(missing_ok=True)


def read_state(raw):
    """Decode the CLAP payload for test hosts that use legacy JSON fixtures."""
    if not raw.startswith(b"PK"):
        return json.loads(raw)
    with ZipFile(BytesIO(raw)) as archive:
        state = json.loads(archive.read("state.json"))
    return dict(state, pack=read_bank(raw, hex_strings=True))
