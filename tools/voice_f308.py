"""Reduce three coincident performances at different close microphones to one bank.

Run after fit_f308 and calibrate_f308 --dry for each microphone. Measurements
are private, stereo 48 kHz. No waveform or per-recording impulse response is
stored. All gain changes below refer to sound pressure in dB.
"""

import argparse
from pathlib import Path

import numpy as np
from f308_board import BOARD
from f308_coupling import measure
from scipy.ndimage import gaussian_filter1d, median_filter

MICS = ("ribbon", "tube", "condenser")
WEIGHTS = np.array([0.39, 0.36, 0.25])
ORDERS = 24
DB = np.log(10) / 20


def pressure(db):
    return np.exp(db * DB)


def decibels(power):
    return 10 * np.log10(np.maximum(power, 1.0e-24))


def projection(rows):
    """Integrate each close pair's unison energy including coherent beats."""
    t = np.arange(0.026, 0.186, 0.0015)
    coefficient = rows[:, 3:7:2] + 1j * rows[:, 4:7:2]
    poles = 2j * np.pi * (rows[:, 1] - np.mean(rows[:, 1])) - rows[:, 2]
    drive = rows[:, 7:, None] * coefficient[:, None, :]
    # The carrier drops out of energy and the cross spectrum.
    y = np.exp(np.outer(t - 0.006, poles)) @ drive.reshape(len(rows), -1)
    y = y.reshape(len(t), -1, 2)
    return np.einsum("tvi,tvj->vij", y, y.conj()) * (0.5 / len(t))


def estimate(data):
    modes = data["modes"]
    result = np.zeros((ORDERS + 1, len(data["vel"]), 2, 2), complex)
    for order in np.unique(modes[:, 0]).astype(int):
        result[min(order - 1, ORDERS)] += projection(modes[modes[:, 0] == order])
    return result


def energy(cov):
    return 0.5 * (cov[..., 0, 0] + cov[..., 1, 1]).real


def averages(cov):
    """Normalize the microphones independently before pooling each order."""
    power = energy(cov)
    total = decibels(power.sum(axis=2))
    rel = decibels(power) - total[:, :, None, :]
    # Blend log pressure with a smaller contribution from the best-exposed
    # microphone. Avoid filling the physical strike-position nodes.
    common = np.sum(WEIGHTS[None, :, None, None] * np.maximum(rel, -82), axis=1)
    median = np.median(rel, axis=1)
    peak = np.max(rel, axis=1)
    shape = 0.44 * common + 0.38 * median + 0.18 * peak
    shape = np.where(peak < -70, peak, shape)
    level = np.sum(WEIGHTS[None, :, None] * total, axis=1)
    local = median_filter(level, size=(7, 1), mode="nearest")
    # Keep audible differences between notes, limit deep local nulls.
    center = gaussian_filter1d(local, 1.35, axis=0, mode="nearest")
    level = center + 2.4 * np.tanh((level - center) / 4.5)
    return shape, level, total


def voicing(key, order, velocity, frequency):
    """Broad register-dependent corrections after comparison to a second F308."""

    def register(*values):
        return np.interp(key, [21, 34, 46, 54, 62, 70, 80, 89, 100, 108], values)

    # Give the tenor's third order room next to a strong second. In the
    # treble, support the inner partials without indiscriminate HF boost.
    if order == 1:
        shift = register(0.8, 0.5, -0.9, -1, 0.5, 0, 0, 0, 0, 0)
    elif order == 2:
        shift = register(-0.3, -0.9, -0.6, -0.6, -0.8, 0.2, 2.1, 1.4, 0.5, 0)
    elif order == 3:
        shift = register(1.1, 1.4, 2.4, 4.4, 2.4, 2.1, 4.3, 3.5, 0.3, 0)
    elif order <= 7:
        shift = register(0.1, 0.3, 1.6, 1.7, 2.3, 3.3, 3.9, 2.7, 0, 0)
        if order == 4:
            shift -= register(0, 0.2, 1.1, 0.8, -0.2, 0, 0, 0, 0, 0)
    else:
        shift = register(0.2, 0.3, 0.6, 0.5, 0.6, 1.3, 1.0, 0, 0, 0)
    # Felt does not erase the lower orders when the hammer is driven hard.
    bright = np.clip((frequency - 2600) / 3600, 0, 1)
    hard = np.clip((velocity.astype(float) - 82) / 42, 0, 1)
    soft = np.clip((50 - velocity.astype(float)) / 36, 0, 1)
    if order >= 6:
        # Wound strings keep an audible upper structure. Recover the measured
        # narrow partials in the attack instead of boosting the noise between.
        body = np.interp(
            frequency,
            [320, 850, 1850, 3000, 4600, 8000],
            [0.0, 0.9, 3.7, 3.3, 1.9, 0.0],
        )
        shift += body * register(1.1, 1.12, 0.83, 0.7, 0.3, 0.15, 0, 0, 0, 0)
    if order == 2:
        shift += register(-0.3, 0, 0.4, 0.5, -0.4, -0.9, -1.4, 1.9, 2.4, 0.6)
    if order == 3:
        shift += register(0, -0.4, -0.6, -0.7, 0.6, 0.4, 0.3, 1.0, 0.0, 0)
    if order in [4, 5, 6, 7]:
        shift += register(0, 0.6, 0.3, 0.3, -0.9, -1.75, 0, 1.2, 0, 0)
    return shift * (1 + 0.08 * soft - 0.10 * hard) - bright * (
        0.55 + 1.35 * hard + 0.35 * soft
    ) * min(1, (order - 1) / 3)


