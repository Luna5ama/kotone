"""Build the standalone F308 modal instrument, leaving build/dist untouched."""

import argparse
import math
from pathlib import Path

import numpy as np
from f308_board import BOARD
from f308_coupling import LAST_KEY, WIDTH
from factory import calibrate
from factory_rack import configure
from pack import cpp_module, pack, root

from instruments import control


def bank():
    controls = [
        control(
            "felt",
            "Hammer hardness",
            "毛毡硬度。改变击弦时的接触时间与分音能量。",
            0.4,
            1.8,
            1,
        ),
        control(
            "stretch",
            "String stiffness",
            "弦的刚度。越高，泛音偏离整数倍频率越多。",
            0.25,
            1.75,
            1,
        ),
        control("decay", "Sustain", "琴弦自由衰减时长的倍率。", 0.4, 2, 1),
        control("unison", "Unison", "同音弦之间的频率差和拍频。", 0, 2, 1),
        control("board", "Soundboard", "共鸣板传递和声场的反射量。", 0, 1, 0.35),
        control(
            "pedal",
            "Damper pedal",
            "抬起制音器。可连续控制，与 MIDI CC64 取较大值。",
            0,
            1,
            0,
        ),
        control("width", "Width", "调节左右辐射宽度。零为单声道。", 0, 1.5, 0.9),
        control(
            "release", "Damper time", "制音器落回弦上之后的收音时长。", 0.32, 1.8, 1
        ),
        control("touch", "Touch curve", "调节键盘响应。调大时弱奏更轻。", 0.6, 1.65, 1),
        control("trim", "Output", "输出电平，留意强奏和多声部叠加。", -18, 6, 0, "dB"),
        control(
            "action", "Hammer & case", "琴槌接触、机械击声和琴箱短促共振。", 0, 2, 1
        ),
        control(
            "catch",
            "Pedal catch",
            "松键后可用延音踏板接住余振的时间。",
            0,
            120,
            6,
            "ms",
        ),
        control(
            "travel",
            "Hammer travel",
            "击弦前的机械行程。向左调可缩短响应时间。",
            0,
            1.25,
            1,
        ),
        control(
            "resonance",
            "Sympathetic strings",
            "按住的键或踩下踏板时，其他弦经琴桥引起的共鸣。",
            0,
            1,
            0.045,
        ),
        control(
            "soft",
            "Una corda",
            "左踏板。改变击弦位置、接触硬度与同音弦平衡。与 MIDI CC1 取较大值。",
            0,
            1,
            0,
        ),
        control(
            "half",
            "Half-pedal range",
            "CC64 连续半踏区的宽度。设为零时从 64 开始延音。",
            0,
            1,
            0,
        ),
    ]
    presets = [
        ("Concert", [1, 1, 1, 1, 0.35, 0, 0.9, 1, 1, 0, 1, 6, 1, 0.045, 0, 0]),
        (
            "Felt",
            [
                0.56,
                1,
                0.86,
                0.82,
                0.26,
                0,
                0.72,
                0.86,
                1.13,
                2,
                1.08,
                24,
                0.9,
                0.14,
                0.18,
                0.65,
            ],
        ),
        (
            "Open lid",
            [
                1.38,
                1,
                1.16,
                1.08,
                0.51,
                0,
                1.04,
                1.14,
                0.95,
                -2,
                0.96,
                42,
                1,
                0.235,
                0,
                0.45,
            ],
        ),
        (
            "Stage",
            [
                1.15,
                1,
                0.92,
                0.88,
                0.19,
                0,
                0.68,
                0.78,
                0.94,
                -1.5,
                0.65,
                20,
                0.12,
                0.06,
                0,
                0,
            ],
        ),
    ]
    return controls, presets


