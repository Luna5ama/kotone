"""Independent, editable performance fixtures. Times are absolute seconds."""

from bisect import bisect_right
from pathlib import Path

from mido import Message, MetaMessage, MidiFile, MidiTrack


def note(events, time, key, velocity, length):
    events.append(Message("note_on", note=key, velocity=velocity, time=time))
    events.append(Message("note_off", note=key, velocity=0, time=time + length))


def pedal(events, time, value):
    events.append(Message("control_change", control=64, value=value, time=time))


def sort(events):
    return sorted(events, key=lambda m: m.time)


STUDY_EIGHTHS = (0.341, 0.344, 0.328, 0.350, 0.313, 0.321, 0.356, 0.404)


def study():
    """Eight bars in 6/8. Left-hand movement under a sustained top line."""
    e = []
    # Bass and inner voices, top-line events (position in eighths, note,
    # velocity, duration), eighth-note length and pedal depth.
    bars = [
        (
            (38, 45, 53, 57, 64),
            [
                (0.04, 69, 67, 2.68),
                (2.60, 72, 72, 0.68),
                (3.22, 76, 78, 1.86),
                (5.03, 74, 67, 1.12),
            ],
            STUDY_EIGHTHS[0],
            101,
        ),
        (
            (34, 41, 50, 57, 60),
            [(0.06, 72, 69, 3.24), (3.21, 69, 61, 1.08), (4.23, 65, 57, 1.58)],
            STUDY_EIGHTHS[1],
            96,
        ),
        (
            (31, 38, 46, 53, 58),
            [
                (0.01, 62, 60, 1.89),
                (2.00, 69, 69, 1.15),
                (3.08, 67, 63, 0.92),
                (4.03, 64, 58, 1.83),
            ],
            STUDY_EIGHTHS[2],
            112,
        ),
        (
            (33, 40, 49, 55, 58),
            [
                (0.14, 64, 65, 0.62),
                (0.99, 64, 71, 0.49),
                (1.90, 64, 78, 0.52),
                (2.97, 67, 80, 1.07),
                (4.01, 70, 87, 1.30),
                (5.32, 73, 91, 0.60),
            ],
            STUDY_EIGHTHS[3],
            96,
        ),
        (
            (26, 38, 45, 53, 60),
            [
                (0.12, 77, 97, 2.25),
                (2.28, 81, 102, 0.77),
                (3.05, 84, 109, 1.12),
                (4.04, 81, 94, 0.99),
                (5.01, 79, 85, 1.05),
            ],
            STUDY_EIGHTHS[4],
            127,
        ),
        (
            (29, 36, 45, 52, 57),
            [
                (0.07, 76, 90, 2.46),
                (2.43, 74, 83, 0.71),
                (3.01, 72, 79, 1.19),
                (4.14, 69, 75, 1.88),
            ],
            STUDY_EIGHTHS[5],
            114,
        ),
        (
            (31, 38, 47, 53, 57),
            [
                (0.03, 67, 72, 1.97),
                (1.98, 65, 65, 0.95),
                (3.02, 64, 63, 1.34),
                (4.39, 61, 55, 1.61),
            ],
            STUDY_EIGHTHS[6],
            77,
        ),
        (
            (38, 45, 53, 57, 64),
            [(0.15, 62, 52, 4.85), (3.85, 69, 40, 0.86), (4.94, 76, 35, 1.24)],
            STUDY_EIGHTHS[7],
            105,
        ),
    ]
    t = 0.18
    for i, (chord, melody, q, depth) in enumerate(bars):
        dynamic = [0, -4, -3, 1, 19, 11, -4, -14][i]
        for j, (offset, vel, dur) in enumerate(
            [
                (0, 58, 2.85),
                (0.79, 47, 1.68),
                (1.60, 50, 1.22),
                (2.97, 44, 1.75),
                (3.86, 41, 1.56),
            ]
        ):
            if i == 7 and j == 4:
                continue
            note(e, t + offset * q, chord[j], vel + dynamic, dur * q)
        if i == 4:
            for k, v in [(65, 72), (69, 78), (72, 81)]:
                note(e, t + 3.08 * q + (k - 65) * 0.004, k, v, 0.62)
        for offset, k, v, d in melody:
            note(e, t + offset * q, k, v, d * q)
        if i:
            pedal(e, t + 0.018, 0)
        pedal(e, t + 0.106, depth)
        t += 6 * q
    pedal(e, t + 0.65, 0)
    return sort(e), round(t + 2.65, 3)


