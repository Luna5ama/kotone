"""Drive the real plug-in panel through WebView2, on a hidden desktop.

Uses build/host/Release/check.exe and the instruments in build/dist. The user's
desktop, mouse and WebView2 profile are not touched. Pass --shots DIR to keep
screenshots.
"""

import argparse
import json
import os
import re
import shutil
import socket
import subprocess
import time
import winreg
import sys
from pathlib import Path
from tempfile import TemporaryDirectory

from playwright.sync_api import expect, sync_playwright

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from bank import read_bank

ROOT = Path(__file__).resolve().parents[1]
HOST = Path(os.environ.get("KOTONE_TEST_HOST", ROOT / "build/host/Release/check.exe"))
KEY = r"Software\Kotone"


def saved_theme():
    try:
        with winreg.OpenKey(winreg.HKEY_CURRENT_USER, KEY) as key:
            return winreg.QueryValueEx(key, "Theme")[0]
    except FileNotFoundError:
        return None


def restore_theme(value):
    with winreg.CreateKey(winreg.HKEY_CURRENT_USER, KEY) as key:
        if value is not None:
            winreg.SetValueEx(key, "Theme", 0, winreg.REG_DWORD, value)
        elif saved_theme() is not None:
            winreg.DeleteValue(key, "Theme")


class Panel:
    def __init__(self, play, work, instrument=None, host=HOST):
        with socket.socket() as s:
            s.bind(("127.0.0.1", 0))
            port = s.getsockname()[1]
        env = os.environ | {
            "WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS": f"--remote-debugging-port={port}",
            "WEBVIEW2_USER_DATA_FOLDER": str(work / f"profile-{port}"),
        }
        command = [host, "--hidden"] + ([instrument] if instrument else [])
        self.process = subprocess.Popen(
            command,
            creationflags=subprocess.CREATE_NO_WINDOW,
            cwd=work,
            env=env,
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            encoding="utf8",
        )
        for _ in range(100):
            try:
                self.browser = play.chromium.connect_over_cdp(f"http://127.0.0.1:{port}")
                if self.browser.contexts[0].pages:
                    break
            except Exception:
                if self.process.poll() is not None:
                    raise RuntimeError("The panel host exited")
            time.sleep(0.1)
        self.page = self.browser.contexts[0].pages[0]
        self.errors = []
        self.page.on("pageerror", lambda e: self.errors.append(str(e)))
        expect(self.page.locator("h1")).to_be_visible(timeout=20000)

    def __enter__(self):
        return self

    def __exit__(self, kind, *_):
        # Closes the native window. A crash on teardown shows in the exit code.
        self.process.stdin.close()
        code = self.process.wait(20)
        if kind is None:
            assert code == 0, code
            assert not self.errors, self.errors

    def tell(self, line):
        """Run a command in the host and return its answer."""
        self.process.stdin.write(f"{line}\n")
        self.process.stdin.flush()
        return self.process.stdout.readline().strip()

    def drag(self, *files, drop=True):
        """Drag files over the page. Skips the Windows side, see tell()."""
        cdp = self.page.context.new_cdp_session(self.page)
        data = {"items": [], "files": [str(f) for f in files], "dragOperationsMask": 1}
        for kind in ("dragEnter", "dragOver") + (("drop",) if drop else ()):
            cdp.send(
                "Input.dispatchDragEvent",
                {"type": kind, "x": 200, "y": 200, "data": data},
            )
        cdp.detach()


def pick(row, value):
    row.get_by_role("combobox").first.click()
    row.page.locator(f'[data-choice="{value}"]').click()


def chosen(row, value):
    expect(row.get_by_role("combobox").first).to_have_attribute("data-value", str(value))


