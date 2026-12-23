#!/usr/bin/env python3
"""Puts the web version's files together in one folder that any static host can serve."""
import argparse
import hashlib
import shutil
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
PAGE = ["index.html", "app.js", "files.js", "link.js", "text.js", "probe.js", "touch.js", "zip.js", "style.css", "manifest.webmanifest"]


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--build", type=Path, required=True, help="the CMake build folder")
    ap.add_argument("--out", type=Path, required=True)
    ap.add_argument("--version", default="dev")
    args = ap.parse_args()

    files = {name: (ROOT / "web" / name).read_bytes() for name in PAGE}
    for name in ("NuWorld.js", "NuWorld.wasm"):
        files[name] = (args.build / name).read_bytes()
    files["icons/icon.svg"] = (ROOT / "assets/branding/nuworld-icon.svg").read_bytes()
    files["icons/icon-256.png"] = (ROOT / "assets/branding/nuworld-icon-256.png").read_bytes()
    files["LICENSE.txt"] = (ROOT / "LICENSE").read_bytes()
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