def direct_controls():
    return [
        control(
            "partials",
            "Inner partials",
            "近场琴弦的中低阶分音。调高可增加琴音厚度，下一次击弦生效。",
            -5,
            5,
            0,
            "dB",
        ),
        control(
            "wood",
            "Rim and plate",
            "近场琴框与板体的短共振。由琴槌和随后同一根弦的振动共同驱动。",
            0,
            2,
            0,
        ),
        control(
            "crown",
            "Felt surface",
            "近场槌毡表层的压力宽度。调高可磨柔音头，零为瞬时表层冲击。",
            0,
            2,
            0,
        ),
        control(
            "forte",
            "Forte softness",
            "近场强奏的缓冲。只在较重的击键中减轻高阶分音的前沿，保留基音。",
            0,
            2,
            0,
        ),
        control(
            "perspective",
            "Perspective",
            "相对于琴盖辐射轴的拾音方向。右端明亮，向左逐渐柔和。下一次击弦生效。",
            0,
            1,
            0,
        ),
        control(
            "axial",
            "Axial coupling",
            "近场低音弦的纵向耦合。由成对弦振激发的和频跟随两者一起制音。",
            0,
            1.6,
            0,
        ),
        control(
            "clarity",
            "Brilliance",
            "近场高阶分音的清亮度。主要改变落槌后几十毫秒的光泽，随后逐渐收回。",
            -1,
            2,
            0,
        ),
        control(
            "fourth",
            "Fourth pedal",
            "近场短槌程踏板。降低下一次击弦的力度和行程，保留原来力度层的分音比例。",
            0,
            1,
            0,
        ),
    ]


def floats(x):
    return ",".join(f"{v:.8e}f" for v in x)


def regulation(levels):
    from scipy.ndimage import gaussian_filter1d

    # Retain the measured bass-to-treble slope. Share large single-key
    # steps between the neighbours, smoothly across velocities.
    x = np.mean(levels.astype(float), axis=0)
    smooth = gaussian_filter1d(x, 0.97, axis=0, mode="nearest")
    center = gaussian_filter1d(x, 2.4, axis=0, mode="nearest")
    offset = 0.54 * (smooth - x) + 0.17 * (center - x)
    offset = gaussian_filter1d(offset, 1.8, axis=1)
    return 1.9 * np.tanh(offset / 1.9)


def even_touch(levels):
    """Find a smooth minimum-change hammer trim from the VST3 sweep.

    Unison contributions can cancel between two perfectly ordered strikes.
    Put bounds on the actual increments in dB and penalise curvature of
    the corrections. Store one scalar log gain per MIDI velocity, with
    linear interpolation for fractional velocities.
    """
    from scipy.optimize import LinearConstraint, minimize

    levels = np.atleast_2d(levels)
    if levels.ndim != 2 or levels.shape[1] != 127 or not np.all(np.isfinite(levels)):
        raise ValueError("Expected 127 measured strike levels per key and rate")
    steps = np.diff(levels.astype(float), axis=1)
    n = levels.shape[1]
    v = np.arange(1, n)
    # One correction curve must satisfy all measured sample rates.
    lower = np.where(v < 4, 0.026, 0.055) - steps.min(axis=0)
    upper = np.interp(v, [4, 15, 32, 54, 127], [2.1, 2.1, 1.4, 1.0, 0.92]) - steps.max(
        axis=0
    )
    if np.any(lower > upper):
        raise ValueError("Incompatible velocity increments across sample rates")
    if lower.max() <= 0 and upper.min() >= 0:
        return np.zeros(n)
    change = np.diff(np.eye(n), axis=0)
    bend = np.diff(change, axis=0)
    penalty = np.eye(n) + 0.58 * (bend.T @ bend)
    constraints = LinearConstraint(change, lower, upper)
    solution = minimize(
        lambda g: (g @ penalty @ g, 2 * (penalty @ g)),
        np.zeros(n),
        jac=True,
        constraints=constraints,
        method="SLSQP",
    )
    if not solution.success:
        raise ValueError(solution.message)
    return solution.x * (np.log(10) / 20)


