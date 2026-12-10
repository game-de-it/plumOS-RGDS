#!/usr/bin/env python3
"""Prepare the RGDS boot FIT for the lower-panel logo and upper touchscreen."""

import hashlib
from pathlib import Path
import struct
import sys


STOCK_SHA256 = "df044c8bd664e40ad00f846cc547e681ca4cc3f25734bd97be3e47c216e75e92"
BLANK_SHA256 = "d4bab7b83cd2a4986b15b10823b49f6a7963049e801dad75754616fb00714b40"
UPPER_TOUCH_SHA256 = "58b45a918b4862141d55dba943130dda9c20e03df4bd8f3f0d39bdda6983aad9"
SECTOR = 512
UPPER_TOUCH = "/i2c@fe5c0000/gt9xx-1@14"


def fit_properties(data):
    magic, total, cursor, strings, _, _, _, _, strings_size, structure_size = struct.unpack_from(
        ">10I", data
    )
    if magic != 0xD00DFEED or total > len(data):
        raise ValueError("invalid FIT header")
    if max(cursor + structure_size, strings + strings_size) > total:
        raise ValueError("FIT tables are out of range")
    end = cursor + structure_size
    stack = []
    properties = {}
    while cursor < end:
        token, = struct.unpack_from(">I", data, cursor)
        cursor += 4
        if token == 1:
            stop = data.index(0, cursor, end)
            stack.append(data[cursor:stop].decode())
            cursor = (stop + 4) & ~3
        elif token == 2:
            stack.pop()
        elif token == 3:
            size, name = struct.unpack_from(">II", data, cursor)
            cursor += 8
            start = strings + name
            stop = data.index(0, start, strings + strings_size)
            properties["/".join(stack), data[start:stop].decode()] = slice(cursor, cursor + size)
            cursor = (cursor + size + 3) & ~3
        elif token == 9:
            return properties
        elif token != 4:
            raise ValueError(f"unexpected FIT token {token}")
    raise ValueError("missing FIT end token")


def blank_logo(original):
    if hashlib.sha256(original).hexdigest() != STOCK_SHA256:
        raise ValueError("source does not match the verified stock RGDS boot partition")
    props = fit_properties(original)
    if any("/signature" in path and name == "value" for path, name in props):
        raise ValueError("FIT contains a signature value")
    resource = "/images/resource"
    if original[props[resource + "/hash", "algo"]] != b"sha256\0":
        raise ValueError("unexpected resource hash type")
    resource_start = int.from_bytes(original[props[resource, "data-position"]], "big")
    resource_size = int.from_bytes(original[props[resource, "data-size"]], "big")
    resource_range = slice(resource_start, resource_start + resource_size)
    sha256_range = props[resource + "/hash", "value"]
    contents = bytearray(original[resource_range])
    if contents[:4] != b"RSCE" or hashlib.sha256(contents).digest() != original[sha256_range]:
        raise ValueError("resource image integrity check failed")
    entry = resource_entry(contents, b"logo_kernel.bmp")
    hash_len, sector, size = struct.unpack_from("<3I", contents, entry + 256)
    logo_start = sector * SECTOR
    logo_range = slice(logo_start, logo_start + size)
    sha1_range = slice(entry + 224, entry + 224 + hash_len)
    bmp = contents[logo_range]
    if hash_len != 20 or hashlib.sha1(bmp).digest() != contents[sha1_range]:
        raise ValueError("lower-panel logo integrity check failed")
    file_size, pixel_offset = struct.unpack_from("<I4xI", bmp, 2)
    dib, width, height, planes, bpp, compression = struct.unpack_from("<IiiHHI", bmp, 14)
    if bmp[:2] != b"BM" or (dib, width, height, planes, bpp, compression) != (40, 640, -480, 1, 24, 0):
        raise ValueError("unexpected lower-panel bitmap format")
    if pixel_offset != 54 or file_size != pixel_offset + width * -height * 3 or file_size > size:
        raise ValueError("invalid lower-panel bitmap bounds")
    pixel_range = slice(logo_start + pixel_offset, logo_start + file_size)
    contents[pixel_range] = bytes(file_size - pixel_offset)
    contents[sha1_range] = hashlib.sha1(contents[logo_range]).digest()
    patched = bytearray(original)
    patched[resource_range] = contents
    patched[sha256_range] = hashlib.sha256(contents).digest()
    verify_blank_logo(patched)
    return patched


