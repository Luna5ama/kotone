"""Build the Aurora bank using only analytical timbre and effect parameters."""

import argparse
import json
import math
import sys
from dataclasses import astuple
from pathlib import Path

from voicings import PICKS, PRESETS

from plucks import separate

ID = "music.aurora.drop-leads.20261226"
SPACE = "music.aurora.space.mix.v1"
SPACE_MAX = 150

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parents[2] / "tools"))
from factory_levels import apply_levels
from pack import cpp_module, pack


def control(
    key, title, hint, initial, lo=0, hi=160, unit="%", curve="linear", steps=None
):
    item = {
        "id": key,
        "name": title,
        "description": hint,
        "type": "knob",
        "min": lo,
        "max": hi,
        "default": initial,
        "unit": unit,
        "curve": curve,
        "automatable": True,
    }
    if steps:
        item.update(type="steps", steps=steps)
    return item


def controls():
    # Keep the order in sync with the enum in aurora.cpp.
    return [
        control("core", "中心  Core", "中间的定音层。单声道偏薄时提高。", 100),
        control(
            "unison", "齐奏  Unison", "十二个侧向声部的总电平。0 只关这一层。", 100
        ),
        control("upper", "高八度  Upper", "独立的高八度声部，补亮度和穿透力。", 100),
        control("lower", "低八度  Lower", "下方的空心脉冲层。用 0 清空低八度。", 0),
        control(
            "strike",
            "音头  Strike",
            "最短的触键和气声。Pluck 有独立的开关和衰减。",
            100,
            hi=200,
        ),
        control(
            "noise",
            "气流  Noise",
            "独立的带通气声，跟随音高和力度。设为 0 可去掉。",
            0,
            hi=100,
        ),
        control(
            "width",
            "宽度  Width",
            "声源的立体声宽度。设为 0 后空间回送仍可为立体声。",
            123,
            hi=165,
        ),
        control(
            "detune",
            "失谐  Detune",
            "改变齐奏的音高间距。100 恢复各波形组自己的分布。",
            100,
            hi=180,
        ),
        control(
            "rise",
            "起音  Attack",
            "按下到主体打开的时间。音头层另调。",
            2.3,
            0.4,
            110,
            "ms",
            "log",
        ),
        control(
            "fade",
            "松键  Release",
            "直达声从松键到衰减 60 dB 的时间。空间尾音在效果页调。",
            365,
            25,
            1400,
            "ms",
            "log",
        ),
        control(
            "kick",
            "音头弯音  Bend",
            "按键瞬间的短弯音，正值从上向下，负值从下向上。0 关闭。",
            1.55,
            -6,
            6,
            "st",
        ),
        control(
            "air",
            "高频  Air",
            "逐步提升或衰减高次谐波，保留低阶轮廓。0 为预设原色。",
            0,
            -18,
            12,
            "dB",
        ),
        control(
            "motion",
            "揉音  Vibrato",
            "持音的揉音量。调制轮可在此基础上加深。",
            100,
            hi=240,
        ),
        dict(
            control(
                "space",
                "空间  Space",
                "0 去掉出厂延迟与混响，100 恢复。效果页可分别微调。",
                100,
                hi=SPACE_MAX,
            ),
            semantic=SPACE,
        ),
        control(
            "output", "音量  Level", "效果前的总电平。100 为预设校准状态。", 100, hi=180
        ),
        control(
            "wave",
            "波形组  Wave",
            "下次落键生效。只换振荡器组，整套音色与空间请从预设菜单选择。",
            1,
            1,
            len(PRESETS),
            "",
            steps=[f"{i:02d}" for i in range(1, len(PRESETS) + 1)],
        ),
        control(
            "pluck",
            "拨音  Pluck",
            "独立的带音高拨弦层，0 关闭。与 Strike 分开调节。",
            0,
        ),
        control(
            "pluckDecay",
            "拨音衰减  Decay",
            "按住时基音自然衰减约 8.7 dB 所用的时间，泛音先收。",
            90,
            24,
            360,
            "ms",
            "log",
        ),
        control(
            "pluckTone",
            "拨音明暗  Tone",
            "改变中高次泛音，保留拨音的基音。",
            0,
            -18,
            12,
            "dB",
        ),
        control(
            "pluckWidth",
            "拨音宽度  Spread",
            "拨音两侧的电平。总宽度 Width 也会影响这一层。",
            100,
        ),
        control(
            "pluckBend",
            "拨音弯音  Scoop",
            "拨音起点相对落键音高的偏移，正值向下落，负值向上滑。",
            0,
            -4,
            4,
            "st",
        ),
        control(
            "pluckRise",
            "拨音起音  Pick",
            "拨音从触键到打开的时间，和主体 Attack 分开。",
            1.4,
            0.3,
            16,
            "ms",
            "log",
        ),
    ]


