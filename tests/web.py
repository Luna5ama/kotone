"""Exercise the shipped worklet in Chromium, with only local test fixtures."""

import argparse
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from threading import Thread

ROOT = Path(__file__).resolve().parents[1]


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument(
        "package", nargs="?", type=Path, default=ROOT / "build/dist/Glass.kotone"
    )
    parser.add_argument("--channel", default="chrome")
    parser.add_argument(
        "--serve", action="store_true", help="Open the printed URL manually"
    )
    args = parser.parse_args()
    paths = {
        "/": (ROOT / "tests/web.html", "text/html"),
        "/instrument.kotone": (args.package.resolve(strict=True), "application/octet-stream"),
        "/src/web/kotone.js": (ROOT / "src/web/kotone.js", "text/javascript"),
        "/src/web/processor.js": (ROOT / "src/web/processor.js", "text/javascript"),
    }

    class Handler(BaseHTTPRequestHandler):
        def do_GET(self):
            path_key = self.path.split("?")[0]
            if path_key not in paths:
                self.send_error(404)
                return
            path, mime = paths[path_key]
            body = path.read_bytes()
            self.send_response(200)
            self.send_header("Content-Type", mime + "; charset=utf-8")
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)

    with ThreadingHTTPServer(("127.0.0.1", 0), Handler) as server:
        url = f"http://127.0.0.1:{server.server_port}/"
        print(url, flush=True)
        if args.serve:
            server.serve_forever()
            return
        from playwright.sync_api import sync_playwright

        Thread(target=server.serve_forever, daemon=True).start()
        try:
            with sync_playwright() as driver:
                browser = driver.chromium.launch(
                    channel=args.channel,
                    args=["--autoplay-policy=no-user-gesture-required"],
                )
                print(browser.version)
                page = browser.new_page()
                page.on("pageerror", lambda error: print(error))
                page.on("console", lambda entry: print(entry.text))
                page.goto(url + "?live")
                page.wait_for_function("['PASS', 'FAIL'].includes(document.title)")
                result = page.locator("#result").inner_text()
                print(result)
                if not result.startswith("PASS "):
                    raise RuntimeError(result)
                browser.close()
        finally:
            server.shutdown()


if __name__ == "__main__":
    main()
