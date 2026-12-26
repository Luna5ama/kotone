"""Original Lume Grove study and two shared Lume Reed performances. Score in beats, MIDI on a 960 PPQ grid."""

import sys
from pathlib import Path

from mido import Message, MetaMessage, MidiFile, MidiTrack, bpm2tempo

TPQ = 960


class Score:
    def __init__(self, name, bpm):
        self.name = name
        self.tempo = bpm2tempo(bpm)
        self.events = []
        self.meter = (4, 4)

    def put(self, beat, event):
        self.events.append(event.copy(time=round(beat * TPQ)))

    def note(self, t, k, v, d):
        self.put(t, Message("note_on", note=k, velocity=v))
        self.put(t + d, Message("note_off", note=k, velocity=0))

    def cc(self, t, n, v):
        self.put(t, Message("control_change", control=n, value=v))

    def rake(self, t, notes, vel, hold, spread=0.025):
        for i, k in enumerate(notes):
            delay = spread * i + (0.004 if i % 2 else 0)
            self.note(
                t + delay,
                k,
                vel[i] if isinstance(vel, (list, tuple)) else vel,
                hold - delay,
            )

    def curve(self, t, end, x, y, steps=12):
        for i in range(steps + 1):
            self.cc(t + (end - t) * i / steps, 1, round(x + (y - x) * i / steps))

    def write(self, path):
        f = MidiFile(type=0, ticks_per_beat=TPQ)
        a = MidiTrack()
        f.tracks.append(a)
        a.append(MetaMessage("track_name", name=self.name, time=0))
        a.append(MetaMessage("set_tempo", tempo=self.tempo, time=0))
        a.append(
            MetaMessage(
                "time_signature",
                numerator=self.meter[0],
                denominator=self.meter[1],
                time=0,
            )
        )
        active = set()
        clock = 0
        for e in sorted(self.events, key=lambda e: (e.time, e.type != "note_off")):
            if e.type == "note_on":
                if e.note in active:
                    raise ValueError(f"Key overlap at {e}")
                active.add(e.note)
            if e.type == "note_off":
                active.remove(e.note)
            a.append(e.copy(time=e.time - clock))
            clock = e.time
        if active:
            raise ValueError(active)
        a.append(MetaMessage("end_of_track", time=0))
        f.save(path)


