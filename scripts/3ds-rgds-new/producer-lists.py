#!/usr/bin/env python3
"""Log actual PICA command-list ranges and the active guest ARM11 thread."""

import argparse
from pathlib import Path


GPU = Path("src/video_core/gpu.cpp")
PICA = Path("src/video_core/pica/pica_core.cpp")
CORE = Path("src/core/core.cpp")
FILES = (GPU, PICA, CORE)
HEADER = Path("src/video_core/rgds_producer_lists.h")


def install(root: Path) -> None:
    patches = {name: (root / name).read_text() for name in FILES}

    def replace(file, before, after):
        if patches[file].count(before) != 1:
            raise ValueError(f"{file}: expected one list tracing anchor {before!r}")
        patches[file] = patches[file].replace(before, after, 1)

    include = '#include "video_core/rgds_producer_lists.h"'
    for file, anchor in ((GPU, '#include "core/core_timing.h"'),
                         (CORE, '#include "core/core.h"'),
                         (PICA, '#include "video_core/pica/pica_core.h"')):
        replace(file, anchor, f"{anchor}\n{include}")

    replace(GPU, '#include "core/core.h"', '#include "core/arm/arm_interface.h"\n#include "core/core.h"')
    replace(GPU, '''    impl->pica.ProcessCmdList(addr, size,
                              !right_eye_disabler->ShouldAllowCmdQueueTrigger(addr, size));''',
            '''    const auto sender_pc = RgdsProducer::enabled && RgdsProducer::active_tid
                               ? impl->system.GetRunningCore().GetPC()
                               : 0;
    const RgdsProducer::SubmitScope producer{sender_pc};
    impl->pica.ProcessCmdList(addr, size,
                              !right_eye_disabler->ShouldAllowCmdQueueTrigger(addr, size));''')
    replace(PICA, '''    cmd_list.Reset(list, head, size);

    bool stop_requested''',
            '''    RgdsProducer::List("root", list, head, size);
    cmd_list.Reset(list, head, size);

    bool stop_requested''')
    replace(PICA, '''        cmd_list.Reset(addr, head, size);
        break;''',
            '''        RgdsProducer::List("jump", addr, head, size);
        cmd_list.Reset(addr, head, size);
        break;''')
    anchor = 'static void ExecuteCore(ARM_Interface& core, Kernel::Thread* thread, bool tight_loop) {'
    replace(CORE, anchor, anchor + '\n    RgdsProducer::Thread(thread ? thread->GetThreadId() : 0, core.GetID());')

    for file, content in patches.items():
        (root / file).write_text(content)
    (root / HEADER).write_bytes(Path(__file__).with_name("producer-lists.h").read_bytes())


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path, nargs="?")
    modes = parser.add_mutually_exclusive_group()
    modes.add_argument("--files", action="store_true")
    modes.add_argument("--created", action="store_true")
    args = parser.parse_args()
    if args.files:
        print(*FILES, sep="\n")
    elif args.created:
        print(HEADER)
    elif args.source is None:
        parser.error("pass an Azahar source directory")
    else:
        install(args.source)


if __name__ == "__main__":
    main()
