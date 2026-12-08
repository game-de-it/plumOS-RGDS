"""Add the RGDS window and the native Azahar executable to the pinned source."""

from pathlib import Path
import subprocess
import sys

source = Path(sys.argv[1]) / "src"
support = Path(__file__).parent


def replace_once(path, original, replacement):
    text = path.read_text()
    if replacement in text:
        return
    if text.count(original) != 1:
        raise ValueError(f"Azahar source anchor changed in {path}: {original}")
    path.write_text(text.replace(original, replacement, 1))


def remove_legacy_patch(path, original, patched):
    text = path.read_text()
    if patched in text:
        path.write_text(text.replace(patched, original, 1))


def native_patch_command(name):
    return ["patch", "--force", "-p1", "-d", str(source.parent), "-i",
            str((support / name).resolve())]


def is_native_patch_applied(name):
    # --force prevents patch from silently testing the opposite direction.
    result = subprocess.run(native_patch_command(name) + ["--dry-run", "--reverse"],
                            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                            check=False)
    return result.returncode == 0


native_patches = ("native-fragment.patch", "native-tev.patch", "native-lighting.patch",
                  "native-tev-stage.patch", "native-tev-rounding.patch", "native-tev-combiner.patch",
                  "native-tev-range.patch", "native-tev-precision.patch")
first_pending = next((index + 1 for index in reversed(range(len(native_patches)))
                      if is_native_patch_applied(native_patches[index])), 0)
for name in native_patches[first_pending:]:
    command = native_patch_command(name)
    subprocess.run(command + ["--dry-run", "--forward"], check=True)
    subprocess.run(command + ["--forward"], check=True)
    subprocess.run(command + ["--dry-run", "--reverse"], check=True,
                   stdout=subprocess.DEVNULL)


window_header = source / "core/frontend/emu_window.h"
replace_once(window_header, "    LibRetro,\n",
             "    LibRetro,\n    RgdsDisplay,\n")
replace_once(window_header, "#include <memory>\n",
             "#include <memory>\n#include <string_view>\n")
replace_once(window_header, "    virtual void PollEvents() = 0;\n",
             "    virtual void PollEvents() = 0;\n"
             "    virtual std::string_view GetFpsOverlayText() const { return {}; }\n")
replace_once(window_header, "    virtual std::string_view GetFpsOverlayText() const { return {}; }\n",
             "    virtual std::string_view GetFpsOverlayText() const { return {}; }\n"
             "    virtual bool IsThirtyFpsPresentation() const { return false; }\n")
replace_once(window_header, "    virtual bool IsThirtyFpsPresentation() const { return false; }\n",
             "    virtual bool IsThirtyFpsPresentation() const { return false; }\n"
             "    virtual u64 GetThirtyFpsSlot() const { return 0; }\n")
remove_legacy_patch(window_header, "    virtual u64 GetThirtyFpsSlot() const { return 0; }\n",
             "    virtual u64 GetThirtyFpsSlot() const { return 0; }\n"
             "    virtual bool IsThirtyFpsGuestRender() const { return false; }\n"
             "    virtual void ReportRgdsDrawnFrame() {}\n"
             "    void SetRgdsGpuFrameSkipped(bool skipped) { rgds_gpu_frame_skipped = skipped; }\n"
             "    bool WasRgdsGpuFrameSkipped() const { return rgds_gpu_frame_skipped; }\n")
remove_legacy_patch(window_header, "    WindowSystemInfo window_info;\n",
             "    WindowSystemInfo window_info;\n    bool rgds_gpu_frame_skipped{};\n")

# Undo the original RGDS guest draw skipping in builds that reuse a prepared source tree.
# Presentation is capped after drawing so the game's framebuffer transfers remain intact.
gpu = source / "video_core/gpu.cpp"
remove_legacy_patch(gpu, '#include "core/core_timing.h"\n',
             '#include "core/core_timing.h"\n#include "core/frontend/emu_window.h"\n')
# Upgrade source trees prepared by the previous native build.
gpu_text = gpu.read_text()
legacy_gpu = gpu_text.replace('''        if (impl->renderer && !impl->pica.IsSkippingRgdsDraws()) {
            impl->renderer->GetRenderWindow().ReportRgdsDrawnFrame();
        }
''', '').replace('''    auto& window = impl->renderer->GetRenderWindow();
    const bool skipped = impl->pica.IsSkippingRgdsDraws();
    window.SetRgdsGpuFrameSkipped(skipped);
    impl->renderer->SwapBuffers();
    // Keep both guest VBlank interrupts and their game updates at the native rate.
    // Alternate PICA rendering so scanout can hold the last fully drawn frame.
    impl->pica.SetRgdsDrawSkipping(window.IsThirtyFpsGuestRender() && !skipped);
''', '    impl->renderer->SwapBuffers();\n').replace('''    if constexpr (Archive::is_loading::value) {
        impl->pica.SetRgdsDrawSkipping(false);
    }
''', '')
if legacy_gpu != gpu_text:
    gpu.write_text(legacy_gpu)