def lantern():
    """Tide Lights. A short refrain in D, stated first quietly then a third higher."""
    s = Score("Tide Lights  /  Lume Reed", 84)
    # bass, inner voicing, attack strengths, top line (onset, key, velocity, duration)
    # Open space for the answering line. Staggered lifts shorten the dominant chords.
    bars = [
        (
            43,
            50,
            [54, 59, 62],
            50,
            [
                (0.14, 71, 63, 1.15),
                (1.46, 69, 58, 0.42),
                (2.01, 66, 66, 0.84),
                (3.20, 62, 50, 0.41),
                (3.68, 64, 55, 0.24),
            ],
        ),
        (
            42,
            49,
            [57, 61, 62],
            48,
            [
                (0.04, 69, 68, 1.55),
                (1.84, 64, 52, 0.31),
                (2.43, 66, 61, 1.18),
                (3.75, 69, 48, 0.20),
            ],
        ),
        (
            40,
            47,
            [55, 59, 62],
            56,
            [
                (0.09, 67, 69, 0.74),
                (0.97, 66, 62, 0.47),
                (1.53, 64, 60, 1.12),
                (2.98, 71, 72, 0.54),
                (3.59, 74, 82, 0.36),
            ],
        ),
        (
            45,
            52,
            [55, 59, 62],
            55,
            [
                (0.05, 76, 84, 0.91),
                (1.16, 74, 74, 0.36),
                (1.59, 71, 64, 0.33),
                (2.28, 70, 76, 0.54),
                (3.02, 67, 58, 0.45),
                (3.65, 64, 60, 0.23),
            ],
        ),
        (
            47,
            54,
            [57, 61, 66],
            69,
            [
                (0.12, 74, 96, 1.11),
                (1.46, 73, 79, 0.40),
                (2.03, 69, 91, 0.80),
                (3.16, 66, 71, 0.39),
                (3.61, 68, 74, 0.26),
            ],
        ),
        (
            45,
            52,
            [57, 61, 64],
            63,
            [
                (0.06, 73, 94, 1.46),
                (1.78, 69, 71, 0.36),
                (2.39, 71, 78, 0.39),
                (2.93, 73, 87, 0.38),
                (3.53, 76, 93, 0.32),
            ],
        ),
        (
            43,
            50,
            [54, 59, 62],
            68,
            [
                (0.08, 78, 106, 1.24),
                (1.48, 76, 85, 0.37),
                (2.01, 74, 95, 0.76),
                (2.93, 73, 83, 0.38),
                (3.49, 71, 78, 0.31),
            ],
        ),
        (
            42,
            49,
            [55, 58, 64],
            58,
            [
                (0.11, 70, 81, 1.19),
                (1.52, 66, 73, 0.40),
                (2.15, 64, 66, 0.56),
                (3.04, 61, 57, 0.40),
                (3.61, 64, 60, 0.26),
            ],
        ),
        (
            40,
            47,
            [55, 59, 62],
            50,
            [
                (0.09, 67, 69, 0.70),
                (0.96, 66, 61, 0.49),
                (1.54, 64, 57, 0.92),
                (2.99, 71, 63, 0.45),
                (3.53, 74, 70, 0.30),
            ],
        ),
        (
            45,
            52,
            [55, 59, 62],
            52,
            [
                (0.05, 76, 79, 0.94),
                (1.19, 74, 63, 0.34),
                (1.64, 71, 62, 0.28),
                (2.38, 69, 61, 1.29),
            ],
        ),
        (
            38,
            45,
            [54, 57, 61],
            43,
            [(0.15, 66, 62, 1.20), (1.49, 64, 49, 0.51), (2.17, 62, 54, 1.52)],
        ),
    ]
    for i, (bass, fifth, inside, v, top) in enumerate(bars):
        t = i * 4 + 0.12
        dom = i in (3, 9)
        s.note(t, bass, v + 5, 1.81 if dom else 2.71)
        s.note(t + (0.39 if i not in (4, 6) else 0.11), fifth, v - 5, 1.36)
        s.rake(
            t + (0.68 if i in (0, 1, 8, 10) else 0.25),
            inside,
            [v - 2, v - 7, v],
            1.20,
            0.047,
        )
        s.cc(t + 0.055, 64, 111)
        if dom:
            s.cc(t + 1.967, 64, 0)
            s.note(t + 2.012, bass, v + 1, 1.28)
            s.rake(t + 2.058, [55, 61, 64], [v - 6, v, v - 8], 1.03, 0.021)
            s.cc(t + 2.12, 64, 99)
        elif i in (2, 4, 5, 6):
            s.note(t + 2.34, fifth, v - 8, 0.45)
            s.rake(t + 2.70, inside[:2], [v - 2, v - 6], 0.57, 0.019)
        elif i == 10:
            s.rake(t + 2.48, [57, 64, 71, 76], [39, 43, 48, 52], 2.48, 0.194)
        else:
            s.note(t + 2.83, inside[0], v - 8, 0.60)
        for pos, key, vel, d in top:
            s.note(t + pos, key, vel, d)
        s.cc(t + (5.61 if i == 10 else 3.935), 64, 0)
    # The first four bars use the untouched default. The second statement opens.
    s.curve(15.5, 18.5, 0, 47, 21)
    s.curve(21.2, 24.3, 47, 88, 23)
    s.curve(25.2, 30.2, 88, 0, 35)
    return s


def touch():
    """The same key and grip, a short pedal catch and two matched long chords."""
    s = Score("Touch and Light  /  Lume Reed", 60)
    for i, v in enumerate([33, 71, 111]):
        s.note(0.12 + 1.22 * i, 62, v, 0.81)
    for i, v in enumerate([46, 94]):
        s.rake(
            4.04 + 2.1 * i,
            [43, 54, 59, 64, 69],
            [v - 4, v - 8, v - 3, v, v + 4],
            1.41,
            0.028,
        )
    for i in range(2):
        t = 8.56 + 3.97 * i
        s.cc(t - 0.08, 1, 0)
        s.rake(t, [40, 52, 55, 59, 66, 71], [66, 49, 50, 53, 62, 76], 0.89, 0.024)
        s.cc(t + 0.15, 64, 127)
        if i:
            s.curve(t + 0.28, t + 1.8, 0, 127, 32)
            s.curve(t + 2.44, t + 3.12, 127, 0, 16)
        s.cc(t + 3.13, 64, 0)
    return s


