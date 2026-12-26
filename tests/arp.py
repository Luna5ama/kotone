"""Check the order and timing of instruments/arp.h. Needs only clang++."""

import ctypes
import subprocess
import sys
from pathlib import Path
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
from arp import IDS, value

SHIM = r"""
#include <math.h>
namespace {
#include "arp.h"
Arp arp;
}
struct Out { int frame, key; float side, hold; };
extern "C" __declspec(dllexport) int play(const float *in, int events, int frames,
    int block, float sr, float *p, Out *out) {
  arp = {};
  int at = 0, e = 0, n = 0;
  while (at < frames) {
    for (; e < events && int(in[4 * e]) <= at; ++e) {
      int kind = int(in[4 * e + 1]), key = int(in[4 * e + 2]);
      float v = in[4 * e + 3];
      if (kind == 0) arp.note(key, 100, v);
      if (kind == 1) arp.pedal(v);
      if (kind == 2) arp.tempo(v);
      if (kind == 3) p[key] = v;
    }
    int end = (at / block + 1) * block;
    if (end > frames) end = frames;
    if (e < events && int(in[4 * e]) < end) end = int(in[4 * e]);
    int m = arp.until(end - at, sr, p,
      [&](int k, float, float, float s, float h) { out[n++] = {at, k, s, h}; },
      [&](int k) { out[n++] = {at, k, 0, 0}; });
    arp.advance(m);
    at += m;
  }
  return n;
}
"""


class Out(ctypes.Structure):
    _fields_ = [
        ("frame", ctypes.c_int),
        ("key", ctypes.c_int),
        ("side", ctypes.c_float),
        ("hold", ctypes.c_float),
    ]


SR, BPM = 48000, 120  # a sixteenth is 6000 frames
S = SR * 60 // BPM // 4
LATE = 24  # guard in frames
KNOBS = {
    "rate": "1/16",
    "feel": "直拍",
    "gate": 50,
    "mode": "上行",
    "octaves": "1",
    "swing": 0,
    "spread": 0,
}