gpu_impl = source / "video_core/gpu_impl.h"
remove_legacy_patch(gpu_impl, '#pragma once\n', '#pragma once\n\n#include <unordered_set>\n')
remove_legacy_patch(gpu_impl, "    Pica::PicaCore pica;\n",
             "    Pica::PicaCore pica;\n"
             "    std::unordered_set<PAddr> rgds_incomplete_lcd_buffers;\n"
             "    bool rgds_top_buffer_swapped{};\n")
remove_legacy_patch(gpu, "        impl->system.perf_stats->EndGameFrame();\n",
             "        impl->system.perf_stats->EndGameFrame();\n"
             "        impl->rgds_top_buffer_swapped = true;\n")
remove_legacy_patch(gpu, "                impl->sw_blitter->DisplayTransfer(config);\n            }\n", '''                impl->sw_blitter->DisplayTransfer(config);
            }
            // The LCD can latch a transfer after the VBlank in which it was made.
            // Track incomplete scanout buffers by destination, across those VBlanks.
            if (config.output_width == 240 &&
                (config.output_height == 400 || config.output_height == 320)) {
                const auto destination = config.GetPhysicalOutputAddress();
                if (impl->pica.IsSkippingRgdsDraws()) {
                    impl->rgds_incomplete_lcd_buffers.insert(destination);
                } else {
                    impl->rgds_incomplete_lcd_buffers.erase(destination);
                }
            }
''')
remove_legacy_patch(gpu, "    impl->renderer->SwapBuffers();\n", '''    auto& window = impl->renderer->GetRenderWindow();
    const bool skipped = impl->pica.IsSkippingRgdsDraws();
    const auto incomplete = [this](const Pica::FramebufferConfig& framebuffer) {
        const auto address = framebuffer.active_fb == 0 ? framebuffer.address_left1
                                                       : framebuffer.address_left2;
        return impl->rgds_incomplete_lcd_buffers.contains(address);
    };
    const auto& lcd = impl->pica.regs.framebuffer_config;
    if (!window.IsThirtyFpsPresentation() && !skipped) {
        impl->rgds_incomplete_lcd_buffers.clear();
    }
    const bool hold_frame = skipped || (!impl->rgds_incomplete_lcd_buffers.empty() &&
                                       (incomplete(lcd[0]) || incomplete(lcd[1])));
    window.SetRgdsGpuFrameSkipped(hold_frame);
    const bool complete_top_frame = impl->rgds_top_buffer_swapped && !hold_frame;
    if (complete_top_frame) {
        window.ReportRgdsDrawnFrame();
    }
    impl->rgds_top_buffer_swapped = false;
    impl->renderer->SwapBuffers();
    // Keep the guest VBlank interrupts at their native rate. Arm the next skip
    // after a complete frame so an idle VBlank cannot suppress the first redraw.
    impl->pica.SetRgdsDrawSkipping(window.IsThirtyFpsGuestRender() && complete_top_frame);
''')
remove_legacy_patch(gpu, "    ar & impl->pica;\n",
             "    ar & impl->pica;\n"
             "    if constexpr (Archive::is_loading::value) {\n"
             "        impl->pica.SetRgdsDrawSkipping(false);\n"
             "        impl->rgds_incomplete_lcd_buffers.clear();\n"
             "        impl->rgds_top_buffer_swapped = false;\n"
             "    }\n")

pica_header = source / "video_core/pica/pica_core.h"
remove_legacy_patch(pica_header, "    void BindRasterizer(VideoCore::RasterizerInterface* rasterizer);\n",
             "    void BindRasterizer(VideoCore::RasterizerInterface* rasterizer);\n"
             "    void SetRgdsDrawSkipping(bool skip) { rgds_skip_draws = skip; }\n"
             "    bool IsSkippingRgdsDraws() const { return rgds_skip_draws; }\n")
remove_legacy_patch(pica_header, "    PrimitiveAssembler primitive_assembler;\n",
             "    PrimitiveAssembler primitive_assembler;\n    bool rgds_skip_draws{};\n")
pica = source / "video_core/pica/pica_core.cpp"
remove_legacy_patch(pica, "void PicaCore::DrawImmediate() {",
             """void PicaCore::DrawImmediate() {
    if (rgds_skip_draws) {
        immediate.current_attribute = 0;
        immediate.reset_geometry_pipeline = true;
        return;
    }
""")
remove_legacy_patch(pica, "    // Attempt to use hardware vertex shaders if possible.\n",
             """    // Draw skipping retains register writes, transfers and command-list completion.
    if (rgds_skip_draws && regs.internal.pipeline.use_gs != PipelineRegs::UseGS::Yes) {
        primitive_assembler.Reset();
        return;
    }

    // Attempt to use hardware vertex shaders if possible.
""")

replace_once(window_header, "    virtual u64 GetThirtyFpsSlot() const { return 0; }\n",
             "    virtual u64 GetThirtyFpsSlot() const { return 0; }\n"
             "    virtual bool IsRgdsIntegerScaling() const { return false; }\n")

