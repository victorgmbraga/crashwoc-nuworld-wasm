#!/usr/bin/env python3
"""NuWorld's Android packages, APKs made with the SDK's own tools.

  apk.py make BUILD OUT [--build N]  OUT/crashwoc-nuworld-android-arm64.apk, the test build: installs as "NuWorld Dev"
                                     (com.crashwoc.nuworld.dev), signed with the public key android/dev.keystore, so
                                     that every test build updates the one before; N is 1 to 98
  apk.py make BUILD OUT --release    the same file for the release (com.crashwoc.nuworld), not signed
  apk.py sign APK KEYSTORE OUT       signs a release; the password is in ANDROID_KEYSTORE_PASSWORD, and the key's
                                     certificate must be the one in android/release-cert.sha256

BUILD is the android preset's build dir. Needs ANDROID_HOME with build-tools;36.1.0, for make also
platforms;android-35, and a JDK.
"""
import argparse
import os
import re
import shutil
import subprocess
import sys
import tempfile
import zipfile
from pathlib import Path

import deny_gamedata
import package

REPO = Path(__file__).resolve().parent.parent
ANDROID = REPO / "android"
APP_ID = "com.crashwoc.nuworld"
DEV = ".dev"
MIN_SDK, TARGET_SDK = 29, 35
BUILD_TOOLS = "36.1.0"
BUILDS = 99
RELEASE = BUILDS
CERT = ANDROID / "release-cert.sha256"


def version_code(version, build):
    major, minor, patch = (int(part) for part in (*version.split("."), "0", "0")[:3])
    if minor > 99 or patch > 99 or not 1 <= build <= BUILDS:
        raise ValueError(f"no version code for {version} build {build}")
    return major * 1000000 + minor * 10000 + patch * 100 + build


def dev_manifest():
    text = (ANDROID / "AndroidManifest.xml").read_text(encoding="utf-8")
    return text.replace('label="NuWorld"', 'label="NuWorld Dev"').replace(f'authorities="{APP_ID}.',
                                                                          f'authorities="{APP_ID}{DEV}.')


def find_tool(name, folders):
    found = shutil.which(name, path=os.pathsep.join(map(str, folders))) or shutil.which(name)
    if not found:
        raise ValueError(f"{name} was not found")
    return found


def add(apk, name, path, compress=zipfile.ZIP_DEFLATED):
    info = zipfile.ZipInfo(name)
    info.compress_type = compress
    apk.writestr(info, path.read_bytes(), compresslevel=9)


def run(name, *args, **how):
    folders = [Path(os.environ.get("ANDROID_HOME", "")) / "build-tools" / BUILD_TOOLS,
               Path(os.environ.get("JAVA_HOME", "")) / "bin"]
    return subprocess.run([find_tool(name, folders), *map(str, args)], check=True, **how)


def certificate(text):
    found = re.findall(r"certificate SHA-256 digest: ([0-9a-f]{64})$", text, re.M)
    if len(set(found)) != 1:
        raise ValueError("the APK does not have exactly one signer")
    return found[0]


def sign(unsigned, keystore, out):
    out.parent.mkdir(parents=True, exist_ok=True)
    run("apksigner", "sign", "--ks", keystore, "--ks-pass", "env:ANDROID_KEYSTORE_PASSWORD",
        "--v4-signing-enabled", "false", "--out", out, unsigned)
    got = certificate(run("apksigner", "verify", "--print-certs", out, capture_output=True, text=True).stdout)
    want = CERT.read_text(encoding="ascii").replace(":", "").strip().lower() if CERT.is_file() else "missing"
    if got != want:
        out.unlink()
        raise ValueError(f"the key's certificate is {got}, {CERT.name} is {want}")
    return out


