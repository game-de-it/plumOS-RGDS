// The RGDS MaliSX2 ICD exposes its DSI connectors through VK_KHR_display.
static vk::SurfaceKHR CreateRgdsDisplaySurface(vk::Instance instance) {
    constexpr vk::Extent2D panel_extent{640, 480};
    for (const auto& gpu : instance.enumeratePhysicalDevices()) {
        const auto displays = gpu.getDisplayPropertiesKHR();
        const auto planes = gpu.getDisplayPlanePropertiesKHR();
        for (const auto& display : displays) {
            if (display.physicalResolution != panel_extent)
                continue;
            const auto modes = gpu.getDisplayModePropertiesKHR(display.display);
            const auto mode = std::ranges::find_if(modes, [&](const auto& candidate) {
                return candidate.parameters.visibleRegion == panel_extent &&
                       candidate.parameters.refreshRate >= 59000 &&
                       candidate.parameters.refreshRate <= 61000;
            });
            if (mode == modes.end())
                continue;
            for (u32 index = 0; index < planes.size(); ++index) {
                const auto supported = gpu.getDisplayPlaneSupportedDisplaysKHR(index);
                if (std::ranges::find(supported, display.display) == supported.end())
                    continue;
                const auto plane = planes[index];
                if (plane.currentDisplay && plane.currentDisplay != display.display)
                    continue;
                const auto caps = gpu.getDisplayPlaneCapabilitiesKHR(mode->displayMode, index);
                if (!(caps.supportedAlpha & vk::DisplayPlaneAlphaFlagBitsKHR::eOpaque))
                    continue;
                const vk::DisplaySurfaceCreateInfoKHR info = {
                    .displayMode = mode->displayMode,
                    .planeIndex = index,
                    .planeStackIndex = plane.currentStackIndex,
                    .transform = vk::SurfaceTransformFlagBitsKHR::eIdentity,
                    .globalAlpha = 1.0f,
                    .alphaMode = vk::DisplayPlaneAlphaFlagBitsKHR::eOpaque,
                    .imageExtent = panel_extent,
                };
                return instance.createDisplayPlaneSurfaceKHR(info);
            }
        }
    }
    throw std::runtime_error("MaliSX2 did not expose a compatible RGDS LCD mode");
}