arm64_jit = source.parent / "externals/dynarmic/src/dynarmic/backend/arm64"
allocator_header = arm64_jit / "reg_alloc.h"
replace_once(allocator_header, "    int FindFreeSpill() const;", "    int FindFreeSpill();")
replace_once(allocator_header, "    std::array<HostLocInfo, SpillCount> spills;\n",
             "    std::array<HostLocInfo, SpillCount> spills;\n"
             "    size_t used_spill_slots{};\n")
allocator = arm64_jit / "reg_alloc.cpp"
replace_once(allocator, '''            ASSERT_MSG(ValueLocation(arg.GetInst()), "argument must already been defined");
            ValueInfo(arg.GetInst()).uses_this_inst++;
''', '''            const auto location = ValueLocation(arg.GetInst());
            ASSERT_MSG(location, "argument must already have been defined");
            ValueInfo(*location).uses_this_inst++;
''')
replace_once(allocator, '''    for (auto& spill : spills) {
        spill.UpdateUses();
    }
''', '''    for (size_t i = 0; i < used_spill_slots; ++i) {
        spills[i].UpdateUses();
    }
''')
replace_once(allocator, '''int RegAlloc::FindFreeSpill() const {
    const auto iter = std::find_if(spills.begin(), spills.end(), [](const HostLocInfo& info) { return info.values.empty(); });
    ASSERT_MSG(iter != spills.end(), "All spill locations are full");
    return static_cast<int>(iter - spills.begin());
}''', '''int RegAlloc::FindFreeSpill() {
    // Untouched spill slots start empty. Search only the slots used in this block.
    const auto used_end = spills.begin() + used_spill_slots;
    const auto iter = std::find_if(spills.begin(), used_end, [](const HostLocInfo& info) { return info.values.empty(); });
    if (iter != used_end) {
        return static_cast<int>(iter - spills.begin());
    }
    ASSERT_MSG(used_spill_slots < spills.size(), "All spill locations are full");
    return static_cast<int>(used_spill_slots++);
}''')
replace_once(allocator, '''    if (const auto iter = std::find_if(spills.begin(), spills.end(), contains_value); iter != spills.end()) {
        return HostLoc{HostLoc::Kind::Spill, static_cast<int>(iter - spills.begin())};
    }
''', '''    const auto used_end = spills.begin() + used_spill_slots;
    if (const auto iter = std::find_if(spills.begin(), used_end, contains_value); iter != used_end) {
        return HostLoc{HostLoc::Kind::Spill, static_cast<int>(iter - spills.begin())};
    }
''')
replace_once(allocator, '''    if (const auto iter = std::find_if(spills.begin(), spills.end(), contains_value); iter != spills.end()) {
        return *iter;
    }
''', '''    const auto used_end = spills.begin() + used_spill_slots;
    if (const auto iter = std::find_if(spills.begin(), used_end, contains_value); iter != used_end) {
        return *iter;
    }
''')
replace_once(arm64_jit / "emit_arm64.cpp", "        reg_alloc.AssertAllUnlocked();\n",
             "#ifndef NDEBUG\n        reg_alloc.AssertAllUnlocked();\n#endif\n")

renderer_header = source / "video_core/renderer_vulkan/renderer_vulkan.h"
overlay_includes = "#include <string>\n#include <vector>\n"
if overlay_includes not in renderer_header.read_text():
    replace_once(renderer_header, "#pragma once\n", "#pragma once\n\n" + overlay_includes)
replace_once(renderer_header, overlay_includes, "#include <chrono>\n" + overlay_includes)
replace_once(renderer_header, "    void DrawCursor(const Layout::FramebufferLayout& layout);",
             "    void DrawCursor(const Layout::FramebufferLayout& layout);\n"
             "    void DrawFpsOverlay(const Layout::FramebufferLayout& layout);")
replace_once(renderer_header, "    void DrawFpsOverlay(const Layout::FramebufferLayout& layout);\n",
             "    void DrawFpsOverlay(const Layout::FramebufferLayout& layout);\n"
             "    bool ShouldPresentRgdsFrame();\n")
if "    std::string fps_overlay_text;" not in renderer_header.read_text():
    replace_once(renderer_header, "    vk::ShaderModule cursor_vertex_shader{};",
                 "    std::string fps_overlay_text;\n"
                 "    std::vector<float> fps_overlay_vertices;\n\n"
                 "    vk::ShaderModule cursor_vertex_shader{};")
replace_once(renderer_header, "    std::vector<float> fps_overlay_vertices;\n",
             "    std::vector<float> fps_overlay_vertices;\n"
             "    std::chrono::steady_clock::time_point rgds_present_deadline{};\n")
replace_once(renderer_header, "    std::chrono::steady_clock::time_point rgds_present_deadline{};\n",
             "    std::chrono::steady_clock::time_point rgds_present_deadline{};\n"
             "    u64 rgds_present_slot{};\n")
