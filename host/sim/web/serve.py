"""Serves the browser simulator as the site has it: the simulator at /sim/ from
host/out/sim-web, the manuals from host/out/manual/site when `make manual` has made them,
the preset editor's synth from host/out/synth-web, and the rest of the site (web/src)
around it, so its links work.

Threads in WebAssembly need SharedArrayBuffer, which browsers only give a page that is
cross-origin isolated, so /sim/ goes out with the headers for that, as web/build.py
asks Cloudflare to. Run from host/:  python3 sim/web/serve.py [port]
"""
import http.server
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
SIM = os.path.normpath(os.path.join(HERE, "..", "..", "out", "sim-web"))
SITE = os.path.normpath(os.path.join(HERE, "..", "..", "..", "web", "src"))
MANUALS = os.path.normpath(os.path.join(HERE, "..", "..", "out", "manual", "site"))
SYNTH = os.path.normpath(os.path.join(HERE, "..", "..", "out", "synth-web"))


class Handler(http.server.SimpleHTTPRequestHandler):
    def translate_path(self, path):
        clean = path.split("?", 1)[0].split("#", 1)[0]
        if clean == "/sim" or clean.startswith("/sim/"):
            return os.path.join(SIM, clean[len("/sim/"):]) if clean != "/sim" else SIM
        if clean == "/presets/synth.wasm":
            return os.path.join(SYNTH, "synth.wasm")
        if clean.startswith("/manual/") or clean == "/pixel.ttf":
            return os.path.join(MANUALS, clean.lstrip("/"))
        return os.path.join(SITE, clean.lstrip("/"))

    def end_headers(self):
        if self.path.startswith("/sim"):
            self.send_header("Cross-Origin-Opener-Policy", "same-origin")
            self.send_header("Cross-Origin-Embedder-Policy", "require-corp")
        self.send_header("Cache-Control", "no-cache")
        super().end_headers()


def main():
    port = int(sys.argv[1]) if len(sys.argv) > 1 else 8765
    print("Serving the simulator at http://localhost:%d/sim/" % port)
    http.server.ThreadingHTTPServer(("localhost", port), Handler).serve_forever()


if __name__ == "__main__":
    main()