def resource_entry(contents, filename):
    if contents[:4] != b"RSCE":
        raise ValueError("invalid resource header")
    count, = struct.unpack_from("<I", contents, 12)
    for entry in range(SECTOR, (count + 1) * SECTOR, SECTOR):
        if contents[entry:entry + 4] != b"ENTR":
            raise ValueError("invalid resource entry")
        if contents[entry + 4:entry + 224].split(b"\0", 1)[0] == filename:
            return entry
    raise ValueError(f"missing resource entry {filename!r}")


def enable_upper_touch(original):
    if hashlib.sha256(original).hexdigest() != BLANK_SHA256:
        raise ValueError("source does not match the verified RGDS boot partition")
    fit = fit_properties(original)
    if any("/signature" in path and name == "value" for path, name in fit):
        raise ValueError("FIT contains a signature value")

    def fit_region(name):
        node = f"/images/{name}"
        start = int.from_bytes(original[fit[node, "data-position"]], "big")
        size = int.from_bytes(original[fit[node, "data-size"]], "big")
        return slice(start, start + size), fit[node + "/hash", "value"]

    dtb_range, dtb_hash = fit_region("fdt")
    resource_range, resource_hash = fit_region("resource")
    dtb = bytearray(original[dtb_range])
    resources = bytearray(original[resource_range])
    if (hashlib.sha256(dtb).digest() != original[dtb_hash] or
            hashlib.sha256(resources).digest() != original[resource_hash]):
        raise ValueError("invalid FIT payload hash")

    entry = resource_entry(resources, b"rk-kernel.dtb")
    hash_len, sector, size = struct.unpack_from("<3I", resources, entry + 256)
    copy_start = sector * SECTOR
    copy_range = slice(copy_start, copy_start + size)
    copy_hash = slice(entry + 224, entry + 224 + 20)
    if (hash_len != 20 or resources[copy_range] != dtb or
            hashlib.sha1(dtb).digest() != resources[copy_hash]):
        raise ValueError("invalid resource DTB copy")

    status = fit_properties(dtb)[UPPER_TOUCH, "status"]
    if dtb[status] != b"disabled\0":
        raise ValueError("unexpected upper touchscreen status")
    # Keep the FIT layout and both DTB sizes unchanged. Insert FDT_NOP in
    # the four bytes freed by the shorter, canonically encoded property.
    struct.pack_into(">I", dtb, status.start - 8, 5)
    dtb[status.start:status.start + 8] = b"okay\0\0\0\0"
    struct.pack_into(">I", dtb, status.start + 8, 4)

    patched = bytearray(original)
    resources[copy_range] = dtb
    resources[copy_hash] = hashlib.sha1(dtb).digest()
    patched[dtb_range] = dtb
    patched[dtb_hash] = hashlib.sha256(dtb).digest()
    patched[resource_range] = resources
    patched[resource_hash] = hashlib.sha256(resources).digest()
    if hashlib.sha256(patched).hexdigest() != UPPER_TOUCH_SHA256:
        raise ValueError("unexpected patched boot data")
    return patched


def verify_blank_logo(data):
    if hashlib.sha256(data).hexdigest() not in (BLANK_SHA256, UPPER_TOUCH_SHA256):
        raise ValueError("boot partition does not match the verified blank-logo RGDS boot partition")


if __name__ == "__main__":
    if len(sys.argv) == 3 and sys.argv[1] == "--verify":
        verify_blank_logo(Path(sys.argv[2]).read_bytes())
        print("Verified the RGDS boot partition with the lower-screen logo blanked.")
        sys.exit(0)
    src, dest = map(Path, sys.argv[1:])
    result = blank_logo(src.read_bytes())
    with dest.open("xb") as file:
        file.write(result)
    print(f"{hashlib.sha256(result).hexdigest()}  {dest}")
