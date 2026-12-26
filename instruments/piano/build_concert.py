import argparse
import shutil
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))
from build_f308 import package

cli = argparse.ArgumentParser()
cli.add_argument("--out", type=Path, required=True)
out = cli.parse_args().out
out.mkdir(parents=True, exist_ok=True)
header = Path(__file__).parent / ".local" / "F308Direct.h"
if not header.is_file():
    raise SystemExit(f"Missing calibrated {header}. See docs/build.md.")
shutil.copyfile(header, out / header.name)
package(out, direct=True)
