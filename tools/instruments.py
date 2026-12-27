"""Shared instrument controls and piano example packaging."""


def control(id, name, desc, lo, hi, val, unit=""):
    return {
        "id": id,
        "name": name,
        "description": desc,
        "type": "knob",
        "min": lo,
        "max": hi,
        "default": val,
        "curve": "linear",
        "unit": unit,
        "automatable": True,
    }


def piano(controls, bank, include, dest, *, wasm_only=False):
    from pack import cpp_module, pack, root

    key = "piano"
    module = cpp_module(
        root / "instruments/piano/piano.cpp",
        include,
        key,
        ["-I" + str(include)],
        native=False if wasm_only else None,
    )
    presets = [
        {
            "id": str(i),
            "name": n,
            "structure": key,
            "values": dict(zip([c["id"] for c in controls], v, strict=True)),
        }
        for i, (n, v) in enumerate(bank)
    ]
    m = {
        "formatVersion": 2,
        "instrumentId": "dev.luna5ama.piano.demo",
        "name": "素音  Ivory • Acoustic Piano",
        "controls": controls,
        "defaultPreset": "0",
        "presets": presets,
        "structures": [{"id": key}],
        "dsp": {"abiVersion": 1, "stateVersion": 1, "portableEntry": True},
    }
    pack(m, {key: module}, dest)