def touches():
    """Velocity ladder, short notes, legato, repeated key, pedal and treble."""
    e = []
    for j, v in enumerate((25, 46, 67, 88, 106, 125)):
        note(e, 0.18 + 0.62 * j, 60, v, 0.29)
    for j, k in enumerate((48, 55, 60, 62, 64, 67, 72, 76)):
        note(e, 4.44 + 0.212 * j, k, 58 + j * 4, 0.284)
    for j, v in enumerate((71, 55, 81, 70, 96, 90)):
        note(e, 6.77 + 0.159 * j, 69, v, 0.107)
    pedal(e, 8.1, 127)
    for j, k in enumerate((33, 45, 52, 57, 64, 71, 76, 81, 88, 93)):
        note(e, 8.16 + j * 0.121, k, 77 + 3 * j, 0.39)
    pedal(e, 10.27, 0)
    note(e, 11.31, 24, 103, 0.67)
    note(e, 12.76, 102, 95, 0.62)
    return sort(e), 14.5


def clarity():
    e = []
    for i, (k, v) in enumerate(
        [(29, 67), (43, 89), (58, 50), (67, 86), (79, 111), (91, 83), (104, 115)]
    ):
        note(e, 0.14 + 1.60 * i, k, v, 0.82)
    return sort(e), 11.98


def repedal():
    e = []
    for j, (at, depth) in enumerate([(0, 0), (2.2, 127), (4.4, 64), (6.6, 44)]):
        for k in [36, 55, 60, 64, 71]:
            note(e, 0.14 + at + (k - 36) * 0.001, k, 89, 0.34)
        pedal(e, 0.54 + at, depth)
        pedal(e, 1.68 + at, 0)
    return sort(e), 9.2


def stress():
    e = []
    pedal(e, 0.03, 127)
    for i in range(4):
        for j in range(11):
            offset = 0.09 + i * 1.45 + j * 0.105
            for n in range(8):
                k = 21 + (j * 8 + n + 17 * i) % 88
                note(e, offset, k, 62 + (n * 9 + j + i * 7) % 53, 0.088)
        if i == 1:
            pedal(e, offset + 0.14, 0)
            pedal(e, offset + 0.23, 127)
    pedal(e, 6.11, 0)
    return sort(e), 9.0


def save_midi(path: Path, name):
    """Preserve the rubato as an editable tempo map and verify its timing."""
    performances = {
        "study": (study, 0.18, 6, 8, "Dm", [2 * t for t in STUDY_EIGHTHS]),
        "nocturne": (nocturne, 0.28, 3, 4, "Eb", NOCTURNE_BEATS),
        "shift": (shift, 0.18, 4, 4, "Gm", SHIFT_BEATS),
        "touches": (touches, 0.0, 4, 4, None, (0.5,)),
    }
    play, origin, num, den, tonality, quarters = performances[name]
    events, _ = play()
    ppq = 3840
    ticks_per_bar = ppq * 4 * num // den
    midi = MidiFile(type=0, ticks_per_beat=ppq)
    track = MidiTrack()
    midi.tracks.append(track)
    track.append(MetaMessage("track_name", name=name.title(), time=0))
    track.append(
        MetaMessage(
            "time_signature",
            numerator=num,
            denominator=den,
            clocks_per_click=36 if den == 8 else 24,
            time=0,
        )
    )
    if tonality:
        track.append(MetaMessage("key_signature", key=tonality, time=0))
    t = origin
    starts = []
    timeline = []
    for bar, q in enumerate(quarters):
        starts.append(t)
        timeline.append(
            (bar * ticks_per_bar, MetaMessage("set_tempo", tempo=round(q * 1.0e6)))
        )
        t += q * ticks_per_bar / ppq
    for msg in events:
        bar = max(0, bisect_right(starts, msg.time) - 1)
        tick = bar * ticks_per_bar + round(
            (msg.time - starts[bar]) * ppq / quarters[bar]
        )
        timeline.append((tick, msg))
    previous = 0
    for tick, msg in sorted(timeline, key=lambda point: point[0]):
        track.append(msg.copy(time=tick - previous))
        previous = tick
    midi.save(path)
    now = origin
    decoded = []
    for msg in MidiFile(path):
        now += msg.time
        if not msg.is_meta:
            decoded.append(msg.copy(time=now))
    worst = 0.0
    for event, copy in zip(events, decoded, strict=True):
        if event.bytes() != copy.bytes():
            raise ValueError(f"MIDI mismatch in {name}")
        worst = max(worst, abs(event.time - copy.time))
    if worst > 0.00015:
        raise ValueError(f"Timing error of {worst} s in {name}")
    return worst


