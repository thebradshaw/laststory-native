"""Disc-free build tests. Run python3 -m unittest discover -s android/tests."""
from pathlib import Path
import struct
import shutil
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import build


class AndroidBuildTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.game = self.root / "test extraction"
        for name in ("sys/main.dol", "sys/fst.bin", "sys/bi2.bin", "sys/apploader.img", "files/LastWorld.sel"):
            path = self.game / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(b"test")
        self.boot = self.game / "sys/boot.bin"
        self.boot.write_bytes(b"SLSEXJ".ljust(0x440, b"\0"))

    def test_missing_extraction(self):
        with self.assertRaisesRegex(SystemExit, "Missing sys/main.dol"):
            build.validate_game(self.root / "missing")

    def test_wrong_region(self):
        self.boot.write_bytes(b"SLSP01".ljust(0x440, b"\0"))
        with self.assertRaisesRegex(SystemExit, "USA release"):
            build.validate_game(self.game)

    def test_wrong_revision(self):
        with self.assertRaisesRegex(SystemExit, "revision"):
            build.validate_game(self.game)

    def test_device_copy_uses_only_relevant_files(self):
        with patch.object(build, "call") as adb:
            build.deploy(self.root, "local.apk", self.game, None)
        args = [list(map(str, call.args)) for call in adb.call_args_list]
        self.assertEqual(args[0][1:], ["install", "-r", "local.apk"])
        synced = [a[3] for a in args if a[1:3] == ["push", "--sync"]]
        self.assertEqual(synced, [str(self.game / "sys"), str(self.game / "files")])
        self.assertFalse(any("nand" in arg for command in args for arg in command))
        self.assertEqual(args[-1][-1], "org.laststory.nativeport/org.laststory.nativeport.MainActivity")

    def test_probe_never_pushes_data(self):
        with patch.object(build, "call") as adb:
            build.deploy(self.root, "probe.apk", None, None)
        self.assertEqual(adb.call_count, 2)
        self.assertEqual(adb.call_args.args[-1], "org.laststory.nativeport.probe/org.laststory.nativeport.MainActivity")

    def test_portable_starts_at_importer(self):
        with patch.object(build, "call") as adb:
            build.deploy(self.root, "portable.apk", None, None, True)
        self.assertEqual(adb.call_count, 2)
        self.assertEqual(adb.call_args.args[-1],
                         "org.laststory.nativeport.portable/org.laststory.nativeport.ImportActivity")

    @unittest.skipUnless(shutil.which("javac") and shutil.which("java"), "JDK needed for file table checks")
    def test_extracted_files(self):
        subprocess.run(["javac", "-d", self.root, build.HERE / "java/GameFiles.java",
                        build.HERE / "tests/GameFilesTest.java"], check=True)
        subprocess.run(["java", "-cp", self.root, "org.laststory.nativeport.GameFilesTest", self.game], check=True)

    @unittest.skipUnless(shutil.which("javac") and shutil.which("java"), "JDK needed for touch checks")
    def test_touch_layout_and_input(self):
        subprocess.run(["javac", "-d", self.root, build.HERE / "java/TouchPad.java",
                        build.HERE / "tests/TouchPadTest.java"], check=True)
        subprocess.run(["java", "-cp", self.root, "org.laststory.nativeport.TouchPadTest"], check=True)

    def test_synthetic_translation(self):
        with patch.object(build, "BUILD", self.root), patch.object(build, "STAGE", build.ROOT):
            generated = build.generate(None, None, "test")
        self.assertIn("unsupported      none", (generated / "report.txt").read_text())
        self.assertIn("f_80004000", (generated / "table.cpp").read_text())
        dol = (generated.parent / "test.dol").read_bytes()
        self.assertEqual(struct.unpack_from(">I", dol, 0x90)[0], 16)


if __name__ == "__main__":
    unittest.main()