def tests(play):
    def run(events, steps, block=512, **knobs):
        flat = [0, 2, 0, BPM]
        for event in sorted(events, key=lambda e: e[0]):
            flat += event
        p = [float(value(k, (KNOBS | knobs)[k])) for k in IDS]
        out = (Out * 9999)()
        n = play(
            (ctypes.c_float * len(flat))(*flat),
            len(flat) // 4,
            round(steps * S),
            block,
            SR,
            (ctypes.c_float * len(p))(*p),
            out,
        )
        return [(o.frame, o.key, o.side, o.hold) for o in out[:n]]

    def chord(a, b, *keys):
        return [(round(a * S), 0, k, 0.8) for k in keys] + [
            (round(b * S), 0, k, 0) for k in keys
        ]

    on = lambda rows: [r for r in rows if r[2]]
    keys = lambda rows: [r[1] for r in on(rows)]
    held = chord(0, 99, 64, 60, 67)

    orders = {
        "上行": [60, 64, 67, 60, 64, 67, 60],
        "下行": [67, 64, 60, 67, 64, 60, 67],
        "上下": [60, 64, 67, 64, 60, 64, 67],
        "下上": [67, 64, 60, 64, 67, 64, 60],
        "顺序": [64, 60, 67, 64, 60, 67, 64],
    }
    for mode, expected in orders.items():
        assert keys(run(held, 7, mode=mode)) == expected, mode
    assert keys(run(held, 7, octaves="2")) == [60, 64, 67, 72, 76, 79, 60]
    assert keys(run(held, 2, mode="和弦")) == [60, 64, 67] * 2
    shuffled = keys(run(held, 200, mode="随机"))
    assert set(shuffled) == {60, 64, 67}
    assert all(a != b for a, b in zip(shuffled, shuffled[1:]))

    rows = on(run(held, 7))
    assert [r[0] for r in rows] == [0] + [i * S + LATE for i in range(1, 7)]
    assert [r[2] for r in rows] == [-1, 1, -1, 1, -1, 1, -1]
    assert all(abs(r[3] - S / 2) < 0.01 for r in rows)

    # Fractions of a bar, dotted and triplet.
    for rate, feel, length in (
        ("1/1", "直拍", 16),
        ("1/8", "直拍", 2),
        ("1/8", "附点", 3),
        ("1/8", "三连", 4 / 3),
        ("1/32", "直拍", 0.5),
        ("1/64", "直拍", 0.25),
    ):
        rows = on(run(held, 48.6, rate=rate, feel=feel))
        assert len(rows) == int(48.6 / length) + 1, (rate, feel)
        for i, r in enumerate(rows[1:], 1):
            assert 0 <= r[0] - i * length * S - LATE < 1.01, (rate, feel, i, r)
    late = [r[0] for r in on(run(held, 4, swing=100))]
    assert late == [0, S * 4 // 3 + LATE, 2 * S + LATE, S * 10 // 3 + LATE]

    # Changing gear in the middle keeps the grid of the bar.
    gear = lambda at, label: (round(at * S), 3, 0, value("rate", label))
    rows = on(run([*held, gear(3.5, "1/8"), gear(8.6, "1/32")], 10.2))
    assert [round((r[0] - LATE) / S, 1) for r in rows[1:]] == [
        1, 2, 3, 4, 6, 8, 9, 9.5, 10,
    ]  # fmt: skip

    # A new chord on the beat replaces the old one, whichever event is first.
    legato = chord(0, 4, 60, 64) + chord(4, 8, 65, 60)
    for events in (legato, legato[::-1]):
        rows = on(run(events, 8.4))
        assert [r[1] for r in rows] == [60, 64, 60, 64, 60, 65, 60, 65]
        assert [r[2] for r in rows] == [-1, 1] * 4
    # An odd number of steps does not put two notes on the same side.
    rows = on(run(chord(0, 3, 60) + chord(3, 6, 62), 6))
    assert [r[2] for r in rows] == [-1, 1] * 3
    # After a rest the first note leans left again.
    rows = on(run(chord(0, 3, 60) + chord(5, 7, 62), 7))
    assert [r[2] for r in rows] == [-1, 1, -1, -1, 1]
    # Releasing the chord ends its last note.
    assert run(chord(0, 1.5, 60), 3)[-1][:3] == (round(1.5 * S), -1, 0)

    # A finger that joins later takes its place without a restart.
    rows = on(run(chord(0, 9, 60, 67) + chord(1.5, 9, 64), 6))
    assert [r[1] for r in rows] == [60, 67, 67, 60, 64, 67]
    # Pedal keeps the chord. Repeating a held key does not get stuck.
    rows = on(run(chord(0, 2, 60) + [(0, 1, 0, 1), (4 * S, 1, 0, 0)], 8))
    assert len(rows) == 4
    twice = [(0, 0, 60, 0.8), (S, 0, 60, 0.8), (2 * S, 0, 60, 0)]
    assert len(on(run(twice, 8))) <= 3
    # Without the pattern the instrument plays plain notes.
    rows = run(chord(0, 2, 60, 64), 4, mode="关")
    assert [r[1] for r in rows if r[2]] == [60, 64]
    assert all(r[3] < 0 for r in rows if r[2])
    assert [r[:2] for r in rows[-2:]] == [(2 * S, 60), (2 * S, 64)]

    # The host's buffer size changes nothing.
    piece = legato + chord(9.3, 20, 60, 63, 70)
    for knobs in ({}, {"swing": 40, "rate": "1/32", "feel": "三连", "octaves": "3"}):
        reference = run(piece, 24, 512, **knobs)
        for block in (1, 37, 128, 4096):
            assert run(piece, 24, block, **knobs) == reference, block


if __name__ == "__main__":
    with TemporaryDirectory(ignore_cleanup_errors=True) as tmp:
        source = Path(tmp) / "shim.cpp"
        source.write_text(SHIM, encoding="utf8")
        library = Path(tmp) / "shim.dll"
        subprocess.run(
            ["clang++", "-std=c++20", "-O2", "-ffp-contract=off", "-shared"]
            + ["-I", ROOT / "instruments", source, "-o", library],
            check=True,
        )
        code = ctypes.CDLL(str(library))
        play = code.play
        play.argtypes = [
            ctypes.c_void_p, ctypes.c_int, ctypes.c_int, ctypes.c_int,
            ctypes.c_float, ctypes.c_void_p, ctypes.c_void_p,
        ]  # fmt: skip
        tests(play)
        del play, code
    print("Arpeggiator order, gears, chord changes, sides, pedal and blocks passed")
