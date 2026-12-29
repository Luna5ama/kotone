"""Browser regression for the built player. Audio runs through the real Wasm worklet."""

import argparse
import json
import subprocess
from functools import partial
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
import sys
from pathlib import Path
from threading import Thread

from playwright.sync_api import sync_playwright

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from bank import read_bank

ROOT = Path(__file__).resolve().parents[1]
WEB = ROOT / "build/web"
OUT = ROOT / "build/player-test"


class Quiet(SimpleHTTPRequestHandler):
    def log_message(self, *_):
        pass


def read_export(page, selector="#export"):
    with page.expect_download() as download:
        page.click(selector)
    path = download.value.path()
    result = subprocess.check_output(
        [
            "node",
            "--input-type=module",
            "-e",
            """import fs from 'node:fs';
         import {readMidi} from './src/web/midi.js';
         const song=readMidi(fs.readFileSync(process.argv[1]),{});
         console.log(JSON.stringify({count:song.notes.length,notes:song.notes.slice(0,12),
           events:song.events.filter(e=>['controller','pitchBend'].includes(e.type)).slice(0,10),
           credit:song.events.some(e=>e.type==='copyrightNotice')}))""",
            str(path),
        ],
        cwd=ROOT,
    )
    return json.loads(result)


def check_factory(page):
    # The player can be built with only the four original instruments. Exercise
    # every optional package installed in this distribution.
    for name, title in [
        ("F308 Model", "F308"),
        ("Piano", "Piano"),
        ("Glass", "Glass FM"),
        ("Wire", "Timber"),
        ("D274", "D-274"),
        ("Luce-Violin", "Luce II"),
        ("LumeReed", "Lume Reed"),
        ("LumeGrove", "Lume Grove"),
    ]:
        path = ROOT / "build/dist" / (name + ".kotone")
        if not path.is_file():
            continue
        desktop = read_bank(path)
        for module in desktop["modules"].values():
            module["bitcode"] = {}
        assert desktop == read_bank((WEB / path.name)), name
        page.locator("#instruments button").filter(has_text=title).first.click()
        page.wait_for_function(
            """([title, preset]) => document.querySelector('#instrumentName').textContent === title
                && document.querySelector('#preset').value === preset""",
            arg=[title, desktop["defaultPreset"]],
        )
        active = [c for c in desktop["controls"] if not c.get("retired")]
        assert page.locator(".dial").count() == len(active)
        preset = next(
            p for p in desktop["presets"] if p["id"] == desktop["defaultPreset"]
        )
        for i, control in enumerate(active):
            if control["id"] in ("trim", "level", "gain"):
                value = preset["values"][control["id"]]
                assert value == control["default"]
                field = page.locator(".knob input").nth(i)
                assert float(field.input_value()) == value
                field.fill("0")
                field.press("Enter")
                page.click("#reset")
                assert float(field.input_value()) == value
        # Repeated notes share a final release in the sequencer. A live input
        # holding the same key must keep sounding until it too is released.
        attack, held, tail = page.evaluate(
            """async file => {
            const {loadInstrument} = await import("./kotone.js");
            const ctx = new OfflineAudioContext(2, 48000 * 4, 48000);
            const synth = await loadInstrument(ctx, await (await fetch(file)).arrayBuffer());
            synth.node.connect(ctx.destination);
            synth.note(64, .8, .1);
            synth.note(64, .7, .24);
            synth.note(64, .9, .36, true);
            synth.note(64, 0, .55);
            synth.note(64, 0, .96, true);
            await synth.flush();
            const sound = (await ctx.startRendering()).getChannelData(0);
            synth.dispose();
            const peak = (a,b) => sound.subarray(48000*a, 48000*b)
                .reduce((x,y) => Math.max(x, Math.abs(y)), 0);
            return [peak(.1,.5), peak(.8,.96), peak(3,4)];
        }""",
            path.name,
        )
        assert 0.001 < attack < 1 and held > 0.001 and tail < 0.001, (
            name,
            attack,
            held,
            tail,
        )


