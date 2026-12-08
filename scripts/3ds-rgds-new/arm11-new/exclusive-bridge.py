#!/usr/bin/env python3
"""Expose stopped A32 exclusive word accesses to the independent CPU harness."""

import argparse
from pathlib import Path


DYNARMIC = Path("externals/dynarmic/src/dynarmic")
API = DYNARMIC / "interface/A32/a32.h"
AARCH64 = DYNARMIC / "backend/arm64/a32_interface.cpp"
BRIDGE = Path("src/core/arm/rgds_arm11/exclusive-bridge.h")


def replace(source, before, after):
    if source.count(before) != 1:
        raise ValueError(f"Expected one ARM11 exclusive bridge anchor: {before!r}")
    return source.replace(before, after, 1)


def install(root):
    api = (root / API).read_text()
    api = replace(api, '    void ClearExclusiveState();\n', '''    void ClearExclusiveState();

#if defined(__aarch64__)
    /// Access the configured exclusive monitor while this JIT is stopped.
    /// The caller must validate an ordinary aligned word address. False means
    /// the operation was declined before any CPU or memory state changed.
    bool TryReadExclusiveWord(VAddr address, std::uint32_t& word);
    bool TryWriteExclusiveWord(VAddr address, std::uint32_t word, bool& stored);
#endif
''')
    implementation = (root / AARCH64).read_text()
    implementation = replace(implementation, '#include "dynarmic/interface/A32/a32.h"',
                             '#include "dynarmic/interface/A32/a32.h"\n'
                             '#include "dynarmic/interface/exclusive_monitor.h"')
    mark = '''    void ClearExclusiveState() {
        current_state.exclusive_state = false;
    }
'''
    implementation = replace(implementation, mark, mark + '''
    bool TryReadExclusiveWord(VAddr address, u32& word) {
        if (jit_interface->is_executing || !conf.global_monitor || (address & 3) != 0 ||
            Atomic::Load(&halt_reason) != 0) {
            return false;
        }
        // Match CallbackOnlyEmitExclusiveReadMemory and its A32 trampoline.
        current_state.exclusive_state = true;
        word = conf.global_monitor->ReadAndMark<u32>(conf.processor_id, address, [&] {
            return conf.callbacks->MemoryRead32(address);
        });
        return true;
    }

    bool TryWriteExclusiveWord(VAddr address, u32 word, bool& stored) {
        if (jit_interface->is_executing || !conf.global_monitor || (address & 3) != 0 ||
            Atomic::Load(&halt_reason) != 0) {
            return false;
        }
        stored = false;
        if (current_state.exclusive_state) {
            // Reuse both the local reservation and the global expected-value CAS.
            current_state.exclusive_state = false;
            stored = conf.global_monitor->DoExclusiveOperation<u32>(conf.processor_id, address,
                [&](u32 expected) { return conf.callbacks->MemoryWriteExclusive32(address, word, expected); });
        }
        return true;
    }
''')
    mark = '''void Jit::ClearExclusiveState() {
    impl->ClearExclusiveState();
}
'''
    implementation = replace(implementation, mark, mark + '''
bool Jit::TryReadExclusiveWord(VAddr address, std::uint32_t& word) {
    return impl->TryReadExclusiveWord(address, word);
}

bool Jit::TryWriteExclusiveWord(VAddr address, std::uint32_t word, bool& stored) {
    return impl->TryWriteExclusiveWord(address, word, stored);
}
''')
    bridge = root / BRIDGE
    bridge.parent.mkdir(parents=True, exist_ok=True)
    bridge.write_bytes(Path(__file__).with_name("exclusive-bridge.h").read_bytes())
    (root / API).write_text(api)
    (root / AARCH64).write_text(implementation)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path, nargs="?")
    modes = parser.add_mutually_exclusive_group()
    modes.add_argument("--files", action="store_true")
    modes.add_argument("--created", action="store_true")
    args = parser.parse_args()
    if args.files:
        print(API, AARCH64, sep="\n")
    elif args.created:
        print(BRIDGE)
    elif args.source is not None:
        install(args.source)
    else:
        parser.error("pass an Azahar source directory")


if __name__ == "__main__":
    main()