renderer = source / "video_core/renderer_vulkan/renderer_vulkan.cpp"
replace_once(renderer, "    DrawCursor(layout);", "    DrawCursor(layout);\n    DrawFpsOverlay(layout);")
replace_once(renderer, "void RendererVulkan::DrawCursor(const Layout::FramebufferLayout& layout) {",
             '#include "video_core/renderer_vulkan/rgds_fps_overlay.inl"\n\n'
             "void RendererVulkan::DrawCursor(const Layout::FramebufferLayout& layout) {")
replace_once(renderer, """void RendererVulkan::SwapBuffers() {
    system.perf_stats->StartSwap();
    screenRendered = false;
""", """void RendererVulkan::SwapBuffers() {
    system.perf_stats->StartSwap();
    screenRendered = false;
    if (!ShouldPresentRgdsFrame() && !IsScreenshotPending()) {
        // Continue executing guest GPU work, audio, input and timing for this update.
        scheduler.Flush();
        system.perf_stats->EndSwap();
        rasterizer.TickFrame();
        EndFrame();
        return;
    }
""")

core_header = source / "core/core.h"
replace_once(core_header, "    void SaveState(u32 slot) const;\n",
             "    bool IsSaveStateRequestPending() const {\n"
             "        return save_state_request_status != SaveStateStatus::NONE;\n"
             "    }\n\n    void SaveState(u32 slot) const;\n")

savestate = source / "core/savestate.cpp"
replace_once(savestate, '''static std::string GetSaveStatePath(u64 program_id, u64 movie_id, u32 slot) {
    if (movie_id) {
        return fmt::format("{}{:016X}.movie{:016X}.{:02d}.cst",
                           FileUtil::GetUserPath(FileUtil::UserPath::StatesDir), program_id,
                           movie_id, slot);
    } else {
        return fmt::format("{}{:016X}.{:02d}.cst",
                           FileUtil::GetUserPath(FileUtil::UserPath::StatesDir), program_id, slot);
    }
}''', '''static std::string GetSaveStatePath(u64 program_id, u64 movie_id, u32 slot,
                                    bool for_save = false) {
    const auto filename = movie_id
                              ? fmt::format("{:016X}.movie{:016X}.{:02d}.cst", program_id, movie_id, slot)
                              : fmt::format("{:016X}.{:02d}.cst", program_id, slot);
    const auto& folder = FileUtil::GetUserPath(FileUtil::UserPath::StatesDir);
    const auto path = folder + filename;
    const auto& original_folder = FileUtil::GetDefaultUserPath(FileUtil::UserPath::StatesDir);
    // RGDS stores new states on the data partition and can still load older files in place.
    if (!for_save && folder != original_folder && !FileUtil::Exists(path)) {
        const auto original = original_folder + filename;
        if (FileUtil::Exists(original))
            return original;
    }
    return path;
}''')
replace_once(savestate, '''    const auto path = GetSaveStatePath(title_id, movie_id, slot);
    if (!FileUtil::CreateFullPath(path))''', '''    const auto path = GetSaveStatePath(title_id, movie_id, slot, true);
    if (!FileUtil::CreateFullPath(path))''')
state_source = source / "core/savestate.cpp"
replace_once(state_source, "#include <sstream>\n", "#include <sstream>\n#include <unistd.h>\n")
replace_once(state_source, '''    FileUtil::IOFile file(path, "wb");
    if (!file) {
        throw std::runtime_error("Could not open file " + path);
    }
''', '''    if (buffer.empty()) {
        throw std::runtime_error("Could not compress save state");
    }
    const auto temporary = fmt::format("{}.{}.tmp", path, getpid());
    FileUtil::IOFile file(temporary, "wb");
    if (!file) {
        throw std::runtime_error("Could not open file " + temporary);
    }
''')
replace_once(state_source, '''    if (file.WriteBytes(&header, sizeof(header)) != sizeof(header) ||
        file.WriteBytes(buffer.data(), buffer.size()) != buffer.size()) {
        throw std::runtime_error("Could not write to file " + path);
    }
''', '''    if (file.WriteBytes(&header, sizeof(header)) != sizeof(header) ||
        file.WriteBytes(buffer.data(), buffer.size()) != buffer.size() || !file.Close() ||
        !FileUtil::Rename(temporary, path)) {
        file.Close();
        FileUtil::Delete(temporary);
        throw std::runtime_error("Could not write to file " + path);
    }
''')
replace_once(state_source, '''        std::vector<u8> buffer(FileUtil::GetSize(path) - sizeof(CSTHeader));

        FileUtil::IOFile file(path, "rb");
''', '''        FileUtil::IOFile file(path, "rb");
        if (!file || file.GetSize() <= sizeof(CSTHeader)) {
            throw std::runtime_error("Invalid save state size");
        }
        std::vector<u8> buffer(file.GetSize() - sizeof(CSTHeader));
''')
replace_once(state_source, '''        decompressed = Common::Compression::DecompressDataZSTD(buffer);
    }
    std::istringstream sstream{''', '''        decompressed = Common::Compression::DecompressDataZSTD(buffer);
        if (decompressed.empty()) {
            throw std::runtime_error("Could not decompress save state");
        }
    }
    std::istringstream sstream{''')