def rack(p):
    voice, glide, curve = p.voice
    div, echo, feedback, cross, low, high = p.echo
    mix, room, pre, tail, damp, cut, width = p.room
    params = {
        "voice": voice,
        "glide": glide,
        "curve": curve,
        "division": div,
        "echoMix": echo,
        "feedback": feedback,
        "ping": cross,
        "echoLow": low,
        "echoHigh": high,
        "wow": 0.24,
        "verbMix": mix,
        "room": room,
        "pre": pre,
        "tail": tail,
        "damp": damp,
        "verbLow": cut,
        "verbWidth": width,
        "diffuse": 91,
    }
    enabled = {"delay": bool(echo), "reverb": bool(mix)}
    # Keep a reversible high cut when the whole mix rolls off unusually
    # early. For lossy sources, leave the filter ready but bypassed.
    corner = {
        "ignite": 18100,
        "alive": 15800,
        "melomania": 17300,
        "calling": 19400,
        "puzzle": 16000,
    }.get(p.ident)
    if corner:
        # Only band six is used. Leaving flat filters running can cause
        # expensive near-zero filter states late in a release on some hosts.
        params.update({f"eq{i}Type": 5 for i in range(1, 6)})
        params.update(eq6Type=4, eq6Freq=corner, eq6Q=0.7071)
        enabled["eq"] = p.ident in ("alive", "melomania", "puzzle")
    if p.chorus:
        ch_mix, rate, delay, depth = p.chorus
        enabled.update(chorus=True)
        params.update(
            chMix=ch_mix,
            chRate=rate,
            chDelay=delay,
            depth=depth,
            width=105,
            voices=2,
            chFeed=0,
        )
    if p.drive:
        shape, push, gain, amount = p.drive
        enabled["drive"] = True
        params.update(
            shape=shape,
            drive=push,
            lowCut=117,
            highCut=17950,
            bias=0.044,
            tone=17100,
            trim=gain,
            dirtMix=amount,
        )
    # Runtime control identities include the semantic, double-valued range,
    # unit and curve. Use the same compact string as Control::identity.
    origin = "@" + json.dumps(
        [SPACE, 0.0, float(SPACE_MAX), "%", False], separators=(",", ":")
    )

    def connect(dest, amount):
        # At 100% the user's per-effect value is unchanged.
        return {
            "from": origin,
            "to": dest,
            "direction": 0,
            "depth": amount * SPACE_MAX / 100,
            "offset": -amount,
        }

    routes = [
        connect("echoMix", echo / 100),
        connect("verbMix", mix / 100),
        connect("level", p.space_trim / 72),  # rack level spans -60 to +12 dB
    ]
    return {"enabled": enabled, "params": params, "routes": routes, "protect": True}


