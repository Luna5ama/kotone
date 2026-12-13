"""Fit losses to pairs of notes with and without damper contact.

Use the amplitude ratio so that both free decay and unison beating largely
cancel. Only nine loss coefficients per key are retained. These determine
how felt contact builds as the damper settles, and how that varies with the
amount of motion already lost at key release.
"""

import numpy as np
from scipy.ndimage import median_filter
from scipy.optimize import lsq_linear

SR = 48000
RELEASE_MS = (120, 560, 1260)


def ramp_integral(t, start, length):
    active = np.maximum(t - start, 0)
    return np.minimum(active, length) ** 2 / (2 * length) + np.maximum(
        0, active - length
    )


def fit_release(free, damped, ms, key):
    t0 = round(ms * SR * 0.001)
    # Integrate the three overlapping contact regimes. Use an energy
    # centroid for the time of each observation, especially in the bass.
    window = round(0.04 * SR)

    def section(x):
        return np.mean(x[:, t0 : t0 + 32 * window].astype("d") ** 2, axis=0).reshape(
            -1, window
        )

    a, b = section(free), section(damped)
    t = np.arange(a.size).reshape(a.shape) / SR
    t = np.sum(a * t, 1) / (np.sum(a, 1) + 1.0e-20)
    fast = t - 0.009 * (1 - np.exp(-t / 0.009))
    transition = ramp_integral(t, 0.080, 0.168)
    late = ramp_integral(t, 0.37, 0.31)
    basis = np.column_stack([fast - transition, transition - late, late])
    A, B = a.mean(1), b.mean(1)
    delta = 0.5 * np.log((A + 1.0e-22) / (B + 1.0e-22))
    # Avoid trying to correct the termination of a quiet reference.
    snr = np.clip((10 * np.log10(B + 1.0e-22) + 112) / 25, 0, 1)
    weight = snr / (0.09 + t) ** 0.65
    upper = np.clip((key - 55) / 34, 0, 1) * np.clip((1300 - ms) / 820, 0, 1)
    prior = np.array([3.45 - 2.1 * upper, 5.5 - 3.3 * upper, 5.85 - 1.4 * upper])
    regularizer = np.diag([0.36, 0.46, 0.42])
    system = np.vstack((basis * weight[:, None], regularizer))
    target = np.r_[delta * weight, regularizer @ prior]
    return lsq_linear(system, target, bounds=(0.45, 8.6)).x


def measure(folder):
    rows = []
    for k in range(21, 109):
        held = np.load(folder / f"free-{k}.npy", mmap_mode="r")
        strikes = []
        for ms in RELEASE_MS:
            stopped = np.load(folder / f"damp-{k}-{ms}.npy", mmap_mode="r")
            strikes.append(fit_release(held, stopped, ms, k))
        rows.append(strikes)
    values = np.array(rows)
    # One deep beat or short ring-out should not make one damper an outlier.
    smooth = median_filter(values, size=(7, 1, 1), mode="nearest")
    return 0.38 * values + 0.62 * smooth
