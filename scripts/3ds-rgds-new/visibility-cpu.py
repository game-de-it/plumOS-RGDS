#!/usr/bin/env python3
"""Overlay guest CPU visibility on the pinned Azahar source.

Set PLUMOS_RGDS_VISIBILITY_CPU=1 before launching the diagnostic JIT.
The recorder receives actual accesses to VRAM using host backing (alias safe).
Non-JIT execution, uninstrumented JIT, raw VRAM pointer consumers, and execution
from VRAM conservatively introduce barriers. FCRAM is outside this trace.
Reject a trace for draw omission if it contains a source-1 opaque barrier. A
guest slice using a bypass may have untracked accesses between GPU events.
"""

from pathlib import Path
import shutil
import sys


def apply(source: Path) -> None:
    changes: dict[Path, str] = {}

    def replace(file: str, before: str, after: str, count: int = 1) -> None:
        path = source / file
        content = changes[path] if path in changes else path.read_text()
        found = content.count(before)
        if found != count:
            raise ValueError(f"{file}: found {found}, expected {count}: {before!r}")
        changes[path] = content.replace(before, after)

    header = 'core/rgds_visibility_cpu.h'
    memory = 'core/memory.cpp'
    replace(memory, '#include "video_core/renderer_base.h"',
            '#include "video_core/renderer_base.h"\n#include "' + header + '"')
    replace(memory, '    template <bool UNSAFE>\n    void ReadBlockImpl', '''    PAddr VramPhysicalAddress(const u8* pointer) const {
        const auto offset = reinterpret_cast<std::uintptr_t>(pointer) -
                            reinterpret_cast<std::uintptr_t>(vram.get());
        return offset < VRAM_SIZE ? VRAM_PADDR + static_cast<PAddr>(offset) : 0;
    }

    void TraceVramAccess(const u8* bytes, std::size_t size, bool write, u32 source) const {
        if (!RgdsVisibility::Recording() || !size) {
            return;
        }
        const PAddr address = VramPhysicalAddress(bytes);
        if (!address) {
            return;
        }
        if (size > VRAM_PADDR_END - address) {
            RgdsVisibility::Opaque(source);
        } else if (write) {
            RgdsVisibility::Write(address, size, source);
        } else {
            RgdsVisibility::Read(address, size, source);
        }
    }

    void TraceVramRawAccess(const u8* bytes) const {
        if (RgdsVisibility::Recording() && VramPhysicalAddress(bytes)) {
            RgdsVisibility::Opaque(2);
        }
    }

    template <bool UNSAFE>
    void ReadBlockImpl''')

    replace(memory, '                std::memset(dest_buffer, 0, copy_amount);',
            '''                TraceVramAccess(static_cast<u8*>(dest_buffer), copy_amount, true, 2);
                std::memset(dest_buffer, 0, copy_amount);''')
    replace(memory, '                std::memcpy(dest_buffer, src_ptr, copy_amount);',
            '''                TraceVramAccess(src_ptr, copy_amount, false, 2);
                TraceVramAccess(static_cast<u8*>(dest_buffer), copy_amount, true, 2);
                std::memcpy(dest_buffer, src_ptr, copy_amount);''', 2)
    replace(memory, '                std::memcpy(dest_buffer, GetPointerForRasterizerCache(current_vaddr), copy_amount);',
            '''                const auto src = GetPointerForRasterizerCache(current_vaddr);
                TraceVramAccess(src.GetPtr(), copy_amount, false, 2);
                TraceVramAccess(static_cast<u8*>(dest_buffer), copy_amount, true, 2);
                std::memcpy(dest_buffer, src, copy_amount);''')
    replace(memory, '                std::memcpy(dest_ptr, src_buffer, copy_amount);',
            '''                TraceVramAccess(static_cast<const u8*>(src_buffer), copy_amount, false, 2);
                TraceVramAccess(dest_ptr, copy_amount, true, 2);
                std::memcpy(dest_ptr, src_buffer, copy_amount);''', 2)
    replace(memory, '                std::memcpy(GetPointerForRasterizerCache(current_vaddr), src_buffer, copy_amount);',
            '''                auto dest = GetPointerForRasterizerCache(current_vaddr);
                TraceVramAccess(static_cast<const u8*>(src_buffer), copy_amount, false, 2);
                TraceVramAccess(dest.GetPtr(), copy_amount, true, 2);
                std::memcpy(dest, src_buffer, copy_amount);''')
    replace(memory, '            std::memset(dest_ptr, 0, copy_amount);',
            '''            impl->TraceVramAccess(dest_ptr, copy_amount, true, 2);
            std::memset(dest_ptr, 0, copy_amount);''', 2)
    replace(memory, '            std::memset(GetPointerForRasterizerCache(current_vaddr), 0, copy_amount);',
            '''            auto dest = GetPointerForRasterizerCache(current_vaddr);
            impl->TraceVramAccess(dest.GetPtr(), copy_amount, true, 2);
            std::memset(dest, 0, copy_amount);''')

    replace(memory, '''    constexpr size_t read_size = sizeof(ReadType);
''', '''    constexpr size_t read_size = sizeof(ReadType);
    const auto observe = [this](const u8* bytes) {
        if constexpr (is_optional) {
            // Dynarmic obtains executable bytes using Read32OrNullopt. Remember
            // this even before recording so cached blocks cannot hide them.
            if (impl->VramPhysicalAddress(bytes)) {
                RgdsVisibility::translated_vram_code.store(true, std::memory_order_relaxed);
                if (RgdsVisibility::Recording()) {
                    RgdsVisibility::Opaque(1);
                }
            }
        }
        impl->TraceVramAccess(bytes, read_size, false, 1);
    };
''')
    replace(memory, '        std::memcpy(&value, &page_pointer[vaddr & CITRA_PAGE_MASK], read_size);',
            '''        const u8* bytes = &page_pointer[vaddr & CITRA_PAGE_MASK];
        observe(bytes);
        std::memcpy(&value, bytes, read_size);''')
    replace(memory, '        std::memcpy(&value, it->second.memory.GetPtr() + (vaddr & CITRA_PAGE_MASK), read_size);',
            '''        const u8* bytes = it->second.memory.GetPtr() + (vaddr & CITRA_PAGE_MASK);
        observe(bytes);
        std::memcpy(&value, bytes, read_size);''')
    replace(memory, '        std::memcpy(&value, GetPointerForRasterizerCache(vaddr), read_size);',
            '''        const auto bytes = GetPointerForRasterizerCache(vaddr);
        observe(bytes.GetPtr());
        std::memcpy(&value, bytes, read_size);''', 2)
    replace(memory, '        std::memcpy(&page_pointer[vaddr & CITRA_PAGE_MASK], &data, sizeof(T));',
            '''        u8* bytes = &page_pointer[vaddr & CITRA_PAGE_MASK];
        impl->TraceVramAccess(bytes, sizeof(T), true, 1);
        std::memcpy(bytes, &data, sizeof(T));''')
    replace(memory, '        std::memcpy(it->second.memory.GetPtr() + (vaddr & CITRA_PAGE_MASK), &data, sizeof(T));',
            '''        u8* bytes = it->second.memory.GetPtr() + (vaddr & CITRA_PAGE_MASK);
        impl->TraceVramAccess(bytes, sizeof(T), true, 1);
        std::memcpy(bytes, &data, sizeof(T));''')
    replace(memory, '        std::memcpy(GetPointerForRasterizerCache(vaddr), &data, sizeof(T));',
            '''        auto bytes = GetPointerForRasterizerCache(vaddr);
        impl->TraceVramAccess(bytes.GetPtr(), sizeof(T), true, 1);
        std::memcpy(bytes, &data, sizeof(T));''', 2)

    mmio = '        if ((paddr & 0xF0000000) == 0x10000000 && paddr >= Memory::IO_AREA_PADDR) [[unlikely]] {'
    replace(memory, mmio, mmio + '''
            if (RgdsVisibility::Recording()) {
                RgdsVisibility::Opaque(1);
            }''', 2)

    replace(memory, '''bool MemorySystem::WriteExclusive(const VAddr vaddr, const T data, const T expected) {
''', '''bool MemorySystem::WriteExclusive(const VAddr vaddr, const T data, const T expected) {
    const auto compare_and_swap = [this, data, expected](volatile T* pointer) {
        const auto bytes = reinterpret_cast<const u8*>(const_cast<const T*>(pointer));
        impl->TraceVramAccess(bytes, sizeof(T), false, 1);
        const bool written = Common::AtomicCompareAndSwap(pointer, data, expected);
        if (written) {
            impl->TraceVramAccess(bytes, sizeof(T), true, 1);
        }
        return written;
    };
''')
    replace(memory, 'Common::AtomicCompareAndSwap(volatile_pointer, data, expected)',
            'compare_and_swap(volatile_pointer)', 4)

    replace(memory, '        return page_pointer + (vaddr & CITRA_PAGE_MASK);',
            '''        auto* bytes = page_pointer + (vaddr & CITRA_PAGE_MASK);
        impl->TraceVramRawAccess(bytes);
        return bytes;''', 2)
    replace(memory, '''        return GetPointerForRasterizerCache(vaddr);
    }

    LOG_ERROR''', '''        auto bytes = GetPointerForRasterizerCache(vaddr);
        impl->TraceVramRawAccess(bytes.GetPtr());
        return bytes.GetPtr();
    }

    LOG_ERROR''', 2)
    replace(memory, '''        ar & save_n3ds_ram;
        ar& boost::serialization::make_binary_object(vram.get(), Memory::VRAM_SIZE);''',
            '''        ar & save_n3ds_ram;
        if (RgdsVisibility::Recording()) {
            RgdsVisibility::Opaque(2);
        }
        ar& boost::serialization::make_binary_object(vram.get(), Memory::VRAM_SIZE);''')

    for filename, before, observer in [
        ('audio_core/hle/source.cpp', 'memory_system->GetPhysicalPointer(', '*memory_system'),
        ('audio_core/csnd.cpp', 'memory.GetPhysicalPointer(', 'memory'),
    ]:
        include = '#include "core/memory.h"'
        replace(filename, include, include + '\n#include "' + header + '"')
        replace(filename, before, f'RgdsVisibility::PhysicalPointerForObserver({observer}, ', 3)

    cpu = 'core/arm/dynarmic/arm_dynarmic.cpp'
    replace(cpu, '#include <csignal>', '#include <csignal>\n#include <cstdlib>')
    replace(cpu, '#include "core/memory.h"', '#include "core/memory.h"\n#include "' + header + '"')
    replace(cpu, 'namespace Core {', '''namespace Core {

namespace {
bool TraceCpuCallbacks() {
    static const bool enabled = [] {
        const char* value = std::getenv("PLUMOS_RGDS_VISIBILITY_CPU");
        return value && std::strcmp(value, "1") == 0;
    }();
    return enabled;
}
} // namespace''')
    replace(cpu, '''    if (current_page_table) {
        config.page_table = &current_page_table->GetPointerArray();
    }''', '''    if (current_page_table && !TraceCpuCallbacks()) {
        config.page_table = &current_page_table->GetPointerArray();
    }
    if (TraceCpuCallbacks()) {
        // Both direct routes must remain off for every compiled block. Tracks a
        // later recording window even if the JIT was created before it opened.
        config.fastmem_pointer = std::nullopt;
        config.fastmem_exclusive_access = false;
    }''')
    for operation in ['Run', 'Step']:
        replace(cpu, f'    jit->{operation}();', '''    if (RgdsVisibility::Recording() &&
        (!TraceCpuCallbacks() || RgdsVisibility::translated_vram_code.load(std::memory_order_relaxed))) {
        RgdsVisibility::Opaque(1);
    }
''' + f'    jit->{operation}();')

    for variant, filename, include in [
        ('FastInterp', 'core/arm/fastinterp/fastinterp.cpp', '#include "core/memory.h"'),
        ('DynCom', 'core/arm/dyncom/arm_dyncom.cpp', '#include "core/core_timing.h"'),
    ]:
        replace(filename, include, include + '\n#include "video_core/rgds_visibility.h"')
        for operation in ['Run', 'Step']:
            anchor = f'void ARM_{variant}::{operation}() {{'
            replace(filename, anchor, anchor + '''
    if (RgdsVisibility::Recording()) {
        RgdsVisibility::Opaque(1);
    }''')

    for path, content in changes.items():
        path.write_text(content)
    shutil.copy2(Path(__file__).with_name('visibility-cpu.h'), source / header)


if __name__ == '__main__':
    apply(Path(sys.argv[1]))
