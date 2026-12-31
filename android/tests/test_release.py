"""Guard the boundary between a private translation and the hybrid build."""
import contextlib
import io
import os
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch
from xml.etree import ElementTree as ET

ROOT = Path(__file__).resolve().parents[1]
with patch.object(sys, "path", [str(ROOT), *sys.path]):
    import build
    import package_apk as apk


class ReleaseTests(unittest.TestCase):
    def test_separate_identities(self):
        static = apk.app_id(True, False)
        preview = apk.app_id(True, True, True)
        release = apk.app_id(True, True, True, True)
        self.assertEqual(static, "org.laststory.nativeport.static.portable")
        self.assertNotEqual(static, apk.app_id(True, True))
        self.assertEqual(len({static, preview, release}), 3)
        for name in [preview, release]:
            self.assertTrue(name.endswith(".portable"))
        for args in [(True, False, True), (False, True, True), (True, False, False, True)]:
            with self.assertRaises(ValueError):
                apk.app_id(*args)

    def test_reject_inputs(self):
        for flags in [["--game", "game"], ["--rvz", "input.rvz"], ["--static-inputs", "inputs.zip"], ["--sys", "sys"],
                      ["--host-test"], ["--abi", "x86_64"], ["--release"]]:
            with self.subTest(flags=flags), patch.object(sys, "argv", ["build.py", "--public", *flags]), \
                    patch.dict(os.environ, {}, clear=True), contextlib.redirect_stderr(io.StringIO()), \
                    self.assertRaises(SystemExit) as error:
                build.main()
            self.assertEqual(error.exception.code, 2)
        with patch.object(sys, "argv", ["build.py", "--portable", "--release"]), \
                contextlib.redirect_stderr(io.StringIO()), self.assertRaises(SystemExit):
            build.main()

    def test_signing(self):
        with tempfile.TemporaryDirectory() as td, patch.dict(os.environ, {
                "TLS_KEYSTORE": str(ROOT / "README.md"), "TLS_KEY_ALIAS": "example",
                "TLS_STORE_PASS": "private-test-value", "TLS_KEY_PASS": "test-value-only"}):
            with self.assertRaises(ValueError):
                apk.release_signing()
            key = Path(td) / "outside.jks"
            key.touch()
            os.environ["TLS_KEYSTORE"] = str(key)
            args = apk.release_signing()
            self.assertIn("env:TLS_STORE_PASS", args)
            self.assertIn("env:TLS_KEY_PASS", args)
            self.assertNotIn(os.environ["TLS_KEY_PASS"], args)
            self.assertNotIn(os.environ["TLS_STORE_PASS"], args)

    def test_manifest_and_edition(self):
        ns = "{http://schemas.android.com/apk/res/android}"
        manifest = ET.parse(ROOT / "PortableManifest.xml")
        app = manifest.find("application")
        self.assertEqual(app.get(ns + "icon"), "@mipmap/ic_launcher")
        self.assertEqual(app.get(ns + "roundIcon"), "@mipmap/ic_launcher")
        self.assertEqual(app.get(ns + "allowBackup"), "false")
        self.assertEqual([a.get(ns + "name") for a in app.findall("activity")
                          if a.get(ns + "exported") == "true"], [apk.PACKAGE + ".ImportActivity"])
        self.assertEqual([p.get(ns + "name") for p in manifest.findall("uses-permission")],
                         ["android.permission.VIBRATE"])
        version = manifest.getroot().get(ns + "versionName")
        self.assertIn('VERSION = "' + version + '"', (ROOT / "java/ImportActivity.java").read_text())
        self.assertIn('Android ' + version + ':', (ROOT / "native/entry.cpp").read_text())
        for level in [26, 33]:
            xml = ET.parse(ROOT / f"res/mipmap-anydpi-v{level}/ic_launcher.xml")
            self.assertEqual(xml.getroot().tag, "adaptive-icon")
            self.assertIsNotNone(xml.find("foreground"))
            if level == 33:
                self.assertIsNotNone(xml.find("monochrome"))
