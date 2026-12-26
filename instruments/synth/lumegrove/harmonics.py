"""Generate single-cycle mathematical spectra. Nothing is read from audio."""

import math

# Number of harmonics in each octave band. The engine selects from the
# oscillator frequency before bending, leaving space for its modulation.
BANDS = (48, 32, 24, 16, 12, 8, 6, 4, 3, 2, 1)
N = 512


def tone(i, n):
    # Different phase laws keep the courses from collapsing to one saw wave.
    if i == 0:
        mag = (
            (1 if n == 1 else (1.28 if n % 2 else 0.87))
            * (0.94 + 0.18 * math.cos(n * 0.83))
            / n**1.14
        )
        phase = 1.23 * math.sin(0.77 * n) - 0.85 + 0.43 * math.sin(2.41 * n)
    elif i == 1:
        mag = (
            (1 if n == 1 else (1.04 if n % 2 else 0.83))
            * (1 + 0.31 * math.sin(1.34 * n - 0.93))
            / n**1.02
        )
        phase = -1.04 * math.sin(0.92 * n) + 0.83 + 0.51 * math.sin(1.9 * n)
    elif i == 2:
        mag = (1 if n == 1 else 1.01 if n == 3 else 0.83 if n % 2 else 0.54) / n**1.25
        phase = 0.54 * math.sin(n * 1.12)
    elif i == 4:
        # Lower partials share the centre course's phase and pitch.
        mag = {2: 0.29, 3: 0.24, 4: 0.16, 5: 0.12, 6: 0.065}.get(n, 0.0)
        phase = 0.54 * math.sin(n * 1.12)
    else:
        mag = (1 if n == 1 else 0.36 if n == 2 else 0.88 if n == 3 else 0.44) / n**1.21
        phase = 0.63 * math.sin(n * 1.72)
    return mag / (1 + (n / 23) ** 2), phase


def make_tables(path):
    with path.open("w", encoding="ascii", newline="\n") as out:
        out.write("constexpr int limits[]={" + ",".join(map(str, BANDS)) + "};\n")
        out.write(f"constexpr int width={N}, bands={len(BANDS)};\n")
        out.write("constexpr float waves[5][bands][width+1]={\n")
        for i in range(5):
            out.write("{\n")
            for count in BANDS:
                values = []
                for j in range(N):
                    u = math.tau * j / N
                    x = sum(
                        mag * math.sin(n * u + phase)
                        for n, (mag, phase) in (
                            (k, tone(i, k)) for k in range(1, count + 1)
                        )
                    )
                    values.append(f"{x:.8f}f")
                out.write("{" + ",".join(values + [values[0]]) + "},\n")
            out.write("},\n")
        out.write("};\n")
