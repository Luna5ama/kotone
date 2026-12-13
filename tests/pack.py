"""Run after tools/pack.py. Exercise the public prebuilt-module CLI."""

import json
import subprocess
import sys
import tempfile
from pathlib import Path

root = Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory() as tmp:
    folder = Path(tmp)
    manifest = folder / "manifest.json"
    manifest.write_bytes((root / "docs/example.instrument.json").read_bytes())
    dest = folder / "test.kotone"
    cmd = [sys.executable, root / "tools/pack.py", manifest, dest]
    for key in ("pair", "twin"):
        (folder / f"{key}.wasm").write_bytes((root / f"build/{key}.wasm").read_bytes())
    # Only packaging is under test here. These markers are never executed.
    for triple in ("x86_64-pc-windows-msvc", "aarch64-apple-darwin"):
        (folder / f"pair.{triple}.bc").write_bytes(b"BC\xc0\xde" + triple.encode())
    subprocess.run(cmd, check=True)
    pack = json.loads(dest.read_text("utf8"))
    assert pack["formatVersion"] == 2
    assert len(pack["modules"]["pair"]["bitcode"]) == 2
    assert not pack["modules"]["twin"]["bitcode"]
    subprocess.run([*cmd, "--wasm-only"], check=True)
    before = dest.read_bytes()
    for key, module in json.loads(before)["modules"].items():
        assert not module["bitcode"]
        assert module["wasm"] == pack["modules"][key]["wasm"]
    twin = folder / "twin.wasm"
    twin.unlink()
    for invalid in (None, b"\0asm\1\0\0\0", b"not wasm"):
        if invalid:
            twin.write_bytes(invalid)
        assert subprocess.run(cmd, check=False, capture_output=True).returncode != 0
        assert dest.read_bytes() == before
print("Multi-target, Wasm-only and failed replacement passed")