def manifest(direct_20=False):
    knobs, presets = controls(), []
    for index, p in enumerate(PRESETS, 1):
        values = (*p.gains, *p.touch, 100, 100, 100, index, *PICKS[p.ident].controls)
        presets.append(
            {
                "id": p.ident,
                "name": f"{index:02d}  {p.label}",
                "structure": "aurora",
                "rack": rack(p),
                "values": dict(zip((k["id"] for k in knobs), values, strict=True)),
            }
        )
    bank = apply_levels(
        {
            "formatVersion": 2,
            "name": "极光  Aurora • Drop Leads",
            "instrumentId": ID,
            "dsp": {"abiVersion": 1, "stateVersion": 1, "portableEntry": True},
            "controls": knobs,
            "structures": [{"id": "aurora"}],
            "defaultPreset": presets[0]["id"],
            "presets": presets,
        }
    )
    if direct_20:
        # The desktop library is calibrated to -18 LUFS after -5.2 dB.
        # Keep the direct-output bank independent and use a static trim.
        bank["instrumentId"] = ID + ".direct"
        bank["name"] = "极光  Aurora • Direct −20"
        for preset in bank["presets"]:
            preset["outputGainDb"] = round(preset["outputGainDb"] - 7.2, 3)
    return bank


def literals(array):
    return (
        "{"
        + ", ".join(
            literals(a) if isinstance(a, tuple) else f"{float(a):.10e}f" for a in array
        )
        + "}"
    )


def write_header(dest, voices=PRESETS, strings=PICKS):
    # Only a small set of scalar controls, Fourier twiddles and an FIR.
    # All oscillator cycles are built at run time at the played frequency.
    tones = [astuple(p.tone) for p in voices]
    for tone in tones:
        if (
            tuple(map(len, tone[1:12])) != (20, 5, 3, 3, 6, 4, 4, 4, 4, 5, 4)
            or len(tone[-1]) != 4
        ):
            raise ValueError("Incomplete Aurora tone")
    picks = [astuple(strings[p.ident])[:-1] for p in voices]
    if set(strings) != {p.ident for p in voices} or any(len(p[0]) != 6 for p in picks):
        raise ValueError("Incomplete Aurora pluck")
    roots = [
        (math.cos(math.tau * i / 512), math.sin(math.tau * i / 512)) for i in range(256)
    ]
    # 2x decimator. Alternate taps vanish apart from the middle sample.
    taps = []
    for i in range(79):
        t = i - 39
        window = (
            0.42
            - 0.5 * math.cos(math.tau * i / 78)
            + 0.08 * math.cos(2 * math.tau * i / 78)
        )
        taps.append(
            window * (math.sin(math.pi * 0.5 * t) / (math.pi * t) if t else 0.5)
        )
    fir = [x / sum(taps) for x in taps[:39:2]] + [0.5 / sum(taps)]
    dest.write_text(
        "constexpr Tone tones[] = " + literals(tones) + ";\n"
        "constexpr Pick picks[] = " + literals(picks) + ";\n"
        "constexpr Complex roots[] = " + literals(roots) + ";\n"
        "constexpr float halfBand[] = " + literals(fir) + ";\n",
        encoding="ascii",
    )


def build(out, wasm_only, direct_20=False, plucks=False):
    out.mkdir(exist_ok=True, parents=True)
    write_header(out / "Voicing.h")
    module = cpp_module(
        HERE / "aurora.cpp",
        out,
        "aurora",
        ["-I" + str(out), "-Wall", "-Wextra"],
        False if wasm_only else None,
    )
    name = "Aurora Direct.kotone" if direct_20 else "Aurora.kotone"
    data = manifest(direct_20)
    if plucks:
        name = "Aurora Plucks.kotone"
        data = apply_levels(separate(data, rack))
    pack(data, {"aurora": module}, out / name)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--wasm-only", action="store_true")
    edition = parser.add_mutually_exclusive_group()
    edition.add_argument(
        "--plucks",
        action="store_true",
        help="Build the optional polyphonic pluck bank for separate layering",
    )
    edition.add_argument(
        "--direct-20",
        action="store_true",
        help="Build the separate -20 LUFS-I direct output edition",
    )
    args = parser.parse_args()
    build(args.out, args.wasm_only, args.direct_20, args.plucks)
