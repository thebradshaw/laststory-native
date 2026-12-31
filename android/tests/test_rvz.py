"""Synthetic Wii RVZ fixtures and importer checks. No retail data required.

Set TLS_RVZ_TEST to the native test executable to exercise extraction.
The standalone host CTest suite also sets TLS_RVZ_INPUTS and TLS_RVZ_INPUTS_TEST.
Run this script with --fixture PATH to make a small Zstandard test image.
"""
import bz2
import ctypes as ct
import ctypes.util
import hashlib
import lzma
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest
import zlib


SECTOR, PAYLOAD, CHUNK = 0x8000, 0x7c00, 0x10000
DATA, DATA_OFF = 0x80000, 0x20000
CODECS = (0, 2, 3, 4, 5)


def encoder(codec, omit_size=False):
    if codec == 0:
        return bytes, b""
    if codec == 2:
        return bz2.compress, b""
    if codec in (3, 4):
        filt = {"id": lzma.FILTER_LZMA1 if codec == 3 else lzma.FILTER_LZMA2, "dict_size": 1 << 18}
        return (lambda raw: lzma.compress(raw, format=lzma.FORMAT_RAW, filters=[filt]),
                lzma._encode_filter_properties(filt))
    if codec != 5:
        raise ValueError("unknown fixture codec")
    lib = ct.CDLL(ct.util.find_library("zstd") or "libzstd.so.1")
    lib.ZSTD_compressBound.argtypes = [ct.c_size_t]
    lib.ZSTD_compressBound.restype = ct.c_size_t
    lib.ZSTD_compress.argtypes = [ct.c_void_p, ct.c_size_t, ct.c_void_p, ct.c_size_t, ct.c_int]
    lib.ZSTD_compress.restype = ct.c_size_t

    def compress(raw):
        output = ct.create_string_buffer(lib.ZSTD_compressBound(len(raw)))
        if omit_size:
            # Some RVZ writers use streaming frames with no output size.
            lib.ZSTD_createCCtx.restype = ct.c_void_p
            lib.ZSTD_compress2.argtypes = [ct.c_void_p, ct.c_void_p, ct.c_size_t, ct.c_void_p, ct.c_size_t]
            lib.ZSTD_compress2.restype = ct.c_size_t
            context = ct.c_void_p(lib.ZSTD_createCCtx())
            try:
                if not context or lib.ZSTD_CCtx_setParameter(context, 200, 0) != 0:  # ZSTD_c_contentSizeFlag
                    raise ValueError("cannot configure Zstandard")
                size = lib.ZSTD_compress2(context, output, len(output), bytes(raw), len(raw))
            finally:
                lib.ZSTD_freeCCtx(context)
        else:
            size = lib.ZSTD_compress(output, len(output), bytes(raw), len(raw), 3)
        if size > len(output):
            raise ValueError("fixture compression failed")
        return output.raw[:size]
    return compress, b""


def words(*args):
    return struct.pack(">" + "I" * len(args), *args)


