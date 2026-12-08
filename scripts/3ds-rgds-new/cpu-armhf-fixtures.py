#!/usr/bin/env python3
"""Build a local differential test for a bounded subset of ARM11 A32 instructions."""

import argparse
from dataclasses import dataclass
import re
import struct
from pathlib import Path


OPCODES = {
    0: "AND", 1: "EOR", 2: "SUB", 3: "RSB", 4: "ADD", 5: "ADC", 6: "SBC",
    10: "CMP", 12: "ORR", 13: "MOV", 14: "BIC", 15: "MVN",
}
ARITHMETIC = {"ADD", "SUB", "RSB", "ADC", "SBC", "CMP"}


@dataclass(frozen=True)
class Instruction:
    word: int
    op: str
    rd: int
    rn: int
    rm: int
    immediate: int
    uses_immediate: bool
    sets_flags: bool


def decode(word):
    if word >> 26 != 0b111000:  # AL and data processing only
        return None
    op = OPCODES.get((word >> 21) & 15)
    sets_flags = bool(word & (1 << 20))
    rn, rd = (word >> 16) & 15, (word >> 12) & 15
    if op is None or (sets_flags and op not in ARITHMETIC) or max(rn, rd) > 12:
        return None
    if op == "CMP" and (rd or not sets_flags):
        return None
    if op in {"MOV", "MVN"} and rn:
        return None
    uses_immediate = bool(word & (1 << 25))
    if uses_immediate:
        rotate = ((word >> 8) & 15) * 2
        value = word & 255
        immediate = ((value >> rotate) | (value << (32 - rotate))) & 0xffffffff
        return Instruction(word, op, rd, rn, 0, immediate, True, sets_flags)
    rm = word & 15
    if word & 0xff0 or rm > 12:  # Reject shifts and other instructions in this encoding space.
        return None
    return Instruction(word, op, rd, rn, rm, 0, False, sets_flags)


def encode(op, rd, rn, operand, *, immediate=False, flags=False):
    opcode = next(code for code, name in OPCODES.items() if name == op)
    word = (0xe0000000 | (immediate << 25) | (opcode << 21) | (flags << 20) |
            (rn << 16) | (rd << 12) | operand)
    instruction = decode(word)
    if instruction is None:
        raise ValueError(f"unsupported synthetic instruction {op}")
    return instruction


def a64(insn):
    left, right, dest = f"w{insn.rn}", f"w{insn.rm}", f"w{insn.rd}"
    prefix = []
    if insn.uses_immediate:
        right = "w15"
        prefix.append(f"movz {right}, #{insn.immediate & 65535}")
        if insn.immediate >> 16:
            prefix.append(f"movk {right}, #{insn.immediate >> 16}, lsl #16")
    op = insn.op.lower()
    if op in {"mov", "mvn"}:
        prefix.append(f"{op} {dest}, {right}")
        return prefix
    if op == "cmp":
        prefix.append(f"cmp {left}, {right}")
        return prefix
    if op == "rsb":
        op, left, right = "sub", right, left
    if insn.sets_flags:
        op += "s"
    prefix.append(f"{op} {dest}, {left}, {right}")
    return prefix


def decompress_code(raw, limit):
    header, extra = struct.unpack_from("<II", raw, len(raw) - 8)
    stop = len(raw) - (header & 0xffffff)
    source = len(raw) - (header >> 24)
    cursor = len(raw) + extra
    if not (0 <= stop <= source <= len(raw) - 8 and cursor <= limit):
        raise ValueError("invalid compressed .code size")
    output = bytearray(raw) + bytearray(extra)
    while source > stop:
        source -= 1
        flags = raw[source]
        for bit in range(7, -1, -1):
            if source == stop:
                break
            if flags & (1 << bit):
                if source - stop < 2:
                    raise ValueError("truncated .code back reference")
                source -= 2
                pair = struct.unpack_from("<H", raw, source)[0]
                length, distance = (pair >> 12) + 3, (pair & 4095) + 2
                if cursor < length or cursor + distance >= len(output):
                    raise ValueError("invalid .code back reference")
                for _ in range(length):
                    output[cursor - 1] = output[cursor + distance]
                    cursor -= 1
            else:
                source -= 1
                if not cursor:
                    raise ValueError("invalid .code literal")
                cursor -= 1
                output[cursor] = raw[source]
    return output


def read_code(path):
    with path.open("rb") as rom:
        def read(offset, size):
            rom.seek(offset)
            data = rom.read(size)
            if len(data) != size:
                raise ValueError("truncated executable partition")
            return data

        def u32(data, offset):
            return struct.unpack_from("<I", data, offset)[0]

        header = read(0, 512)
        partition = u32(header, 0x120) * 512 if header[0x100:0x104] == b"NCSD" else 0
        header = read(partition, 512)
        if header[0x100:0x104] != b"NCCH" or not header[0x18f] & 4:
            raise ValueError("expected a decrypted NCCH/NCSD image")
        exheader = read(partition + 512, 512)
        text_start, text_pages, text_size = struct.unpack_from("<III", exheader, 0x10)
        exe_fs = partition + u32(header, 0x1a0) * 512
        files = read(exe_fs, 512)
        entry = next((offset for offset in range(0, 160, 16)
                      if files[offset:offset + 8].rstrip(b"\0") == b".code"), None)
        if entry is None:
            raise ValueError("no .code entry in the executable partition")
        code_offset, size = struct.unpack_from("<II", files, entry + 8)
        capacity = (text_pages + u32(exheader, 0x24) + u32(exheader, 0x34)) * 4096
        if not 0 < text_size <= text_pages * 4096 <= capacity <= 64 * 1024 * 1024 or not 0 < size <= capacity:
            raise ValueError("executable size is outside expected segment sizes")
        code = read(exe_fs + 512 + code_offset, size)
        if exheader[0xd] & 1:
            code = decompress_code(code, capacity)
        if len(code) < text_size:
            raise ValueError("truncated text segment")
        return text_start, code[:text_size]


