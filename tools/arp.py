"""Panel controls of instruments/arp.h, shared by every arpeggiated instrument.

They come first on the panel, in this order. The semantic IDs let a DAW slot keep
its automation when the user switches between two such instruments.
"""

RATES = ["1/1", "1/2", "1/4", "1/8", "1/16", "1/32", "1/64"]
FEELS = ["直拍", "附点", "三连"]
MODES = ["关", "上行", "下行", "上下", "下上", "顺序", "随机", "和弦"]
OCTAVES = ["1", "2", "3", "4"]

# id, name, description, labels or range, first value
_TABLE = [
    (
        "rate",
        "速度  Rate",
        "每一步的时值，跟随工程速度。自动化换挡时会落回同一套节拍网格。",
        RATES,
        0,
    ),
    ("feel", "律动  Feel", "把每一步改成附点或三连音。", FEELS, 0),
    (
        "gate",
        "音长  Gate",
        "每个音占一步的多少。小则短促，超过 100% 会和后面的音重叠。",
        (5, 200),
        0,
    ),
    (
        "mode",
        "走向  Pattern",
        "按住和弦时的出音顺序。和弦挡每步齐奏，关则像普通音色一样弹。",
        MODES,
        0,
    ),
    ("octaves", "音区  Octaves", "把和弦向上重复几个八度。", OCTAVES, 1),
    (
        "swing",
        "摇摆  Swing",
        "推迟每组的第二步。100% 时落在三连音的最后一格。",
        (0, 100),
        0,
    ),
    (
        "spread",
        "左右  Spread",
        "第一个音偏左，第二个音偏右，依次交替。0 留在中间，100% 完全分到两侧。",
        (0, 100),
        0,
    ),
]
IDS = [row[0] for row in _TABLE]


def controls(**defaults):
    """Labels are given for the defaults of stepped controls."""
    result = []
    for key, name, text, span, first in _TABLE:
        steps = span if isinstance(span, list) else None
        low, high = (first, first + len(steps) - 1) if steps else span
        item = {
            "id": key,
            "semantic": f"common.arp.{key}.v1",
            "name": name,
            "description": text,
            "type": "steps" if steps else "knob",
            "unit": "" if steps else "%",
            "min": low,
            "max": high,
            "default": value(key, defaults[key]),
            "curve": "linear",
            "automatable": True,
        }
        if steps:
            item["steps"] = steps
        result.append(item)
    return result


def value(key, label):
    """The number stored in a preset. Stepped controls accept their label."""
    row = next(r for r in _TABLE if r[0] == key)
    if isinstance(row[3], list) and isinstance(label, str):
        return row[4] + row[3].index(label)
    return label


if __name__ == "__main__":
    # Reuse the same ranges, order and step names in the desktop rack.
    import json
    import sys
    from pathlib import Path

    rows = controls(
        rate="1/16", feel="直拍", gate=80, mode="关", octaves=1, swing=0, spread=0
    )
    with Path(sys.argv[1]).open("w", encoding="utf8") as out:
        for c in rows:
            labels = ", ".join(
                json.dumps(x, ensure_ascii=False) for x in c.get("steps", [])
            )
            out.write(
                '{"%s",%s,%s,%s,false,{%s}},\n'
                % (c["id"], c["min"], c["max"], c["default"], labels)
            )
