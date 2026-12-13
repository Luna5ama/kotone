"""Identify a bank of damped, coupled piano resonators from local performances.

The fitting input is 48 kHz stereo, note on at t=0, note off at t=3.6 s.
Only pole frequencies, losses, radiation and hammer sensitivities leave the fit.
"""

import argparse
import os
import time
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

# Each key is independent. Keep the small normal equations on one thread.
os.environ["OPENBLAS_NUM_THREADS"] = "1"
os.environ["MKL_NUM_THREADS"] = "1"
import numpy as np
from f308_board import fit_board
from scipy import fft, optimize

RATE = 48000
TAU = 2 * np.pi
ROOT = Path(__file__).resolve().parents[1]
DEFAULT = ROOT / "build/f308"
BASIC = (45, 98, 120)
EXTENDED = (8, 22, 32, 45, 54, 65, 86, 98, 115, 120, 127)
FINE = (4, 15, 22, 75, 106)


def source(folder, extra, mechanics, velocity):
    if velocity in BASIC:
        return folder
    if velocity in FINE and mechanics is not None:
        return mechanics
    if not extra:
        raise ValueError("Extended strikes need --extra")
    return extra


def level(a):
    return np.sqrt(np.mean(np.abs(a) ** 2, axis=-1))


def db(a):
    return 20 * np.log10(np.maximum(a, 1e-15))


def read_key(folder, extra, key, mechanics=None):
    velocities = EXTENDED if extra else BASIC
    if mechanics is not None:
        if not extra:
            raise ValueError("--mechanics needs --extra")
        velocities = tuple(sorted(set(velocities) | set(FINE)))
    notes = []
    for vel in velocities:
        root = source(folder, extra, mechanics, vel)
        x = np.load(root / f"ref-{key}-{vel}.npy", mmap_mode="r")
        if x.shape[0] != 2 or x.shape[1] < RATE * 4.3:
            raise ValueError(f"Bad duration/channels for {key}/{vel}")
        notes.append(x[:, : round(3.6 * RATE)])
    a = np.stack(notes)
    if not np.all(np.isfinite(a)) or np.min(np.max(np.abs(a), axis=(1, 2))) < 1e-6:
        raise ValueError(f"Invalid reference for {key}")
    return a, velocities


def comb(x, key):
    """Fit the stiff-string law, then allow small deviations of individual poles."""
    et = 440 * 2 ** ((key - 69) / 12)
    length = round(RATE * np.clip(100 / et, 0.13, 0.62))
    nfft = 2 * RATE
    spec = np.abs(fft.rfft(x[..., :length] * np.hanning(length), n=nfft))
    y = np.sqrt((spec**2).mean((0, 1)))
    axis = np.arange(len(y)) * RATE / nfft
    y /= y.max()
    n = np.arange(1, min(38, int(11500 / et)) + 1)
    B = np.geomspace(1.2e-5, 0.028, 100)[:, None, None]
    ratio = 2 ** (np.arange(-42, 56)[None, :, None] / 1200)
    freq = et * n * ratio * np.sqrt((1 + B * n * n) / (1 + B))
    peaks = np.interp(freq, axis, y, right=0)
    scores = (np.log1p(peaks / 0.02) * n**-0.26).sum(-1)
    i, j = np.unravel_index(scores.argmax(), scores.shape)
    b, f0 = B[i, 0, 0], ratio[0, j, 0] * et

    def law(n, f, b):
        return f * n * np.sqrt((1 + b * n * n) / (1 + b))

    # Recover winding stiffness from the upper partials, where tiny errors
    # in the fitted B would otherwise shift a whole band across its neighbour.
    if key < 93:
        for count in (22, 38, 65, 110):
            n = np.arange(1, count + 1)
            pred = law(n, f0, b)
            n = n[pred < 11000]
            pred = pred[: len(n)]
            spread = np.clip(0.01 * pred + 3, 4, 0.32 * f0)
            grid = pred[:, None] + np.linspace(-1, 1, 65)[None, :] * spread[:, None]
            band = np.interp(grid, axis, y, right=0)
            peak = grid[np.arange(len(n)), band.argmax(1)]
            strength = np.minimum(1, np.sqrt(band.max(1) / 0.07))
            strength *= np.exp(-0.7 * ((peak - pred) / spread) ** 2)
            scale = np.maximum(1.2, 0.0018 * pred)

            def err(params, n=n, peak=peak, strength=strength, scale=scale):
                return (law(n, *params) - peak) * strength / scale

            fit = optimize.least_squares(
                err,
                (f0, b),
                bounds=([0.974 * et, 1.0e-5], [1.035 * et, 0.033]),
                x_scale="jac",
                loss="soft_l1",
                max_nfev=12,
            )
            f0, b = fit.x
    n = np.arange(1, 225)
    pred = law(n, f0, b)
    pred = pred[pred < 14700]
    # Wound bass strings depart from a uniform-stiffness law at high
    # orders. Centre each of these analysis windows on its own ridge,
    # within a disjoint neighbourhood of the theoretical partial.
    start = max(11, np.searchsorted(pred, 1650))
    if start < len(pred):
        spacing = np.diff(pred)[start - 1 :]
        offset = np.linspace(-0.39, 0.39, 91)
        probe = pred[start:, None] + spacing[:, None] * offset
        peak = np.interp(probe, axis, y, right=0) * np.exp(-2.2 * offset**2)
        pred[start:] = probe[np.arange(len(probe)), peak.argmax(1)]
    return f0, b, pred


