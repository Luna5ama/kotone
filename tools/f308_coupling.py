"""Find coherent sum components missed by the transverse stiff-string fit.

Each root note is measured independently. A candidate must be separated
from fitted transverse modes and recur in at least two microphone positions.
Only contact sensitivities, radiation and losses are retained.
"""

import numpy as np
from scipy import fft
from scipy.ndimage import gaussian_filter1d
from scipy.signal import find_peaks

SR = 48000
WIDTH = 8
LAST_KEY = 56


def db(x):
    return 20 * np.log10(np.maximum(x, 1.0e-12))


def views(paths, key, velocities):
    strikes = []
    for root in paths:
        notes = []
        for v in velocities:
            x = np.load(root / f"ref-{key}-{v}.npy", mmap_mode="r")
            if x.ndim != 2 or x.shape[0] != 2 or x.shape[1] < 2 * SR:
                raise ValueError(
                    f"Expected at least two seconds of stereo at {root}, key {key}, velocity {v}"
                )
            notes.append(x[:, : 2 * SR])
        strikes.append(np.stack(notes))
    x = np.stack(strikes)
    rms = np.sqrt((x[..., 960:8640] ** 2).mean(axis=(-1, -2), keepdims=True))
    return x / np.maximum(rms, 1.0e-9)


def spectrum(x, start, stop):
    segment = x[..., round(start * SR) : round(stop * SR)]
    window = np.hanning(segment.shape[-1]).astype("f")
    # A sinusoid of unit RMS has unit magnitude on a centred bin.
    z = fft.rfft(segment * window, n=2 * SR, axis=-1)[..., :12000].copy()
    return z * (np.sqrt(2.0) / window.sum())


def candidates(data, x, anchor):
    f0 = float(data["base"])
    b = float(data["stiffness"])
    modes = data["modes"]
    orders = np.arange(2, 150)

    def freq(n):
        return f0 * n * np.sqrt((1 + b * n * n) / (1 + b))

    lines = freq(np.r_[1, orders])
    combination = freq(orders // 2) + freq(orders - orders // 2)
    z = spectrum(x[:, anchor], 0.28, 1.24)
    spec = db(np.sqrt((abs(z) ** 2).mean(axis=2)))
    consensus = np.median(spec, axis=(0, 1))
    peaks, _ = find_peaks(consensus, height=-57, prominence=8, distance=8)
    transverse = modes[modes[:, 2] < 6, 1]
    chosen = {}
    for index in peaks[np.argsort(-consensus[peaks])]:
        hz = index * 0.5
        if not 135 < hz < 5500:
            continue
        if min(abs(lines - hz)) < 4.8 + 0.002 * hz:
            continue
        if len(transverse) and min(abs(transverse - hz)) < 3.6:
            continue
        j = np.argmin(abs(combination - hz))
        if abs(combination[j] - hz) > 1.25 + 0.001 * hz:
            continue
        order = int(orders[j])
        if order in chosen:
            continue
        # Reject isolated room peaks or a single microphone's side band.
        strength = spec[..., index - 2 : index + 3].max(axis=-1).mean(axis=1)
        if (strength > -58).sum() < 2:
            continue
        chosen[order] = (index, float(combination[j]))
        if len(chosen) == WIDTH:
            break
    return chosen


def measure(key, data, paths):
    velocity = data["vel"]
    rows = np.zeros((WIDTH, 6 + len(velocity)))
    if key > LAST_KEY:
        return rows
    x = views(paths, key, velocity)
    ix = {v: i for i, v in enumerate(velocity)}
    anchor = [ix[v] for v in (98, 120)]
    chosen = candidates(data, x, anchor)
    if not chosen:
        return rows
    early = spectrum(x, 0.12, 0.49)
    mid = spectrum(x, 0.28, 1.24)
    late = spectrum(x, 0.78, 1.80)
    pitch = data["pitch"]
    pressure = data["pressure"] * (20 / np.log(10))
    for row, (order, (i, nominal)) in enumerate(chosen.items()):
        hz = i / 2
        bins = np.rint(i * np.exp2((pitch - pitch[ix[98]]) / 1200)).astype(int)

        def level(y, bins=bins):
            partial = np.take_along_axis(
                y, bins[None, :, None, None] + np.arange(-2, 3), axis=-1
            )
            power = (abs(partial) ** 2).mean(axis=2).max(axis=-1)
            return np.median(db(np.sqrt(power)), axis=0)

        d0, d1, d2 = map(level, (early, mid, late))
        # Fit loss on the portion still clear of the noise floor. Correct
        # the earlier window back to the middle of the felt contact.
        active = (velocity >= 65) & (d0 > -63)
        if not active.any():
            continue
        slope = 0.56 * (d0 - d1) / 0.46 + 0.44 * (d0 - d2) / 0.99
        loss = np.clip(np.median(slope[active]) * np.log(10) / 20, 0.63, 6.8)
        attack = 0.54 * d0 + 0.46 * d1 + 8.686 * 0.51 * loss
        # A quadratic extension normally grows faster than its parent
        # transverse pressure. Bound the slope at quiet keys to avoid hiss.
        a = pressure[active] - np.mean(pressure[active])
        change = np.clip((a @ attack[active] + 4) / (a @ a + 14), 0.13, 0.82)
        level0 = np.median(attack[active] - change * pressure[active])
        trend = level0 + pressure * change
        observed = np.clip(attack - trend, -4.0, 4.0)
        gain = (
            trend + np.clip((velocity.astype(float) - 40) / 60, 0, 1) * 0.55 * observed
        )
        gain = np.clip(gaussian_filter1d(gain, 0.75), -98, -17)
        z = mid[:, ix[98], :, i]
        phase = np.angle(z[:, 0] * z[:, 1].conj())
        angle = 0.38 * np.angle(np.exp(1j * phase).sum())
        pan = np.clip(
            0.48 * np.median(db(abs(z[:, 1])) - db(abs(z[:, 0]))) - 1.25, -4, 3
        )
        origin = np.angle(z[0, 0] * np.exp(-2j * np.pi * hz * (0.28 - 0.006))) - angle
        split = hz / np.exp2(pitch[ix[98]] / 1200) - nominal
        rows[row] = [order, split, loss, origin, angle, pan, *gain]
    return rows
