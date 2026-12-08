#!/usr/bin/env python3
"""Enable Dynarmic's AArch64 page-table addressing on an opt-in RGDS run."""

import argparse
from pathlib import Path


MEMORY_HEADER = Path("src/core/memory.h")
MEMORY = Path("src/core/memory.cpp")
ARM_CORE = Path("src/core/arm/dynarmic/arm_dynarmic.cpp")
BACKEND = Path("externals/dynarmic/src/dynarmic/backend/arm64/emit_arm64_memory.cpp")
FILES = (MEMORY_HEADER, MEMORY, ARM_CORE, BACKEND)


def install(root: Path) -> None:
    sources = {relative: (root / relative).read_text() for relative in FILES}

    def edit(relative: Path, before: str, after: str) -> None:
        source = sources[relative]
        if source.count(before) != 1:
            raise ValueError(f"Expected one {relative} guest page-table anchor: {before!r}")
        sources[relative] = source.replace(before, after)

    edit(MEMORY_HEADER, "#include <cstddef>", "#include <cstddef>\n#include <cstdint>\n#include <memory>")
    edit(MEMORY_HEADER, "    struct Pointers {", """    using PointerArray = std::array<u8*, PAGE_TABLE_NUM_ENTRIES>;

    struct Pointers {""")
    edit(MEMORY_HEADER, "                pointers.raw[idx] = value.GetPtr();",
         "                pointers.SetRaw(idx, value.GetPtr());")
    edit(MEMORY_HEADER, "        std::array<u8*, PAGE_TABLE_NUM_ENTRIES> raw;", """        static u8* AbsoluteOffset(std::size_t idx, u8* ptr) noexcept {
            if (!ptr) {
                return nullptr;
            }
            // The JIT adds the entire zero-extended guest address to these bits.
            // Integer arithmetic avoids constructing an out-of-bounds C++ pointer
            // through subtraction on the backing object.
            const auto bias = reinterpret_cast<std::uintptr_t>(ptr) - (idx << CITRA_PAGE_BITS);
            return reinterpret_cast<u8*>(bias);
        }

        void SetRaw(std::size_t idx, u8* ptr) noexcept {
            raw[idx] = ptr;
            if (absolute) {
                (*absolute)[idx] = AbsoluteOffset(idx, ptr);
            }
        }

        PointerArray raw;
        std::unique_ptr<PointerArray> absolute;""")
    edit(MEMORY_HEADER, """    std::array<u8*, PAGE_TABLE_NUM_ENTRIES>& GetPointerArray() {
        return pointers.raw;
    }
""", """    PointerArray& GetPointerArray() {
        return pointers.raw;
    }

    PointerArray* GetAbsolutePointerArray();
""")
    edit(MEMORY_HEADER, "            pointers.raw[i] = pointers.refs[i].GetPtr();",
         "            pointers.SetRaw(i, pointers.refs[i].GetPtr());")

    edit(MEMORY, "#include <cstring>", "#include <cstring>\n#include <new>")
    edit(MEMORY, "    pointers.raw.fill(nullptr);", """    pointers.raw.fill(nullptr);
    if (pointers.absolute) {
        pointers.absolute->fill(nullptr);
    }""")
    edit(MEMORY, "class RasterizerCacheMarker {", """PageTable::PointerArray* PageTable::GetAbsolutePointerArray() {
    if (!pointers.absolute) {
        auto absolute = std::unique_ptr<PointerArray>(new (std::nothrow) PointerArray);
        if (!absolute) {
            return nullptr;
        }
        for (std::size_t i = 0; i < PAGE_TABLE_NUM_ENTRIES; ++i) {
            (*absolute)[i] = Pointers::AbsoluteOffset(i, pointers.raw[i]);
        }
        pointers.absolute = std::move(absolute);
    }
    return pointers.absolute.get();
}

class RasterizerCacheMarker {""")

    edit(ARM_CORE, "#include <csignal>", "#include <csignal>\n#include <cstdlib>")
    edit(ARM_CORE, """    if (current_page_table) {
        config.page_table = &current_page_table->GetPointerArray();
    }""", """    if (current_page_table) {
        static const bool use_absolute_page_table = [] {
            const char* value = std::getenv("RGDS_CPU_CACHED_GUEST");
            return value && std::strcmp(value, "1") == 0;
        }();
        if (use_absolute_page_table) {
            config.page_table = current_page_table->GetAbsolutePointerArray();
            config.absolute_offset_page_table = config.page_table != nullptr;
        }
        if (!config.page_table) {
            config.page_table = &current_page_table->GetPointerArray();
        }
    }""")

    # A32 addresses are 32-bit IR values. The corresponding AArch64 X register
    # can also contain upper bits. In absolute mode keep the normal 32-bit
    # mirroring rule by using AArch64's UXTW register-offset addressing form.
    edit(BACKEND, "template<size_t bitsize>\nvoid InlinePageTableEmitReadMemory(", """bool UsePageTableOffset32(const EmitContext& ctx) {
    return ctx.conf.absolute_offset_page_table && ctx.conf.silently_mirror_page_table &&
           ctx.conf.page_table_address_space_bits == 32;
}

template<size_t bitsize>
void InlinePageTableEmitReadMemory(""")
    for op in ("Ldr", "Str"):
        edit(BACKEND, f"    EmitMemory{op}<bitsize>(code, Rvalue->index(), Xbase, Xoffset, ordered);",
             f"    EmitMemory{op}<bitsize>(code, Rvalue->index(), Xbase, Xoffset, ordered,\n"
             "                          UsePageTableOffset32(ctx));")

    for relative, source in sources.items():
        (root / relative).write_text(source)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", nargs="?", type=Path)
    modes = parser.add_mutually_exclusive_group()
    modes.add_argument("--files", action="store_true")
    modes.add_argument("--created", action="store_true")
    args = parser.parse_args()
    if args.files:
        print(*FILES, sep="\n")
    elif args.created:
        return
    elif args.source:
        install(args.source)
    else:
        parser.error("pass the Azahar source directory")


if __name__ == "__main__":
    main()
