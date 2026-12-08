#!/usr/bin/env python3
"""Extract the matching Wi-Fi kernel module from the stock RGDS GPT image."""
import gzip
from hashlib import sha256
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

stock, destination = map(Path, sys.argv[1:])
expected = "dd2cdbf59d98ca3363ee9e5498e5182b8af8f9fb12628ea11e786a843e7b6949"
module_path = "/usr/lib/modules/RTL8821CS.ko"
if destination.is_file() and sha256(destination.read_bytes()).hexdigest() == expected:
    sys.exit(0)
with tempfile.TemporaryDirectory() as temp:
    root = Path(temp) / "root.ext4"
    module = Path(temp) / "RTL8821CS.ko"
    with gzip.open(stock, "rb") as stream, root.open("wb") as image:
        header = stream.read(34 * 512)
        if header[512:520] != b"EFI PART":
            raise ValueError("The stock image lacks a GPT")
        for offset in range(1024, len(header), 128):
            entry = header[offset:offset+128]
            if entry[56:].decode("utf-16le").rstrip("\0") == "rootfs":
                first, last = struct.unpack_from("<QQ", entry, 32)
                break
        else:
            raise ValueError("The stock image lacks a rootfs partition")
        stream.seek(first * 512)
        remaining = (last - first + 1) * 512
        image.truncate(remaining)
        zeros = bytes(2**20)
        while remaining:
            block = stream.read(min(remaining, len(zeros)))
            if not block:
                raise EOFError("Truncated stock rootfs")
            if block == zeros[:len(block)]:
                image.seek(len(block), 1)
            else:
                image.write(block)
            remaining -= len(block)
    subprocess.run(["debugfs", "-R", f"dump {module_path} {module}", str(root)], check=True)
    if sha256(module.read_bytes()).hexdigest() != expected:
        raise ValueError("Stock Wi-Fi module does not match the RGDS 6.1.141 kernel")
    destination.write_bytes(module.read_bytes())
