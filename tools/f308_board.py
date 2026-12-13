"""Estimate broadband bridge and action excitation from inter-partial energy."""

from functools import lru_cache

import numpy as np
from scipy import fft, optimize

# Resonance centres and quality factors of a small, shared soundboard.
# The two cascaded sections limit leakage into adjacent string bands.
BOARD = np.array(
    [
        (44, 4),
        (65, 5),
        (85, 6),
        (108, 6),
        (156, 5),
        (205, 5),
        (273, 4),
        (375, 4),
        (522, 5),
        (670, 4),
        (895, 7),
        (978, 10),
        (1080, 8),
        (1320, 5),
        (1665, 5),
        (2100, 4),
        (2700, 4),
        (3500, 4),
        (4700, 4),
        (6100, 4),
        (8000, 4),
        (10500, 3.5),
        (13200, 4),
        (15600, 4),
    ]
)
RATE = 48000


@lru_cache
def transfer(size):
    freq = fft.rfftfreq(size, 1 / RATE)
    f, q = BOARD.T
    theta = 2 * np.pi * f / RATE
    alpha = np.sin(theta) / (2 * q)
    b0 = alpha / (1 + alpha)
    a1 = 2 * np.cos(theta) / (1 + alpha)
    a2 = (alpha - 1) / (1 + alpha)
    z = np.exp(-2j * np.pi * freq[:, None] / RATE)
    h = b0 * (1 - z * z) / (1 - a1 * z - a2 * z * z)
    # For unit-variance input, the sum over positive frequencies is the
    # expected mean-square contribution from the cascaded bandpass pair.
    response = (abs(h) ** 4) * 2 / size
    limits = np.r_[24, np.sqrt(f[1:] * f[:-1]), 18200]
    bins = np.searchsorted(freq, limits)
    return freq, response, bins


def diffuse(x, nominal, f0, start, end):
    n = end - start
    w = np.hanning(n)
    X = fft.rfft(x[..., start:end] * w)
    power = (abs(X) ** 2).sum(axis=1) / (n * (w @ w))
    freq, response, bins = transfer(n)
    j = np.searchsorted(nominal, freq)
    df = np.minimum(
        abs(freq - nominal[np.maximum(j - 1, 0)]),
        abs(freq - nominal[np.minimum(j, len(nominal) - 1)]),
    )
    # Remove resolved string peaks, keeping radiation between them.
    width = np.minimum(0.435 * f0, np.maximum(2.1 * RATE / n, 11 + 0.005 * freq))
    mask = np.clip((df / width - 0.9) * 4, 0, 1)

    # A broad pedestal near the string frequency is part of the room
    # impulse response and should not be rendered as a second sharp note.
    def integrate(v):
        s = np.cumsum(v, axis=0)
        return s[bins[1:] - 1] - s[bins[:-1] - 1]

    basis = integrate(response * mask[:, None])
    target = integrate(power.T * mask[:, None])
    # Inter-partial estimates in poorly resolved bass bands are noisy.
    usable = integrate(mask) > np.diff(bins) * 0.10
    peak = power.sum(1)
    floors = peak[None, :] * 1e-8
    gains = []
    for col in range(x.shape[0]):
        data = np.maximum(target[:, col], floors[0, col])
        weight = usable / (data + peak[col] * 1.0e-7) ** 0.78
        a = basis * weight[:, None]
        b = data * weight
        scale = np.sqrt(np.sum(a * a, axis=0)) + 1.0e-15
        result = optimize.nnls(a / scale, b, maxiter=256)[0] / scale
        # Prevent an unresolved low-frequency gap from adding another bass.
        cap = np.where(BOARD[:, 0] < f0 * 0.84, 0.45, 0.16)
        cap = np.where(f0 < 90, 0.065, cap)
        lim = peak[col] * (cap**2) / (response.sum(0) + 1.0e-20)
        gains.append(np.minimum(result, lim))
    return np.array(gains)


def fit_board(x, nominal, f0):
    # Fit two positive energy decays to a strike and its diffused return.
    short = diffuse(x, nominal, f0, 0, 4320)
    long = diffuse(x, nominal, f0, 5280, 14400)
    # Approximate window centres at 45 and 205 ms, relative to the action.
    slow = np.minimum(2.0 * short, np.exp(2 * 5.6 * 0.192) * long)
    fast = np.maximum(0, short - slow * np.exp(-2 * 5.6 * 0.032)) * np.exp(
        2 * 24 * 0.032
    )
    return np.stack((np.sqrt(slow), np.sqrt(fast)), axis=-1)