def envelopes(x, f0, predicted):
    """Extract analytic baseband motion for estimation only.

    A smooth guard band rejects the next string partial. All FFT and envelope
    arrays are temporary analysis data, never used by the instrument.
    """
    width = min(104, 0.43 * f0)
    size = int(2 ** np.ceil(np.log2(4 * width * 2.45)))
    freq = np.rint(predicted * 4) / 4
    taper = x.copy()
    taper[..., -2400:] *= np.cos(np.linspace(0, np.pi / 2, 2400)) ** 2
    y = fft.rfft(taper, n=4 * RATE)
    df = fft.fftfreq(size, d=4 / size)
    offset = np.abs(df) / width
    mask = np.cos(np.clip((offset - 0.63) / 0.37, 0, 1) * np.pi / 2) ** 2
    idx = np.rint((freq[:, None] + df[None, :]) * 4).astype(int)
    data = y[..., idx.clip(1)] * mask
    z = fft.ifft(data, axis=-1) * (2 * size / (4 * RATE))
    t = np.arange(size) * 4 / size
    sel = (t >= max(0.009, 0.48 / width)) & (t <= 3.54)
    # (mode, velocity, time, channel)
    return t[sel], freq, z[..., sel].transpose(2, 0, 3, 1)


def string_response(t, frequency, z, vel):
    """Estimate the tension shift and initial direction of modal motion.

    All partials share one pitch change per touch. Only the low orders
    carry velocity-dependent phase, and only when cross-layer coherence
    supports it.
    """
    count = min(24, len(z))
    sel = (t > 0.045) & (t < 1.35)
    w = np.exp(-t[sel] * 0.8)
    z = z[:count, :, sel]
    f = frequency[:count]
    anchor = z[:, vel.index(98)]
    pair = (z * anchor[:, None].conj()).sum(-1) * w
    amps = (abs(z) ** 2).sum(-1) @ w
    extent = np.sqrt(amps[:, [vel.index(98)]] * amps)
    cents = np.linspace(-1.2, 1.2, 61)
    delta = (2 ** (cents / 1200) - 1)[None, :] * f[:, None]
    phasors = np.exp(-2j * np.pi * delta[:, :, None] * t[sel])
    power = abs(phasors @ pair.transpose(0, 2, 1)) ** 2
    score = (power / (extent**1.30 + 1e-15)[:, None, :]).sum(0)
    c = cents[score.argmax(0)]
    phase = np.exp(
        -2j * np.pi * (2 ** (c / 1200) - 1)[None, :, None] * f[:, None, None] * t[sel]
    )
    corr = (pair * phase).sum(-1)
    coherence = abs(corr) / (extent + 1e-14)
    phi = np.angle(corr) * np.clip((coherence - 0.45) / 0.36, 0, 1)
    phases = np.zeros((24, len(vel)))
    phases[:count] = np.unwrap(phi, axis=1)
    return c, phases


def project(t, y, weights, poles, ridge):
    phi = np.exp(t[:, None] * poles[None, :])
    A = phi * weights[:, None]
    h = A.conj().T
    lhs = h @ A
    lhs.flat[:: len(poles) + 1] += ridge
    coeff = np.linalg.solve(lhs, h @ y)
    return A, coeff, A @ coeff - y


