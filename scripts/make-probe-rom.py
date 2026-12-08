#!/usr/bin/env python3
"""Generate an original 16 KiB NES test: green picture, blue and tone while A is held."""
from pathlib import Path
import struct
import sys

program = bytearray()
labels = {}
branches = []

def emit(*values):
    program.extend(values)

def branch(opcode, label):
    emit(opcode, 0)
    branches.append((len(program) - 1, label, True))

def jump(label):
    emit(0x4c, 0, 0)
    branches.append((len(program) - 2, label, False))

def register(address, value):
    emit(0xa9, value, 0x8d, address & 255, address >> 8)

labels["reset"] = len(program)
emit(0x78, 0xd8, 0xa2, 0xff, 0x9a, 0xe8)
register(0x2000, 0)
register(0x2001, 0)
register(0x4010, 0)
register(0x4015, 0)
register(0x4017, 0x40)
for label in ("warmup1", "warmup2"):
    labels[label] = len(program)
    emit(0x2c, 0x02, 0x20)
    branch(0x10, label)

labels["frame"] = len(program)
emit(0x2c, 0x02, 0x20)
branch(0x10, "frame")
register(0x4016, 1)
register(0x4016, 0)
emit(0xad, 0x16, 0x40, 0x29, 1)
branch(0xf0, "green")
register(0x4015, 1)
register(0x4000, 0xb3)
register(0x4002, 0xfd)
register(0x4003, 0x08)
emit(0xa2, 0x21)
branch(0xd0, "draw")
labels["green"] = len(program)
register(0x4015, 0)
emit(0xa2, 0x2a)
labels["draw"] = len(program)
register(0x2006, 0x3f)
register(0x2006, 0)
emit(0x8e, 0x07, 0x20)
register(0x2006, 0)
register(0x2006, 0)
register(0x2001, 0x08)
jump("frame")

for offset, label, relative in branches:
    if relative:
        delta = labels[label] - offset - 1
        assert -128 <= delta <= 127
        program[offset] = delta & 255
    else:
        struct.pack_into("<H", program, offset, 0x8000 + labels[label])
vectors = struct.pack("<HHH", 0x8000, 0x8000, 0x8000)
header = b"NES\x1a" + bytes((1, 1)) + bytes(10)
Path(sys.argv[1]).write_bytes(header + program.ljust(16384 - 6, b"\xea") + vectors + bytes(8192))
