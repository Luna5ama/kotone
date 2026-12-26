"""Extra high-rate timing after short-buffer overruns. Run at normal priority."""

import hashlib
import json
from argparse import ArgumentParser
from pathlib import Path

import audition as au
from score import read
from validate import pressure

cli = ArgumentParser(description=__doc__)
cli.add_argument("instrument", type=Path)
cli.add_argument("--root", type=Path, default=Path(__file__).resolve().parents[3])
cli.add_argument("--out", type=Path, required=True)
a = cli.parse_args()
au.setup(a.root)
rep = {"sha256": hashlib.sha256(a.instrument.read_bytes()).hexdigest(), "timings": []}
for name, perf in [
    ("music", read(a.instrument.parent / "TideLights.mid")),
    ("stress", pressure()),
]:
    stats, x = au.play(
        a.instrument, perf, a.out.resolve(), name, rate=96000, block=512, repeat=2
    )
    rep["timings"].append(dict(piece=name, **stats, **au.summary(x, 96000)))
    print(name, stats["p99_us"], stats["max_us"], stats["overruns"], flush=True)
(a.out / "extra.json").write_text(json.dumps(rep, indent=2), encoding="utf8")
