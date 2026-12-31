"""Run the host shadow replay on a launcher ZIP and optionally save receiver data."""
import argparse
import json
from pathlib import Path
import stat
import struct
import subprocess
import tempfile
import zipfile
import zlib

from shadow_receivers import decode


SLOTS, STRIDE = 48, 131072
HEADER = struct.Struct("<8s4I5Q")
PREFIX = struct.Struct("<Q2IQ9I")
SIZE = HEADER.size + SLOTS * STRIDE


def read_archive(path: Path) -> bytes:
    # Bound the outer file before reading its central directory. The launcher
    # writes one compressed entry, with no images, nested paths or extra files.
    if path.stat().st_size > SIZE * 2:
        raise ValueError("Oversized shadow ZIP")
    with zipfile.ZipFile(path) as archive:
        entries = archive.infolist()
        if len(entries) != 1 or entries[0].orig_filename != "shadow.bin":
            raise ValueError("Expected just shadow.bin in the ZIP")
        entry = entries[0]
        if (entry.file_size != SIZE or entry.flag_bits & 1 or
                stat.S_IFMT(entry.external_attr >> 16) not in (0, stat.S_IFREG) or
                entry.compress_type not in (zipfile.ZIP_STORED, zipfile.ZIP_DEFLATED)):
            raise ValueError("Unexpected shadow.bin size, type or compression")
        with archive.open(entry) as stream:
            data = stream.read(SIZE + 1)
        if len(data) != SIZE:
            raise ValueError("Incomplete shadow.bin")
        return data


def receivers(data: bytes) -> list:
    magic, version, slots, stride, flags, session, written, _, r0, r1 = HEADER.unpack_from(data)
    if ((magic, version, slots, stride) != (b"TLSH492\0", 1, SLOTS, STRIDE)
            or flags or not session or r0 or r1):
        raise ValueError("Invalid shadow replay header")
    result = []
    for index in range(SLOTS):
        start = HEADER.size + index * STRIDE
        seq, used, flags, frame, missed, *counts, words = PREFIX.unpack_from(data, start)
        if not seq:
            continue  # Empty or interrupted before publishing the sequence.
        # The last committed slot can be one step ahead of the written count.
        if (seq - 1) % SLOTS != index or not written - SLOTS < seq <= written + 1:
            raise ValueError(f"Invalid sequence in slot {index}")
        end = PREFIX.size + 4 * words
        if not end <= used <= STRIDE:
            raise ValueError(f"Invalid receiver length in slot {index}")
        section = decode(data[start + PREFIX.size:start + end])
        result.append(dict(sequence=seq, frame=frame, flags=flags, missed=missed, **section))
    if not result:
        raise ValueError("No complete shadow updates")
    return sorted(result, key=lambda row: row["sequence"])


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("zip", type=Path, help="TLS-Shadow-0.5.2.zip or earlier shadow replay saved by the launcher")
    parser.add_argument("shadow_replay", type=Path, help="Path to the trusted host replay executable")
    parser.add_argument("--receivers", type=Path, help="New JSON file for per-frame receiver data")
    args = parser.parse_args()
    try:
        data = read_archive(args.zip)
        frames = receivers(data)
        if args.receivers is not None:
            encoded = json.dumps(frames, allow_nan=False, indent=2)
            with args.receivers.open("x", encoding="utf-8") as output:
                output.write(encoded + "\n")
        with tempfile.TemporaryDirectory(prefix="tls-shadow-") as temp:
            capture = Path(temp) / "shadow.bin"
            capture.write_bytes(data)
            return subprocess.run([args.shadow_replay.resolve(strict=True), capture]).returncode
    except (OSError, ValueError, IndexError, struct.error, zipfile.BadZipFile,
            NotImplementedError, zlib.error) as error:
        parser.error(str(error))


if __name__ == "__main__":
    raise SystemExit(main())
