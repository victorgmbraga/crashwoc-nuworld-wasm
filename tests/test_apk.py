import fnmatch
import re
import sys
import tempfile
import unittest
import xml.etree.ElementTree as ET
from pathlib import Path
from unittest import mock

REPO = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(REPO / "tools"))
import apk  # noqa: E402
import package  # noqa: E402

NAME = "{http://schemas.android.com/apk/res/android}"


class Apk(unittest.TestCase):
    def test_version_codes_rise(self):
        order = [("0.8.0", 1), ("0.8.0", 98), ("0.8.0", 99), ("0.8.1", 1), ("0.9.0", 1), ("0.10.0", 1), ("1.0.0", 1),
                 ("1.0.0.7", 2), ("2.0", 1)]
        codes = [apk.version_code(*step) for step in order]
        self.assertEqual(codes, sorted(set(codes)))
        self.assertEqual(apk.version_code("1.2.3", 4), 1020304)

    def test_version_codes_that_would_overlap_fail(self):
        for version, build in (("0.100.0", 1), ("0.0.100", 1), ("0.8.0", 0), ("0.8.0", 100)):
            with self.assertRaises(ValueError):
                apk.version_code(version, build)

    def test_the_version_in_cmake_has_a_code(self):
        self.assertGreater(apk.version_code(package.version(), 1), 0)

    def test_provider_is_the_test_builds_own(self):
        for text, package_name in (((REPO / "android/AndroidManifest.xml").read_text(encoding="utf-8"), apk.APP_ID),
                                   (apk.dev_manifest(), apk.APP_ID + apk.DEV)):
            provider = ET.fromstring(text).find("application/provider")
            self.assertEqual(provider.get(NAME + "authorities"), package_name + ".documents")
            self.assertEqual(provider.get(NAME + "permission"), "android.permission.MANAGE_DOCUMENTS")
        source = (REPO / "android/src/com/crashwoc/nuworld/NuWorldDocuments.java").read_text(encoding="utf-8")
        paths = (REPO / "src/platform/paths.h").read_text(encoding="utf-8")
        shown = re.search(r"SHOWN =\s+Arrays.asList\(([^)]*)\)", source).group(1)
        names = dict(re.findall(r'#define NW_PATHS_(\w+) "([^"]*)"', paths))
        self.assertEqual({"saves" if name == "SAVES" else name.strip('"') for name in shown.split(", ")},
                         {names[key] for key in ("SAVES", "SETTINGS", "LOG", "LOG_PREVIOUS", "CRASHES")})

    def test_update_file_is_the_test_builds_own(self):
        for text, package_name in (((REPO / "android/AndroidManifest.xml").read_text(encoding="utf-8"), apk.APP_ID),
                                   (apk.dev_manifest(), apk.APP_ID + apk.DEV)):
            provider = ET.fromstring(text).findall("application/provider")[1]
            self.assertEqual(provider.get(NAME + "authorities"), package_name + ".update")
            self.assertEqual(provider.get(NAME + "exported"), "false")
        java = (REPO / "android/src/com/crashwoc/nuworld/NuWorldUpdateFile.java").read_text(encoding="utf-8")
        name = re.search(r'NAME = "([^"]*)"', java).group(1)
        header = (REPO / "src/updater/appupdate.h").read_text(encoding="utf-8")
        self.assertIn(f'#define NW_APPUPDATE_FILE "{name}"', header)
        folder = re.search(r'"(\w+/)" \+ NAME', java).group(1)
        self.assertIn(f'"%s/{folder}"', (REPO / "src/platform/androidupdate.c").read_text(encoding="utf-8"))

    def test_test_builds_do_not_ask_github(self):
        java = (REPO / "android/src/com/crashwoc/nuworld/NuWorldActivity.java").read_text(encoding="utf-8")
        body = re.search(r"String\[\] updates\(\) \{\s*(.*?)\s*\}", java, re.S).group(1)
        self.assertEqual(body, 'return debuggable() ? getIntent().getStringArrayExtra("updates") : new String[0];')

    def test_lower_screen(self):
        activity = (REPO / "android/src/com/crashwoc/nuworld/NuWorldActivity.java").read_text(encoding="utf-8")
        self.assertIn('lower.start(debuggable() && getIntent().getBooleanExtra("lower", false));', activity)
        self.assertRegex(activity, r"void onStop\(\) \{\s*lower\.stop\(\);")
        self.assertRegex(activity, r"super\.onConfigurationChanged\(now\);\s*lower\.run\(\);")
        java = (REPO / "android/src/com/crashwoc/nuworld/NuWorldLower.java").read_text(encoding="utf-8")
        self.assertIn("LayoutParams.FLAG_NOT_FOCUSABLE", java)
        native = re.search(r"static native void (\w+)\(Surface surface, int width, int height\);", java).group(1)
        self.assertIn(f"Java_com_crashwoc_nuworld_NuWorldLower_{native}(JNIEnv *env, jclass cls, jobject surface,",
                      (REPO / "src/platform/androidlower.c").read_text(encoding="utf-8"))

    def test_update_questions_have_answers(self):
        java = (REPO / "android/src/com/crashwoc/nuworld/NuWorldActivity.java").read_text(encoding="utf-8")
        asked = re.findall(r'nw_android_ask\("(\w+)"\)',
                           (REPO / "src/platform/androidupdate.c").read_text(encoding="utf-8"))
        self.assertEqual(sorted(asked), ["install", "trust", "trusted"])
        for name in asked:
            self.assertRegex(java, rf"\n    boolean {name}\(\) \{{")

    def test_certificate(self):
        line = "V3 Signer (minSdkVersion=29, maxSdkVersion=2147483647): certificate SHA-256 digest: "
        self.assertEqual(apk.certificate(line + "ab" * 32 + "\nSigner #1 certificate SHA-1 digest: 12\n"), "ab" * 32)
        for text in ("", f"{line}{'ab' * 32}\n{line}{'cd' * 32}\n"):
            with self.assertRaises(ValueError):
                apk.certificate(text)

    def test_sign_keeps_only_the_pinned_key(self):
        with tempfile.TemporaryDirectory() as tmp:
            out, cert = Path(tmp) / "sub/out.apk", Path(tmp) / "cert"

            def run(name, *args, **how):
                if args[0] == "sign":
                    out.write_bytes(b"apk")
                return mock.Mock(stdout=f"certificate SHA-256 digest: {'ab' * 32}\n")
            with mock.patch.object(apk, "run", run), mock.patch.object(apk, "CERT", cert):
                for pinned in (None, "cd" * 32):
                    if pinned:
                        cert.write_text(pinned)
                    with self.assertRaisesRegex(ValueError, "ab" * 32):
                        apk.sign(Path("in.apk"), Path("key"), out)
                    self.assertFalse(out.exists())
                cert.write_text(":".join(["AB"] * 32) + "\n")
                self.assertEqual(apk.sign(Path("in.apk"), Path("key"), out), out)

    @unittest.skipUnless((REPO / ".github/workflows/release.yml").is_file(), "this fork makes no releases")
    def test_release_signs_the_apk_before_the_sums(self):
        text = (REPO / ".github/workflows/release.yml").read_text(encoding="utf-8")
        steps = [text.index(step) for step in ("tools/apk.py sign", "tools/package.py archive",
                                               "-out out/SHA256SUMS.sig")]
        self.assertEqual(steps, sorted(steps))
        signed = re.search(r"tools/apk\.py sign \S+ \S+ \\\s+(\S+)", text).group(1)
        self.assertTrue(fnmatch.fnmatch(signed, re.search(r"package\.py archive .* (\S+)$", text, re.M).group(1)))

    def test_manifest(self):
        root = ET.parse(REPO / "android/AndroidManifest.xml").getroot()
        activity = root.find("application/activity")
        self.assertEqual(root.get("package"), apk.APP_ID)
        self.assertTrue(activity.get(NAME + "name").startswith(apk.APP_ID + "."))
        source = "android/src/" + activity.get(NAME + "name").replace(".", "/") + ".java"
        self.assertTrue((REPO / source).is_file())
        changes = ET.parse(REPO / "android/res/values/integers.xml").getroot().find("integer")
        self.assertEqual(activity.get(NAME + "configChanges"), "@integer/" + changes.get("name"))
        self.assertEqual(changes.text, "-1")
        features = {f.get(NAME + "name") or "gl": f.get(NAME + "required") for f in root.findall("uses-feature")}
        self.assertEqual({name for name, required in features.items() if required == "true"}, {"gl"})


if __name__ == "__main__":
    unittest.main()