def profiled_fragments(rom, profile, slug):
    base, code = read_code(rom)
    starts = re.findall(r"^Guest descriptor ([0-9a-fA-F]{16}), (\d+) samples", profile.read_text(), re.M)
    candidates = []
    for descriptor, samples in starts:
        location = int(descriptor, 16)
        pc = location & 0xffffffff
        if location & (1 << 32) or pc % 4 or not base <= pc < base + len(code):
            continue
        begin = pc - base
        block = []
        for offset in range(begin, min(begin + 48, len(code) - 3), 4):
            insn = decode(struct.unpack_from("<I", code, offset)[0])
            if insn is None:
                break
            block.append(insn)
        if len(block) >= 2:
            candidates.append((f"{slug}_{pc:x}_{samples}s", block))
    print(f"{slug}: {len(candidates)} safe prefixes from {len(starts)} profiled block starts")
    return candidates


ARM32_ENTRY = ["push {r0, r4-r11, lr}", "ldr r1, [r0, #52]", "msr APSR_nzcvq, r1", "ldmia r0, {r0-r12}"]
ARM32_EXIT = ["push {r12}", "ldr r12, [sp, #4]", "stmia r12, {r0-r11}", "pop {r1}",
              "str r1, [r12, #48]", "mrs r1, APSR", "and r1, r1, #0xf0000000",
              "str r1, [r12, #52]", "pop {r0, r4-r11, pc}"]
ARM64_ENTRY = ["mov x14, x0", "ldr w13, [x14, #52]", "msr nzcv, x13"] + [
    f"ldp w{reg}, w{reg + 1}, [x14, #{reg * 4}]" for reg in range(0, 12, 2)
] + ["ldr w12, [x14, #48]"]
ARM64_EXIT = [f"stp w{reg}, w{reg + 1}, [x14, #{reg * 4}]" for reg in range(0, 12, 2)] + [
    "mrs x13, nzcv", "stp w12, w13, [x14, #48]", "ret",
]


def assembly(fixtures, host32):
    assembly = [".text"]
    if host32:
        assembly += [".syntax unified", ".arm"]
    for index, (_, instructions) in enumerate(fixtures):
        name = f"rgds_cpu_fixture_{index}"
        assembly.extend([".p2align 4", f".global {name}", f".type {name}, %function", f"{name}:"])
        lines = list(ARM32_ENTRY if host32 else ARM64_ENTRY)
        for insn in instructions:
            lines.extend([f".inst 0x{insn.word:08x}"] if host32 else a64(insn))
        lines.extend(ARM32_EXIT if host32 else ARM64_EXIT)
        assembly.extend(f"    {line}" for line in lines)
        assembly.append(f".size {name}, .-{name}")
    assembly.append('.section .note.GNU-stack, "", %progbits')
    return "\n".join(assembly) + "\n"


def header(fixtures):
    lines = []
    for index, (_, instructions) in enumerate(fixtures):
        lines.append(f"void rgds_cpu_fixture_{index}(struct State *);")
        if instructions:
            lines.append(f"static const struct Instruction test_{index}[] = {{")
            for insn in instructions:
                lines.append(f"    {{{insn.op}, {insn.rd}, {insn.rn}, {insn.rm}, "
                             f"0x{insn.immediate:08x}u, {int(insn.uses_immediate)}, {int(insn.sets_flags)}}},")
            lines.append("};")
    lines.append("static const struct Fixture fixtures[] = {")
    for index, (name, instructions) in enumerate(fixtures):
        table = f"test_{index}" if instructions else "NULL"
        lines.append(f'    {{"{name}", rgds_cpu_fixture_{index}, {table}, {len(instructions)}}},')
    lines.append("};")
    return "\n".join(lines) + "\n"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("destination", type=Path)
    parser.add_argument("--sample", nargs=3, action="append", default=[], metavar=("SLUG", "ROM", "PROFILE"))
    args = parser.parse_args()
    fixtures = [
        ("boundary_only", []),
        ("arm11_integer", [
            encode("ADD", 2, 0, 1, flags=True), encode("ADC", 3, 2, 4, flags=True),
            encode("SBC", 4, 3, 5, flags=True), encode("RSB", 5, 4, 6, flags=True),
            encode("CMP", 0, 5, 7, flags=True), encode("ADC", 6, 3, 2),
            encode("SUB", 7, 6, 8, flags=True), encode("SBC", 8, 7, 9),
        ]),
        ("arm11_logic", [
            encode("MOV", 0, 0, 0x4ff, immediate=True), encode("BIC", 1, 0, 2),
            encode("EOR", 2, 1, 3), encode("ORR", 3, 2, 4), encode("AND", 4, 3, 5),
            encode("MVN", 5, 0, 6), encode("EOR", 6, 5, 7), encode("CMP", 0, 6, 6, flags=True),
        ]),
    ]
    for slug, rom, profile in args.sample:
        if not re.fullmatch(r"[A-Za-z0-9_]+", slug):
            parser.error("sample slugs may only contain ASCII alphanumeric characters and underscores")
        fixtures.extend(profiled_fragments(Path(rom), Path(profile), slug))

    args.destination.mkdir(parents=True, exist_ok=True)
    (args.destination / "cpu-armhf-fixtures.h").write_text(header(fixtures))
    for host32 in (False, True):
        name = "cpu-armhf-a32.S" if host32 else "cpu-armhf-a64.S"
        (args.destination / name).write_text(assembly(fixtures, host32))


if __name__ == "__main__":
    main()