def radiation(key, rows, cov, seat):
    """One stereo transform per complete unison. Keep its internal phases."""
    en = energy(cov)
    good = np.maximum(en[:, None, None], 1.0e-22)
    mean = (cov / good)[4:].mean(axis=0)
    a, b = np.maximum(np.diag(mean).real, 1.0e-9)
    angle = np.angle(mean[0, 1])
    turn = 0.5 * seat * (angle - 1.18 * np.tanh(angle * 0.68))
    pan = decibels(b / a)
    position = np.interp(key, [21, 51, 70, 108], [-2.9, -0.9, 0.75, 3.1])
    trim = 0.5 * seat * (position + 2.2 * np.tanh(pan / 4.9) - pan)
    rotate = pressure(-trim) * np.exp(-1j * turn)
    side = 1.0 - 0.13 * seat
    mix = 0.5 * np.array([[1 + side, 1 - side], [1 - side, 1 + side]])
    transfer = mix @ np.diag([rotate, 1 / rotate])
    before = rows[:, 3:7:2] + 1j * rows[:, 4:7:2]
    after = before @ transfer.T
    rows[:, 3:7:2] = after.real
    rows[:, 4:7:2] = after.imag
    # Normalization is per strike, not per sinusoid. Do not change the beat.
    after = energy(transfer @ cov @ transfer.T.conj())
    rows[:, 7:] *= np.sqrt((en + 1e-22) / (after + 1e-22))


def upper_orders(key, data):
    """Rebalance the wound courses and the upper break independently."""
    m = data["modes"]
    n = m[:, 0]
    hz = m[:, 1]
    # High orders of the low courses may sit above the first 24 measured
    # families. Keep their original splits, decay and velocity dependence.
    bass = np.interp(key, [21, 29, 34, 40, 48, 56], [1.12, 1.0, 0.85, 0.54, 0.15, 0])
    top = np.interp(
        key, [60, 69, 75, 81, 87, 92, 98], [0, 0.21, 0.76, 1, 0.91, 0.42, 0]
    )
    wound = np.interp(
        hz,
        [620, 1150, 1450, 2200, 3700, 4900, 6400, 8500],
        [0, 0.6, 2.4, 3.4, 4, 3.1, 1, 0],
    )
    edge = np.interp(
        hz,
        [2750, 4000, 5100, 6300, 8300, 10500, 13000],
        [0, 0.63, 1.36, 2.65, 3.45, 3.9, 2.2],
    )
    ring = np.interp(
        hz, [1150, 1650, 2250, 2950, 3300, 4500], [0, 0.42, 1.66, 2.42, 2.3, 0]
    )
    shift = bass * wound + edge - top * ring
    # The highest pitch may cross bands. Never brighten its fundamental.
    shift *= np.minimum(n - 1, 1)
    m[:, 7:] *= np.exp(DB * shift[:, None])
    f = BOARD[:, 0]
    # Retain the very short, unpitched front of the felt contact separately.
    fast = np.interp(
        f, [2000, 3500, 5300, 8500, 11500, 15000], [0, 0.75, 2.45, 4.2, 4.0, 1.65]
    )
    data["board"][:, :, 1] *= np.exp(DB * fast)


