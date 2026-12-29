import contextlib
import hashlib
import io
import json
import plistlib
import re
import struct
import sys
import tarfile
import tempfile
import unittest
import zipfile
from pathlib import Path
from unittest import mock

REPO = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(REPO / "tools"))
import deny_gamedata  # noqa: E402
import package  # noqa: E402


def quiet(fn, *args):
    with contextlib.redirect_stdout(io.StringIO()):
        return fn(*args)


def pe(imports=(), delayed=()):
    names, at = b"", {}
    for name in (*imports, *delayed):
        at[name] = 0x1100 + len(names)
        names += name.encode() + b"\0"
    table = b"".join(struct.pack("<5I", 0, 0, 0, at[n], 0) for n in imports) + bytes(20)
    delay = b"".join(struct.pack("<8I", 1, at[n], 0, 0, 0, 0, 0, 0) for n in delayed) + bytes(32)
    body = table.ljust(0x80, b"\0") + delay.ljust(0x80, b"\0") + names
    head = bytearray(0x200)
    head[:2] = b"MZ"
    struct.pack_into("<I", head, 0x3C, 0x40)
    head[0x40:0x44] = b"PE\0\0"
    struct.pack_into("<HH", head, 0x44, 0x8664, 1)
    struct.pack_into("<H", head, 0x54, 240)
    struct.pack_into("<H", head, 0x58, 0x20B)
    struct.pack_into("<I", head, 0x58 + 108, 16)
    if imports:
        struct.pack_into("<II", head, 0x58 + 112 + 8, 0x1000, len(table))
    if delayed:
        struct.pack_into("<II", head, 0x58 + 112 + 8 * 13, 0x1080, len(delay))
    struct.pack_into("<8sIIII", head, 0x58 + 240, b".rdata", len(body), 0x1000, len(body), 0x200)
    return bytes(head) + body


def macho(libraries=("/usr/lib/libSystem.B.dylib",), minos=(14, 0), cpu=0x0100000C):
    commands = [struct.pack("<6I", 0x32, 24, 1, minos[0] << 16 | minos[1] << 8, 26 << 16, 0)]
    for name in libraries:
        text = name.encode() + b"\0"
        text += bytes(-len(text) % 8)
        commands.append(struct.pack("<6I", 0x0C, 24 + len(text), 24, 2, 0x10000, 0x10000) + text)
    body = b"".join(commands)
    return struct.pack("<8I", 0xFEEDFACF, cpu, 0, 2, len(commands), len(body), 0, 0) + body