def exercise(page, url):
    page.set_default_timeout(10000)
    # Observe the actual signal before --mute-audio. Only the external MIDI port is simulated.
    page.add_init_script("""
      const gain = AudioContext.prototype.createGain;
      AudioContext.prototype.createGain = function() {
        const node = gain.call(this);
        window.masterGain = node.gain;
        return node;
      };
      const create = AudioContext.prototype.createAnalyser;
      AudioContext.prototype.createAnalyser = function(...args) {
        const meter = create.apply(this,args);
        window.signal = () => {
          const a = new Float32Array(meter.fftSize);
          meter.getFloatTimeDomainData(a);
          return Math.max(...a.map(Math.abs));
        };
        return meter;
      };
      window.port = { id:"test", name:"Virtual input", state:"connected" };
      Object.defineProperty(navigator, "requestMIDIAccess", { value:async () => ({
        inputs: new Map([["test",window.port]])
      })});
    """)
    page.goto(url)
    github = page.locator("header #github")
    github.locator("svg").wait_for()
    assert github.get_attribute("href") == "https://github.com/Luna5ama/kotone"
    assert github.get_attribute("target") == "_blank"
    assert github.get_attribute("aria-label")
    page.wait_for_selector("#play:enabled")
    assert page.inner_text("#title") == "La Campanella · Short"
    assert page.inner_text("#total") == "1:47"
    assert page.input_value("#volume") == "1"
    assert page.is_visible("#credit")
    assert page.inner_text("#instrumentName") == "F308"
    assert page.locator("#space").get_attribute("data-quality") in {
        "high",
        "medium",
        "ultra",
        "low",
    }
    assert page.evaluate(
        "document.querySelector('#space').getContext('webgl2') !== null"
    )
    page.wait_for_function("document.querySelector('#bar').textContent === '001'")
    assert page.inner_text("#signature") == "6/8"
    assert page.inner_text("#bpm") == "80"
    assert not page.is_visible("#edgeProgress")
    assert page.evaluate("""() => {
        const roll = document.querySelector('#overview');
        return roll.getContext('2d').getImageData(0,0,roll.width,roll.height).data.some(n => n);
    }""")
    page.wait_for_function("document.body.classList.contains('playing') && window.signal && signal()>1e-5")
    page.click("#play")
    page.wait_for_function("!document.body.classList.contains('playing') && signal()===0")
    page.screenshot(path=OUT / "player.png")
    page.mouse.move(640, 555)
    page.mouse.down()
    page.wait_for_function("window.signal && window.signal()>0.00001")
    assert abs(page.evaluate("masterGain.value") - 1) < 1e-5
    page.mouse.up()
    page.click("#play")
    page.wait_for_function("window.signal && window.signal()>0.00001")
    page.wait_for_function(
        "getComputedStyle(document.querySelector('footer')).opacity === '0'"
    )
    assert page.evaluate("""() => {
        const edge = document.querySelector('#edgeProgress');
        const box = edge.getBoundingClientRect();
        const progress = +document.querySelector('#seek').value;
        return getComputedStyle(edge).visibility === 'visible'
          && getComputedStyle(edge).backgroundImage === 'none'
          && box.left === 0 && box.bottom === innerHeight && box.width > 0
          && Math.abs(progress * innerWidth - box.width) < 1;
    }""")
    page.mouse.move(640, 400)
    page.wait_for_function(
        "getComputedStyle(document.querySelector('footer')).opacity === '1'"
    )
    assert not page.is_visible("#edgeProgress")
    page.mouse.move(641, 400)
    assert not page.evaluate("document.body.classList.contains('idle')")
    page.click("#instrumentButton")
    grand = read_bank(WEB / "F308 Model.kotone")
    assert page.locator(".dial").count() == sum(not c.get("retired") for c in grand["controls"])
    page.select_option("#preset", label="Felt")
    page.wait_for_function("document.querySelector('#presetName').textContent==='Felt'")
    page.locator(".knob input").first.fill("1.1")
    page.locator(".knob input").first.press("Enter")
    assert page.locator(".dial").first.get_attribute("aria-valuenow") == "1.1"
    check_factory(page)
    page.locator("#instruments button").filter(has_text="Glass FM").click()
    page.wait_for_function(
        "document.querySelector('#instrumentName').textContent==='Glass FM'"
    )
    page.wait_for_function("signal()>0.00001")
    assert page.locator(".dial").count() == 3
    piano = ROOT / "build/dist/Piano.kotone"
    imported = read_bank(piano)["name"].split("  ")[-1]
    page.set_input_files("#pack", piano)
    page.wait_for_function(
        "name => document.querySelector('#instrumentName').textContent === name", arg=imported
    )
    assert page.locator(".dial").count() == 7
    page.set_input_files(
        "#pack", {"name": "bad.kotone", "mimeType": "text/plain", "buffer": b"{}"}
    )
    page.wait_for_function(
        "document.querySelector('#message').textContent.includes('Unsupported')"
    )
    assert page.inner_text("#instrumentName") == imported
    page.click("#close")
    page.click("#mute")
    page.wait_for_function("signal()<1e-6")
    page.click("#mute")
    page.wait_for_function("signal()>1e-5")
    # A deliberate return to the former default must survive reload.
    page.locator("#volume").evaluate(
        "v => {v.value = 0.44; v.dispatchEvent(new Event('input'))}"
    )
    page.wait_for_function("Math.abs(masterGain.value - 0.44) < 1e-4")
    page.click("#speed")
    page.locator("#speeds button").nth(3).click()
    assert page.inner_text("#speed").startswith("1.25")
    page.click("#close")
    page.click("#play")
    page.wait_for_function("signal()===0")
    page.click("#edit")
    assert page.is_visible("#roll")
    short = read_export(page)
    assert short["count"] == 2053 and short["credit"]
    page.click("#new")
    assert not page.is_visible("#credit")
    box = page.locator("#roll").bounding_box()
    x = box["x"] + 112
    y = box["y"] + 127
    page.mouse.move(x, y)
    page.mouse.down()
    page.mouse.move(x + 110, y, steps=4)
    page.mouse.up()
    result = read_export(page)
    assert result["count"] == 1 and not result["credit"], result
    note = result["notes"][0]
    assert note["end"] - note["tick"] >= 480
    page.mouse.click(x + 12, box["y"] + box["height"] - 12)
    altered = read_export(page)
    assert altered["notes"][0]["velocity"] < note["velocity"], altered
    page.click("#undo")
    page.click("#undo")
    assert read_export(page)["count"] == 0
    page.click("#redo")
    assert read_export(page)["count"] == 1
    page.select_option("#lane", "sustain")
    page.mouse.click(x + 80, box["y"] + box["height"] - 65)
    assert read_export(page)["events"][0]["controllerType"] == 64
    page.reload()
    page.wait_for_selector("#play:enabled")
    page.click("#libraryButton")
    page.click("#recover")
    assert read_export(page)["count"] == 1
    page.set_input_files("#midi", WEB / "midi/elise.mid")
    page.wait_for_function("document.title.startsWith('elise')")
    assert not page.is_visible("#credit")
    assert read_export(page)["count"] == 1041
    page.evaluate("""async () => {
        const dt = new DataTransfer();
        for (const file of ['Wire.kotone','midi/mond_1.mid']) {
            const blob = await (await fetch(file)).blob();
            dt.items.add(new File([blob],file.split('/').pop()));
        }
        document.dispatchEvent(new DragEvent('drop',{dataTransfer:dt,bubbles:true}));
    }""")
    page.wait_for_function(
        "document.title.startsWith('mond_1') && document.querySelector('#instrumentName').textContent==='Timber'"
    )
    page.click("#instrumentButton")
    page.locator("#instruments button").first.click()
    page.wait_for_function(
        "document.querySelector('#instrumentName').textContent==='F308'"
    )
    page.click("#close")
    page.click("#libraryButton")
    assert page.locator("#songs button").count() == 8
    page.locator("#songs button").nth(1).click()
    page.wait_for_function(
        "document.querySelector('#title').textContent === 'La Campanella'"
    )
    assert page.inner_text("#total") == "4:13"
    page.click("#libraryButton")
    assert read_export(page, "#saveMidi")["count"] == 4144
    page.locator("#songs button").last.click()
    page.wait_for_function("document.title.startsWith('Clair de lune')")
    assert page.is_visible("#credit")
    page.click("#loop")
    page.click("#setA")
    page.locator("#seek").evaluate(
        "el=>{el.value=.004;el.dispatchEvent(new Event('input'))}"
    )
    page.click("#setB")
    assert page.is_visible("#region")
    page.click("#close")
    page.click("#play")
    page.wait_for_timeout(1430)
    assert page.inner_text("#elapsed") == "0:00"
    page.click("#play")
    page.click("#record")
    page.click("#recordNew")
    page.wait_for_selector("#recStatus")
    page.keyboard.down("a")
    page.wait_for_function("signal()>1e-5")
    page.keyboard.up("a")
    page.click("#live")
    page.click("#connect")
    page.wait_for_selector("#devices")
    page.evaluate("""() => {
      port.onmidimessage({data:[0x91,67,110]});
      port.onmidimessage({data:[0xb1,64,127]});
      port.onmidimessage({data:[0xe1,0,72]});
    }""")
    page.wait_for_timeout(190)
    page.evaluate("port.onmidimessage({data:[0x81,67,0]})")
    page.click("#close")
    page.click("#record")
    page.click("#edit")
    recording = read_export(page)
    assert [n["key"] for n in recording["notes"]] == [60, 67], recording
    assert (
        recording["notes"][1]["velocity"] == 110
        and recording["notes"][1]["channel"] == 1
    )
    assert any(
        e["type"] == "pitchBend" and e["value"] == 1024 for e in recording["events"]
    )
    assert any(
        e.get("controllerType") == 64 and e["value"] == 127 for e in recording["events"]
    )
    page.click("#record")
    page.click("#overdub")
    page.wait_for_selector("#recStatus")
    page.keyboard.press("d", delay=110)
    page.click("#record")
    assert read_export(page)["count"] == 3
    page.click("#performance")
    page.mouse.move(368, 270)
    page.mouse.down()
    page.mouse.move(438, 290, steps=3)
    page.mouse.up()
    page.wait_for_function(
        "JSON.parse(localStorage['kotone:settings']).camera==='free'"
    )
    zoom = page.evaluate("JSON.parse(localStorage['kotone:settings']).pose.zoom")
    page.mouse.wheel(0, -78)
    page.wait_for_function(
        "old=>JSON.parse(localStorage['kotone:settings']).pose.zoom < old", arg=zoom
    )
    page.click("[data-panel=settings]")
    for quality in ["ultra", "medium", "high", "low"]:
        page.select_option("#quality", quality)
        page.wait_for_function(
            "q => document.querySelector('#space').dataset.quality === q", arg=quality
        )
    page.select_option("#language", "zh")
    page.check("#reduce")
    page.reload()
    page.wait_for_selector("#play:enabled")
    assert page.locator("html").get_attribute("lang") == "zh-CN"
    assert page.input_value("#volume") == "0.44"
    assert page.inner_text("#title") == "La Campanella · 短版"
    assert page.locator("#space").get_attribute("data-quality") == "low"
    assert page.evaluate("JSON.parse(localStorage['kotone:settings']).reduce")
    page.set_viewport_size({"width": 390, "height": 844})
    page.wait_for_timeout(250)
    assert page.evaluate("""() => ['#desk', '#seek', '#credit', '#github'].every(id => {
        const box = document.querySelector(id).getBoundingClientRect();
        return box.left >= 0 && box.right <= innerWidth && box.bottom <= innerHeight;
    })""")
    page.touchscreen.tap(192, 495)
    page.wait_for_function("window.signal && signal()>1e-5")
    page.click("#libraryButton")
    page.wait_for_selector("#songs")
    assert page.evaluate("document.documentElement.scrollWidth<=innerWidth")
    page.screenshot(path=OUT / "mobile.png")
    page.click("#close")
    page.click("#edit")
    page.screenshot(path=OUT / "editor.png")


