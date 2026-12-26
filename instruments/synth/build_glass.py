import argparse
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))
from pack import glass

cli = argparse.ArgumentParser()
cli.add_argument("--out", type=Path, required=True)
out = cli.parse_args().out
out.mkdir(parents=True, exist_ok=True)
glass(out, out / "Glass.kotone", native=True)