# A second performance in E flat, held out of the parameter estimation.
# Each entry uses quarter-note positions in its own bar. The changing bar
# lengths are intentional, especially at the two cadences.
NOCTURNE_BEATS = (
    0.696,
    0.674,
    0.686,
    0.730,
    0.659,
    0.637,
    0.652,
    0.773,
    0.616,
    0.604,
    0.625,
    0.664,
    0.700,
    0.736,
    0.810,
    0.908,
)


def nocturne():
    # Left-hand bass and broken voicings, then the melody with independent
    # touch, breathing space and small releases across the bar lines.
    progression = [
        (
            (39, 46, 55, 62),
            [(0.15, 70, 40, 1.40), (1.55, 74, 47, 0.52), (2.04, 75, 55, 0.86)],
        ),
        (
            (38, 46, 53, 58),
            [(0.04, 77, 60, 1.12), (1.12, 74, 50, 0.73), (2.01, 70, 44, 0.68)],
        ),
        (
            (36, 43, 51, 58),
            [
                (0.10, 67, 41, 0.90),
                (0.97, 70, 47, 0.57),
                (1.51, 74, 51, 0.59),
                (2.04, 72, 48, 1.22),
            ],
        ),
        (
            (34, 41, 51, 55),
            [(0.67, 67, 38, 1.1), (1.80, 65, 34, 0.63), (2.47, 63, 29, 0.26)],
        ),
        (
            (32, 39, 48, 55),
            [
                (0.01, 63, 44, 1.05),
                (1.06, 67, 51, 0.49),
                (1.50, 70, 53, 0.49),
                (1.97, 72, 61, 1.22),
            ],
        ),
        (
            (31, 38, 46, 53),
            [
                (0.10, 74, 64, 1.1),
                (1.25, 70, 50, 0.48),
                (1.77, 65, 47, 0.40),
                (2.19, 67, 44, 0.71),
            ],
        ),
        (
            (29, 36, 44, 51),
            [
                (0.00, 68, 53, 1.05),
                (1.11, 67, 49, 0.50),
                (1.59, 65, 45, 0.40),
                (2.04, 63, 42, 0.75),
            ],
        ),
        (
            (34, 41, 50, 56),
            [
                (0.07, 62, 46, 1.35),
                (1.78, 65, 52, 0.37),
                (2.14, 68, 65, 0.30),
                (2.48, 70, 71, 0.53),
            ],
        ),
        (
            (27, 39, 55, 62),
            [
                (0.06, 74, 80, 0.43),
                (0.53, 75, 88, 0.57),
                (1.06, 79, 95, 0.80),
                (1.79, 82, 100, 0.41),
                (2.14, 86, 109, 0.79),
            ],
        ),
        (
            (26, 38, 53, 58),
            [
                (0.06, 89, 113, 0.98),
                (1.05, 86, 103, 0.54),
                (1.57, 82, 93, 0.53),
                (2.11, 77, 81, 0.94),
            ],
        ),
        (
            (24, 36, 51, 58),
            [
                (0.05, 79, 86, 1.02),
                (1.02, 82, 92, 0.48),
                (1.52, 86, 95, 0.48),
                (2.04, 84, 92, 1.20),
            ],
        ),
        (
            (29, 36, 45, 51),
            [
                (0.37, 81, 80, 0.46),
                (0.85, 79, 76, 0.67),
                (1.57, 75, 69, 0.50),
                (2.08, 72, 61, 0.71),
            ],
        ),
        (
            (32, 39, 48, 55),
            [
                (0.04, 70, 58, 1.02),
                (1.12, 72, 62, 0.50),
                (1.59, 75, 67, 0.53),
                (2.07, 79, 72, 0.89),
            ],
        ),
        (
            (32, 39, 47, 53),
            [(0.00, 77, 60, 1.34), (1.33, 75, 55, 0.66), (2.05, 71, 45, 0.83)],
        ),
        (
            (34, 41, 50, 56),
            [
                (0.06, 70, 44, 0.78),
                (0.88, 68, 39, 0.55),
                (1.46, 65, 35, 0.42),
                (1.97, 62, 33, 0.82),
            ],
        ),
        (
            (27, 34, 51, 55),
            [(0.14, 63, 39, 2.71), (1.15, 70, 28, 1.35), (1.98, 79, 21, 1.59)],
        ),
    ]
    e = []
    t = 0.28
    for i, ((bass, fifth, inner, top), melody) in enumerate(progression):
        q = NOCTURNE_BEATS[i]
        color = (32, 34, 31, 26, 38, 37, 35, 39, 62, 68, 65, 51, 42, 36, 32, 27)[i]
        if i:
            pedal(e, t + 0.015, 0)
        pedal(e, t + 0.097, 113 if i < 8 else 127)
        note(e, t, bass, color + 8, 1.18 * q)
        if i in (8, 9, 10, 15):
            note(e, t + 0.022, fifth, color + 4, 0.94 * q)
            note(e, t + 0.51 * q, inner - 12, color - 3, 0.42 * q)
        else:
            note(e, t + 0.486 * q, fifth, color - 3, 0.73 * q)
        note(e, t + q * 1.004, inner, color, 0.81 * q)
        note(e, t + q * 1.481, top, color - 4, 0.94 * q)
        if i not in (3, 7, 14, 15):
            note(e, t + q * 2.054, inner, color - 6, 0.58 * q)
        if i in (8, 9, 10):
            note(e, t + 0.062, melody[0][1] - 12, color + 3, 0.77 * q)
            note(e, t + q * 2.136, melody[-1][1] - 12, color, 0.65 * q)
        for beat, key, velocity, length in melody:
            note(e, t + q * beat, key, velocity, q * length)
        t += 3 * q
    pedal(e, t + 1.76, 0)
    return sort(e), round(t + 3.88, 3)