def run(panel, work, shots, scatter):
    def shot(panel, name):
        if shots:
            shots.mkdir(parents=True, exist_ok=True)
            panel.page.wait_for_timeout(350)
            panel.page.screenshot(path=shots / f"{name}.png")

    page = panel.page
    title = page.locator("h1")
    source = page.locator("[data-source]")
    expect(title).to_have_text("琉璃 Glass • FM Bells")
    expect(source).to_have_attribute("data-source", "builtin")
    shot(panel, "builtin")
    page.evaluate("""() => chrome.webview.addEventListener("message", ({data}) => {
        if (data.type === "monitor") window.spectrum = data;
    })""")
    assert panel.tell("spectrum") == "sent"
    page.wait_for_function("!!window.spectrum", timeout=2500)
    frame = page.evaluate("window.spectrum")
    assert frame["left"] == frame["right"] == 0.5
    bins = frame["bins"]
    assert len(bins) == 192 and -7 <= max(bins) <= -5
    assert abs(20 * 1000 ** (bins.index(max(bins)) / 191) - 1500) < 40
    panel.tell("toggleMenu")
    page.locator("[data-control]").first.click(button="right", position={"x": 20, "y": 14})
    page.wait_for_timeout(250)
    result = panel.tell("lastMenu")
    assert result == "2100", (result, page.get_by_role("menuitem").count(), panel.errors)
    expect(page.get_by_role("menuitem")).to_have_count(0)

    # Close the editor with an unfinished edit. A new host window must not
    # inherit it, accept old messages, or lose the WebView's OLE drop target.
    initial_box = page.locator("[data-control]").first.get_by_role("textbox")
    initial = initial_box.input_value()
    initial_box.fill("13")
    assert panel.tell("park") == "parked"
    assert panel.tell("resume") == "resumed"
    expect(initial_box).to_have_value(initial)
    page.evaluate("chrome.webview.postMessage({type:'set',session:1,rev:1,slot:0,value:0})")
    assert panel.tell("park") == "parked"
    assert panel.tell("resume") == "resumed"
    expect(initial_box).to_have_value(initial)

    # Edit the actual rack via WebView2. Reopening forces a host round trip.
    def tab(name):
        page.locator(f'[data-tab="{name}"]').click()

    def param(key):
        return page.locator(f'[data-param="{key}"]')

    tab("Sequencer")
    # One click must keep the list open past the keyboard hand-off timer.
    page.wait_for_timeout(450)
    assert panel.tell("enter") == "focus panel"
    menu = param("mode").get_by_role("combobox")
    menu.click()
    page.wait_for_timeout(750)
    expect(menu).to_have_attribute("aria-expanded", "true")
    assert panel.tell("focus") == "focus panel"
    page.locator('[data-choice="1"]').click()
    chosen(param("mode"), "1")
    pick(param("voice"), "2")
    length = param("length").locator("input")
    length.fill("7")
    length.press("Enter")
    expect(page.locator("[data-step]:visible")).to_have_count(7)
    page.locator("[data-step='1'] button").click()
    page.locator(".kr-lanes button").nth(3).click()
    page.locator("[data-step='2'] input").press("End")
    shot(panel, "steps")
    tab("Effects")
    expect(page.locator("[data-fx]")).to_have_count(6)
    decimate = page.locator("[data-fx=decimate]")
    decimate.locator(".kr-power").click()
    expect(param("decimateHz").locator("input")).to_have_value("5383")
    expect(param("decimateMix").locator("input")).to_have_value("100")
    param("decimateMix").locator("input").fill("35")
    param("decimateMix").locator("input").press("Enter")
    shot(panel, "decimate")
    page.locator("[data-fx=drive] button").first.click()
    page.locator("[data-fx=delay] button").last.click()
    expect(page.locator("[data-fx]").last).to_have_attribute("data-fx", "delay")
    grip = page.locator("[data-fx=drive] .kr-grip")
    grip.drag_to(page.locator("[data-fx=chorus]"))
    expect(page.locator("[data-fx]").first).to_have_attribute("data-fx", "chorus")
    clip = page.locator(".kr-protect")
    protected = clip.get_attribute("aria-pressed")
    clip.click()
    expect(clip).to_have_attribute("aria-pressed", "false" if protected == "true" else "true")
    clip.click()
    expect(clip).to_have_attribute("aria-pressed", protected)
    shot(panel, "distortion")
    param("drive").locator(".kr-dial").click(button="right")
    page.wait_for_timeout(250)
    result = panel.tell("lastMenu")
    assert result == "2282", (result, page.get_by_role("menuitem").count(), panel.errors)
    expect(page.get_by_role("menuitem")).to_have_count(0)
    panel.tell("toggleMenu")
    page.locator("[data-fx=eq] button").first.click()
    for i, shape, hz, direction in [(1, "3", 20, 1), (6, "4", 20000, -1)]:
        node = page.locator(f"[data-node='{i}']")
        bounds = node.bounding_box()
        x, y = bounds["x"] + bounds["width"]/2, bounds["y"] + bounds["height"]/2
        page.mouse.move(x, y)
        page.mouse.down()
        chosen(param(f"eq{i}Type"), shape)
        expect(param(f"eq{i}Gain")).to_have_count(0)
        freq = param(f"eq{i}Freq").locator("input")
        assert float(freq.input_value()) == hz
        page.mouse.move(x + direction * 55, y - 25, steps=5)
        assert direction * (float(freq.input_value()) - hz) > 0
        page.mouse.move(x - direction * 15, y, steps=5)
        page.mouse.up()
        assert float(freq.input_value()) == hz
        slope = param(f"eq{i}Slope")
        chosen(slope, "1")
        pick(slope, "0")
        expect(param(f"eq{i}Q")).to_have_count(0)
        pick(slope, "3")
        chosen(slope, "3")
        expect(param(f"eq{i}Q")).to_be_visible()
    node = page.locator("[data-node='3']")
    bounds = node.bounding_box()
    x, y = bounds["x"] + bounds["width"]/2, bounds["y"] + bounds["height"]/2
    page.mouse.move(x, y)
    page.mouse.down()
    page.mouse.move(x + 25, y - 20, steps=8)
    page.mouse.up()
    assert float(param("eq3Gain").locator("input").input_value()) > 1
    shot(panel, "eq")
    # Use CSS pixels for hit targets even when the response plot widens.
    point = node.locator(".kr-point")
    diameter = point.bounding_box()["width"]
    old_size = page.evaluate("({width: innerWidth, height: innerHeight})")
    page.set_viewport_size({"width": 1600, "height": 900})
    page.wait_for_timeout(150)
    bounds = point.bounding_box()
    assert abs(bounds["width"] - diameter) < 0.1 and abs(bounds["height"] - diameter) < 0.1
    page.set_viewport_size(old_size)
    param("eq3Gain").locator(".kr-dial").click(button="middle")
    row = page.locator("[data-route='0']")
    pick(row, "A")
    row.get_by_role("button", name="±").click()
    row.locator('[aria-label=offset]').press("ArrowLeft")
    shot(panel, "modulation")
    tab("Instrument")
    page.locator("[data-control]").first.click(button="right", position={"x":20,"y":14})
    page.get_by_role("menuitem").last.click()
    expect(page.locator("[data-route]")).to_have_count(2)
    assert panel.tell("park") == "parked"
    assert panel.tell("resume") == "resumed"
    tab("Sequencer")
    expect(length).to_have_value("7")
    expect(page.locator("[data-step='1'] button")).to_have_attribute("aria-pressed", "false")
    tab("Effects")
    expect(page.locator("[data-fx]").last).to_have_attribute("data-fx", "delay")
    expect(decimate.locator(".kr-power")).to_have_attribute("aria-pressed", "true")
    decimate.locator(".kr-name").click()
    expect(param("decimateMix").locator("input")).to_have_value("35")
    tab("Modulation")
    chosen(page.locator("[data-route='1']"), "A")
    tab("Instrument")

    # Drop an instrument.
    panel.drag(work / "Wire.kotone", drop=False)
    expect(page.locator("[data-drop]")).to_be_visible()
    shot(panel, "drop")
    panel.drag(work / "Wire.kotone")
    expect(title).to_have_text("木鸣 Timber")
    expect(page.locator("[data-drop]")).to_have_count(0)
    expect(source).to_have_attribute("data-source", "file")
    expect(source).to_contain_text("Wire.kotone")

    # Dragging a bank with no rack clears all local edits from Glass.
    tab("Sequencer")
    chosen(param("mode"), "0")
    chosen(param("voice"), "0")
    expect(length).to_have_value("16")
    expect(page.locator("[data-step='1'] button")).to_have_attribute("aria-pressed", "true")
    tab("Effects")
    expect(page.locator("[data-fx]").first).to_have_attribute("data-fx", "drive")
    expect(page.locator(".kr-power[aria-pressed=true]")).to_have_count(0)
    tab("Modulation")
    expect(page.locator("[data-route]")).to_have_count(0)
    tab("Instrument")

    # The same through OLE, inside a host window that accepts files as well.
    copy = work / "玻璃 Glass.kotone"
    shutil.copyfile(work / "Glass.kotone", copy)
    assert panel.tell(copy) == "drop effect 1"
    expect(title).to_have_text("琉璃 Glass • FM Bells")
    expect(source).to_contain_text(copy.name)
    panel.drag(work / "Wire.kotone")
    expect(title).to_have_text("木鸣 Timber")

    # The DAW gets the keyboard back after a click, but not while typing.
    assert panel.tell("enter") == "focus panel"
    page.locator("[data-control]").first.get_by_role("textbox").click()
    page.wait_for_timeout(600)
    assert panel.tell("focus") == "focus panel"
    page.keyboard.press("Escape")
    page.wait_for_timeout(600)
    assert panel.tell("focus") == "focus host"
    assert panel.tell("enter") == "focus panel"
    page.locator("h1").click()
    page.wait_for_timeout(600)
    assert panel.tell("focus") == "focus host"

    # Unsupported and damaged files keep the current sound.
    (work / "note.txt").write_text("x")
    (work / "Broken 坏.kotone").write_text("{}")
    panel.drag(work / "note.txt")
    alert = page.locator(".fui-MessageBar")
    expect(alert).to_contain_text("note.txt")
    panel.drag(work / "Broken 坏.kotone")
    expect(alert).to_contain_text("Broken 坏.kotone")
    expect(title).to_have_text("木鸣 Timber")
    shot(panel, "error")
    alert.get_by_role("button").click()
    expect(alert).to_have_count(0)

    # The first instrument among several files wins.
    panel.drag(work / "note.txt", work / "Glass.kotone", work / "Wire.kotone")
    expect(title).to_have_text("琉璃 Glass • FM Bells")

    # Presets, exact values, reset.
    card = page.locator("[data-control]").first
    slider = card.get_by_role("slider")
    box = card.get_by_role("textbox")
    preset = page.get_by_role("combobox")
    first = preset.inner_text()
    initial = box.input_value()
    page.get_by_role("toolbar").get_by_role("button").nth(1).click()
    expect(preset).not_to_have_text(first)
    preset.click()
    page.wait_for_timeout(600)
    expect(page.get_by_role("listbox")).to_be_visible()
    page.get_by_role("option").first.click()
    expect(preset).to_have_text(first)
    box.click()
    box.fill("50")
    box.press("Enter")
    expect(slider).to_have_value("500")
    expect(box).to_have_value("50")
    box.click()
    box.fill("12")
    box.press("Escape")
    expect(box).to_have_value("50")
    bounds = slider.bounding_box()
    page.mouse.move(bounds["x"] + bounds["width"] / 2, bounds["y"] + bounds["height"] / 2)
    page.mouse.down()
    page.mouse.move(bounds["x"] + bounds["width"] * 0.8, bounds["y"] + 5, steps=8)
    page.mouse.up()
    assert 75 < float(box.input_value()) < 85, box.input_value()
    card.click(button="right", position={"x": 20, "y": 14})
    shot(panel, "context")
    page.get_by_role("menuitem").first.click()
    expect(box).to_have_value(initial)

    # A control with labelled steps moves from label to label.
    data = read_bank((work / "Glass.kotone"), hex_strings=True)
    names = ["1/4", "1/8", "1/16", "1/32"]
    data["controls"][0] |= {"type": "steps", "steps": names, "min": 0, "max": 3, "default": 2}
    for item in data["presets"]:
        item["values"][data["controls"][0]["id"]] = 2
    (work / "Geared.kotone").write_text(json.dumps(data), encoding="utf8")
    panel.drag(work / "Geared.kotone")
    expect(source).to_contain_text("Geared.kotone")
    value = card.locator("[data-value]")
    expect(value).to_have_text("1/16")
    card.get_by_role("button", name="1/4", exact=True).click()
    expect(value).to_have_text("1/4")
    slider.press("ArrowRight")
    expect(value).to_have_text("1/8")
    bounds = slider.bounding_box()
    page.mouse.click(bounds["x"] + bounds["width"] * 0.95, bounds["y"] + bounds["height"] / 2)
    expect(value).to_have_text("1/32")
    slider.dblclick()
    expect(value).to_have_text("1/16")
    migrated = False
    if shots and scatter.exists():
        panel.drag(scatter)
        expect(source).to_contain_text("Scatter")
        shot(panel, "Scatter")
        migrated = bool(read_bank(scatter)["dsp"].get("factoryRack"))
        if migrated:
            expect(page.locator("[data-control]")).to_have_count(5)
            tab("Sequencer")
            chosen(param("mode"), "1")
            tab("Effects")
            expect(page.locator("[data-fx]").first).to_have_attribute("data-fx", "chorus")
            for fx in ["drive", "eq", "chorus"]:
                expect(page.locator(f"[data-fx={fx}] .kr-power")).to_have_attribute("aria-pressed", "true")
            page.locator("[data-fx=eq] .kr-power").click()
            tab("Sequencer")
            pick(param("mode"), "0")
            page.get_by_role("toolbar").get_by_role("button").last.click()
            expect(page.locator('[data-tab="Instrument"]')).to_have_attribute("data-active", "true")
            tab("Sequencer")
            chosen(param("mode"), "1")
            tab("Effects")
            expect(page.locator("[data-fx=eq] .kr-power")).to_have_attribute("aria-pressed", "true")
    panel.drag(work / "Glass.kotone")
    expect(source).to_contain_text("Glass.kotone")

    if migrated:
        tab("Sequencer")
        chosen(param("mode"), "0")
        tab("Instrument")

    # Move the control to an occupied slot. Both controls swap.
    names = page.locator("[data-control]").filter(has=page.get_by_role("button"))
    badge = [names.nth(i).locator("[data-slot]") for i in range(2)]
    before = [b.inner_text() for b in badge]
    badge[0].click()
    dialog = page.get_by_role("dialog")
    dialog.get_by_role("combobox").click()
    page.get_by_role("option", name=re.compile(before[1])).click()
    expect(dialog.locator(".fui-MessageBar")).to_be_visible()
    shot(panel, "slot")
    dialog.get_by_role("button").last.click()
    expect(dialog).to_have_count(0)
    expect(badge[0]).to_have_text(before[1])
    expect(badge[1]).to_have_text(before[0])

    # The followed file changes on disk, then becomes another instrument.
    data = read_bank((work / "Glass.kotone"), hex_strings=True)
    data["name"] = "Glass edited"
    assert panel.tell("park") == "parked"
    (work / "Glass.kotone").write_text(json.dumps(data), encoding="utf8")
    page.wait_for_timeout(450)
    expect(title).to_have_text("琉璃 Glass • FM Bells")
    assert panel.tell("resume") == "resumed"
    expect(title).to_have_text("Glass edited")
    shutil.copyfile(work / "Wire.kotone", work / "Glass.kotone")
    expect(alert).to_contain_text("Glass.kotone")
    expect(title).to_have_text("Glass edited")

    # Theme choice.
    for name, index in [("dark", 2), ("light", 1), ("dark", 2), ("light", 1)]:
        page.locator("header").get_by_role("button").last.click()
        page.get_by_role("menuitemradio").nth(index).click()
        expect(page.get_by_role("menuitemradio")).to_have_count(0)
        color = "rgb(24, 24, 23)" if name == "dark" else "rgb(241, 240, 236)"
        expect(page.locator(".kr-app")).to_have_css("background-color", color)
        assert saved_theme() == index
        for file in ("D274", "LumeReed"):
            path = ROOT / f"build/dist/{file}.kotone"
            if shots and path.exists():
                panel.drag(path)
                expect(source).to_contain_text(file)
                shot(panel, f"{file}-{name}")
    # No sideways scrolling at the smallest size.
    page.set_viewport_size({"width": 440, "height": 360})
    assert page.evaluate(
        "document.querySelector('main').scrollWidth <= document.querySelector('main').clientWidth"
    )
    shot(panel, "small")
    for name in ("Sequencer", "Effects", "Modulation"):
        tab(name)
        assert page.locator("main").evaluate("el => el.scrollWidth <= el.clientWidth")
        shot(panel, name + "-small")
    page.locator(".kr-clear").dblclick()
    expect(page.locator("[data-route]")).to_have_count(0)
    tab("Sequencer")
    chosen(param("mode"), "0")
    expect(length).to_have_value("16")


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("--shots", type=Path)
    cli.add_argument("--scatter", type=Path, default=ROOT / "build/scatter/Scatter.kotone")
    args = cli.parse_args()
    theme = saved_theme()
    try:
        with TemporaryDirectory(ignore_cleanup_errors=True) as tmp, sync_playwright() as p:
            folder = Path(tmp)
            for name in ("Glass", "Wire"):
                shutil.copy(Path(os.environ.get("KOTONE_TEST_BANKS", ROOT / "build/dist")) / f"{name}.kotone", folder)
            with Panel(p, folder) as panel:
                run(panel, folder, args.shots, args.scatter.resolve())
    finally:
        restore_theme(theme)
    print("Panel drop, presets, values, slots, reload, theme and layout passed")
