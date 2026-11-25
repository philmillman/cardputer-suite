"""Serves the browser simulator from host/out/sim-web, with the headers it needs.

Threads in WebAssembly need SharedArrayBuffer, which browsers only give a page that is
cross-origin isolated. Run from host/:  python3 sim/web/serve.py [port]
"""
import http.server
import os
import sys


class Handler(http.server.SimpleHTTPRequestHandler):
    def end_headers(self):
        self.send_header("Cross-Origin-Opener-Policy", "same-origin")
        self.send_header("Cross-Origin-Embedder-Policy", "require-corp")
        self.send_header("Cache-Control", "no-cache")
        super().end_headers()


def main():
    port = int(sys.argv[1]) if len(sys.argv) > 1 else 8765
    root = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "out", "sim-web")
    os.chdir(root)
    print("Serving the simulator at http://localhost:%d/" % port)
    http.server.ThreadingHTTPServer(("localhost", port), Handler).serve_forever()


if __name__ == "__main__":
    main()
