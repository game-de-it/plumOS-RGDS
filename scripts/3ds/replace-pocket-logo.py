#!/usr/bin/env python3
"""Replace only the known Pocket Native v0.6.6 embedded mono.alpha resource."""
import argparse
import hashlib
from pathlib import Path
import subprocess
import tempfile

ORIGINAL = "948a30a8173329c6f546baa157379b61e3a44b7feeefd8d3eb5f21045118c6bc"
HEADER = b"\x6e\x00\x70\x00"
SIZE = 4 + 110 * 112


def encode(project):
    with tempfile.TemporaryDirectory() as work:
        tool = Path(work) / "encode"
        subprocess.run(["cc", "-Wall", "-Wextra", "-Werror",
                        project / "scripts/3ds/plumos-logo-alpha.c", "-lpng", "-o", tool],
                       check=True)
        data = subprocess.check_output([tool, project / "docs/images/plumos-logo.png"])
    if len(data) != SIZE or not data.startswith(HEADER) or max(data[4:]) != 255:
        raise ValueError("Invalid plumOS texture")
    return data


def replace(binary, texture):
    if not binary.startswith(b"\x7fELF\x02\x01") or binary[18:20] != b"\xb7\x00":
        raise ValueError("Expected an AArch64 ELF")
    matches = []
    pos = binary.find(HEADER)
    while pos >= 0:
        block = binary[pos:pos + SIZE]
        if block == texture or hashlib.sha256(block).hexdigest() == ORIGINAL:
            matches.append(pos)
        pos = binary.find(HEADER, pos + 1)
    if len(matches) != 1:
        raise ValueError("Unexpected Pocket Native logo count or format, review upstream assets")
    start, = matches
    return binary[:start] + texture + binary[start + SIZE:]


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("binary", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    path = args.binary
    if path.is_symlink():
        raise ValueError("Expected a staged copy of Pocket Native")
    old = path.read_bytes()
    new = replace(old, encode(Path(__file__).resolve().parents[2]))
    if old != new:
        if args.check:
            parser.error("Upstream logo still present")
        path.write_bytes(new)