def header(path, folder, scan=None, *, direct=False):
    pressures = []
    pairs = []
    meta = []
    drives = []
    adjustments = []
    pitches = []
    phases = []
    dampers = []
    losses = []
    offset = 0
    velocities = None
    with path.open("w", encoding="ascii") as stream:
        for key in range(21, 109):
            with np.load(folder / f"key-{key}.npz") as a:
                modes = a["modes"]
                if direct:
                    pressures.append(a["pressure"])
                    if key <= LAST_KEY:
                        pairs.append(a["pairs"])
                b = float(a["stiffness"])
                action = a["board"]
                pitches.append(a["pitch"])
                phases.append(a["phase"])
                dampers.append(a.get("damping", np.tile([3.5, 5.18, 5.65], (3, 1))))
                losses.append(float(a.get("late_loss", 0.0)))
                adjustments.append(a.get("adjust", np.zeros((len(a["vel"]), 7))))
                f0 = float(a["base"])
                if velocities is None:
                    velocities = a["vel"]
                    print(
                        "static constexpr float layers[] = {"
                        + floats(velocities)
                        + "};",
                        file=stream,
                    )
                    print(
                        "constexpr int Levels = sizeof layers / sizeof *layers;",
                        file=stream,
                    )
                    print(
                        "struct Mode { float hz, split, stiff, loss, l, ql, r, qr, drive[Levels]; int order; };",
                        file=stream,
                    )
                    print("static constexpr Mode poles[] = {", file=stream)
                if not np.array_equal(velocities, a["vel"]):
                    raise ValueError("All keys must have the same velocity knots")
            if (
                not np.isfinite(modes).all()
                or len(modes) == 0
                or len(modes) > 216
                or np.any(modes[:, 2] <= 0)
                or np.any(modes[:, 7:] <= 0)
            ):
                raise ValueError(f"Bad modes for {key}")
            center = BOARD[:, 0]
            weight = np.where(
                center < 0.84 * f0,
                1.0,
                np.interp(f0, [80, 300, 650, 2300], [0.18, 0.35, 0.46, 0.72]),
            )
            weight *= np.where(abs(center - f0) < 0.17 * f0, 0.55, 1)
            drives.append(action * weight[None, :, None])
            meta.append(f"{{{offset},{len(modes)},{f0:.9e}f,{b:.9e}f}}")
            offset += len(modes)
            for row in modes[np.argsort(modes[:, 2])]:
                n, hz, loss, l, ql, r, qr = row[:7]
                # The centre frequency follows the stiff-string law. Only
                # nearby unisons should move with the player's Unison knob.
                center = f0 * n * math.sqrt((1 + b * n * n) / (1 + b))
                delta = hz - center
                split = delta / (1 + (delta / (0.48 + 0.0016 * hz)) ** 4)
                stiff = b * (n * n - 1) / (1 + b * n * n) / (1 + b)
                print(
                    "{"
                    + floats([hz, split, stiff, loss, l, -ql, r, -qr])
                    + ",{"
                    + floats(row[7:])
                    + "},"
                    + str(int(n))
                    + "},",
                    file=stream,
                )
        print("};", file=stream)
        print("struct Key { int first, count; float f0, b; };", file=stream)
        print("static constexpr Key keys[] = {" + ",\n".join(meta) + "};", file=stream)
        print(f"constexpr int Bands = {len(BOARD)};", file=stream)
        print("constexpr float boardHz[] = {" + floats(BOARD[:, 0]) + "};", file=stream)
        print("constexpr float boardQ[] = {" + floats(BOARD[:, 1]) + "};", file=stream)
        print("struct Strike { float slow[Bands], fast[Bands]; };", file=stream)
        print("static constexpr Strike actions[88][Levels] = {", file=stream)
        for key in drives:
            print(
                "{"
                + ",".join(
                    "{{" + floats(slow) + "},{" + floats(fast) + "}}"
                    for slow, fast in key.transpose(0, 2, 1)
                )
                + "},",
                file=stream,
            )
        print("};", file=stream)
        print("static constexpr float calibration[88][Levels][7] = {", file=stream)
        for rows in adjustments:
            print(
                "{" + ",".join("{" + floats(v) + "}" for v in rows) + "},", file=stream
            )
        print("};", file=stream)
        print("static constexpr float felt[88][3][3] = {", file=stream)
        for damping in dampers:
            print(
                "{" + ",".join("{" + floats(row) + "}" for row in damping) + "},",
                file=stream,
            )
        print("};", file=stream)
        print(
            "static constexpr float tailLoss[88] = {" + floats(losses) + "};",
            file=stream,
        )
        trims = np.zeros((88, 127))
        if scan is not None:
            with np.load(scan) as data:
                levels = data["levels"]
            if levels.ndim == 2:
                levels = levels[None, :, :]
            if levels.ndim != 3 or levels.shape[1:] != (88, 127):
                raise ValueError("Invalid velocity sweep")
            if direct:
                shift = regulation(levels)
                levels = levels + shift
                trims = shift * (np.log(10) / 20)
            trims += np.array([even_touch(row) for row in levels.swapaxes(0, 1)])
            print("Maximum touch correction (dB)", np.max(abs(trims)) * 20 / np.log(10))
        print("static constexpr float touchTrim[88][127] = {", file=stream)
        for row in trims:
            print("{" + floats(row) + "},", file=stream)
        print("};", file=stream)
        print(f"constexpr int PhaseOrders = {len(phases[0])};", file=stream)
        print("static constexpr float tension[88][Levels] = {", file=stream)
        for row in pitches:
            print("{" + floats(row) + "},", file=stream)
        print("};", file=stream)
        print(
            "static constexpr float angleOffset[88][PhaseOrders][Levels] = {",
            file=stream,
        )
        for rows in phases:
            print(
                "{" + ",".join("{" + floats(v) + "}" for v in rows) + "},", file=stream
            )
        print("};", file=stream)
        if direct:
            print("static constexpr float pressureAtKey[88][Levels] = {", file=stream)
            for value in pressures:
                if value.shape != velocities.shape or not np.isfinite(value).all():
                    raise ValueError("Invalid calibrated hammer pressure")
                print("{" + floats(value) + "},", file=stream)
            print("};", file=stream)
            print(f"constexpr int LastWound = {len(pairs) + 20};", file=stream)
            print(
                "struct Pair { int order; float split, loss, phase, angle, pan, level[Levels]; };",
                file=stream,
            )
            print(
                f"static constexpr Pair pairs[LastWound - 20][{WIDTH}] = {{",
                file=stream,
            )
            for key in pairs:
                if (
                    key.shape != (WIDTH, 6 + len(velocities))
                    or not np.isfinite(key).all()
                    or np.any((key[:, 0] != 0) & ((key[:, 0] < 2) | (key[:, 2] <= 0)))
                ):
                    raise ValueError("Invalid sum-mode measurements")
                print("{", file=stream)
                for row in key:
                    print(
                        "{"
                        + str(int(row[0]))
                        + ","
                        + floats(row[1:6])
                        + ",{"
                        + floats(row[6:])
                        + "}},",
                        file=stream,
                    )
                print("},", file=stream)
            print("};", file=stream)
    print(offset, "poles", len(velocities), "velocity knots")


