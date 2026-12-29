import argparse
import contextlib
import io
import shlex
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

REPO = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(REPO / "tools"))
import determinism  # noqa: E402

APP = "com.crashwoc.nuworld.dev"
HOME = f"/data/data/{APP}/determinism"


class FakePhone:
    def __init__(self, lines, code=0, disc=True):
        self.lines, self.code, self.disc = lines, code, disc
        self.commands, self.started, self.pads = [], [], []
        self.files = {f"{HOME}/hash.txt": b"# head\n" + b"0 0 old\n" * 5}
        self.alive = 0

    def __call__(self, command, data=None):
        words = shlex.split(command)
        self.commands.append(command)
        if words[0] == "run-as":
            return self.shell(words[4], data)
        if words[:2] == ["am", "start"]:
            args = words[words.index("--esa") + 2].split(",")
            self.started.append(args)
            hashes = b"".join(b"%d %d aa\n" % (i, i) for i in range(self.lines))
            log = b"why it failed\n[00:01.000] main    app    exit code %d\n" % self.code
            self.files[args[args.index("--state-hash") + 1]] = b"# head\n" + hashes
            self.files[args[args.index("--log-file") + 1]] = log
            self.alive = 2
        if words[0] == "pidof":
            self.alive -= 1
            return b"4711\n" if self.alive >= 0 else b""
        if words[0] == "dumpsys":
            return b"  Package\n    versionName=0.8.0 BETA\n"
        return b""

    def shell(self, command, data):
        if data is not None:
            self.pads.append((command, data))
        if command.endswith("echo ready"):
            return b"ready\n" if self.disc else b""
        words = shlex.split(command)
        if words[0] == "rm":
            for name in words[1:]:
                self.files.pop(name, None)
        return self.files.get(words[1], b"") if words[0] == "cat" else b""


class PhoneRun(unittest.TestCase):
    def run_levels(self, phone, levels, **more):
        args = argparse.Namespace(levels=levels, list=None, profiles="nhanced", vblanks=5, j=4, quiet=False)
        vars(args).update(more)
        report = io.StringIO()
        with tempfile.TemporaryDirectory() as tmp, mock.patch.object(determinism, "adb", phone), \
                mock.patch.object(determinism.time, "sleep"), contextlib.redirect_stdout(report):
            failed = determinism.run(f"adb:{APP}", "files", Path(tmp), args)
            info = (Path(tmp) / "info.txt").read_text()
            self.logs = {path.stem: path.read_text() for path in Path(tmp).glob("*/*.log")}
        return failed, report.getvalue(), info

    def test_the_game_gets_the_same_arguments_as_on_a_pc(self):
        phone, seen = FakePhone(5), []
        failed, report, info = self.run_levels(phone, ["hub", "snow"])
        self.assertEqual(failed, 0, report)
        self.assertIn("0.8.0 BETA", info)
        self.assertEqual(self.logs, {})

        def played(command, **_):
            seen.append(command[1:])
            return mock.Mock(returncode=1, stderr="", stdout="")

        with tempfile.TemporaryDirectory() as tmp, mock.patch.object(determinism.subprocess, "run", played):
            for level in ("hub", "snow"):
                determinism.play("NuWorld", HOME, Path(tmp), "nhanced", (level, "auto", 5))
        for pc, args in zip(seen, phone.started, strict=True):
            at = args.index("--log-file")
            self.assertEqual(args[at + 1], f"{HOME}/run.log")
            del args[at:at + 2]
            pc[pc.index("--state-hash") + 1] = f"{HOME}/hash.txt"
            self.assertEqual(args, pc)

    def test_the_saves_stay_apart_and_the_disc_is_linked(self):
        phone = FakePhone(5)
        self.run_levels(phone, ["hub"])
        self.assertIn(f"ln -s /data/data/{APP}/files/disc {HOME}/disc", phone.commands[0])

    def test_a_short_run_fails_and_shows_the_log(self):
        failed, report, _ = self.run_levels(FakePhone(3), ["hub"])
        self.assertEqual(failed, 1)
        self.assertIn("3 of 5 vblanks", report)
        self.assertIn("why it failed", report)
        self.assertIn("why it failed", self.logs["hub"])

    def test_a_full_run_that_ends_with_an_error_fails(self):
        failed, report, _ = self.run_levels(FakePhone(5, code=1), ["hub"])
        self.assertEqual(failed, 1)
        self.assertIn("exit 1", report)

    def test_the_last_run_is_not_taken_for_this_one(self):
        class Stuck(FakePhone):
            def __call__(self, command, data=None):
                return b"" if command.startswith("am start") else super().__call__(command, data)

        failed, report, _ = self.run_levels(Stuck(5), ["hub"])
        self.assertEqual(failed, 1)
        self.assertIn("0 of 5 vblanks", report)

    def test_a_pad_script_is_copied_to_the_phone(self):
        with tempfile.TemporaryDirectory() as tmp:
            script = Path(tmp) / "pad.txt"
            script.write_bytes(b"0 cross\n")
            cases = Path(tmp) / "list.txt"
            cases.write_text(f"hub {script}\n")
            phone = FakePhone(5)
            failed, report, _ = self.run_levels(phone, [], list=str(cases))
        self.assertEqual(failed, 0, report)
        self.assertEqual(phone.pads, [(f"cat > {HOME}/pad.txt", b"0 cross\n")])
        self.assertIn(f"{HOME}/pad.txt", phone.started[0])

    def test_no_disc_on_the_phone(self):
        with self.assertRaises(SystemExit):
            self.run_levels(FakePhone(5, disc=False), ["hub"])


if __name__ == "__main__":
    unittest.main()
