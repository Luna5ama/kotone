import argparse
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))
from pack import wire

cli = argparse.ArgumentParser()
cli.add_argument("--out", type=Path, required=True)
out = cli.parse_args().out
out.mkdir(parents=True, exist_ok=True)
wire(out, out / "Wire.kotone", native=True)