platform = source / "video_core/renderer_vulkan/vk_platform.cpp"
replace_once(platform, "#include <memory>\n", "#include <algorithm>\n#include <memory>\n#include <stdexcept>\n")
replace_once(platform, "    boost::container::erase_if(layers, [&](const char* layer) -> bool {",
             "    const auto unavailable_layer = [&](const char* layer) -> bool {")
replace_once(platform, "        return false;\n    });\n\n    vk::InstanceCreateInfo instance_ci",
             "        return false;\n    };\n    layers.erase(std::remove_if(layers.begin(), layers.end(), unavailable_layer), layers.end());"
             "\n\n    vk::InstanceCreateInfo instance_ci")
anchor = "vk::SurfaceKHR CreateSurface(vk::Instance instance, const Frontend::EmuWindow& emu_window) {\n"
replace_once(platform, anchor,
             '#include "video_core/renderer_vulkan/rgds_direct_display.inl"\n\n' +
             anchor + "    if (emu_window.GetWindowInfo().type == Frontend::WindowSystemType::RgdsDisplay)\n"
             "        return CreateRgdsDisplaySurface(instance);\n\n")
replace_once(platform, "    case Frontend::WindowSystemType::Headless:\n        break;\n",
             "    case Frontend::WindowSystemType::Headless:\n        break;\n"
             "    case Frontend::WindowSystemType::RgdsDisplay:\n"
             "        extensions.push_back(VK_KHR_DISPLAY_EXTENSION_NAME);\n        break;\n")

# Render the game at native size. The taller RGDS swapchain holds the 1x upper
# image and the 2x lower image so KMS can scan out both regions without scaling.
swapchain_h = source / "video_core/renderer_vulkan/vk_swapchain.h"
replace_once(swapchain_h, "    void Create(u32 width, u32 height, vk::SurfaceKHR surface, bool low_refresh_rate);",
             "    void Create(u32 width, u32 height, vk::SurfaceKHR surface, bool low_refresh_rate,\n"
             "                bool rgds_integer = false);")
replace_once(swapchain_h, "    void SetSurfaceProperties();", "    void SetSurfaceProperties(bool rgds_integer);")
swapchain_cpp = swapchain_h.with_suffix(".cpp")
replace_once(swapchain_cpp, '#include "video_core/renderer_vulkan/vk_swapchain.h"\n',
             '#include "rgds-controls.h"\n#include "video_core/renderer_vulkan/vk_swapchain.h"\n')
replace_once(swapchain_cpp, "void Swapchain::Create(u32 width_, u32 height_, vk::SurfaceKHR surface_, bool low_refresh_rate_) {",
             "void Swapchain::Create(u32 width_, u32 height_, vk::SurfaceKHR surface_, bool low_refresh_rate_,\n"
             "                       bool rgds_integer) {")
replace_once(swapchain_cpp, "    SetSurfaceProperties();", "    SetSurfaceProperties(rgds_integer);")
replace_once(swapchain_cpp, "void Swapchain::SetSurfaceProperties() {",
             "void Swapchain::SetSurfaceProperties(bool rgds_integer) {")
replace_once(swapchain_cpp, "    // Select number of images in swap chain, we prefer one buffer in the background to work on\n",
             """    if (rgds_integer && height == RGDS_3DS_INTEGER_ATLAS_HEIGHT &&
        height >= capabilities.minImageExtent.height && height <= capabilities.maxImageExtent.height) {
        extent.height = height;
    }

    // Select number of images in swap chain, we prefer one buffer in the background to work on
""")
present = source / "video_core/renderer_vulkan/vk_present_window.cpp"
replace_once(present, '#include "core/frontend/emu_window.h"\n',
             '#include "core/frontend/emu_window.h"\n#include "rgds-controls.h"\n')
replace_once(present, "      swapchain{instance, emu_window.GetFramebufferLayout().width,\n",
             "      swapchain{instance, emu_window.GetWindowInfo().type == Frontend::WindowSystemType::RgdsDisplay\n"
             "                              ? 640 : emu_window.GetFramebufferLayout().width,\n")
copy_start = "void PresentWindow::CopyToSwapchain(Frame* frame) {\n"
old_copy_start = copy_start + """    const bool rgds_display = emu_window.GetWindowInfo().type == Frontend::WindowSystemType::RgdsDisplay;
    const u32 present_width = rgds_display ? 640 : frame->width;
"""
new_copy_start = copy_start + """    const bool rgds_display = emu_window.GetWindowInfo().type == Frontend::WindowSystemType::RgdsDisplay;
    const u32 present_width = rgds_display ? RGDS_3DS_PANEL_WIDTH : frame->width;
    const bool rgds_integer_requested = rgds_display && blit_supported && emu_window.IsRgdsIntegerScaling();
    const u32 present_height = rgds_integer_requested ? RGDS_3DS_INTEGER_ATLAS_HEIGHT : frame->height;
"""
replace_once(present, old_copy_start if old_copy_start in present.read_text() else copy_start,
             new_copy_start)