def refine(t, y, weights, poles, ridge, bandwidth, steps):
    """Variable projection. Fit positive losses and physical frequency splits.

    For a fixed set of complex poles, solve both radiators in closed form.
    The normal equations cancel the derivative through these coefficients.
    """
    scale = np.maximum(1.2, -poles.real)

    def unpack(u):
        return scale * (-u[::2] + 1j * u[1::2])

    def objective(u):
        A, C, r = project(t, y, weights, unpack(u), ridge)
        loss = np.vdot(r, r).real + ridge * np.vdot(C, C).real
        grad = (A * (t[:, None] * r.conj() @ C.T)).sum(axis=0) * scale
        return loss, -2 * np.column_stack((grad.real, grad.imag)).ravel()

    lower = (
        np.column_stack(
            (np.full_like(scale, 0.17), np.full_like(scale, -bandwidth * TAU))
        )
        / scale[:, None]
    )
    upper = (
        np.column_stack(
            (np.full_like(scale, 100), np.full_like(scale, bandwidth * TAU))
        )
        / scale[:, None]
    )
    u = np.column_stack((-poles.real, poles.imag)) / scale[:, None]
    res = optimize.minimize(
        objective,
        u.ravel(),
        jac=True,
        method="L-BFGS-B",
        bounds=optimize.Bounds(lower.ravel(), upper.ravel()),
        options={"maxiter": steps, "ftol": 1e-7, "gtol": 1e-7, "maxls": 8},
    )
    return unpack(res.x)


def decompose(t, z, budget, band, fundamental):
    """Match a small set of resonant modes to one string partial."""
    scale = np.max(level(z))
    if scale < 1.0e-9:
        return None
    z = z / scale
    # Weight quiet late motion without trying to fit the room noise floor.
    w = (0.0025 + level(z)) ** -0.55
    w *= np.sqrt(np.clip(fundamental * 0.003, 0.2, 0.95) + np.exp(-t * 5.0))
    w /= np.sqrt(np.sum((w * level(z)) ** 2))
    y = z * w[:, None]
    ridge = 0.00025
    # Non-uniform frequency grids put more resolution on the long-lived poles.
    grid = []
    for loss in (0.34, 1.25, 4, 13, 40, 77):
        spread = min(band, max(2.8 + 0.0035 * fundamental, loss * 0.56))
        freqs = np.linspace(
            -spread, spread, int(2 * spread / max(0.16, loss * 0.11)) + 1
        )
        grid.extend(-loss + 1j * TAU * freqs)
    grid = np.array(grid)
    phi = np.exp(t[:, None] * grid[None, :]) * w[:, None]
    bank = phi.conj().T / np.sqrt(np.sum(abs(phi) ** 2, axis=0)[:, None] + ridge)
    poles = np.array([], complex)
    residual = -y
    old = 2.0
    for j in range(budget):
        score = np.sum(np.abs(bank @ residual) ** 2, axis=1)
        k = np.argmax(score)
        if j and score[k] < 0.0008:
            break
        poles = np.append(poles, grid[k])
        poles = refine(t, y, w, poles, ridge, band, 11 if j < 2 else 17)
        _, C, residual = project(t, y, w, poles, ridge)
        err = np.vdot(residual, residual).real
        if err < 0.003 or old - err < 0.001:
            break
        old = err
    return poles, C * scale, err


def partial_loss(t, early, z, pred, frequency):
    """A single, positive-loss pole cannot reproduce split-string beating.

    For upper partials, constrain the change in average energy as well as
    complex phase. Estimate a small rate adjustment over the first second,
    rejecting windows already at the local noise floor.
    """
    energy = np.column_stack((level(z) ** 2, level(pred) ** 2))
    base = energy[early].mean(0)
    if base.min() < 1.0e-19:
        return 0.0
    residual = 0.0
    weight = 0.11
    for lo, hi in ((0.16, 0.30), (0.30, 0.50), (0.50, 0.76), (0.76, 1.08)):
        section = (t >= lo) & (t < hi)
        ratio = energy[section].mean(0) / base
        if ratio.min() < 1.0e-13:
            continue
        confidence = np.clip((db(np.sqrt(ratio[0])) + 33) / 17, 0, 1)
        dt = (lo + hi) * 0.5 - 0.105
        error = 0.5 * np.log(ratio[1] / ratio[0])
        residual += confidence * dt * np.clip(error, -1.45, 1.45)
        weight += confidence * dt * dt
    return np.clip((frequency - 1100) / 1850, 0, 1) * np.clip(
        residual / weight, -1.28, 1.18
    )


