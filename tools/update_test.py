#!/usr/bin/env python3
"""A newer release for the Android test build's updater, without publishing one.

  update_test.py APK OUT [--tag vX.Y.Z]

APK is a test build with a higher --build than the installed one. OUT gets latest.json, SHA256SUMS, SHA256SUMS.sig and
the APK, signed with a key made for this test, and the adb commands to start with them are printed. The tag must be
newer than the installed version; without --tag it is CMakeLists.txt's with the last number raised. Needs openssl.
"""
import argparse
import hashlib
import json
import subprocess
import sys
import tempfile
from pathlib import Path

import apk
import package

FOLDER = "/data/local/tmp/nuworld-update"


def raised(version):
    *head, last = version.split(".")
    return "v" + ".".join((*head, str(int(last) + 1)))


def make(built, out, tag):
    out.mkdir(parents=True, exist_ok=True)
    data = built.read_bytes()
    name = f"CrashWOC-NuWorld-{tag}-android-arm64.apk"
    (out / name).write_bytes(data)
    (out / "latest.json").write_text(json.dumps({"tag_name": tag, "assets": [{"name": name, "size": len(data)}]}))
    (out / "SHA256SUMS").write_bytes(f"{hashlib.sha256(data).hexdigest()}  {name}\n".encode())
    openssl = apk.find_tool("openssl", [])
    with tempfile.TemporaryDirectory() as tmp:
        key = Path(tmp) / "key.pem"
        subprocess.run([openssl, "genpkey", "-algorithm", "ed25519", "-out", key], check=True)
        subprocess.run([openssl, "pkeyutl", "-sign", "-inkey", key, "-rawin", "-in", out / "SHA256SUMS",
                        "-out", out / "SHA256SUMS.sig"], check=True)
        public = subprocess.run([openssl, "pkey", "-in", key, "-pubout", "-outform", "DER"], check=True,
                                capture_output=True).stdout
    return public[-32:].hex()


def commands(out, key):
    app = apk.APP_ID + apk.DEV
    return [f"adb push {out}/. {FOLDER}/", f"adb shell chmod -R a+rX {FOLDER}", f"adb shell am force-stop {app}",
            f"adb shell am start -n {app}/{apk.APP_ID}.NuWorldActivity --esa updates {FOLDER},{key}"]


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("apk", type=Path)
    ap.add_argument("out", type=Path)
    ap.add_argument("--tag", default=raised(package.version()))
    args = ap.parse_args()
    try:
        key = make(args.apk, args.out, args.tag)
    except (OSError, ValueError, subprocess.CalledProcessError) as e:
        print(f"error: {e}", file=sys.stderr)
        return 1
    print("\n".join(commands(args.out, key)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