for old_width in ("frame->width", "present_width"):
    remove_legacy_patch(
        present, "        // Recreate the swapchain for the current RGDS layout.\n",
        f"        swapchain.Create({old_width}, frame->height, surface, low_refresh_rate);\n")
    remove_legacy_patch(
        present, "        // Compare the requested dimensions.\n",
        f"        swapchain.GetWidth() != {old_width} || swapchain.GetHeight() != frame->height;\n")
replace_once(present, "        // Recreate the swapchain for the current RGDS layout.\n",
             "        swapchain.Create(present_width, present_height, surface, low_refresh_rate,\n"
             "                         rgds_integer_requested);\n")
replace_once(present, "        // Compare the requested dimensions.\n",
             "        swapchain.GetWidth() != present_width || swapchain.GetHeight() != present_height;\n")
legacy_copy = """    if (rgds_display && extent.width == 640 && frame->width == 400) {
        auto copy = MakeImageCopy(frame->width, frame->height, extent.width, extent.height);
        copy.dstOffset.x = 120;
        cmdbuf.copyImage(frame->image, vk::ImageLayout::eTransferSrcOptimal, swapchain_image,
                         vk::ImageLayout::eTransferDstOptimal, copy);
    } else if (blit_supported) {
        """
panel_copy = """    if (rgds_display && extent.width == 640 && frame->width == 400) {
        auto copy = MakeImageCopy(frame->width, frame->height, extent.width, extent.height);
        copy.dstOffset.x = 120;
        if (rgds_two_panels) {
            auto upper = copy;
            upper.extent.height = 240;
            auto lower = upper;
            lower.srcOffset.x = 40;
            lower.srcOffset.y = 240;
            lower.dstOffset.x = 160;
            lower.dstOffset.y = 240;
            lower.extent.width = 320;
            // These two rectangles match the cropped regions scanned out by dual-kms.
            const std::array regions{upper, lower};
            cmdbuf.copyImage(frame->image, vk::ImageLayout::eTransferSrcOptimal, swapchain_image,
                             vk::ImageLayout::eTransferDstOptimal, regions);
        } else {
            cmdbuf.copyImage(frame->image, vk::ImageLayout::eTransferSrcOptimal, swapchain_image,
                             vk::ImageLayout::eTransferDstOptimal, copy);
        }
    } else if (blit_supported) {
        """
integer_panel_copy = panel_copy.replace("        if (rgds_two_panels) {", """        if (rgds_integer) {
            auto upper = copy;
            upper.extent.height = RGDS_3DS_SCREEN_HEIGHT;
            cmdbuf.copyImage(frame->image, vk::ImageLayout::eTransferSrcOptimal, swapchain_image,
                             vk::ImageLayout::eTransferDstOptimal, upper);
            auto lower = MakeImageBlit(RGDS_3DS_TOP_WIDTH, 2 * RGDS_3DS_SCREEN_HEIGHT,
                                       RGDS_3DS_PANEL_WIDTH, RGDS_3DS_INTEGER_ATLAS_HEIGHT);
            lower.srcOffsets[0] = vk::Offset3D{
                (RGDS_3DS_TOP_WIDTH - RGDS_3DS_BOTTOM_WIDTH) / 2, RGDS_3DS_SCREEN_HEIGHT, 0};
            lower.srcOffsets[1].x = (RGDS_3DS_TOP_WIDTH + RGDS_3DS_BOTTOM_WIDTH) / 2;
            lower.dstOffsets[0].y = RGDS_3DS_SCREEN_HEIGHT;
            cmdbuf.blitImage(frame->image, vk::ImageLayout::eTransferSrcOptimal, swapchain_image,
                             vk::ImageLayout::eTransferDstOptimal, lower, vk::Filter::eNearest);
        } else if (rgds_two_panels) {""")
if integer_panel_copy in present.read_text():
    pass
elif panel_copy in present.read_text():
    replace_once(present, panel_copy, integer_panel_copy)
elif legacy_copy in present.read_text():
    replace_once(present, legacy_copy, integer_panel_copy)
else:
    replace_once(present, "    if (blit_supported) {\n        cmdbuf.blitImage(frame->image,",
                 integer_panel_copy + "cmdbuf.blitImage(frame->image,")
replace_once(present, "    const vk::Semaphore present_ready = swapchain.GetPresentReadySemaphore();",
             """    static constexpr std::array<vk::PipelineStageFlags, 2> rgds_wait_stages = {
        vk::PipelineStageFlagBits::eTransfer,
        vk::PipelineStageFlagBits::eTransfer,
    };
    const vk::Semaphore present_ready = swapchain.GetPresentReadySemaphore();""")
