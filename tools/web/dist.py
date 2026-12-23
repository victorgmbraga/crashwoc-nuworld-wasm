#!/usr/bin/env python3
"""Puts the web version's files together in one folder that any static host can serve."""
import argparse
import hashlib
import shutil
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))

import package  # noqa: E402

NOTICES_HEAD = """\
CrashWOC: NuWorld is licensed under the GNU General Public License v3.0 (LICENSE.txt).
Parts of its SPU2 emulation (the interpolation table, the reverb filter) follow PCSX2
(https://pcsx2.net, GPL-3.0-or-later).

The web version includes the following third-party software and assets.
"""
# From Emscripten's folder: what it links into the program.
EMSCRIPTEN = [
    ("Emscripten", "MIT License or University of Illinois/NCSA License", "https://emscripten.org", "LICENSE"),
    ("musl", "MIT License", "https://musl.libc.org", "system/lib/libc/musl/COPYRIGHT"),
    ("LLVM: compiler-rt, libc++", "Apache License 2.0 with LLVM Exceptions", "https://llvm.org",
     "system/lib/compiler-rt/LICENSE.TXT"),
]
PAGE = ["index.html", "app.js", "files.js", "link.js", "text.js", "probe.js", "touch.js", "zip.js", "style.css", "manifest.webmanifest"]


def notices(build, emscripten):
    extra = [(name, None, licence, url, emscripten / file) for name, licence, url, file in EMSCRIPTEN]
    base = [entry for entry in package.NOTICES if entry[1] != "monocypher"]  # only the updater has it
    return package.notices(build, extra, base, NOTICES_HEAD)


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--build", type=Path, required=True, help="the CMake build folder")
    ap.add_argument("--out", type=Path, required=True)
    ap.add_argument("--emscripten", type=Path, required=True, help="Emscripten's folder, for its licences")
    ap.add_argument("--version", default="dev")
    args = ap.parse_args()

    files = {name: (ROOT / "web" / name).read_bytes() for name in PAGE}
    for name in ("NuWorld.js", "NuWorld.wasm"):
        files[name] = (args.build / name).read_bytes()
    files["icons/icon.svg"] = (ROOT / "assets/branding/nuworld-icon.svg").read_bytes()
    files["icons/icon-256.png"] = (ROOT / "assets/branding/nuworld-icon-256.png").read_bytes()
    files["LICENSE.txt"] = (ROOT / "LICENSE").read_bytes()
    files["NOTICES.txt"] = notices(args.build, args.emscripten).encode()
    files["version.txt"] = args.version.encode()

    # The name of the offline cache: any changed file makes a new one.
    digest = hashlib.sha256()
    for name in sorted(files):
        digest.update(name.encode() + b"\0" + hashlib.sha256(files[name]).digest())
    worker = (ROOT / "web/sw.js").read_text(encoding="utf-8")
    names = ", ".join(f"'{name}'" for name in ["./", *sorted(files)])
    files["sw.js"] = (worker.replace("@VERSION@", digest.hexdigest()[:16]).replace("/*@FILES@*/", names)).encode()
    files["_headers"] = (ROOT / "web/_headers").read_bytes()
    files[".nojekyll"] = b""

    if args.out.exists():
        if any(args.out.iterdir()) and not (args.out / "sw.js").exists():
            raise SystemExit(f"{args.out} is not empty and holds no earlier build")
        shutil.rmtree(args.out)
    for name, data in files.items():
        path = args.out / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)
    size = sum(map(len, files.values()))
    print(f"{args.out}: {len(files)} files, {size / 1e6:.1f} MB")


if __name__ == "__main__":
    main()
