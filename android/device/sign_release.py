#!/usr/bin/env python3
"""Sign a checked 0.5.2 installer using an external keystore on Windows or Linux."""
import argparse
import os
from pathlib import Path
import re
import subprocess
import tempfile
from edition import BASENAME, ROOT, UNSIGNED, require, sha, apksigner, verify


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--keystore", required=True, type=Path, help="Your own PKCS12 file, outside the source tree")
    p.add_argument("--alias", default="laststory")
    p.add_argument("--apk", type=Path, default=UNSIGNED)
    p.add_argument("--expect-sha256", help="Check the unsigned installer against a trusted SHA-256")
    p.add_argument("--expect-cert", help="Certificate SHA-256 printed on the first release, for upgrades")
    args = p.parse_args()
    key, apk = args.keystore.expanduser().resolve(), args.apk.resolve()
    if not key.is_file() or key.is_relative_to(ROOT.resolve()):
        p.error("Use a signing keystore stored outside this repository")
    if not apk.is_file():
        p.error("Missing aligned unsigned APK. Build android/device/build_device.py first or supply --apk.")
    if not re.fullmatch(r"[a-zA-Z0-9_.-]+", args.alias):
        p.error("Check the keystore alias")
    pin = args.expect_cert.replace(":", "").lower() if args.expect_cert else None
    if pin is not None and not re.fullmatch(r"[0-9a-f]{64}", pin):
        p.error("Use a SHA-256 certificate fingerprint")
    result = apk.with_name(BASENAME + ".apk")
    if result == apk or result.exists():
        p.error(f"Keep the unsigned file separate and move any previous signed output first: {result}")
    if args.expect_sha256 and sha(apk) != args.expect_sha256.lower():
        p.error("Unsigned APK SHA-256 does not match the expected file")
    verify(apk)
    # Use the SDK's Java entry point directly on both OSes. Key passwords
    # are read by apksigner at its console, never specified in the command.
    with tempfile.TemporaryDirectory(dir=apk.parent) as temp:
        signed = Path(temp) / "candidate.apk"
        subprocess.run([*apksigner(), "sign", "--ks", key, "--ks-key-alias", args.alias,
                        "--v4-signing-enabled", "false", "--out", signed, apk], check=True)
        report = verify(signed, signed=True)
        fingerprint = re.search(r"Signer #1 certificate SHA-256 digest: ([a-f0-9]{64})", report)
        require(fingerprint and (pin is None or pin == fingerprint.group(1)), "Signing certificate mismatch")
        signed.replace(result)
    digest = sha(result)
    result.with_suffix(".apk.sha256").write_text(f"{digest}  {result.name}\n", encoding="ascii")
    print("Verified", result)
    print("APK SHA-256", digest)


if __name__ == "__main__":
    main()
