#!/usr/bin/env python3
"""Serves the web version on this machine, with the headers its threads need."""
import argparse
import functools
import http.server
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]


class Handler(http.server.SimpleHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    extensions_map = {
        **http.server.SimpleHTTPRequestHandler.extensions_map,
        ".js": "text/javascript", ".wasm": "application/wasm", ".webmanifest": "application/manifest+json",
    }
    isolated = True
    quiet = False

    def end_headers(self):
        if self.isolated:
            self.send_header("Cross-Origin-Opener-Policy", "same-origin")
            self.send_header("Cross-Origin-Embedder-Policy", "require-corp")
            self.send_header("Cross-Origin-Resource-Policy", "same-origin")
        self.send_header("Cache-Control", "no-cache")
        super().end_headers()

    def log_message(self, *args):
        if not self.quiet:
            super().log_message(*args)


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("folder", type=Path, nargs="?", default=ROOT / "build/web-release/web")
    ap.add_argument("--port", type=int, default=8080)
    ap.add_argument("--bind", default="127.0.0.1", help="browsers allow the program on localhost or over HTTPS only")
    ap.add_argument("--no-isolation", action="store_true", help="leave the headers out, as GitHub Pages does")
    ap.add_argument("--quiet", action="store_true")
    args = ap.parse_args()
    if not (args.folder / "index.html").is_file():
        raise SystemExit(f"{args.folder} has no index.html: build the target nuworld_web first")
    Handler.isolated = not args.no_isolation
    Handler.quiet = args.quiet
    handler = functools.partial(Handler, directory=str(args.folder))
    with http.server.ThreadingHTTPServer((args.bind, args.port), handler) as server:
        print(f"http://localhost:{server.server_port}/", flush=True)
        try:
            server.serve_forever()
        except KeyboardInterrupt:
            pass


if __name__ == "__main__":
    main()