def fixture(codec=5, fault=None, chunk=CHUNK, omit_size=False):
    """Return an RVZ and the files expected in an otherwise empty staging dir."""
    compress, props = encoder(codec, omit_size)
    outer = bytearray(0x100)
    outer[:6] = b"SLSP01" if fault == "outer" else b"SLSEXJ"
    outer[0x18:0x1c] = words(0x5d1c9ea3)
    outer[0x20:0x28] = b"RVZ TEST"
    # Raw data spans the two partition headers, but not either payload.
    raw = bytearray(DATA + DATA_OFF)
    raw[:0x100] = outer
    raw[0x40000:0x40008] = words(2, 0x40020 >> 2)
    raw[0x40020:0x40030] = words(0x50000 >> 2, 1, DATA >> 2, int(fault == "no_data"))
    raw[0x4e000:0x4e004] = words(1)
    for part, sectors in ((0x50000, 1), (DATA, 7)):
        raw[part+0x2a4:part+0x2ac] = words(0x208, 0x2c0 >> 2)
        raw[part+0x2b8:part+0x2c0] = words(DATA_OFF >> 2, sectors * SECTOR >> 2)
        raw[part+0x1dc:part+0x1e4] = b"TESTDATA" if part == DATA else b"NOTADATA"
        raw[part+0x2c0+0x18c:part+0x2c0+0x194] = raw[part+0x1dc:part+0x1e4]

    # A two-instruction executable, with its first word at a sector boundary.
    dol = bytearray(0x108)
    for at, value in ((0, 0x100), (0x48, 0x80004000), (0x90, 8), (0xe0, 0x80004000)):
        dol[at:at+4] = words(value)
    dol[0x100:] = words(0x38600001, 0x4e800020)
    boot = bytearray(0x440)
    boot[:0x100] = outer
    if fault == "inner":
        boot[:6] = b"SLSP01"
    bi2 = b"Fixture".ljust(8192, b"\0")
    app = bytearray(0x50)
    app[0x14:0x1c] = words(0x20, 0x10)
    sel = b"TEST".ljust(4 if fault == "short_sel" else 128, b"\0")
    # The middle two sectors of this file belong to a sparse group.
    multi = bytes([43]) * (PAYLOAD - 96) + bytes(2 * PAYLOAD) + bytes([87]) * 2048
    # Window of the packed filler stream, calculated independently with
    # WiiKit's LaggedFibonacci for the seed and group offset below.
    sample = bytes.fromhex("542180a7a42a6b27a2bc736bb2bc4cf5616792ed2d4aa4192967e33e5294b5d6")
    dol_at, fst_at = PAYLOAD - 0x100, 2 * PAYLOAD - 32
    sel_at, sample_at, multi_at = 0x9000, 2 * PAYLOAD + 0x800, 3 * PAYLOAD + 96
    names = bytearray()

    def name(s):
        index = len(names)
        names.extend(s.encode("ascii") + b"\0")
        return index

    folder = ".." if fault == "traversal" else "Data"
    records = [words(1 << 24, 0, 6),
               words(name("LastWorld.sel"), sel_at >> 2, len(sel)),
               words(1 << 24 | name(folder), 0, 9 if fault == "directory" else 5),
               words(name("sample.bin"), sample_at >> 2, len(sample)),
               words(name("multi.bin"), multi_at >> 2, 0xffffffff if fault == "range" else len(multi)),
               words(name("LastWorld.sel" if fault == "duplicate" else "empty"), 0x3000, 0)]
    fst = b"".join(records) + names
    fst += bytes(-len(fst) % 4)
    boot[0x420:0x430] = words(dol_at >> 2, fst_at >> 2, len(fst) >> 2, len(fst) >> 2)
    files = {"disc/header.bin": outer, "disc/region.bin": raw[0x4e000:0x4e020],
             "ticket.bin": raw[DATA:DATA+0x2a4], "tmd.bin": raw[DATA+0x2c0:DATA+0x4c8],
             "sys/boot.bin": boot, "sys/bi2.bin": bi2, "sys/apploader.img": app,
             "sys/main.dol": dol, "sys/fst.bin": fst, "files/LastWorld.sel": sel,
             "files/Data/sample.bin": sample, "files/Data/multi.bin": multi, "files/empty": b""}
    payload = bytearray(7 * PAYLOAD)
    for pos, buf in [(0, boot), (0x440, bi2), (0x2440, app), (dol_at, dol),
                     (fst_at, fst), (sel_at, sel), (multi_at, multi)]:
        payload[pos:pos+len(buf)] = buf

    image = bytearray(0x48 + 0xdc)
    groups = []

    def append(buf):
        image.extend(bytes(-len(image) % 4))
        offset = len(image)
        image.extend(buf)
        return offset

    def group(buf, *, partition=False, packed=False, plain=False):
        if not any(buf):
            groups.append(words(0, 0, 0))
            return
        compressed = codec != 0 and not plain
        extra = b""
        if partition:
            extra = b"\0\0" if not packed else b"\0\1" + bytes(22)
            extra += bytes(2 * (max(1, chunk // 0x200000) - 1))
            if not compressed:
                extra += bytes(-len(extra) % 4)
        if packed:
            # One literal, one non-zero filler stream, then another literal.
            run = 0xffffffff if fault == "run" else 0x80002000
            buf = words(0x80) + buf[:0x80] + words(run) + bytes(range(68)) + words(len(buf)-0x2080) + buf[0x2080:]
        data = compress(extra + buf) if compressed else extra + buf
        groups.append(words(append(data) >> 2, len(data) | (int(compressed) << 31), len(buf) if packed else 0))

    raw_entries = []
    for start, end in [(0x80, 0x70000), (0x78000, DATA + DATA_OFF)]:
        index = len(groups)
        for pos in range(start - start % SECTOR, end, chunk):
            group(raw[pos:min(pos + chunk, end)])
        raw_entries.append(struct.pack(">QQII", start, end-start, index, len(groups)-index))
    update = len(groups)
    group(b"UPDATE".ljust(PAYLOAD, b"\0"), partition=True)
    first = len(groups)
    per = chunk // SECTOR
    for start, end in [(0, 2), (2, 7)]:
        for i in range(start, end, per):
            group(payload[i * PAYLOAD:min(i + per, end) * PAYLOAD],
                  partition=True, packed=i == 2, plain=i == 6)
    head_count = (2 + per - 1) // per
    sector = (DATA + DATA_OFF) // SECTOR
    partitions = (bytes(16) + words(0x70000 // SECTOR, 1, update, 1) + bytes(16) +
                  bytes(16) + words(sector, 2, first, head_count, sector + 2, 5, first + head_count, (5 + per - 1) // per))
    disc = bytearray(0xdc)
    disc[:16] = words(2, codec, 3, chunk)
    disc[16:0x90] = outer[:0x80]
    disc[0x90:0xa0] = struct.pack(">IIQ", 2, 48, append(partitions))
    disc[0xa0:0xb4] = hashlib.sha1(partitions).digest()
    for offset, table in [(0xb4, raw_entries), (0xc4, groups)]:
        data = compress(b"".join(table))
        disc[offset:offset+16] = struct.pack(">IQI", len(table), append(data), len(data))
    disc[0xd4] = len(props)
    disc[0xd5:0xd5+len(props)] = props
    image[0x48:0x124] = disc
    image[:16] = b"RVZ\x01" + words(0x01000000, 0x00030000, len(disc))
    image[16:36] = hashlib.sha1(disc).digest()
    image[36:52] = struct.pack(">QQ", (sector + 7) * SECTOR, len(image))
    image[52:72] = hashlib.sha1(image[:52]).digest()
    return image, files


@unittest.skipUnless(os.environ.get("TLS_RVZ_TEST"), "Set TLS_RVZ_TEST to the native RVZ test runner")
class ImportImages(unittest.TestCase):
    def exercise(self, codec=0, fault=None, *, cancel=False, bad_crc=False, sparse=False, **kwargs):
        data, expected = fixture(codec, fault, **kwargs)
        with tempfile.TemporaryDirectory() as tmp:
            src = Path(tmp) / "Synthetic Wii image.rvz"
            root = Path(tmp) / "staging"
            root.mkdir()
            if fault == "truncated":
                data = data[:-5]
            elif fault == "magic":
                data[:4] = b"XXXX"
            elif fault == "missing_table":
                data[0x48+0xc8:0x48+0xd0] = b"\xff" * 8
            if sparse:
                # A sparse file checks the 64-bit RVZ offsets used by large
                # dual-layer discs without allocating a multi-gigabyte fixture.
                group_at, size = struct.unpack_from(">QI", data, 0x48+0xc8)
                large = (1 << 32) + 0x140
                data[0x48+0xc8:0x48+0xd0] = struct.pack(">Q", large)
                data[16:36] = hashlib.sha1(data[0x48:0x124]).digest()
                data[44:52] = struct.pack(">Q", large + size)
                data[52:72] = hashlib.sha1(data[:52]).digest()
                with src.open("wb") as f:
                    f.write(data[:group_at])
                    f.seek(large)
                    f.write(data[group_at:group_at+size])
            else:
                src.write_bytes(data)
            crc = zlib.crc32(expected["sys/main.dol"])
            args = [os.environ["TLS_RVZ_TEST"], src, root, f"{crc ^ int(bad_crc):08x}"]
            if cancel:
                args.append("1")
            result = subprocess.run(args, capture_output=True, text=True, timeout=10)
            details = result.stdout + result.stderr
            self.assertGreaterEqual(result.returncode, 0, f"crash: {details}")
            self.assertEqual({item.name for item in root.parent.iterdir()}, {src.name, root.name})
            if fault or cancel or bad_crc:
                self.assertNotEqual(result.returncode, 0, f"unexpected success: {details}")
                return
            self.assertEqual(result.returncode, 0, details)
            for name, payload in expected.items():
                self.assertEqual((root / name).read_bytes(), payload, name)

    def test_uncompressed(self):
        self.exercise()

    def test_zstd(self):
        self.exercise(5)

    def test_zstd_streaming(self):
        for chunk in (SECTOR, 0x20000, 0x200000, 0x400000):
            with self.subTest(chunk=chunk):
                self.exercise(5, chunk=chunk, omit_size=True)

    def test_bzip2(self):
        self.exercise(2)

    def test_lzma(self):
        self.exercise(3)

    def test_lzma2(self):
        self.exercise(4)

    def test_large_offsets(self):
        self.exercise(sparse=True)

    def test_bad_inputs(self):
        for kind in ("magic", "outer", "inner", "no_data", "directory", "traversal",
                     "duplicate", "range", "truncated", "missing_table", "run"):
            with self.subTest(kind=kind):
                self.exercise(fault=kind)

    def test_wrong_revision(self):
        self.exercise(bad_crc=True)

    def test_cancel(self):
        self.exercise(cancel=True)


@unittest.skipUnless(os.environ.get("TLS_RVZ_INPUTS") and os.environ.get("TLS_RVZ_INPUTS_TEST"),
                     "Run the standalone android/host CTest suite")
class BuilderInputs(unittest.TestCase):
    def run_reader(self, root, codec=5, fault=None, production=False):
        image, expected = fixture(codec, fault)
        src = root.parent / "Test game.rvz"
        src.write_bytes(image)
        if production:
            cmd = [os.environ["TLS_RVZ_INPUTS"], src, root]
        else:
            cmd = [os.environ["TLS_RVZ_INPUTS_TEST"], src, root,
                   f'{zlib.crc32(expected["sys/main.dol"]):08x}']
        result = subprocess.run(cmd, capture_output=True, text=True, timeout=10)
        self.assertEqual(src.read_bytes(), image)
        return result, expected

    def test_only_compiler_inputs(self):
        for codec in CODECS:
            with self.subTest(codec=codec), tempfile.TemporaryDirectory() as tmp:
                root = Path(tmp) / "Private inputs"
                root.mkdir()
                result, expected = self.run_reader(root, codec)
                self.assertEqual(result.returncode, 0, result.stderr)
                names = {"sys/main.dol", "files/LastWorld.sel"}
                self.assertEqual({p.relative_to(root).as_posix() for p in root.rglob("*")},
                                 names | {"sys", "files"})
                for name in names:
                    self.assertEqual((root / name).read_bytes(), expected[name])
                    self.assertEqual((root / name).stat().st_mode & 0o077, 0)
                self.assertEqual(set(Path(tmp).iterdir()), {root, Path(tmp) / "Test game.rvz"})

    def test_production_revision_is_pinned(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp) / "work"
            root.mkdir()
            result, _ = self.run_reader(root, production=True)
            self.assertEqual(result.returncode, 1)
            self.assertIn("Unexpected main.dol revision", result.stderr)
            self.assertFalse(list(root.iterdir()))

    def test_rejects_invalid_file_list_before_writing(self):
        for fault in ("short_sel", "traversal", "duplicate", "range", "inner"):
            with self.subTest(fault=fault), tempfile.TemporaryDirectory() as tmp:
                root = Path(tmp) / "work"
                root.mkdir()
                result, _ = self.run_reader(root, fault=fault)
                self.assertEqual(result.returncode, 1)
                self.assertFalse(list(root.iterdir()))

    def test_existing_files_left_intact(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp) / "work"
            root.mkdir()
            existing = root / "marker"
            existing.write_bytes(b"preserve")
            result, _ = self.run_reader(root)
            self.assertEqual(result.returncode, 1)
            self.assertEqual(list(root.iterdir()), [existing])
            self.assertEqual(existing.read_bytes(), b"preserve")


if __name__ == "__main__" and len(sys.argv) == 3 and sys.argv[1] == "--fixture":
    blob, expected = fixture()
    Path(sys.argv[2]).write_bytes(blob)
    print("Synthetic executable CRC32 %08x" % zlib.crc32(expected["sys/main.dol"]))
elif __name__ == "__main__":
    unittest.main()
