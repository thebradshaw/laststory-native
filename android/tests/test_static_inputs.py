"""Static Android input validation and build selection, without retail data or an SDK."""
from pathlib import Path
import contextlib
import os
import stat
import struct
import sys
import tempfile
import unittest
from unittest.mock import patch
import zipfile
import zlib

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import build


class StaticInputTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.archive = self.root / "Private Inputs.zip"
        self.dol = bytes(0x100) + b"synthetic"
        self.sel = bytearray(0x68) + b"test\0"
        struct.pack_into(">III", self.sel, 0x40, 0x58, 16, 0x68)

    def write_zip(self, dol_name="sys/main.dol", extra=False):
        with zipfile.ZipFile(self.archive, "w", zipfile.ZIP_DEFLATED) as z:
            z.writestr(dol_name, self.dol)
            z.writestr("files/LastWorld.sel", self.sel)
            if extra:
                z.writestr("nand/save", b"unwanted")

    def reject(self, error):
        with self.assertRaisesRegex(SystemExit, error), build.static_inputs(self.archive):
            self.fail("invalid ZIP accepted")

    def test_staged_files_are_temporary(self):
        self.write_zip()
        with patch.object(build, "USA_DOL_CRC", zlib.crc32(self.dol)), build.static_inputs(self.archive) as game:
            self.assertEqual((game / "sys/main.dol").read_bytes(), self.dol)
            self.assertEqual((game / "files/LastWorld.sel").read_bytes(), self.sel)
        self.assertFalse(game.exists())

    def test_wrong_revision_and_incomplete_files(self):
        self.write_zip()
        self.reject("Wrong main.dol revision")
        self.dol = b"short"
        self.write_zip()
        self.reject("size for sys/main.dol")

    def test_extra_entries_and_paths(self):
        self.write_zip(extra=True)
        self.reject("must contain only")
        self.write_zip("../sys/main.dol")
        self.reject("must contain only")
        link = zipfile.ZipInfo("sys/main.dol")
        link.external_attr = (stat.S_IFLNK | 0o777) << 16
        self.write_zip(link)
        self.reject("regular ZIP entry")

    def test_bad_zip_and_invalid_sel(self):
        self.archive.write_bytes(b"not a zip")
        self.reject("Cannot read")
        with patch.object(build, "USA_DOL_CRC", zlib.crc32(self.dol)):
            self.sel[-1] = 1
            self.write_zip()
            self.reject("export name")
            struct.pack_into(">I", self.sel, 0x44, 0xFFFFFFF0)
            self.write_zip()
            self.reject("export table")

    def test_rvz_inputs_use_private_temp(self):
        image = self.root / "original game.rvz"
        image.write_bytes(b"fixture")
        commands = []
        def fake(*cmd):
            commands.append(cmd)
            if cmd[0] == self.root / "host-inputs/rvz-inputs":
                self.assertEqual(cmd[1], image)
                for name, data in (("sys/main.dol", self.dol), ("files/LastWorld.sel", self.sel)):
                    path = cmd[2] / name
                    path.parent.mkdir()
                    path.write_bytes(data)
        with patch.object(build, "BUILD", self.root), patch("rvz_codecs.prepare"), \
                patch.object(build, "call", side_effect=fake), patch.object(build, "USA_DOL_CRC", zlib.crc32(self.dol)):
            with build.rvz_inputs(image, 2) as folder:
                self.assertEqual((folder / "sys/main.dol").read_bytes(), self.dol)
            self.assertFalse(folder.exists())
            self.assertEqual(len(commands), 3)
            self.assertEqual(image.read_bytes(), b"fixture")

    def test_static_combined_selection_and_no_push(self):
        ndk_file = self.root / "build/cmake/android.toolchain.cmake"
        ndk_file.parent.mkdir(parents=True)
        ndk_file.touch()
        self.write_zip()
        game = self.root / "game"
        for name, data in (("sys/main.dol", self.dol), ("files/LastWorld.sel", self.sel),
                           ("sys/boot.bin", b"SLSEXJ".ljust(0x440, b"\0")), ("sys/bi2.bin", b"test"),
                           ("sys/fst.bin", b"test"), ("sys/apploader.img", b"test")):
            path = game / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(data)
        env = {k: str(self.root) for k in ("ANDROID_NDK_HOME", "ANDROID_HOME", "JAVA_HOME")}
        for option, path in (("--game", game), ("--static-inputs", self.archive), ("--rvz", self.archive)):
            argv = ["build.py", option, str(path), "--install"]
            if option != "--rvz":
                argv.append("--portable")
            with (self.subTest(option=option), patch.dict(os.environ, env), patch.object(sys, "argv", argv),
                  patch.object(build, "BUILD", self.root), patch.object(build, "USA_DOL_CRC", zlib.crc32(self.dol)),
                  patch.object(build, "rvz_inputs", return_value=contextlib.nullcontext(game)),
                  patch.object(build, "stage"), patch.object(build, "prepare_sdl"), patch("rvz_codecs.prepare"),
                  patch.object(build, "generate", return_value="generated") as gen,
                  patch.object(build, "call") as call, patch.object(build, "package", return_value="app.apk") as pkg):
                build.main()
                self.assertIsNotNone(gen.call_args.args[0])
                self.assertEqual(pkg.call_args.args[3:], (self.root / "static-portable/arm64-v8a",
                                                          "arm64-v8a", False, True))
                commands = [c.args for c in call.call_args_list]
                cmake = next(c for c in commands if c[:2] == ("cmake", "-G"))
                for flag in ("-DTLS_PORTABLE=ON", "-DTLS_STATIC_GAME=ON", "-DTLS_PROBE=ON"):
                    self.assertIn(flag, cmake)
                self.assertFalse(any("push" in c for c in commands))
                self.assertTrue(commands[-1][-1].startswith("org.laststory.nativeport.static.portable/"))
                self.assertTrue(commands[-1][-1].endswith(".ImportActivity"))


if __name__ == "__main__":
    unittest.main()