def singing(key, data):
    """A driven aftersound on the existing slow polarizations only."""
    # Feed a small amount of the upper strings' slower polarization into the
    # first second of sound. The extra response starts at zero displacement,
    # then approaches zero faster than the measured original resonance.
    weight = np.interp(
        key,
        [59, 66, 73, 78, 83, 91, 99, 108],
        [0, 0.10, 0.52, 0.73, 0.87, 0.77, 0.39, 0],
    )
    if weight == 0:
        return
    modes = data["modes"]
    selected = (modes[:, 0] <= 4) & (modes[:, 2] < 2.85)
    if not selected.any():
        return
    rows = modes[selected].copy()
    order = rows[:, 0].astype(int)
    amount = 0.71 * weight * np.interp(order, [1, 2, 3, 4], [1, 0.72, 0.46, 0.29])
    loss = np.interp(key, [59, 78, 91, 108], [0.41, 0.67, 1.02, 1.35])
    fast = np.interp(key, [59, 78, 91, 108], [3.7, 5.55, 7.6, 10.0])
    rows[:, 7:] *= amount[:, None]
    rows[:, 2] += loss
    back = rows.copy()
    back[:, 2] += fast
    back[:, 3:7] *= -1
    # Match the measured early energy on every partial and velocity.
    extras = np.vstack((rows, back))
    if len(modes) + len(extras) > 216:
        raise ValueError("Excess modes")
    new = np.vstack((modes, extras))
    for n in np.unique(order):
        original = energy(projection(modes[modes[:, 0] == n]))
        extended = energy(projection(new[new[:, 0] == n]))
        match = np.sqrt((original + 1.0e-24) / (extended + 1.0e-24))
        new[new[:, 0] == n, 7:] *= match
    data["modes"] = new


def articulation(key, data):
    """Favour fast, resolved partials over slower ones in the same band."""
    amount = 1.34
    m = data["modes"]
    f = m[:, 1]
    loss = m[:, 2]
    n = m[:, 0]
    sense = np.interp(
        key,
        [21, 36, 45, 56, 69, 74, 82, 90, 98, 108],
        [0.82, 0.80, 0.95, 1, 0.79, 0.55, 0.34, 0.33, 0.38, 0.32],
    )
    # The upper edge is allowed to leave quickly. Support the body by much
    # less than the short-lived modes. Do not raise the highest fundamentals.
    h = np.interp(
        f,
        [1200, 2000, 3200, 4000, 5500, 7000, 9000, 12500],
        [0, 0.18, 0.95, 2.5, 3.5, 4.1, 5.1, 3.7],
    )
    shift = sense * h * (n > 1) * (0.8 + 1.25 * loss / (loss + 18))
    v = data["vel"]
    dyn = np.interp(v, [1, 20, 55, 86, 120, 127], [0.58, 0.75, 1.05, 1, 0.82, 0.8])
    m[:, 7:] *= np.exp(DB * amount * shift[:, None] * dyn)
    f = BOARD[:, 0]
    data["board"][:, :, 1] *= np.exp(
        (DB)
        * amount
        * sense
        * np.interp(
            f,
            [2100, 3400, 4500, 5900, 8500, 11000, 15700],
            [0, 0.9, 2.6, 3.6, 6, 7.6, 4],
        )
    )


