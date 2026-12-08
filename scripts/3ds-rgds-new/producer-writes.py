#!/usr/bin/env python3
"""Trace command-list writer provenance using AArch64 Dynarmic callback paths."""

from pathlib import Path
import shutil
import sys


SRC = Path("src")
BACKEND = Path("externals/dynarmic/src/dynarmic/backend/arm64")
A32_CONFIG = Path("externals/dynarmic/src/dynarmic/interface/A32/config.h")
ARM = SRC / "core/arm/dynarmic/arm_dynarmic.cpp"
MEMORY = SRC / "core/memory.cpp"
GPU = SRC / "video_core/gpu.cpp"
GENERATED = SRC / "core/rgds_producer_writes.h"
FILES = (
    ARM, MEMORY, GPU, A32_CONFIG, BACKEND / "emit_arm64.h",
    BACKEND / "emit_arm64.cpp", BACKEND / "a32_address_space.cpp",
)


def apply(root: Path) -> None:
    changes = {path: (root / path).read_text() for path in FILES}

    def replace(path: Path, before: str, after: str, expected: int = 1) -> None:
        actual = changes[path].count(before)
        if actual != expected:
            raise ValueError(f"{path}: found {actual}, expected {expected}: {before!r}")
        changes[path] = changes[path].replace(before, after)

    def choice(path: Path, *anchors: str) -> str:
        return next(anchor for anchor in anchors if anchor in changes[path])

    replace(A32_CONFIG, "    bool very_verbose_debugging_output = false;",
            "    bool very_verbose_debugging_output = false;\n"
            "    std::uint64_t* rgds_producer_block = nullptr;")
    replace(BACKEND / "emit_arm64.h", "    bool enable_cycle_counting;",
            "    bool enable_cycle_counting;\n    u64* rgds_producer_block{};")
    replace(BACKEND / "a32_address_space.cpp", "        .enable_cycle_counting = conf.enable_cycle_counting,",
            "        .enable_cycle_counting = conf.enable_cycle_counting,\n"
            "        .rgds_producer_block = conf.rgds_producer_block,")
    replace(BACKEND / "emit_arm64.cpp", "    ebi.entry_point = code.xptr<CodePtr>();",
            """    ebi.entry_point = code.xptr<CodePtr>();
    if (conf.rgds_producer_block) {
        code.MOV(Xscratch0, reinterpret_cast<u64>(conf.rgds_producer_block));
        code.MOV(Xscratch1, ctx.block.Location().Value());
        code.STR(Xscratch1, Xscratch0, 0);
    }""")

    replace(ARM, '#include "core/memory.h"',
            '#include "core/memory.h"\n#include "core/hle/kernel/kernel.h"\n'
            '#include "core/hle/kernel/thread.h"\n#include "core/rgds_producer_writes.h"')
    replace(ARM, "    ARM_Dynarmic& parent;",
            """    void SetProducerThread(u32 core_id) {
        if (RgdsProducerWrites::trace.file) {
            auto* thread = parent.system.Kernel().GetThreadManager(core_id).GetCurrentThread();
            RgdsProducerWrites::trace.tid = thread ? thread->GetThreadId() : 0;
        }
    }

    std::uint64_t producer_block{};
    ARM_Dynarmic& parent;""")
    for operation in ("Run", "Step"):
        anchor = f"    jit->{operation}();"
        replace(ARM, anchor, "    cb->SetProducerThread(GetID());\n" + anchor)
    for width in (8, 16, 32, 64):
        for statement in (f"return memory.Read{width}(vaddr);",
                          f"memory.Write{width}(vaddr, value);",
                          f"return memory.WriteExclusive{width}(vaddr, value, expected);"):
            replace(ARM, "        " + statement,
                    "        const RgdsProducerWrites::AccessScope trace(producer_block);\n        " + statement)
    replace(ARM, "        svc_context.CallSVC(swi);",
            """        RgdsProducerWrites::Log(RgdsProducerWrites::Svc, swi, producer_block);
        svc_context.CallSVC(swi);""")
    condition = choice(ARM, "if (current_page_table && !TraceCpuCallbacks()) {", "if (current_page_table) {")
    replace(ARM, condition, condition[:-3] + " && !RgdsProducerWrites::Path()) {")
    native = "    config.rgds_native_cache = true;"
    if native in changes[ARM]:
        replace(ARM, native, "    config.rgds_native_cache = !RgdsProducerWrites::Path();")
    replace(ARM, "    // Multi-process state",
            """    if (RgdsProducerWrites::Path()) {
        config.fastmem_pointer = std::nullopt;
        config.fastmem_exclusive_access = false;
        config.rgds_producer_block = &cb->producer_block;
    }

    // Multi-process state""")

    replace(GPU, '#include "core/core_timing.h"',
            '#include "core/core_timing.h"\n#include "core/rgds_producer_writes.h"')
    anchor = "void GPU::VBlankCallback(std::uintptr_t user_data, s64 cycles_late) {"
    replace(GPU, anchor, anchor + "\n    RgdsProducerWrites::FrameBoundary();")

    replace(MEMORY, '#include "video_core/renderer_base.h"',
            '#include "video_core/renderer_base.h"\n#include "core/rgds_producer_writes.h"')
    replace(MEMORY, "    template <bool UNSAFE>\n    void ReadBlockImpl",
            """    void TraceProducer(RgdsProducerWrites::Kind kind, VAddr vaddr, const u8* bytes,
                       std::size_t width) const {
        if (!RgdsProducerWrites::Observe(kind)) {
            return;
        }
        const auto host = reinterpret_cast<std::uintptr_t>(bytes);
        const auto fcram_offset = host - reinterpret_cast<std::uintptr_t>(fcram.get());
        const auto vram_offset = host - reinterpret_cast<std::uintptr_t>(vram.get());
        PAddr physical = 0;
        if (fcram_offset < FCRAM_N3DS_SIZE && width <= FCRAM_N3DS_SIZE - fcram_offset) {
            physical = FCRAM_PADDR + static_cast<PAddr>(fcram_offset);
        } else if (vram_offset < VRAM_SIZE && width <= VRAM_SIZE - vram_offset) {
            physical = VRAM_PADDR + static_cast<PAddr>(vram_offset);
        }
        RgdsProducerWrites::Access(kind, width, bytes, vaddr, physical);
    }

    template <bool UNSAFE>
    void ReadBlockImpl""")
    memory = changes[MEMORY]
    read_observer = "\n        observe(bytes);\n"
    if read_observer in memory:
        for pointer in ("bytes", "bytes.GetPtr()"):
            line = f"\n        observe({pointer});\n"
            replace(MEMORY, line, line +
                    f"""        if constexpr (!is_optional) {{
            impl->TraceProducer(RgdsProducerWrites::Read, vaddr, {pointer}, read_size);
        }}
""", 2)
    else:
        for expression, count in [
            ("&page_pointer[vaddr & CITRA_PAGE_MASK]", 1),
            ("it->second.memory.GetPtr() + (vaddr & CITRA_PAGE_MASK)", 1),
            ("GetPointerForRasterizerCache(vaddr)", 2),
        ]:
            pointer = "bytes.GetPtr()" if count == 2 else "bytes"
            replace(MEMORY, f"        std::memcpy(&value, {expression}, read_size);",
                    f"""        const auto bytes = {expression};
        if constexpr (!is_optional) {{
            impl->TraceProducer(RgdsProducerWrites::Read, vaddr, {pointer}, read_size);
        }}
        std::memcpy(&value, bytes, read_size);""", count)
    replace(MEMORY, "            std::memcpy(&value, GetFCRAMPointer(paddr - Memory::FCRAM_PADDR), read_size);",
            """            const auto bytes = GetFCRAMPointer(paddr - Memory::FCRAM_PADDR);
            if constexpr (!is_optional) {
                impl->TraceProducer(RgdsProducerWrites::Read, vaddr, bytes, read_size);
            }
            std::memcpy(&value, bytes, read_size);""")

    write_observer = "\n        impl->TraceVramAccess(bytes, sizeof(T), true, 1);"
    if write_observer in memory:
        for pointer in ("bytes", "bytes.GetPtr()"):
            line = f"\n        impl->TraceVramAccess({pointer}, sizeof(T), true, 1);"
            replace(MEMORY, line, line + "\n"
                    f"        impl->TraceProducer(RgdsProducerWrites::Write, vaddr, {pointer}, sizeof(T));", 2)
    else:
        for expression, count in [
            ("&page_pointer[vaddr & CITRA_PAGE_MASK]", 1),
            ("it->second.memory.GetPtr() + (vaddr & CITRA_PAGE_MASK)", 1),
            ("GetPointerForRasterizerCache(vaddr)", 2),
        ]:
            pointer = "bytes.GetPtr()" if count == 2 else "bytes"
            replace(MEMORY, f"        std::memcpy({expression}, &data, sizeof(T));",
                    f"""        auto bytes = {expression};
        impl->TraceProducer(RgdsProducerWrites::Write, vaddr, {pointer}, sizeof(T));
        std::memcpy(bytes, &data, sizeof(T));""", count)
    replace(MEMORY, "            std::memcpy(GetFCRAMPointer(paddr - Memory::FCRAM_PADDR), &data, sizeof(T));",
            """            auto bytes = GetFCRAMPointer(paddr - Memory::FCRAM_PADDR);
            impl->TraceProducer(RgdsProducerWrites::Write, vaddr, bytes, sizeof(T));
            std::memcpy(bytes, &data, sizeof(T));""")

    if "    const auto compare_and_swap = [this, data, expected](volatile T* pointer) {" in memory:
        replace(MEMORY, "    const auto compare_and_swap = [this, data, expected](volatile T* pointer) {",
                "    const auto compare_and_swap = [this, vaddr, data, expected](volatile T* pointer) {")
        replace(MEMORY, "        impl->TraceVramAccess(bytes, sizeof(T), false, 1);",
                "        impl->TraceVramAccess(bytes, sizeof(T), false, 1);\n"
                "        impl->TraceProducer(RgdsProducerWrites::ExclusiveRead, vaddr, bytes, sizeof(T));")
        replace(MEMORY, "            impl->TraceVramAccess(bytes, sizeof(T), true, 1);",
                "            impl->TraceVramAccess(bytes, sizeof(T), true, 1);\n"
                "            impl->TraceProducer(RgdsProducerWrites::ExclusiveWrite, vaddr, bytes, sizeof(T));")
    else:
        replace(MEMORY, "bool MemorySystem::WriteExclusive(const VAddr vaddr, const T data, const T expected) {\n",
                """bool MemorySystem::WriteExclusive(const VAddr vaddr, const T data, const T expected) {
    const auto compare_and_swap = [this, vaddr, data, expected](volatile T* pointer) {
        const auto bytes = reinterpret_cast<const u8*>(const_cast<const T*>(pointer));
        impl->TraceProducer(RgdsProducerWrites::ExclusiveRead, vaddr, bytes, sizeof(T));
        const bool written = Common::AtomicCompareAndSwap(pointer, data, expected);
        if (written) {
            impl->TraceProducer(RgdsProducerWrites::ExclusiveWrite, vaddr, bytes, sizeof(T));
        }
        return written;
    };
""")
        replace(MEMORY, "Common::AtomicCompareAndSwap(volatile_pointer, data, expected)",
                "compare_and_swap(volatile_pointer)", 4)

    mmio = "        if ((paddr & 0xF0000000) == 0x10000000 && paddr >= Memory::IO_AREA_PADDR) [[unlikely]] {"
    replace(MEMORY, mmio, mmio + """
            RgdsProducerWrites::Access(RgdsProducerWrites::Opaque, 1, nullptr, vaddr, paddr);""", 2)
    unmapped = "        (void)UnmappedAccess<T>(vaddr, data, false);"
    replace(MEMORY, unmapped,
            "        RgdsProducerWrites::Access(RgdsProducerWrites::Opaque, 2, nullptr, vaddr, 0);\n" +
            unmapped, 2)
    replace(MEMORY, "        UnmappedAccess<ReadType>(vaddr, 0, true);",
            """        if constexpr (!is_optional) {
            RgdsProducerWrites::Access(RgdsProducerWrites::Opaque, 2, nullptr, vaddr, 0);
        }
        UnmappedAccess<ReadType>(vaddr, 0, true);""")

    for path, content in changes.items():
        (root / path).write_text(content)
    shutil.copyfile(Path(__file__).with_name("producer-writes.h"), root / GENERATED)


if __name__ == "__main__":
    if sys.argv[1] in ("--files", "--created"):
        print(*((GENERATED,) if sys.argv[1] == "--created" else FILES), sep="\n")
    else:
        apply(Path(sys.argv[1]))
