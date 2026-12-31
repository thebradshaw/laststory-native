"""Exercise the Android static hook pass with a synthetic DOL and WiiKit."""
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "android"))
import static_symbols as symbols


BASE, READ_A, READ_B = 0x80046200, symbols.READ_A, symbols.READ_B
REGISTRAR, AUDIO, DVD = BASE + 0x140, BASE + 0x148, BASE + 0x150


def call(pc, target):
    return 0x48000001 | ((target - pc) & 0x03fffffc)


class StaticSymbolsTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.dol = self.root / "test.dol"
        self.tsv = self.root / "names.tsv"
        self.names = {name: BASE + i * 4 for i, name in enumerate(sorted(symbols.REQUIRED))}
        self.names.update(DiscRead_Done=0x80046398, DiscWait_Turn=0x80046228)
        self.data = bytearray(0x100) + bytearray.fromhex("4e800020") * 256  # blr
        for i, addr in enumerate((BASE, READ_A)):
            for p, value in [(0, 0x100 + i * 0x200), (0x48, addr), (0x90, 0x200)]:
                struct.pack_into(">I", self.data, p + i * 4, value)
        struct.pack_into(">I", self.data, 0xe0, BASE)
        self.irq(0x80, 24, self.names["__VIRetraceHandler"])
        self.irq(0xa0, 5, AUDIO)
        for addr in (READ_A, READ_B):
            self.read(addr, DVD)

    def irq(self, pos, number, handler, target=REGISTRAR):
        struct.pack_into(">4I", self.data, 0x100 + pos, 0x38600000 | number,
                         0x3c800000 | handler >> 16, 0x60840000 | (handler & 0xffff),
                         call(BASE + pos + 12, target))

    def read(self, addr, target):
        # lis r5,0x8004 / addi r7,r5,0x6398 / bl target
        struct.pack_into(">3I", self.data, 0x300 + addr - READ_A,
                         0x3ca08004, 0x38e56398, call(addr + 8, target))

    def complete(self):
        self.dol.write_bytes(self.data)
        self.tsv.write_text("addr\tname\tsource\n" + "".join(
            f"{addr:08X}\t{name}\tmanual\n" for name, addr in self.names.items()))
        symbols.complete(self.dol, self.tsv)
        return {name: int(addr, 16) for addr, name, _ in
                (line.split("\t") for line in self.tsv.read_text().splitlines()[1:])}

    def test_generated_hooks(self):
        self.assertEqual(self.complete(), {**self.names, "__AIDHandler": AUDIO, "DVDReadAsync": DVD})
        subprocess.run([sys.executable, "-B", "-m", "wiikit.recomp", self.dol, "--out", self.root,
                        "--symbols", self.tsv, "--hooks", "tools/tls-hooks.txt"],
                       cwd=ROOT, check=True, stdout=subprocess.DEVNULL)
        generated = self.root / "hooks.cpp"
        symbols.verify(generated)
        original = generated.read_text()
        for name in symbols.DISC | symbols.REQUIRED:
            with self.subTest(omitted=name):
                generated.write_text(original.replace(f'{{"{name}",', f'{{"other_{name}",'))
                with self.assertRaisesRegex(SystemExit, name):
                    symbols.verify(generated)

    def test_different_read_targets_and_ambiguous_audio(self):
        self.read(READ_B, DVD + 4)
        self.irq(0xc0, 5, AUDIO + 4)
        names = self.complete()
        self.assertFalse(names.keys() & symbols.DISC)
        self.assertEqual(names["guest_DiscRead_Done"], self.names["DiscRead_Done"])
        self.assertNotIn("__AIDHandler", names)

    def test_wrong_registrar_and_clobbered_callback(self):
        self.irq(0xa0, 5, AUDIO, REGISTRAR + 4)
        struct.pack_into(">2I", self.data, 0x308, 0x80e30000, call(READ_A + 12, DVD))  # lwz r7,0(r3)
        names = self.complete()
        self.assertFalse(names.keys() & symbols.DISC)
        self.assertNotIn("__AIDHandler", names)

    def test_prior_names_win(self):
        self.names.update({"__AIDHandler": AUDIO + 4, "already_named": DVD})
        names = self.complete()
        self.assertEqual(names["__AIDHandler"], AUDIO + 4)
        self.assertEqual(names["already_named"], DVD)
        self.assertFalse(names.keys() & symbols.DISC)

    def test_out_of_range(self):
        self.irq(0xa0, 5, BASE + 0x300)
        for addr in (READ_A, READ_B):
            self.read(addr, READ_A + 0x200)
        names = self.complete()
        self.assertFalse(names.keys() & symbols.DISC)
        self.assertNotIn("__AIDHandler", names)

    def test_truncated_section(self):
        self.data.pop()
        with self.assertRaisesRegex(ValueError, "DOL text"):
            self.complete()
