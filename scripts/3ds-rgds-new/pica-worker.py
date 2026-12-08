#!/usr/bin/env python3
"""Install the synchronous, core-pinned PICA command worker overlay."""

import argparse
from pathlib import Path


BACKEND = Path("src/video_core")
FILES = (BACKEND / "gpu.cpp", BACKEND / "gpu_impl.h")
GENERATED = BACKEND / "rgds_pica_worker.h"


def replace(source: str, before: str, after: str) -> str:
    if source.count(before) != 1:
        raise ValueError(f"Expected one PICA worker anchor: {before!r}")
    return source.replace(before, after, 1)


def install(root: Path) -> None:
    gpu, impl = [root / file for file in FILES]
    implementation = impl.read_text()
    implementation = replace(
        implementation,
        '#include "video_core/video_core.h"',
        '#include "video_core/video_core.h"\n'
        '#if defined(__linux__) && defined(ENABLE_VULKAN)\n'
        '#include "video_core/rgds_pica_worker.h"\n'
        '#endif',
    )
    implementation = replace(
        implementation,
        "    Service::GSP::InterruptHandler signal_interrupt;",
        "    Service::GSP::InterruptHandler signal_interrupt;\n"
        "#if defined(__linux__) && defined(ENABLE_VULKAN)\n"
        "    Rgds::PicaWorker pica_worker;\n"
        "#endif",
    )
    source = gpu.read_text()
    source = replace(source, '    impl->pica.SetInterruptHandler(handler);',
                     '''#if defined(__linux__) && defined(ENABLE_VULKAN)
    if (Rgds::PicaWorker::Requested()) {
        Service::GSP::InterruptHandler on_owner = [this](auto id, auto delay) {
            impl->pica_worker.OnOwner([&] { impl->signal_interrupt(id, delay); });
        };
        impl->pica.SetInterruptHandler(on_owner);
        return;
    }
#endif
    impl->pica.SetInterruptHandler(handler);''')
    source = replace(source, '''    impl->pica.ProcessCmdList(addr, size,
                              !right_eye_disabler->ShouldAllowCmdQueueTrigger(addr, size));''',
                     '''    const bool ignore_list = !right_eye_disabler->ShouldAllowCmdQueueTrigger(addr, size);
    const auto process = [&] { impl->pica.ProcessCmdList(addr, size, ignore_list); };
#if defined(__linux__) && defined(ENABLE_VULKAN)
    if (!ignore_list && !impl->debug_context &&
        Settings::values.graphics_api.GetValue() == Settings::GraphicsAPI::Vulkan) {
        impl->pica_worker.Run(process);
    } else
#endif
    {
        process();
    }''')
    source = replace(source, '    // Reschedule recurrent event',
                     '''#if defined(__linux__) && defined(ENABLE_VULKAN)
    impl->pica_worker.OnVBlank();
#endif

    // Reschedule recurrent event''')
    (root / GENERATED).write_bytes(Path(__file__).with_name("pica-worker.h").read_bytes())
    gpu.write_text(source)
    impl.write_text(implementation)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path, nargs="?")
    paths = parser.add_mutually_exclusive_group()
    paths.add_argument("--files", action="store_true")
    paths.add_argument("--created", action="store_true")
    args = parser.parse_args()
    if args.files:
        print(*FILES, sep="\n")
    elif args.created:
        print(GENERATED)
    elif args.source is None:
        parser.error("pass an Azahar source directory")
    else:
        install(args.source)