def make(build, out, build_number):
    sdk = Path(os.environ.get("ANDROID_HOME", ""))
    platform = sdk / f"platforms/android-{TARGET_SDK}/android.jar"
    if not platform.is_file() or not (sdk / "build-tools" / BUILD_TOOLS).is_dir():
        raise ValueError(f"ANDROID_HOME ({sdk}) needs platforms;android-{TARGET_SDK} and build-tools;{BUILD_TOOLS}")
    release = build_number == RELEASE
    manifest = (ANDROID / "AndroidManifest.xml").read_text(encoding="utf-8") if release else dev_manifest()

    with tempfile.TemporaryDirectory() as tmp:
        work = Path(tmp)
        res, classes = work / "res", work / "classes"
        shutil.copytree(ANDROID / "res", res)
        (res / "drawable-nodpi").mkdir()
        shutil.copy2(REPO / "assets/branding/nuworld-icon-256.png", res / "drawable-nodpi/icon.png")
        (work / "AndroidManifest.xml").write_text(manifest, encoding="utf-8")
        run("aapt2", "compile", "--dir", res, "-o", work / "res.zip")
        run("aapt2", "link", "-o", work / "base.apk", "-I", platform, "--manifest", work / "AndroidManifest.xml",
            "--min-sdk-version", MIN_SDK, "--target-sdk-version", TARGET_SDK,
            "--version-code", version_code(package.version(), build_number),
            "--version-name", package.version(full=True),
            "--java", work / "gen", work / "res.zip",
            *(() if release else ("--rename-manifest-package", APP_ID + DEV, "--debug-mode")))

        classes.mkdir()
        java = [*(build / "_deps/sdl3-src/android-project/app/src/main/java").rglob("*.java"),
                *(ANDROID / "src").rglob("*.java"), *(work / "gen").rglob("*.java")]
        run("javac", "-nowarn", "-Xlint:-options", "-encoding", "utf-8", "-source", "8", "-target", "8",
            "-bootclasspath", platform, "-d", classes, *sorted(java))
        with zipfile.ZipFile(work / "classes.jar", "w") as jar:
            for path in sorted(classes.rglob("*.class")):
                add(jar, path.relative_to(classes).as_posix(), path)
        run("d8", "--release", "--min-api", MIN_SDK, "--lib", platform, "--output", work, work / "classes.jar")

        notices = work / "THIRD_PARTY_NOTICES.txt"
        package.write_text(notices, package.notices(build), "\n")
        parts = [("classes.dex", work / "classes.dex"), ("lib/arm64-v8a/libmain.so", build / "libmain.so"),
                 ("assets/LICENSE.txt", REPO / "LICENSE"), ("assets/THIRD_PARTY_NOTICES.txt", notices)]
        if not deny_gamedata.check([str(path) for _, path in parts]):
            return None
        with zipfile.ZipFile(work / "base.apk", "a") as apk:
            for name, path in parts:
                add(apk, name, path)

        out.mkdir(parents=True, exist_ok=True)
        path = out / f"{package.PREFIX}android-arm64.apk"
        aligned = path if release else work / "aligned.apk"
        run("zipalign", "-f", "-P", "16", "4", work / "base.apk", aligned)
        if release:
            return path
        run("apksigner", "sign", "--ks", ANDROID / "dev.keystore", "--ks-pass", "pass:android",
            "--v4-signing-enabled", "false", "--out", path, aligned)
        return path


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = ap.add_subparsers(dest="command", required=True)
    maker = commands.add_parser("make")
    maker.add_argument("build", type=Path)
    maker.add_argument("out", type=Path)
    kind = maker.add_mutually_exclusive_group()
    kind.add_argument("--build", type=int, default=1, dest="number", metavar="N", choices=range(1, RELEASE))
    kind.add_argument("--release", action="store_const", const=RELEASE, dest="number")
    signer = commands.add_parser("sign")
    signer.add_argument("apk", type=Path)
    signer.add_argument("keystore", type=Path)
    signer.add_argument("out", type=Path)
    args = ap.parse_args()
    try:
        path = (sign(args.apk, args.keystore, args.out) if args.command == "sign"
                else make(args.build, args.out, args.number))
    except (OSError, ValueError, subprocess.CalledProcessError) as e:
        print(f"error: {e}", file=sys.stderr)
        return 1
    if not path:
        return 1
    print(f"{path} ({path.stat().st_size >> 10} KB)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