def build(folder, output, scan=None, wasm_only=False, reference_level=False):
    output.mkdir(parents=True, exist_ok=True)
    header(output / "F308Modes.h", folder, scan)
    return package(output, wasm_only, reference_level)


def package(output, wasm_only=False, reference_level=False, *, direct=False):
    flags = ["-I" + str(output)]
    if direct:
        if reference_level:
            raise ValueError("Fit each microphone at reference level before combining")
        flags.append("-DF308_DIRECT")
    module = cpp_module(
        root / "instruments/piano/f308.cpp",
        output,
        "f308",
        flags,
        native=False if wasm_only else None,
    )
    controls, presets = bank()
    if direct:
        controls[4] = controls[4] | {
            "name": "Room return",
            "description": "额外房间反射由共用 Reverb 控制，关闭后保留琴弦和板体的声音。",
        }
        extra = direct_controls()
        controls.extend(extra)
        presets = [
            (name, values + [c["default"] for c in extra]) for name, values in presets
        ]
    manifest = {
        "formatVersion": 2,
        "instrumentId": "dev.luna5ama.piano",
        "name": "穹音  F308 • Concert Grand",
        "controls": controls,
        "defaultPreset": "0",
        "presets": [
            {
                "id": str(i),
                "name": name,
                "structure": "f308",
                "values": dict(zip((c["id"] for c in controls), values, strict=True)),
            }
            for i, (name, values) in enumerate(presets)
        ],
        "structures": [{"id": "f308"}],
        "dsp": {
            "abiVersion": 1,
            "stateVersion": 2,
            "portableEntry": True,
        },
    }
    # The intermediate model must match the recordings before factory trim.
    if not reference_level:
        calibrate(manifest)
    target = output / "F308 Model.kotone"
    pack(configure(manifest, "F308 Model"), {"f308": module}, target)
    print(target, target.stat().st_size)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--fit", type=Path, default=root / "build/f308")
    parser.add_argument("--out", type=Path, default=root / "build/f308-instrument")
    parser.add_argument(
        "--scan", type=Path, help="Velocities measured by tests/f308_scan.py"
    )
    parser.add_argument(
        "--reuse-header",
        action="store_true",
        help="Use the existing calibration header in --out",
    )
    parser.add_argument("--wasm-only", action="store_true")
    parser.add_argument(
        "--direct",
        action="store_true",
        help="Use the combined dry microphone fit and the five performance presets",
    )
    parser.add_argument(
        "--reference-level",
        action="store_true",
        help="Keep untrimmed levels for fitting",
    )
    args = parser.parse_args()
    if args.direct:
        args.out.mkdir(parents=True, exist_ok=True)
        if not args.reuse_header:
            header(args.out / "F308Direct.h", args.fit, args.scan, direct=True)
        package(args.out, args.wasm_only, args.reference_level, direct=True)
    elif args.reuse_header:
        package(args.out, args.wasm_only, args.reference_level)
    else:
        build(args.fit, args.out, args.scan, args.wasm_only, args.reference_level)