def unison_drive(t, z, poles, C, base, pitch, at, carrier, early):
    """Identify the hammer's participation in the split modes of one string.

    Hold the poles and both radiation directions fixed. Only non-negative
    relative forces may move. Fit baseband envelopes and the distribution
    of power between neighbouring peaks without requiring phase-lock
    between separate strikes. The resulting scalar drives are normalised
    back to the measured early energy.
    """
    motion = np.exp((t[:, None] - 0.006) * poles[None, :])[:, None, :] * C.T[None, :, :]
    correction = carrier * (2 ** ((pitch - pitch[at]) / 1200) - 1)
    target = z.transpose(1, 2, 0) / base[None, None, :]
    target *= np.exp(-1j * TAU * t[:, None] * correction[None, :])[:, None, :]
    blocks = []

    def observe(A, B, weight):
        scale = weight / (np.linalg.norm(A.sum(-1)) + 1.0e-15)
        blocks.append(
            (scale * A.reshape(-1, len(poles)), scale * abs(B.reshape(-1, len(base))))
        )

    initial = np.sqrt(np.mean(abs(motion[early].sum(-1)) ** 2))
    for lo, hi, weight in (
        (0.01, 0.18, 1.0),
        (0.12, 0.46, 0.68),
        (0.38, 0.94, 0.38),
        (0.83, 1.54, 0.37),
        (1.4, 2.95, 0.32),
    ):
        i = (t >= lo) & (t <= hi)
        a, b = motion[i], target[i]
        if len(a) < 3:
            continue
        fraction = np.sqrt(np.mean(abs(a.sum(-1)) ** 2)) / (initial + 1.0e-15)
        if fraction < 0.001:
            continue
        weight *= min(1.0, fraction / 0.015)
        w = np.hanning(len(a))[:, None, None]
        observe(a, b, 0.5 * weight)
        observe(fft.fft(w * a, axis=0), fft.fft(w * b, axis=0), weight)
    A = np.vstack([a for a, _ in blocks])
    B = np.vstack([b for _, b in blocks])
    ridge = 0.19 * np.linalg.norm(A, axis=0) + 0.035
    eye = np.diag(ridge**2)
    # Small real Gauss-Newton steps with a prior towards equal participation.
    factors = np.ones((len(base), len(poles)))
    for _ in range(4):
        y = factors @ A.T
        jac = (A[None, :, :] * (y.conj() / (abs(y) + 1.0e-15))[:, :, None]).real
        h = jac.transpose(0, 2, 1)
        residual = (B.T - abs(y))[:, :, None]
        rhs = h @ residual - ((factors - 1) * ridge**2)[:, :, None]
        step = np.linalg.solve(h @ jac + eye, rhs)[:, :, 0]
        factors = np.clip(factors + 0.72 * step, 0.12, 2.5)
    raised = motion[early].reshape(-1, len(poles)) @ factors.T
    scale = np.sqrt(np.mean(abs(raised) ** 2, axis=0))
    nominal = np.sqrt(np.mean(abs(motion[early].sum(-1)) ** 2))
    factors *= np.clip(nominal / (scale[:, None] + 1.0e-15), 0.72, 1.42)
    return factors.T * base[None, :]