def canopy():
    """Under the Canopy. Original 6/8 miniature in C minor, in two arcs."""
    s = Score("Under the Canopy  /  Lume Grove", 78)
    s.meter = (6, 8)
    # Bass, inner pair, answer, touch, melody in eighth beats.
    # Opening solo can breathe before the first chord enters.
    bars = [
        (
            None,
            [],
            None,
            0,
            [(0.0, 63, 58, 3.12), (3.59, 67, 56, 0.6), (4.45, 70, 69, 1.3)],
        ),
        (
            36,
            [43, 55, 58],
            51,
            56,
            [(0.10, 72, 75, 3.46), (3.91, 70, 69, 0.73), (4.82, 67, 57, 1.03)],
        ),
        (
            32,
            [39, 55, 60],
            51,
            54,
            [
                (0.11, 63, 70, 1.48),
                (1.92, 67, 59, 0.74),
                (2.97, 70, 66, 1.52),
                (4.91, 72, 77, 0.81),
            ],
        ),
        (
            41,
            [48, 56, 60],
            55,
            51,
            [(0.09, 75, 81, 2.7), (3.41, 74, 69, 0.79), (4.63, 72, 58, 0.93)],
        ),
        (
            38,
            [45, 55, 60],
            50,
            49,
            [
                (0.21, 67, 66, 1.77),
                (2.65, 65, 54, 0.51),
                (3.14, 62, 65, 1.69),
                (5.05, 67, 61, 0.57),
            ],
        ),
        (
            39,
            [46, 55, 58],
            51,
            63,
            [
                (0.01, 70, 87, 1.33),
                (1.79, 74, 72, 0.86),
                (2.93, 75, 91, 2.08),
                (5.27, 77, 67, 0.48),
            ],
        ),
        (
            34,
            [41, 50, 58],
            53,
            63,
            [
                (0.06, 79, 96, 2.20),
                (2.65, 77, 74, 0.55),
                (3.32, 74, 70, 0.74),
                (4.41, 72, 66, 0.72),
                (5.39, 70, 63, 0.41),
            ],
        ),
        (
            32,
            [39, 55, 60],
            51,
            66,
            [(0.04, 75, 94, 1.72), (2.02, 74, 75, 0.65), (3.03, 72, 87, 2.48)],
        ),
        (
            41,
            [48, 55, 56],
            60,
            57,
            [
                (0.07, 68, 72, 0.81),
                (1.01, 67, 64, 0.77),
                (1.96, 65, 53, 0.66),
                (3.15, 63, 61, 1.24),
                (4.97, 60, 46, 0.58),
            ],
        ),
        (
            43,
            [50, 53, 59],
            55,
            48,
            [
                (0.13, 62, 60, 2.49),
                (3.25, 65, 46, 0.75),
                (4.12, 68, 55, 0.58),
                (5.04, 71, 58, 0.6),
            ],
        ),
        (
            36,
            [43, 55, 58],
            51,
            50,
            [(0.12, 72, 74, 2.87), (3.55, 67, 56, 0.63), (4.55, 63, 61, 1.27)],
        ),
        (32, [39, 55, 60], 51, 45, [(0.00, 67, 62, 3.29), (3.86, 63, 55, 1.33)]),
        (
            36,
            [43, 51, 55],
            None,
            42,
            [
                (0.18, 62, 47, 1.41),
                (1.86, 60, 60, 5.17),
                (3.33, 67, 35, 3.51),
                (4.53, 74, 40, 2.81),
            ],
        ),
    ]
    for i, (bass, inside, reply, v, mel) in enumerate(bars):
        t = 0.17 + 3 * i
        if bass is not None:
            s.note(t, bass, v + 5, 2.03)
            s.cc(t + 0.036, 64, 104 if i != 8 else 51)
            s.note(t + 0.25, inside[0], v - 8, 1.26)
            s.rake(t + 0.54, inside[1:], [v - 3, v - 6], 0.92, 0.075)
            if reply is not None:
                s.note(t + 1.79, reply, v - 6, 0.46)
            s.cc(t + (4.13 if i == 12 else 2.919), 64, 0)
        for pos, k, vel, d in mel:
            s.note(t + pos * 0.5, k, vel, d * 0.5)
    s.curve(13.5, 16.85, 0, 49, 22)
    s.curve(17.51, 20.7, 49, 92, 24)
    s.curve(21, 25.22, 92, 10, 25)
    s.curve(28, 30, 10, 0, 16)
    return s


def read(path, tail=3.65):
    t = 0
    ev = []
    for msg in MidiFile(path):
        t += msg.time
        if not msg.is_meta:
            ev.append(msg.copy(time=t))
    return ev, round(t + tail, 4)


def write_all(dest):
    dest.mkdir(exist_ok=True, parents=True)
    for name, fn in (("Canopy", canopy), ("TideLights", lantern), ("Touch", touch)):
        path = dest / (name + ".mid")
        fn().write(path)
        ev, length = read(path)
        print(
            name,
            len([m for m in ev if m.type == "note_on"]),
            "notes,",
            length,
            "s with tail",
        )


if __name__ == "__main__":
    write_all(Path(sys.argv[1]))