class Package(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name)
        self.build = self.root / "build"
        for dep, file in (("sdl3", "LICENSE.txt"), ("imgui", "LICENSE.txt"), ("miniz", "LICENSE"),
                          ("monocypher", "LICENCE.md")):
            lic = self.build / "_deps" / f"{dep}-src" / file
            lic.parent.mkdir(parents=True)
            lic.write_text(f"{dep} licence\n")
        for _name, _fetch, _licence, _url, file in package.CRASHPAD:
            lic = self.build / "_deps" / "crashpad-src" / file
            lic.parent.mkdir(parents=True, exist_ok=True)
            lic.write_text(f"{file} licence\n")
        self.runtime = self.root / "redist" / "x64" / "Microsoft.VC143.CRT"
        self.runtime.mkdir(parents=True)
        (self.runtime / "vcruntime140.dll").write_bytes(pe(["api-ms-win-crt-runtime-l1-1-0.dll", "KERNEL32.dll"]))
        (self.runtime / "msvcp140.dll").write_bytes(pe(["VCRUNTIME140.dll"]))
        (self.runtime / "concrt140.dll").write_bytes(pe(["VCRUNTIME140.dll"]))
        (self.build / "NuWorld.exe").write_bytes(pe(["SDL3.dll", "KERNEL32.dll", "VCRUNTIME140.dll"], ["WINHTTP.dll"]))
        (self.build / "crashpad_handler.exe").write_bytes(pe(["POWRPROF.dll", "MSVCP140.dll"]))
        (self.build / "NuWorldUpdater.exe").write_bytes(pe(["SDL3.dll", "WINHTTP.dll"]))
        (self.build / "NuWorldUpdater").write_bytes(b"\x7fELF\x02\x01\x01" + bytes(64))
        (self.build / "SDL3.dll").write_bytes(pe(["USER32.dll", "ole32.dll"]))
        for name in ("NuWorld.sym", "NuWorld.pdb", "NuWorld.map"):
            (self.build / name).write_text(name)
        (self.build / "NuWorld").write_bytes(b"\x7fELF\x02\x01\x01" + bytes(64))

    def tearDown(self):
        self.tmp.cleanup()

    def test_version(self):
        self.assertRegex(package.version(), r"^\d+\.\d+\.\d+$")
        self.assertTrue(package.version(full=True).startswith(package.version()))

    def test_imports(self):
        self.assertEqual(package.pe_imports(pe(["a.dll", "B.DLL"], ["late.dll"])), ["a.dll", "B.DLL", "late.dll"])
        self.assertEqual(package.pe_imports(pe()), [])
        for bad in (b"", b"MZ" + bytes(64)):
            with self.assertRaises((ValueError, struct.error)):
                package.pe_imports(bad)

    def test_sdl_versions_agree(self):
        tag = package.fetch_tags()["SDL3"]
        self.assertIn(f"/{tag}/SDL3-devel-{tag.removeprefix('release-')}-VC.zip", package.cmake_text())

    def test_unknown_library(self):
        (self.build / "NuWorld.exe").write_bytes(pe(["KERNEL32.dll", "other.dll"]))
        report = io.StringIO()
        with contextlib.redirect_stderr(report):
            self.assertFalse(quiet(package.stage, self.build, "windows-x64", self.root / "dist", [self.runtime]))
        self.assertIn("NuWorld.exe loads other.dll", report.getvalue())

    def test_windows(self):
        out = self.root / "dist"
        self.assertTrue(quiet(package.stage, self.build, "windows-x64", out, [self.runtime]))
        staged = out / "crashwoc-nuworld-windows-x64"
        names = sorted(p.name for p in staged.iterdir())
        self.assertEqual(names, ["LICENSE.txt", "NuWorld.exe", "NuWorld.sym", "NuWorldUpdater.exe", "README.txt",
                                 "SDL3.dll", "THIRD_PARTY_NOTICES.txt", "crashpad_handler.exe", "msvcp140.dll",
                                 "recomplauncher.json", "vcruntime140.dll"])
        symbols = out / "crashwoc-nuworld-windows-x64-symbols"
        self.assertEqual(sorted(p.name for p in symbols.iterdir()), ["NuWorld.map", "NuWorld.pdb"])
        readme = (staged / "README.txt").read_bytes()
        self.assertIn(package.version(full=True).encode(), readme)
        self.assertNotIn(b"{version}", readme)
        self.assertEqual(readme.count(b"\n"), readme.count(b"\r\n"))
        notices = (staged / "THIRD_PARTY_NOTICES.txt").read_text()
        self.assertIn("sdl3 licence", notices)
        self.assertIn("imgui licence", notices)
        self.assertRegex(notices, r"miniz \S+ \(MIT License\)")
        self.assertIn("monocypher licence", notices)
        self.assertRegex(notices, r"SDL release-\S+ \(zlib License\)")
        self.assertRegex(notices, r"Crashpad [0-9a-f]{40} \(Apache License 2\.0\)")
        self.assertIn("mini_chromium (BSD 3-Clause License)", notices)
        self.assertIn("third_party/getopt/LICENSE licence", notices)

        self.assertTrue(quiet(package.archive, "CrashWOC-NuWorld-v9.9.9", self.root / "out", [staged, symbols]))
        zip_path = self.root / "out" / "CrashWOC-NuWorld-v9.9.9-windows-x64.zip"
        with zipfile.ZipFile(zip_path) as z:
            self.assertIn("CrashWOC-NuWorld/NuWorld.exe", z.namelist())
            self.assertEqual(len(z.namelist()), 11)
        symbols_path = self.root / "out" / "CrashWOC-NuWorld-v9.9.9-windows-x64-symbols.zip"
        with zipfile.ZipFile(symbols_path) as z:
            self.assertEqual(sorted(z.namelist()), ["CrashWOC-NuWorld/NuWorld.map", "CrashWOC-NuWorld/NuWorld.pdb"])
        sums = (self.root / "out" / "SHA256SUMS").read_text()
        self.assertEqual(sums, "".join(f"{hashlib.sha256(p.read_bytes()).hexdigest()}  {p.name}\n"
                                       for p in (symbols_path, zip_path)))

    def test_apk(self):
        apk = self.root / "crashwoc-nuworld-android-arm64.apk"
        apk.write_bytes(b"PK signed")
        self.assertTrue(quiet(package.archive, "CrashWOC-NuWorld-v9.9.9", self.root / "out", [apk]))
        name = "CrashWOC-NuWorld-v9.9.9-android-arm64.apk"
        self.assertEqual((self.root / "out" / name).read_bytes(), b"PK signed")
        self.assertEqual((self.root / "out/SHA256SUMS").read_text(),
                         f"{hashlib.sha256(b'PK signed').hexdigest()}  {name}\n")
        header = (REPO / "src/updater/appupdate.h").read_text(encoding="utf-8")
        self.assertIn('#define NW_APPUPDATE_ARCHIVE "android-arm64.apk"', header)

    def test_linux(self):
        out = self.root / "dist"
        self.assertTrue(quiet(package.stage, self.build, "linux-x86_64", out))
        staged = out / "crashwoc-nuworld-linux-x86_64"
        self.assertTrue((staged / "nuworld.desktop").is_file())
        self.assertTrue((staged / "nuworld.png").is_file())
        self.assertNotIn(b"\r\n", (staged / "README.txt").read_bytes())
        self.assertTrue(quiet(package.archive, "b", self.root / "out", [staged]))
        with tarfile.open(self.root / "out" / "b-linux-x86_64.tar.gz") as t:
            modes = {m.name: m.mode for m in t.getmembers()}
        self.assertEqual(modes["CrashWOC-NuWorld/NuWorld"], 0o755)
        self.assertEqual(modes["CrashWOC-NuWorld/NuWorldUpdater"], 0o755)
        self.assertEqual(modes["CrashWOC-NuWorld/README.txt"], 0o644)
        self.assertEqual(modes["CrashWOC-NuWorld/recomplauncher.json"], 0o644)
        self.assertEqual(len(modes), 8)

    def test_macos(self):
        for name in ("NuWorld", "NuWorldUpdater"):
            (self.build / name).write_bytes(macho())
        out, signed = self.root / "dist", []
        with mock.patch.object(package, "codesign", signed.append):
            self.assertTrue(quiet(package.stage, self.build, "macos-arm64", out))
        staged = out / "crashwoc-nuworld-macos-arm64"
        self.assertEqual(sorted(p.name for p in staged.iterdir()),
                         ["LICENSE.txt", "NuWorld.app", "README.txt", "THIRD_PARTY_NOTICES.txt", "recomplauncher.json"])
        app = staged / "NuWorld.app"
        self.assertEqual(signed, [app / "Contents/MacOS/NuWorldUpdater", app])
        info = plistlib.loads((app / "Contents/Info.plist").read_bytes())
        self.assertEqual(info["CFBundleIdentifier"], "com.crashwoc.nuworld")
        self.assertEqual(info["CFBundleShortVersionString"], package.version())
        self.assertTrue((app / "Contents/MacOS" / info["CFBundleExecutable"]).is_file())
        self.assertEqual((app / "Contents/Resources" / f"{info['CFBundleIconFile']}.icns").read_bytes()[:4], b"icns")
        for name in package.APP_NOTICES:  # the disk image carries only the app
            self.assertEqual((app / "Contents/Resources" / name).read_bytes(), (staged / name).read_bytes())

        self.assertTrue(quiet(package.archive, "b", self.root / "out", [staged]))
        with zipfile.ZipFile(self.root / "out" / "b-macos-arm64.zip") as z:
            modes = {i.filename: i.external_attr >> 16 for i in z.infolist()}
        self.assertEqual(modes["CrashWOC-NuWorld/NuWorld.app/Contents/MacOS/NuWorld"], 0o100755)
        self.assertEqual(modes["CrashWOC-NuWorld/NuWorld.app/Contents/MacOS/NuWorldUpdater"], 0o100755)
        self.assertEqual(modes["CrashWOC-NuWorld/NuWorld.app/Contents/Info.plist"], 0o100644)
        self.assertEqual(len(modes), 10)

    def test_dmg(self):
        artifact = self.root / "crashwoc-nuworld-macos-arm64.dmg"  # download-artifact's folder for the file
        artifact.mkdir()
        (artifact / artifact.name).write_bytes(b"koly")
        self.assertTrue(quiet(package.archive, "CrashWOC-NuWorld-v9.9.9", self.root / "out", [artifact]))
        name = "CrashWOC-NuWorld-v9.9.9-macos-arm64.dmg"
        self.assertEqual((self.root / "out" / name).read_bytes(), b"koly")
        self.assertEqual((self.root / "out/SHA256SUMS").read_text(), f"{hashlib.sha256(b'koly').hexdigest()}  {name}\n")

    def test_dmg_background(self):
        width, height = package.DMG_WINDOW
        half, line = package.DMG_ICON_SIZE / 2, package.DMG_TEXT_SIZE
        for x, y in package.DMG_ICONS.values():  # each icon and two lines of label in the window
            self.assertTrue(half <= x <= width - half and half <= y <= height - half - 2 * line, (x, y))
        for name, scale in (("dmg-background.png", 1), ("dmg-background@2x.png", 2)):
            png = (REPO / "assets/branding" / name).read_bytes()
            self.assertEqual(png[:8], b"\x89PNG\r\n\x1a\n")
            self.assertEqual(struct.unpack(">II", png[16:24]), (width * scale, height * scale))
            notes, at = {}, 8
            while at < len(png):
                size, kind = struct.unpack(">I4s", png[at:at + 8])
                if kind == b"tEXt":
                    key, _, value = png[at + 8:at + 8 + size].partition(b"\0")
                    notes[key.decode()] = value.decode()
                at += 12 + size
            # a new layout or generator needs a new picture: python tools/dmg_background.py
            self.assertEqual(json.loads(notes[package.DMG_DRAWN]), package.dmg_layout(), name)

    def test_macos_program(self):
        self.assertEqual(package.macho_problems(macho(["/System/Library/Frameworks/AppKit.framework/AppKit"])), [])
        self.assertIn("not an arm64", package.macho_problems(macho(cpu=0x01000007))[0])
        self.assertIn("/opt/homebrew/lib/libc++.1.dylib",
                      package.macho_problems(macho(["/opt/homebrew/lib/libc++.1.dylib"]))[0])
        self.assertIn("needs macOS 15.0", package.macho_problems(macho(minos=(15, 0)))[0])

    def test_game_data_is_refused(self):
        out = self.root / "dist"
        quiet(package.stage, self.build, "windows-x64", out, [self.runtime])
        staged = out / "crashwoc-nuworld-windows-x64"
        (staged / "SYSTEM.CNF").write_text("BOOT2 = cdrom0:\\SLES_503.86;1\n")
        self.assertFalse(quiet(package.archive, "x", self.root / "out", [staged]))
        self.assertFalse((self.root / "out" / "x-windows-x64.zip").exists())


class DenyPaths(unittest.TestCase):
    def test_paths(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "sub").mkdir()
            (root / "readme.txt").write_text("hello")
            (root / "sub" / "NuWorld").write_bytes(b"\x7fELF\x02\x01\x01" + bytes(64))
            self.assertTrue(quiet(deny_gamedata.check, deny_gamedata.files_under([tmp])))
            (root / "sub" / "SLES_503.86").write_bytes(b"\x7fELF\x01\x01\x01" + bytes(64))
            report = io.StringIO()
            with contextlib.redirect_stdout(report):
                self.assertFalse(deny_gamedata.check(deny_gamedata.files_under([tmp])))
            self.assertEqual(len(re.findall(r"SLES_503\.86: ", report.getvalue())), 2)  # name and ELF magic


if __name__ == "__main__":
    unittest.main()
