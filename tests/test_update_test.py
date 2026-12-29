import json
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(REPO / "tools"))
import update_test  # noqa: E402


class UpdateTest(unittest.TestCase):
    def test_raised(self):
        self.assertEqual(update_test.raised("0.12.9"), "v0.12.10")

    @unittest.skipUnless(shutil.which("openssl"), "no openssl")
    def test_release(self):
        with tempfile.TemporaryDirectory() as tmp:
            built, out = Path(tmp) / "built.apk", Path(tmp) / "out"
            built.write_bytes(b"PK new")
            key = update_test.make(built, out, "v9.9.9")
            self.assertEqual(len(bytes.fromhex(key)), 32)
            asset = json.loads((out / "latest.json").read_text())["assets"][0]
            self.assertEqual(asset, {"name": "CrashWOC-NuWorld-v9.9.9-android-arm64.apk", "size": 6})
            self.assertEqual((out / asset["name"]).read_bytes(), b"PK new")
            public = Path(tmp) / "public.der"
            public.write_bytes(bytes.fromhex("302a300506032b6570032100" + key))
            subprocess.run(["openssl", "pkeyutl", "-verify", "-pubin", "-keyform", "DER", "-inkey", public, "-rawin",
                            "-in", out / "SHA256SUMS", "-sigfile", out / "SHA256SUMS.sig"], check=True,
                           stdout=subprocess.DEVNULL)
            self.assertIn(key, update_test.commands(out, key)[-1])


if __name__ == "__main__":
    unittest.main()