def fit_one(key, folder, extra, out, debug=False, mechanics=None):
    start = time.monotonic()
    x, vel = read_key(folder, extra, key, mechanics)
    middle = vel.index(98)
    f0, b, nominal = comb(x[[middle, vel.index(120)]], key)
    t, freq, z = envelopes(x, f0, nominal)
    pitch, phase = string_response(t, freq, z, vel)
    # Use 98 as the common radiation model. Stronger hammer strikes also
    # reveal high-order modes which a quiet strike barely excites.
    early = (t >= 0.025) & (t <= 0.185)
    energy = np.sqrt((np.abs(z[:, :, early]) ** 2).mean(axis=(2, 3)))
    relative = energy / energy.max(axis=0, keepdims=True)
    # Very quiet notes expose the noise floor. Give them their own hammer
    # sensitivities, but don't allocate extra string modes to that floor.
    strength = db(relative[:, np.array(vel) >= 22].max(1))
    order = np.argsort(-strength)
    modes = []
    loss = []
    if debug:
        print("key", key, "f0", f0, "B", b, "step", t[1] - t[0])
    for rank, i in enumerate(order):
        if strength[i] < -57 or len(modes) >= 216:
            break
        at = middle if energy[i, middle] > 0.30 * energy[i, -1] else vel.index(120)
        if i >= 12 and freq[i] > 1700:
            at = vel.index(120)
        num = 8 if rank < 3 else 5 if rank < 8 else 2 if rank < 33 else 1
        if key >= 70 and rank < 2:
            num += 4
        if key >= 83 and rank == 0:
            num += 4
        if strength[i] < -32:
            num = min(num, 2)
        if strength[i] < -40:
            num = 1
        num = min(216 - len(modes), num)
        local = z[i, at]
        result = decompose(t - 0.006, local, num, min(0.33 * f0, 64), freq[i])
        if result is None:
            continue
        poles, C, err = result
        f = freq[i] + poles.imag / TAU
        pred = np.exp((t[:, None] - 0.006) * poles[None, :]) @ C
        if i >= 3 and freq[i] > 1100:
            adjustment = partial_loss(t, early, local, pred, freq[i])
            poles = np.minimum(-0.18, poles.real - adjustment) + 1j * poles.imag
            pred = np.exp((t[:, None] - 0.006) * poles[None, :]) @ C
        amp = np.sqrt(np.mean(abs(pred[early]) ** 2))
        if amp < 1.0e-9:
            continue
        ratio = np.maximum(1e-9, energy[i] / amp)
        drives = np.broadcast_to(ratio, (len(poles), len(vel)))
        if (i < 3 or rank < 6) and len(poles) > 1:
            drives = unison_drive(t, z[i], poles, C, ratio, pitch, at, freq[i], early)
        loss.append((err, energy[i, middle] ** 2))
        # Return from analytic baseband to the physical displacement at
        # the fit origin. Refer each pole to the same nominal tension so
        # the runtime applies the touch correction only once.
        angle = TAU * freq[i] * 0.006
        if i < len(phase):
            angle -= phase[i, at]
        C *= np.exp(1j * angle)
        f *= 2 ** (-pitch[at] / 1200)
        for j in range(len(poles)):
            modes.append(
                [
                    i + 1,
                    f[j],
                    -poles[j].real,
                    C[j, 0].real,
                    C[j, 0].imag,
                    C[j, 1].real,
                    C[j, 1].imag,
                    *drives[j],
                ]
            )
        if debug and rank < 12:
            print(
                i + 1,
                "rel",
                round(strength[i], 1),
                "err",
                round(err, 3),
                "hz,loss",
                np.c_[f, -poles.real].round(2).T.tolist(),
                "ratio",
                ratio.round(2),
            )
    params = np.array(modes)
    if not np.all(np.isfinite(params)):
        raise ValueError("fit failure")
    board = fit_board(x, nominal, f0)
    np.savez(
        out / f"key-{key}.npz",
        modes=params,
        vel=vel,
        base=f0,
        stiffness=b,
        board=board,
        pitch=pitch,
        phase=phase,
    )
    err = np.average(np.array(loss)[:, 0], weights=np.array(loss)[:, 1])
    print(
        key,
        round(f0, 3),
        round(b, 7),
        len(modes),
        round(err, 4),
        round(time.monotonic() - start, 2),
        flush=True,
    )


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("--extra", type=Path)
    parser.add_argument("--mechanics", type=Path)
    parser.add_argument("--out", type=Path, default=DEFAULT)
    parser.add_argument("--keys", nargs="+", type=int, default=range(21, 109))
    parser.add_argument("--jobs", type=int, default=4)
    parser.add_argument("--debug", action="store_true")
    args = parser.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)
    with ProcessPoolExecutor(args.jobs) as pool:
        results = [
            pool.submit(
                fit_one,
                k,
                args.folder,
                args.extra,
                args.out,
                args.debug,
                args.mechanics,
            )
            for k in args.keys
        ]
        for r in results:
            r.result()


if __name__ == "__main__":
    main()
