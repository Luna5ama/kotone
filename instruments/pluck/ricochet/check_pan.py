"""Check repeated attacks through the packaged instrument and Kotone VST3."""

import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tools"))
from bank import read_bank

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tests"))
import f308
import f308_music as music


def check(bank, vst):
    presets = read_bank(bank)["presets"]
    starts = np.arange(8) * 0.5 + 0.125

    def play(index, controls, slide=False):
        events = []
        for t in starts:
            music.note(events, t, 72, 102, 0.24)
        if slide:
            music.note(events, starts[0] + 0.06, 76, 102, 0.10)
        plugin = f308.make(bank, index, {"7": 0, "8": 0, **controls}, vst)
        return f308.render(plugin, (music.sort(events), 4.25))

    for index, preset in enumerate(presets):
        audio = play(index, {})
        frames = np.rint(starts * f308.SR).astype(int)
        attacks = np.stack([audio[:, i : i + round(0.03 * f308.SR)] for i in frames])
        left, right = f308.db(f308.rms(attacks, axis=2)).T
        delta = right - left
        print(preset["name"], "R-L dB", delta.round(2))
        assert np.all(delta[::2] < -1) and np.all(delta[1::2] > 1)
        assert abs(np.diff(f308.db(f308.rms(audio, axis=1))).item()) < 0.1
        if preset["values"]["10"] >= 0.5:
            # A legato note and the slide back must not advance the next attack.
            slid = play(index, {}, slide=True)
            np.testing.assert_allclose(slid[:, frames[1] :], audio[:, frames[1] :], atol=1e-6)
        if preset["id"] == "6":
            centered = play(index, {"5": 0})
            np.testing.assert_allclose(centered[0], centered[1], atol=1e-6)
            np.testing.assert_allclose(centered[0], audio.mean(axis=0), atol=1e-6)


if __name__ == "__main__":
    check(Path(sys.argv[1]), Path(sys.argv[2]))
