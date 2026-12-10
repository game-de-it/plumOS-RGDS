#!/usr/bin/env python3
"""Create a compact SD image from verified boot regions and two new ext4 filesystems."""
import gzip
import hashlib
from pathlib import Path
import runpy
import struct
import sys
import uuid
import zlib

SECTOR = 512
MIB = 1024 * 1024
ENTRY_COUNT = 128
ENTRY_SIZE = 128
GPT_DATA_SECTORS = ENTRY_COUNT * ENTRY_SIZE // SECTOR
ROOT_ID = uuid.UUID("614e0000-0000-4b53-8000-1d28000054a9")
STORAGE_ID = uuid.UUID("5dd0e325-ae20-4cd5-885b-1b50387cb230")
DISK_ID = uuid.UUID("9ce6af93-fac0-40f9-b83b-b351ca719d07")
LINUX_TYPE = uuid.UUID("0fc63daf-8483-4772-8e79-3d69d8477de4")
STOCK_PREFIX_START = 34
UBOOT_START = 16384
BOOT_START = 32768
ROOT_START = 163840

REGIONS = (
    (STOCK_PREFIX_START, UBOOT_START, "7f29e498d9331b32b69e8a45558e675a2b6dd8ca1fbd9fc36c2371148e9ea62f"),
    (UBOOT_START, 24576, "4743e28f840d71a2fad4de3a93fa40fb6ef34453dc40bad22b5b17abc6cb836c"),
    (BOOT_START, ROOT_START, "df044c8bd664e40ad00f846cc547e681ca4cc3f25734bd97be3e47c216e75e92"),
)

boot_patch = runpy.run_path(str(Path(__file__).with_name("blank-lower-boot-logo.py")))


def encode_entry(type_id, part_id, start, end, name):
    return struct.pack("<16s16sQQQ72s", type_id.bytes_le, part_id.bytes_le,
                       start, end, 0, name.encode("utf-16le"))


def header(current, alternate, last, array_start, entries):
    fields = [b"EFI PART", 0x10000, 92, 0, 0, current, alternate, 34,
              last - GPT_DATA_SECTORS - 1, DISK_ID.bytes_le, array_start,
              ENTRY_COUNT, ENTRY_SIZE, zlib.crc32(entries)]
    fmt = "<8sIIIIQQQQ16sQIII"
    fields[3] = zlib.crc32(struct.pack(fmt, *fields))
    return struct.pack(fmt, *fields).ljust(SECTOR, b"\0")


def write_at(output, lba, data):
    output.seek(lba * SECTOR)
    output.write(data)


def copy_sparse(output, lba, source):
    output.seek(lba * SECTOR)
    zeros = bytes(MIB)
    with source.open("rb") as data:
        while chunk := data.read(MIB):
            if chunk == zeros:
                output.seek(MIB, 1)
            else:
                output.write(chunk)


def main(stock_gzip, system, storage, destination):
    system_blocks = system.stat().st_size // SECTOR
    storage_blocks = storage.stat().st_size // SECTOR
    assert all(src.stat().st_size % MIB == 0 for src in (system, storage))
    storage_start = ROOT_START + system_blocks
    free_start = storage_start + storage_blocks
    # Keep room for the first-boot FAT32 even when tested in a file of seed size.
    last = free_start + 256 * MIB // SECTOR - 1

    with gzip.open(stock_gzip, "rb") as stock:
        source_head = stock.read(34 * SECTOR)
        assert source_head[SECTOR:SECTOR + 8] == b"EFI PART"
        original = source_head[2 * SECTOR:]
        entries = [original[:ENTRY_SIZE], original[2 * ENTRY_SIZE:3 * ENTRY_SIZE],
                   encode_entry(LINUX_TYPE, ROOT_ID, ROOT_START, storage_start - 1, "rootfs"),
                   encode_entry(LINUX_TYPE, STORAGE_ID, storage_start, free_start - 1, "storage")]
        table = b"".join(entries).ljust(ENTRY_COUNT * ENTRY_SIZE, b"\0")

        mbr = bytearray(SECTOR)
        struct.pack_into("<B3sB3sII", mbr, 446, 0, b"\0\x02\0",
                         0xee, b"\xff\xff\xff", 1, last)
        mbr[510:] = b"\x55\xaa"

        partial = destination.with_suffix(destination.suffix + ".partial")
        with partial.open("xb") as image:
            image.truncate((last + 1) * SECTOR)
            write_at(image, 0, mbr)
            write_at(image, 1, header(1, last, last, 2, table))
            write_at(image, 2, table)
            for start, end, expected in REGIONS:
                stock.seek(start * SECTOR)
                data = stock.read((end - start) * SECTOR)
                if hashlib.sha256(data).hexdigest() != expected:
                    raise ValueError(f"unexpected official boot bytes at sector {start}")
                if start == BOOT_START:
                    data = boot_patch["enable_upper_touch"](boot_patch["blank_logo"](data))
                write_at(image, start, data)
            copy_sparse(image, ROOT_START, system)
            copy_sparse(image, storage_start, storage)
            write_at(image, last - GPT_DATA_SECTORS, table)
            write_at(image, last, header(last, 1, last, last - GPT_DATA_SECTORS, table))
        partial.rename(destination)


if __name__ == "__main__":
    main(*map(Path, sys.argv[1:]))