replace_once(present, "        .pWaitDstStageMask = wait_stage_masks.data(),",
             "        .pWaitDstStageMask = rgds_display ? rgds_wait_stages.data() : wait_stage_masks.data(),")

old_scanout = """    const vk::Extent2D extent = swapchain.GetExtent();
    const bool rgds_two_panels = rgds_display && extent.width == 640 && extent.height == 480 &&
                                 frame->width == 400 && frame->height == 480;
    const std::array pre_barriers{"""
new_scanout = """    const vk::Extent2D extent = swapchain.GetExtent();
    const bool rgds_frame = rgds_display && extent.width == RGDS_3DS_PANEL_WIDTH &&
                            frame->width == RGDS_3DS_TOP_WIDTH && frame->height == 2 * RGDS_3DS_SCREEN_HEIGHT;
    const bool rgds_integer = rgds_frame && extent.height == RGDS_3DS_INTEGER_ATLAS_HEIGHT;
    const bool rgds_two_panels = rgds_frame && (rgds_integer || extent.height == RGDS_3DS_PANEL_HEIGHT);
    const std::array pre_barriers{"""
if old_scanout in present.read_text():
    replace_once(present, old_scanout, new_scanout)
else:
    replace_once(present, "    const vk::Extent2D extent = swapchain.GetExtent();\n    const std::array pre_barriers{",
                 new_scanout)
replace_once(present, """    const vk::ImageMemoryBarrier post_barrier{
        .srcAccessMask = vk::AccessFlagBits::eTransferWrite,
        .dstAccessMask = vk::AccessFlagBits::eMemoryRead,""",
             """    const vk::ImageMemoryBarrier post_barrier{
        .srcAccessMask = vk::AccessFlagBits::eTransferWrite,
        .dstAccessMask = rgds_two_panels ? vk::AccessFlagBits::eNone : vk::AccessFlagBits::eMemoryRead,""")
replace_once(present, """    cmdbuf.pipelineBarrier(vk::PipelineStageFlagBits::eAllCommands,
                           vk::PipelineStageFlagBits::eAllCommands,
                           vk::DependencyFlagBits::eByRegion, {}, {}, post_barrier);""",
             """    if (rgds_two_panels) {
        // Presentation waits for present_ready and makes transfer writes visible to scanout.
        cmdbuf.pipelineBarrier(vk::PipelineStageFlagBits::eTransfer,
                               vk::PipelineStageFlagBits::eBottomOfPipe,
                               vk::DependencyFlags{}, {}, {}, post_barrier);
    } else {
        cmdbuf.pipelineBarrier(vk::PipelineStageFlagBits::eAllCommands,
                               vk::PipelineStageFlagBits::eAllCommands,
                               vk::DependencyFlagBits::eByRegion, {}, {}, post_barrier);
    }""")
replace_once(present, """    cmdbuf.pipelineBarrier(vk::PipelineStageFlagBits::eColorAttachmentOutput,
                           vk::PipelineStageFlagBits::eTransfer, vk::DependencyFlagBits::eByRegion,
                           {}, {}, pre_barriers);""",
             """    if (rgds_two_panels) {
        // render_ready covers source visibility. Wait on the acquired image at the transfer stage.
        cmdbuf.pipelineBarrier(vk::PipelineStageFlagBits::eTransfer,
                               vk::PipelineStageFlagBits::eTransfer,
                               vk::DependencyFlags{}, {}, {}, pre_barriers.front());
    } else {
        cmdbuf.pipelineBarrier(vk::PipelineStageFlagBits::eColorAttachmentOutput,
                               vk::PipelineStageFlagBits::eTransfer, vk::DependencyFlagBits::eByRegion,
                               {}, {}, pre_barriers);
    }""")

audio = source / "audio_core/dsp_interface.cpp"
codec_header = source / "audio_core/codec.h"
replace_once(codec_header,
             "StereoBuffer16 DecodePCM16(const unsigned num_channels, const u8* const data,\n"
             "                           const std::size_t sample_count);",
             "StereoBuffer16 DecodePCM16(const unsigned num_channels, const u8* const data,\n"
             "                           const std::size_t sample_count);\n\n"
             "void RefreshPCM16(unsigned num_channels, const u8* data, std::size_t sample_count,\n"
             "                  StereoBuffer16& output);")