def burst():
    """Deliberately pathological one-sample chord for dispatch cost."""
    events = []
    for k in range(21, 109):
        note(events, 0.07, k, 75 + (k % 27), 0.68)
    return sort(events), 2.5


def controllers():
    """Off-grid CC1 and CC64 plus repeated keys and half-pedal movement."""
    e = []
    for i in range(9):
        at = 0.05317 + i * 0.41373
        e.append(Message("control_change", control=1, value=(i * 47) % 128, time=at))
        pedal(e, at + 0.017, (0, 127, 37, 64, 50, 58, 83, 63, 105)[i])
        note(e, at + 0.028, 48 + 7 * (i % 3), 38 + 9 * i, 0.193)
        note(e, at + 0.112, 65 + 3 * (i % 4), 81, 0.357)
        pedal(e, at + 0.286, 0)
    return sort(e), 5.35


# A short syncopated etude. The top part alternates between clipped chords
# and a legato single line, over bass anticipations and pedal lifts.
SHIFT_BEATS = (
    0.519,
    0.511,
    0.505,
    0.517,
    0.500,
    0.496,
    0.492,
    0.525,
    0.508,
    0.512,
    0.526,
    0.568,
)


def shift():
    bars = [
        (
            31,
            38,
            (53, 58, 62),
            [
                (0.02, 74, 0.24),
                (0.74, 77, 0.42),
                (1.57, 79, 0.35),
                (2.48, 82, 0.18),
                (2.78, 81, 0.33),
                (3.49, 77, 0.39),
            ],
        ),
        (
            27,
            34,
            (50, 55, 58),
            [
                (0.07, 75, 0.47),
                (0.75, 74, 0.34),
                (1.52, 70, 0.77),
                (2.63, 67, 0.26),
                (3.02, 70, 0.29),
                (3.75, 74, 0.29),
            ],
        ),
        (
            29,
            36,
            (51, 57, 60),
            [
                (0.27, 72, 0.28),
                (0.78, 75, 0.49),
                (1.53, 79, 0.24),
                (2.02, 81, 0.79),
                (3.03, 79, 0.24),
                (3.55, 75, 0.36),
            ],
        ),
        (
            34,
            41,
            (53, 57, 62),
            [
                (0.04, 74, 0.76),
                (1.27, 72, 0.19),
                (1.56, 70, 0.43),
                (2.55, 69, 0.17),
                (2.81, 70, 0.42),
                (3.33, 74, 0.39),
            ],
        ),
        (
            31,
            38,
            (53, 58, 62),
            [
                (0.03, 77, 0.28),
                (0.74, 79, 0.41),
                (1.48, 82, 0.68),
                (2.49, 84, 0.32),
                (3.02, 86, 0.18),
                (3.29, 89, 0.46),
            ],
        ),
        (
            36,
            43,
            (51, 58, 63),
            [
                (0.02, 87, 0.27),
                (0.51, 86, 0.27),
                (0.82, 84, 0.69),
                (1.74, 82, 0.18),
                (2.04, 79, 0.27),
                (2.54, 75, 0.47),
                (3.48, 74, 0.41),
            ],
        ),
        (
            33,
            40,
            (55, 61, 64),
            [
                (0.06, 73, 0.66),
                (0.81, 76, 0.29),
                (1.50, 79, 0.24),
                (1.79, 81, 0.56),
                (2.51, 85, 0.25),
                (3.01, 88, 0.35),
                (3.52, 91, 0.18),
            ],
        ),
        (
            26,
            33,
            (54, 60, 63),
            [
                (0.06, 90, 0.35),
                (0.76, 87, 0.42),
                (1.53, 84, 0.48),
                (2.11, 81, 0.27),
                (2.61, 78, 0.21),
                (2.87, 75, 0.29),
                (3.23, 72, 0.66),
            ],
        ),
        (
            31,
            38,
            (53, 58, 62),
            [
                (0.02, 74, 0.35),
                (0.75, 77, 0.40),
                (1.56, 79, 0.27),
                (2.54, 82, 0.22),
                (2.81, 81, 0.34),
                (3.50, 77, 0.32),
            ],
        ),
        (
            27,
            34,
            (50, 55, 58),
            [
                (0.04, 75, 0.52),
                (0.77, 74, 0.3),
                (1.50, 70, 0.64),
                (2.53, 67, 0.53),
                (3.52, 70, 0.31),
            ],
        ),
        (
            26,
            33,
            (54, 60, 63),
            [
                (0.02, 69, 0.41),
                (0.52, 72, 0.17),
                (0.76, 75, 0.53),
                (1.45, 78, 0.22),
                (1.81, 81, 0.54),
                (2.49, 84, 0.27),
                (2.8, 87, 0.56),
                (3.69, 90, 0.26),
            ],
        ),
        (
            31,
            38,
            (53, 58, 62),
            [(0.04, 91, 0.83), (1.01, 86, 0.18), (1.29, 82, 0.46), (2.07, 79, 1.96)],
        ),
    ]
    e = []
    t = 0.18
    for i, ((bass, fifth, harmony, melody), q) in enumerate(
        zip(bars, SHIFT_BEATS, strict=True)
    ):
        strength = (0, -7, 1, -8, 11, 5, 12, 9, -3, -8, 6, 12)[i]
        note(e, t, bass, 86 + strength, 1.14 * q)
        note(e, t + 0.012, bass + 12, 70 + strength, 0.71 * q)
        if i != 11:
            note(e, t + 1.77 * q, fifth, 68 + strength, 0.42 * q)
            note(e, t + 2.49 * q, bass + 12, 77 + strength, 0.41 * q)
            note(e, t + 3.68 * q, bars[i + 1][0] + 12, 54 + strength, 0.23 * q)
        for j, beat in enumerate((0.52, 1.54, 2.78, 3.50) if i != 11 else (0.03, 2.06)):
            if (i + j) % 4 == 3 and i != 11:
                continue
            for n, k in enumerate(harmony):
                span = 1.81 if i == 11 and j == 1 else (0.35, 0.20, 0.24, 0.18)[j]
                note(
                    e,
                    t + beat * q + 0.003 * (2 - n),
                    k,
                    60 + strength + 4 * n,
                    span * q,
                )
        for j, (beat, k, duration) in enumerate(melody):
            accent = (10, -4, 5, 0, -9, 2, -6, 3)[j]
            note(e, t + q * beat, k, 87 + strength + accent, duration * q)
        pedal(e, t + 0.037, 127)
        pedal(e, t + q * (1.23 if i != 11 else 1.06), 0)
        if i in (3, 7, 11):
            pedal(e, t + q * 2.04, 96)
            pedal(e, t + q * (3.78 if i != 11 else 5.17), 0)
        t += 4 * q
    return sort(e), round(t + 2.85, 3)