def check_blocked(pw, channel, url):
    browser = pw.chromium.launch(
        channel=channel,
        args=["--mute-audio", "--enable-unsafe-swiftshader",
              "--autoplay-policy=document-user-activation-required"],
    )
    try:
        playing = "document.body.classList.contains('playing')"
        for touch in (False, True):
            page = browser.new_page(viewport={"width": 1280, "height": 800}, has_touch=touch)
            page.set_default_timeout(12000)
            if touch:
                page.add_init_script("localStorage['kotone:settings'] = JSON.stringify({volume: 0.4})")
            page.goto(url + "#song=elise&t=12")
            page.wait_for_selector("#startHint")
            assert page.input_value("#volume") == "1"
            page.wait_for_timeout(800)
            assert page.inner_text("#elapsed") == "0:12"
            assert not page.evaluate(playing)
            if touch:
                page.touchscreen.tap(200, 310)
            else:
                page.mouse.move(180, 300)
                page.mouse.down()
                page.mouse.move(260, 325)
                page.mouse.up()
                assert page.is_visible("#startHint")
                page.mouse.click(180, 300)
            page.wait_for_function(playing)
            page.wait_for_function("document.querySelector('#elapsed').textContent !== '0:12'")
            assert page.is_hidden("#startHint")
            page.click("#play")
            page.mouse.click(180, 300)
            page.wait_for_timeout(300)
            assert not page.evaluate(playing)
            page.close()
        print("PASS blocked autoplay, drag, click, touch and manual pause", flush=True)
    finally:
        browser.close()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--channel", default="chrome")
    args = parser.parse_args()
    OUT.mkdir(exist_ok=True, parents=True)
    with ThreadingHTTPServer(("127.0.0.1", 0), partial(Quiet, directory=WEB)) as server:
        Thread(target=server.serve_forever, daemon=True).start()
        url = f"http://127.0.0.1:{server.server_port}/"
        with sync_playwright() as pw:
            check_blocked(pw, args.channel, url)
            browser = pw.chromium.launch(
                channel=args.channel,
                args=["--mute-audio", "--enable-unsafe-swiftshader", "--autoplay-policy=no-user-gesture-required"],
            )
            print(browser.version, url, flush=True)
            page = browser.new_page(
                viewport={"width": 1280, "height": 800}, has_touch=True
            )
            errors = []
            page.on("pageerror", lambda e: errors.append(str(e)))
            page.on(
                "console",
                lambda e: errors.append(e.text) if e.type == "error" else None,
            )
            try:
                exercise(page, url)
                assert not errors, errors
                print(
                    "PASS player, local audio, instruments, editing, recording, export and recovery"
                )
            except Exception:
                page.screenshot(path=OUT / "failed.png")
                (OUT / "failed.html").write_text(page.content(), encoding="utf-8")
                (OUT / "errors.txt").write_text("\n".join(errors), encoding="utf-8")
                print(errors)
                raise
            finally:
                browser.close()
                server.shutdown()


if __name__ == "__main__":
    main()