codec = source / "audio_core/codec.cpp"
replace_once(codec, '''    StereoBuffer16 ret(sample_count);

    if (num_channels == 1) {
        for (std::size_t i = 0; i < sample_count; i++) {
            s16 sample;
            std::memcpy(&sample, data + i * sizeof(s16), sizeof(s16));
            ret[i].fill(sample);
        }
    } else {
        for (std::size_t i = 0; i < sample_count; ++i) {
            std::memcpy(&ret[i], data + i * sizeof(s16) * 2, 2 * sizeof(s16));
        }
    }

    return ret;
''', '''    StereoBuffer16 ret(sample_count);
    RefreshPCM16(num_channels, data, sample_count, ret);
    return ret;
}

void RefreshPCM16(unsigned num_channels, const u8* data, std::size_t sample_count,
                  StereoBuffer16& output) {
    auto frame = output.begin();
    const auto end = frame + static_cast<StereoBuffer16::difference_type>(sample_count);
    if (num_channels == 1) {
        for (; frame != end; ++frame) {
            s16 sample;
            std::memcpy(&sample, data, sizeof(sample));
            frame->fill(sample);
            data += sizeof(sample);
        }
    } else {
        for (; frame != end; ++frame) {
            constexpr std::size_t stereo_bytes = 2 * sizeof(s16);
            std::memcpy(frame->data(), data, stereo_bytes);
            data += stereo_bytes;
        }
    }
''')
interpolate_header = source / "audio_core/interpolate.h"
replace_once(interpolate_header, "/**\n * No interpolation.",
             "// Number of queued samples the next complete output frame can read.\n"
             "std::size_t InputSamplesForFrame(const State& state, float rate, std::size_t available);\n\n"
             "/**\n * No interpolation.")
interpolate = source / "audio_core/interpolate.cpp"
replace_once(interpolate, "constexpr u64 scale_mask = scale_factor - 1;\n", '''constexpr u64 scale_mask = scale_factor - 1;

std::size_t InputSamplesForFrame(const State& state, float rate, std::size_t available) {
    if (available == 0)
        return 0;
    // StepOverSamples prepends two history samples and reads two samples ahead.
    // The two offsets cancel for the highest index in the original queue.
    const u64 last_position = (available - 1) * scale_factor;
    constexpr u64 steps = samples_per_frame - 1;
    const u64 step_size = static_cast<u64>(rate * scale_factor);
    if (state.fposition >= last_position || step_size > (last_position - state.fposition) / steps)
        return available;
    return (state.fposition + step_size * steps) / scale_factor + 1;
}
''')
audio_source = source / "audio_core/hle/source.cpp"
replace_once(audio_source,
             "            state.current_buffer = Codec::DecodePCM16(num_channels, memory, remaining_samples);",
             '''            if (state.current_buffer.size() == remaining_samples) {
                // The guest may rewrite a looping buffer before each DSP tick. Refresh only the
                // samples the interpolator can read during this tick. Keep the queue length and
                // refresh the next prefix again on the next DSP tick.
                const auto input_samples = AudioInterp::InputSamplesForFrame(
                    state.interp_state, state.rate_multiplier, remaining_samples);
                Codec::RefreshPCM16(num_channels, memory, input_samples, state.current_buffer);
            } else {
                state.current_buffer = Codec::DecodePCM16(num_channels, memory, remaining_samples);
            }''')
replace_once(audio, "#include <cstddef>\n", "#include <cstddef>\n#include <cstdlib>\n")
measurement = '    static const bool measure = std::getenv("PLUMOS_AZAHAR_AUDIO_STATS") != nullptr;\n    if (measure) {'
anchor = "    // Hold last emitted frame; this prevents popping.\n"
replace_once(audio, anchor, measurement + """
        static std::size_t requested, repeated;
        requested += num_frames;
        repeated += num_frames - frames_written;
        if (requested >= sink->GetNativeSampleRate()) {
            LOG_INFO(Audio_Sink, "RGDS audio buffer: held {}/{} frames", repeated, requested);
            requested = repeated = 0;
        }
    }

""" + anchor)

input_common = source / "input_common/main.cpp"
replace_once(input_common, "#include <thread>\n", "#include <thread>\n#ifdef HAVE_SDL2\n#include <SDL_power.h>\n#endif\n")
replace_once(input_common, "    sdl->GetSystemBatteryState(new_state.percentage, new_state.charging);\n",
             """    if (sdl) {
        sdl->GetSystemBatteryState(new_state.percentage, new_state.charging);
    } else {
        int percent = -1;
        const auto state = SDL_GetPowerInfo(nullptr, &percent);
        if (percent >= 0)
            new_state.percentage = percent / 100.0f;
        new_state.charging = state != SDL_POWERSTATE_ON_BATTERY;
    }
""")

for original, target in (("direct-display.inc", source / "video_core/renderer_vulkan/rgds_direct_display.inl"),
                         ("fps-overlay.inc", source / "video_core/renderer_vulkan/rgds_fps_overlay.inl"),
                         ("rgds-controls.h", source / "rgds-controls.h"),
                         ("native-main.cpp", source / "citra_rgds.cpp")):
    contents = (support / original).read_bytes()
    if not target.exists() or target.read_bytes() != contents:
        target.write_bytes(contents)

cmake = source / "CMakeLists.txt"
definition = """
if (NOT ENABLE_LIBRETRO)
    add_executable(azahar-rgds citra_rgds.cpp)
    target_link_libraries(azahar-rgds PRIVATE citra_core video_core audio_core input_common
                          Boost::regex Threads::Threads)
    set_target_properties(azahar-rgds PROPERTIES
                          RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin/$<CONFIG>")
endif()
"""
if definition not in cmake.read_text():
    with cmake.open("a") as stream:
        stream.write(definition)
