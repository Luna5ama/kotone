"""Exercise the installed library in a private copy of the WebView2 host."""
import re
import shutil
import sys
from pathlib import Path
from tempfile import TemporaryDirectory
from zipfile import ZipFile

from editor import HOST, Panel, expect, sync_playwright


def verify(package):
    with TemporaryDirectory(ignore_cleanup_errors=True) as tmp, sync_playwright() as play:
        work = Path(tmp)
        host = shutil.copy(HOST, work)
        with Panel(play, work, host=host) as panel:
            page = panel.page
            page.set_viewport_size({"width": 440, "height": 360})
            library = page.locator("header").get_by_role("button").first
            dialog = page.get_by_role("dialog")
            library.click()
            expect(dialog).to_contain_text("Instruments")
            page.keyboard.press("Escape")
            with ZipFile(package) as archive:
                for entry in archive.namelist():
                    if entry.startswith("Kotone/Instruments/"):
                        archive.extract(entry, work)
            shutil.move(work / "Kotone/Instruments", work / "Instruments")
            library.click()
            timber = dialog.get_by_role("button", name=re.compile("Timber"))
            expect(timber).to_have_count(1)
            dialog.get_by_role("combobox").click()
            page.get_by_role("option", name=re.compile("Plucks|拨弦")).click()
            expect(dialog).not_to_contain_text("F308")
            search = dialog.get_by_role("textbox")
            search.fill("missing")
            expect(timber).to_have_count(0)
            search.fill("木鸣")
            expect(timber).to_be_visible()
            assert dialog.evaluate("d => d.scrollWidth <= d.clientWidth")
            timber.click()
            expect(page.locator("h1")).to_contain_text("Timber", timeout=15000)
            expect(page.locator("[data-source]")).to_contain_text("Wire.kotone")
            library.click()
            search.fill("WIRE")
            expect(timber).to_have_attribute("aria-current", "true")
            search.fill("glass")
            dialog.get_by_role("button", name=re.compile("琉璃 Glass • FM Bells")).click()
            expect(page.locator("h1")).to_have_text("琉璃 Glass • FM Bells", timeout=15000)
            # Glass and Wire both omit the rack. A manually edited patch must
            # not survive opening Wire, even when no new rack is supplied.
            page.locator('[data-tab="Sequencer"]').click()
            pattern = page.locator('[data-param="mode"] select')
            voice = page.locator('[data-param="voice"] select')
            pattern.select_option("1")
            voice.select_option("2")
            page.locator('[data-tab="Effects"]').click()
            page.locator("[data-fx=delay] .kr-power").click()
            library.click()
            search.fill("WIRE")
            timber.click()
            expect(page.locator("h1")).to_contain_text("Timber")
            page.locator('[data-tab="Sequencer"]').click()
            expect(pattern).to_have_value("0")
            expect(voice).to_have_value("0")
            page.locator('[data-tab="Effects"]').click()
            expect(page.locator(".kr-power[aria-pressed=true]")).to_have_count(0)
            library.click()
            search.fill("glass")
            dialog.get_by_role("button", name=re.compile("琉璃 Glass • FM Bells")).click()
            expect(page.locator("h1")).to_have_text("琉璃 Glass • FM Bells")
            # Unindexed legacy banks remain accessible. Failure keeps the sound.
            legacy = work / "Instruments/Legacy.kotone"
            shutil.copy(work / "Instruments/Plucks/Wire.kotone", legacy)
            library.click()
            search.fill("legacy")
            row = dialog.get_by_role("button", name=re.compile("Legacy"))
            expect(row).to_be_visible()
            legacy.unlink()
            row.click()
            expect(page.locator(".fui-MessageBar")).to_contain_text("Legacy.kotone")
            expect(page.locator("h1")).to_have_text("琉璃 Glass • FM Bells")
    print("Library discovery, filtering, search and switching passed")


if __name__ == "__main__":
    verify(Path(sys.argv[1]))
