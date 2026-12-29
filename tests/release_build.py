"""Check release layout, discovery of new instruments and conflict handling."""

import json
import sys
from pathlib import Path
from tempfile import TemporaryDirectory
from zipfile import ZipFile

root = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(root / "tools"))
from bank import read_bank
from release import DEFAULT_ZIP, LOCAL_BANKS, build_banks, discover, reuse_banks


def verify(output):
    with ZipFile(output) as package:
        files = set(package.namelist())
        assert len(files) == len(package.namelist())
        instruments = {
            name
            for name in files
            if name.startswith("Kotone/Instruments/") and name.endswith(".kotone")
        }
        assert all(len(Path(name).parts) == 4 for name in instruments)
        assert files - instruments == {
            "Kotone/Instruments/library.json",
            "Kotone/Kotone.vst3",
            "Kotone/LLVM-C.dll",
            "Kotone/LICENSE.txt",
        }
        assert package.testzip() is None
        catalog = json.loads(package.read("Kotone/Instruments/library.json"))
        assert set(catalog) == {Path(n).name for n in instruments}
        for n in instruments:
            assert package.read(n).startswith(b"PK")
            bank = read_bank(package.read(n))
            if Path(n).stem in ("Edge", "Ricochet"):
                assert bank["formatVersion"] == 2
                for module in bank["modules"].values():
                    assert module["wasm"].startswith(b"\0asm")
                    assert module["bitcode"]["x86_64-pc-windows-msvc"].startswith(b"BC")
            assert catalog[Path(n).name] == {"name": bank["name"], "presets": len(bank["presets"])}
        assert "Kotone/Instruments/Plucks/Ricochet.kotone" in instruments
        assert "Kotone/Instruments/Leads/Edge.kotone" in instruments
        assert "Kotone/Instruments/Leads/Aurora.kotone" in instruments
        assert catalog["Aurora.kotone"]["presets"] >= 13
        parts = [n for n in instruments if Path(n).stem.startswith("Aurora ")]
        assert len([n for n in parts if n.endswith(" Lead.kotone")]) >= 11
        assert len([n for n in parts if n.endswith(" Pluck.kotone")]) >= 8
        for part in parts:
            category = "Plucks" if part.endswith(" Pluck.kotone") else "Leads"
            assert Path(part).parent.name == category
            assert catalog[Path(part).name]["presets"] == 1
        template = read_bank(package.read("Kotone/Instruments/Bells/Glass.kotone"), hex_strings=True)
        assert any(name.endswith("LumeGrove.kotone") for name in instruments)
        assert any(name.endswith("LumeReed.kotone") for name in instruments)

    with TemporaryDirectory() as tmp:
        base = Path(tmp)
        entries = list(discover(root / "instruments"))
        reused = reuse_banks(entries, output, base / "reuse")
        assert len(reused) == len(entries)
        assert sum(p.parent == base / "reuse" for p in reused) == len(LOCAL_BANKS)
        with ZipFile(base / "bad.zip", "w") as bad:
            bad.writestr("Kotone/Instruments/F308 Model.kotone", json.dumps(template))
        try:
            reuse_banks([root / "instruments/piano/build_concert.py"], base / "bad.zip", base / "bad")
        except ValueError as error:
            assert "Wrong instrument ID" in str(error)
        else:
            raise AssertionError("Accepted a different instrument as F308")
        tree = base / "instruments"
        source = tree / "new type/new bank"
        source.mkdir(parents=True)
        for name in ("build", "__pycache__", ".local"):
            (source / name).mkdir()
            (source / name / "stale.kotone").write_bytes(b"")
        entry = source / "build.py"
        entry.write_text(
            "import sys, pathlib\n"
            "assert sys.argv[1] == '--out'\n"
            "out = pathlib.Path(sys.argv[2])\n"
            "(out/'New.kotone').write_bytes(pathlib.Path(__file__).with_name('bank.json').read_bytes())\n"
            "(out/'scratch.wav').touch()\n",
            encoding="utf8",
        )
        (source / "bank.json").write_text(json.dumps(template), encoding="utf8")
        second = tree / "new type/Extra.kotone"
        second.write_text(
            json.dumps(template | {"instrumentId": "new.id"}), encoding="utf8"
        )
        assert set(discover(tree)) == {entry, second}
        dest = base / "output"
        build_banks(discover(tree), base / "work", dest)
        assert {p.name for p in (dest / "Other").iterdir()} == {"New.kotone", "Extra.kotone"}
        for i, name in enumerate(("new.kotone", "Copy.kotone")):
            duplicate = tree / name
            duplicate.write_text(json.dumps(template), encoding="utf8")
            try:
                build_banks([entry, duplicate], base / f"work{i}", base / f"test{i}")
            except ValueError as error:
                expected = "new.kotone" if i == 0 else template["instrumentId"]
                assert f"Duplicate {expected} " in str(error), error
            else:
                raise AssertionError(f"Accepted duplicate {name}")
    print("Release tree, recursive discovery, isolation and duplicate checks passed.")


if __name__ == "__main__":
    verify(Path(sys.argv[1]) if len(sys.argv) > 1 else DEFAULT_ZIP)