def shape_key(key, takes, cov, shape, level, total, *, focus, colour, seat):
    # The complete pole families, pitch motion and impact timing of the
    # ribbon take are the reference coordinates. Other views constrain gains.
    data = {s: a.copy() for s, a in takes[0].items() if s != "diagnostic"}
    vel = data["vel"]
    modes = data["modes"]
    rel = decibels(energy(cov[0])) - total[0]
    shift = np.zeros_like(rel)
    for order in np.unique(modes[:, 0]).astype(int):
        if order > ORDERS:
            continue
        where = modes[:, 0] == order
        rows = modes[where]
        j = order - 1
        radiation(key, rows, cov[0, j], seat)
        modes[where] = rows
        # Poorly exposed lines should neither inherit an arbitrary phase
        # from another microphone nor be promoted out of the noise floor.
        amount = focus * np.clip(shape[j] - rel[j], -5.5, 9.5)
        tint = colour * voicing(key, order, vel, np.mean(rows[:, 1]))
        confidence = np.clip((rel[j] + 75) / 21, 0, 1)
        delta = confidence * (amount + tint)
        shift[j] = 0.77 * delta + 0.23 * gaussian_filter1d(delta, 1.0)
    edited = decibels((energy(cov[0]) * pressure(shift) ** 2).sum(axis=0))
    level = level + np.interp(
        key,
        [21, 38, 50, 60, 69, 79, 88, 103, 108],
        [0.45, 0.05, -0.32, 0, 0.72, 1.52, 1.78, 1.14, 1.1],
    )
    change = level - edited
    for order in np.unique(modes[:, 0]).astype(int):
        modes[modes[:, 0] == order, 7:] *= pressure(
            change + shift[min(ORDERS, order - 1)]
        )
    # Retain only the short broadband drive measured at close positions.
    norm = pressure(level[None, :] - total)
    board = np.stack([t["board"] for t in takes]) * norm[:, :, None, None]
    data["board"] = 0.60 * np.median(board, axis=0) + 0.40 * board[0]
    data["board"][:, :, 0] *= 0.76
    coeff = np.stack([t["adjust"] for t in takes])
    adjust = data["adjust"]
    adjust[:, 0] = 0.55 * adjust[:, 0] + 0.45 * np.median(coeff[:, :, 0], 0)
    adjust[:, 1:3] *= 1.0 - seat
    adjust[:, 5] = np.clip(0.77 * adjust[:, 5], -0.20, 0.20)
    adjust[:, 6] = np.clip(np.median(coeff[:, :, 6], 0), -0.0011, 0.00155)
    # Preserve the upper courses' quieter polarization after the first
    # movement has decayed. Keep bass and short contact resonances unchanged.
    weight = np.interp(
        key,
        [21, 59, 68, 74, 79, 85, 92, 101, 108],
        [0, 0, 0.26, 0.72, 1, 0.96, 0.64, 0.48, 0.27],
    )
    rate = modes[:, 2]
    band = np.interp(modes[:, 0], [1, 2, 3, 5, 8], [1, 0.85, 0.71, 0.46, 0])
    slow = np.interp(rate, [0.1, 0.6, 4, 10, 25, 60], [0.17, 0.69, 1, 0.5, 0.08, 0])
    rate *= 1 - 0.245 * weight * band * slow
    # Avoid growing modes even for phases with a deep early cancellation.
    adjust[:, 3:5] = np.maximum(adjust[:, 3:5], 0.053 - rate.min())
    data["late_loss"] = np.maximum(data["late_loss"], 0.045 - rate.min())
    return data


def make(sources, recordings, out, focus=0.94, colour=1.0, seat=0.77):
    if len(sources) != len(MICS) or len(recordings) != len(MICS):
        raise ValueError(f"Expected measurements for {MICS}")
    out.mkdir(parents=True, exist_ok=True)
    takes = []
    for key in range(21, 109):
        group = []
        for root in sources:
            with np.load(root / f"key-{key}.npz") as entry:
                group.append(dict(entry))
        for d in group:
            if not np.array_equal(
                d["vel"], takes[0][0]["vel"] if takes else group[0]["vel"]
            ):
                raise ValueError(f"Mismatched velocity knots for key {key}")
        takes.append(group)
    cov = np.stack([[estimate(d) for d in take] for take in takes])
    shape, level, total = averages(cov)
    for j, group in enumerate(takes):
        key = j + 21
        data = shape_key(
            key,
            group,
            cov[j],
            shape[j],
            level[j],
            total[j],
            focus=focus,
            colour=colour,
            seat=seat,
        )
        # Fit the pressure dependence of the sum tones before voicing.
        data["pressure"] = 0.5 * np.log(
            np.maximum(energy(estimate(data)).sum(0), 1e-18)
        )
        data["pairs"] = measure(key, data, recordings)
        upper_orders(key, data)
        # Reference pressure for the contact and sum modes precedes the last
        # high-frequency voicing stage. Avoid applying its lift twice.
        data["pressure"] = 0.5 * np.log(
            np.maximum(energy(estimate(data)).sum(0), 1e-18)
        )
        singing(key, data)
        articulation(key, data)
        if not all(np.isfinite(x).all() for x in data.values()):
            raise ValueError(f"Bad key {key}")
        np.savez(out / f"key-{key}.npz", **data)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for mic in MICS:
        parser.add_argument("--" + mic, type=Path, required=True)
    parser.add_argument(
        "--recordings",
        nargs=3,
        type=Path,
        required=True,
        metavar=tuple(s.upper() for s in MICS),
        help="Dry reference directories with ref-KEY-VELOCITY.npy",
    )
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    make([getattr(args, m) for m in MICS], args.recordings, args.out)
