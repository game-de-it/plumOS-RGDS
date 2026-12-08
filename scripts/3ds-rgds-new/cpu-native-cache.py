#!/usr/bin/env python3
"""Add a private relinkable ARM64 machine-code cache to the pinned A32 backend."""

import argparse
from pathlib import Path
import re


DYNARMIC = Path("externals/dynarmic/src/dynarmic")
BACKEND = DYNARMIC / "backend/arm64"
ARM_CORE = Path("src/core/arm/dynarmic/arm_dynarmic.cpp")
CONFIG = DYNARMIC / "interface/A32/config.h"
FILES = (*[BACKEND / path for path in (
    "a32_address_space.cpp", "a32_address_space.h", "address_space.cpp", "address_space.h",
    "emit_arm64.h", "emit_arm64.cpp", "emit_arm64_a32_coprocessor.cpp",
    "emit_arm64_vector_floating_point.cpp",
)], ARM_CORE, CONFIG)
HEADER = BACKEND / "rgds_native_cache.h"


def replace(contents: str, before: str, after: str) -> str:
    if contents.count(before) != 1:
        raise ValueError(f"Expected one native-cache anchor: {before!r}")
    return contents.replace(before, after)


def install(root: Path) -> None:
    changed = {name: (root / name).read_text() for name in FILES}

    def edit(file, *changes):
        path = BACKEND / file if isinstance(file, str) else file
        for before, after in changes:
            changed[path] = replace(changed[path], before, after)

    edit(CONFIG, (
        "    bool very_verbose_debugging_output = false;",
        """    bool very_verbose_debugging_output = false;

    // Enable only when translation hooks and tick costs depend on guest code
    // and the executable build, and all literal memory reads stay dynamic.
    bool rgds_native_cache = false;
    // A nonnull page-table entry is equivalent to MemoryReadCode, with no
    // per-read hooks. Special and unmapped pages must leave null entries.
    bool rgds_native_cache_plain_page_table = false;""",
    ))
    edit(ARM_CORE, (
        "    config.define_unpredictable_behaviour = true;",
        """    config.define_unpredictable_behaviour = true;
    config.rgds_native_cache = true;
    config.rgds_native_cache_plain_page_table = true;""",
    ))

    edit("emit_arm64.h", (
        "    size_t size;",
        "    size_t size;\n    bool rgds_unshareable = false;",
    ))
    edit("emit_arm64.cpp", (
        "    ctx.reg_alloc.PrepareForCall(args[1], args[2], args[3]);",
        "    ctx.ebi.rgds_unshareable = true;\n    ctx.reg_alloc.PrepareForCall(args[1], args[2], args[3]);",
    ))
    edit("emit_arm64_vector_floating_point.cpp", (
        "    code.MOV(Xscratch0, mcl::bit_cast<u64>(fn));",
        "    ctx.ebi.rgds_unshareable = true;\n    code.MOV(Xscratch0, mcl::bit_cast<u64>(fn));",
    ))
    coproc = BACKEND / "emit_arm64_a32_coprocessor.cpp"
    # Every straight absolute host pointer returned by a coprocessor compile
    # hook makes the body non-portable. Unlinked callback-free IR is retained.
    changed[coproc], count = re.subn(
        r"(?m)^([ ]*)(code\.MOV\(.+reinterpret_cast<u64>.+;)$",
        r"\1ctx.ebi.rgds_unshareable = true;\n\1\2",
        changed[coproc],
    )
    if count != 8:
        raise ValueError(f"Expected eight coprocessor pointer sites, got {count}")

    edit("address_space.h", (
        "#include <optional>",
        "#include <optional>\n#include <span>",
    ), (
        "    virtual EmitConfig GetEmitConfig() = 0;",
        """    virtual EmitConfig GetEmitConfig() = 0;
    virtual CodePtr LoadNativeBlock(IR::LocationDescriptor) { return nullptr; }
    virtual void SaveNativeBlock(const IR::Block&, const EmittedBlockInfo&) {}
    CodePtr InstallNativeBlock(IR::LocationDescriptor descriptor, EmittedBlockInfo info,
                               std::span<const std::byte> body, bool fast_install);
    void LinkEmittedBlock(IR::LocationDescriptor descriptor, EmittedBlockInfo& info,
                          bool fast_install = false);""",
    ), (
        "    void Link(EmittedBlockInfo& block);",
        "    void Link(EmittedBlockInfo& block, bool fast_install = false);",
    ), (
        "    void RelinkForDescriptor(IR::LocationDescriptor target_descriptor, CodePtr target_ptr);",
        """    void RelinkForDescriptor(IR::LocationDescriptor target_descriptor, CodePtr target_ptr,
                             bool fast_install = false);""",
    ))

    edit("address_space.cpp", (
        "#include <cstdio>",
        "#include <algorithm>\n#include <cstdio>\n#include <cstring>",
    ), (
        """CodePtr AddressSpace::GetOrEmit(IR::LocationDescriptor descriptor) {
    if (CodePtr block_entry = Get(descriptor)) {
        return block_entry;
    }""",
        """CodePtr AddressSpace::GetOrEmit(IR::LocationDescriptor descriptor) {
    if (CodePtr block_entry = Get(descriptor)) {
        return block_entry;
    }
    if (CodePtr block_entry = LoadNativeBlock(descriptor)) {
        return block_entry;
    }""",
    ), (
        """    ASSERT(block_entries.insert({block.Location(), block_info.entry_point}).second);
    ASSERT(reverse_block_entries.insert({block_info.entry_point, block.Location()}).second);
    ASSERT(block_infos.insert({block_info.entry_point, block_info}).second);

    Link(block_info);
    RelinkForDescriptor(block.Location(), block_info.entry_point);

    mem.invalidate(reinterpret_cast<u32*>(block_info.entry_point), block_info.size);
    ProtectCodeMemory();

    RegisterNewBasicBlock(block, block_info);

    return block_info;
}""",
        """    SaveNativeBlock(block, block_info);
    LinkEmittedBlock(block.Location(), block_info);
    RegisterNewBasicBlock(block, block_info);
    return block_info;
}

CodePtr AddressSpace::InstallNativeBlock(IR::LocationDescriptor descriptor, EmittedBlockInfo info,
                                         std::span<const std::byte> body, bool fast_install) {
    if (GetRemainingSize() < 1024 * 1024) {
        ClearCache();
    }
    UnprotectCodeMemory();
    info.entry_point = code.xptr<CodePtr>();
    info.size = body.size();
    std::memcpy(code.wptr<std::byte*>(), body.data(), body.size());
    code.set_offset(code.offset() + static_cast<std::ptrdiff_t>(body.size()));
    const auto entry_point = info.entry_point;
    LinkEmittedBlock(descriptor, info, fast_install);
    return entry_point;
}

void AddressSpace::LinkEmittedBlock(IR::LocationDescriptor descriptor, EmittedBlockInfo& info,
                                    bool fast_install) {
    const auto entry_point = info.entry_point;
    const auto size = info.size;
    ASSERT(block_entries.insert({descriptor, entry_point}).second);
    ASSERT(reverse_block_entries.insert({entry_point, descriptor}).second);
    if (fast_install) {
        const auto [it, inserted] = block_infos.try_emplace(entry_point, std::move(info));
        ASSERT(inserted);
        Link(it.value(), true);
    } else {
        ASSERT(block_infos.insert({entry_point, info}).second);
        Link(info);
    }
    RelinkForDescriptor(descriptor, entry_point, fast_install);

    mem.invalidate(reinterpret_cast<u32*>(entry_point), size);
    ProtectCodeMemory();
}""",
    ), (
        "void AddressSpace::Link(EmittedBlockInfo& block_info) {",
        "void AddressSpace::Link(EmittedBlockInfo& block_info, bool fast_install) {",
    ), (
        """    for (auto [target_descriptor, list] : block_info.block_relocations) {
        block_references[target_descriptor].insert(block_info.entry_point);
        LinkBlockLinks(block_info.entry_point, Get(target_descriptor), list);
    }""",
        """    const auto register_links = [&](const auto& target_descriptor, const auto& list) {
        block_references[target_descriptor].insert(block_info.entry_point);
        LinkBlockLinks(block_info.entry_point, Get(target_descriptor), list);
    };
    if (fast_install) {
        for (const auto& [target_descriptor, list] : block_info.block_relocations) {
            register_links(target_descriptor, list);
        }
    } else {
        for (auto [target_descriptor, list] : block_info.block_relocations) {
            register_links(target_descriptor, list);
        }
    }""",
    ), (
        """void AddressSpace::RelinkForDescriptor(IR::LocationDescriptor target_descriptor, CodePtr target_ptr) {
    for (auto code_ptr : block_references[target_descriptor]) {""",
        """void AddressSpace::RelinkForDescriptor(IR::LocationDescriptor target_descriptor, CodePtr target_ptr,
                                       bool fast_install) {
    const auto references = fast_install ? block_references.find(target_descriptor)
                                         : block_references.try_emplace(target_descriptor).first;
    if (references == block_references.end()) {
        return;
    }
    for (auto code_ptr : references->second) {""",
    ), (
        """                LinkBlockLinks(block_info.entry_point, target_ptr, relocation_iter->second);
            }

            mem.invalidate(reinterpret_cast<u32*>(block_info.entry_point), block_info.size);""",
        """                const auto& relocations = relocation_iter->second;
                LinkBlockLinks(block_info.entry_point, target_ptr, relocations);
                if (fast_install && !relocations.empty()) {
                    auto start = relocations.front().code_offset;
                    auto end = start;
                    for (const auto& reloc : relocations) {
                        const auto width = reloc.type == BlockRelocationType::Branch ? 4 : 8;
                        start = std::min(start, reloc.code_offset);
                        end = std::max(end, reloc.code_offset + width);
                    }
                    mem.invalidate(reinterpret_cast<u32*>(block_info.entry_point + start), end - start);
                    continue;
                }
            }

            mem.invalidate(reinterpret_cast<u32*>(block_info.entry_point), block_info.size);""",
    ))

    edit("a32_address_space.h", (
        "struct EmittedBlockInfo;",
        "struct EmittedBlockInfo;\nnamespace RgdsNative { class Cache; }",
    ), (
        "    BlockRangeInformation<u32> block_ranges;",
        """    BlockRangeInformation<u32> block_ranges;
    std::unique_ptr<RgdsNative::Cache> rgds_native_cache;
    CodePtr LoadNativeBlock(IR::LocationDescriptor descriptor) override;
    void SaveNativeBlock(const IR::Block& block, const EmittedBlockInfo& info) override;""",
    ))
    source = changed[BACKEND / "a32_address_space.cpp"]
    edit("a32_address_space.cpp", (
        '#include "dynarmic/backend/arm64/stack_layout.h"',
        '#include "dynarmic/backend/arm64/stack_layout.h"\n#include "dynarmic/backend/arm64/rgds_native_cache.h"',
    ), (
        "    EmitPrelude();\n}",
        "    rgds_native_cache = RgdsNative::Cache::Create(this->conf);\n    EmitPrelude();\n}",
    ), (
        "    IR::Block ir_block = A32::Translate(A32::LocationDescriptor{descriptor}, conf.callbacks, {conf.arch_version, conf.define_unpredictable_behaviour, conf.hook_hint_instructions});",
        """    const A32::LocationDescriptor location{descriptor};
    auto* callbacks = rgds_native_cache ? rgds_native_cache->BeginTranslation(location.SingleStepping()) : conf.callbacks;
    IR::Block ir_block = A32::Translate(location, callbacks, {conf.arch_version, conf.define_unpredictable_behaviour, conf.hook_hint_instructions});""",
    ), (
        "        Optimization::A32ConstantMemoryReads(ir_block, conf.callbacks);",
        """        if (!rgds_native_cache) {
            Optimization::A32ConstantMemoryReads(ir_block, conf.callbacks);
        }""",
    ), (
        "void A32AddressSpace::InvalidateCacheRanges(",
        """CodePtr A32AddressSpace::LoadNativeBlock(IR::LocationDescriptor descriptor) {
    if (!rgds_native_cache || rgds_native_cache->Recording() || A32::LocationDescriptor{descriptor}.SingleStepping()) {
        return nullptr;
    }
    const auto entry = rgds_native_cache->Find(descriptor);
    if (!entry) {
        return nullptr;
    }
    EmittedBlockInfo info{};
    if (rgds_native_cache->Fast()) {
        info.relocations.reserve(entry->reloc_count);
    }
    for (size_t i = 0; i < entry->reloc_count; ++i) {
        const auto reloc = entry->Reloc(i);
        if (reloc.kind == RgdsNative::RelocKind::Prelude) {
            info.relocations.push_back({reloc.offset, static_cast<LinkTarget>(reloc.value)});
        } else {
            const auto type = reloc.kind == RgdsNative::RelocKind::GuestBranch ? BlockRelocationType::Branch : BlockRelocationType::MoveToScratch1;
            info.block_relocations[IR::LocationDescriptor{reloc.value}].push_back({reloc.offset, type});
        }
    }
    auto* start = InstallNativeBlock(descriptor, std::move(info), entry->code, rgds_native_cache->Fast());
    const u32 first = entry->Word(0).address;
    const u32 last = std::max(entry->end - 1, entry->Word(entry->word_count - 1).address + 3);
    block_ranges.AddRange(boost::icl::discrete_interval<u32>::closed(first, last), descriptor);
    return start;
}

void A32AddressSpace::SaveNativeBlock(const IR::Block& block, const EmittedBlockInfo& info) {
    if (rgds_native_cache && !A32::LocationDescriptor{block.Location()}.SingleStepping()) {
        rgds_native_cache->Record(block.Location(), A32::LocationDescriptor{block.EndLocation()}.PC(), info);
    }
}

void A32AddressSpace::InvalidateCacheRanges(""",
    ))
    if "A32AddressSpace::~A32AddressSpace()" not in source:
        edit("a32_address_space.h", (
            "    explicit A32AddressSpace(const A32::UserConfig& conf);",
            "    explicit A32AddressSpace(const A32::UserConfig& conf);\n    ~A32AddressSpace() override;",
        ))
        edit("a32_address_space.cpp", (
            "IR::Block A32AddressSpace::GenerateIR(",
            "A32AddressSpace::~A32AddressSpace() = default;\n\nIR::Block A32AddressSpace::GenerateIR(",
        ))

    for path, contents in changed.items():
        (root / path).write_text(contents)
    (root / HEADER).write_bytes(Path(__file__).with_name("cpu-native-cache.h").read_bytes())


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("source", type=Path, nargs="?")
    modes = cli.add_mutually_exclusive_group()
    modes.add_argument("--files", action="store_true")
    modes.add_argument("--created", action="store_true")
    args = cli.parse_args()
    if args.files or args.created:
        print(*(FILES if args.files else (HEADER,)), sep="\n")
    elif args.source is not None:
        install(args.source)
    else:
        cli.error("pass the Azahar source directory")


if __name__ == "__main__":
    main()
