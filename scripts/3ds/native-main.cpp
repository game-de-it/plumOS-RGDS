// SPDX-License-Identifier: GPL-3.0-or-later
#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>
#include <dlfcn.h>
#include <fcntl.h>
#include <linux/input.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <unistd.h>

#include "audio_core/sink_details.h"
#include "common/file_util.h"
#include "common/logging/backend.h"
#include "common/settings.h"
#include "core/core.h"
#include "core/frontend/applets/default_applets.h"
#include "core/frontend/emu_window.h"
#include "core/hle/service/service.h"
#include "input_common/keyboard.h"
#include "input_common/main.h"
#include "rgds-controls.h"
#include "video_core/gpu.h"
#include "video_core/rasterizer_interface.h"
#include "video_core/renderer_base.h"

namespace {

volatile std::sig_atomic_t stop_requested{};
constexpr int select_key = BTN_TL;
constexpr int start_key = BTN_TR;
constexpr int left_stick_click = BTN_TR2;
constexpr int right_stick_click = BTN_MODE;

void RequestStop(int) {
    stop_requested = 1;
}

bool ReadPreference(const char* name) {
    const auto* value = std::getenv(name);
    return value && std::string_view{value} == "1";
}

std::string FindInput(std::string_view name) {
    for (const auto& item : std::filesystem::directory_iterator("/dev/input")) {
        if (!item.path().filename().string().starts_with("event"))
            continue;
        const int fd = open(item.path().c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0)
            continue;
        std::array<char, 128> found{};
        const bool matches = ioctl(fd, EVIOCGNAME(found.size()), found.data()) >= 0 &&
                             name == found.data();
        close(fd);
        if (matches)
            return item.path().string();
    }
    return {};
}

struct Axis {
    input_absinfo info{};
    bool available{};

    void Open(int fd, int code) {
        available = fd >= 0 && ioctl(fd, EVIOCGABS(code), &info) == 0 &&
                    info.maximum > info.minimum;
    }

    float Position() const {
        if (!available)
            return 0.0f;
        const float value = (info.value - info.minimum) / float(info.maximum - info.minimum);
        return std::clamp(value, 0.0f, 1.0f);
    }
};

using Stick = std::array<Axis, 2>;
using Sticks = std::array<Stick, 2>;

class Analog final : public Input::AnalogDevice {
public:
    explicit Analog(const Stick& stick_) : stick{stick_} {}

    std::tuple<float, float> GetStatus() const override {
        const auto scale = [](const Axis& axis) {
            if (!axis.available)
                return 0.0f;
            const float value = axis.Position() * 2.0f - 1.0f;
            constexpr float deadzone = 0.12f;
            const float linear = std::max(std::abs(value) - deadzone, 0.0f) / (1.0f - deadzone);
            return value < 0.0f ? -linear : linear;
        };
        const float x = scale(stick[0]), y = -scale(stick[1]);
        const float length = std::max(std::hypot(x, y), 1.0f);
        return {x / length, y / length};
    }

private:
    const Stick& stick;
};

class AnalogFactory final : public Input::Factory<Input::AnalogDevice> {
public:
    explicit AnalogFactory(const Sticks& sticks_) : sticks{sticks_} {}

    std::unique_ptr<Input::AnalogDevice> Create(const Common::ParamPackage& params) override {
        return std::make_unique<Analog>(sticks[params.Get("stick", 0) == 1]);
    }

private:
    const Sticks& sticks;
};

class RgdsWindow final : public Frontend::EmuWindow {
public:
    RgdsWindow() {
        const auto layout = Layout::FramebufferLayout{
            .width = RGDS_3DS_TOP_WIDTH, .height = 2 * RGDS_3DS_SCREEN_HEIGHT,
            .top_screen_enabled = true, .bottom_screen_enabled = true,
            .top_screen = {0, 0, RGDS_3DS_TOP_WIDTH, RGDS_3DS_SCREEN_HEIGHT},
            .bottom_screen = {bottom_left, RGDS_3DS_SCREEN_HEIGHT,
                              bottom_left + RGDS_3DS_BOTTOM_WIDTH, 2 * RGDS_3DS_SCREEN_HEIGHT},
            .is_rotated = true,
        };
        NotifyFramebufferLayoutChanged(layout);
        window_info.type = Frontend::WindowSystemType::RgdsDisplay;
        window_info.render_surface = this;

        SetIntegerScaling(ReadPreference(RGDS_AZAHAR_INTEGER_SCALING));
        SetThirtyFps(ReadPreference(RGDS_AZAHAR_LCD_30));
        fps_visible = !ReadPreference(RGDS_AZAHAR_HIDE_FPS);

        if (const char* value = std::getenv(RGDS_AZAHAR_CONTROL_FD)) {
            char* end{};
            const long fd = std::strtol(value, &end, 10);
            if (end != value && *end == '\0' && fd >= 3 && fd <= INT32_MAX &&
                fcntl(static_cast<int>(fd), F_SETFD, FD_CLOEXEC) == 0)
                control = static_cast<int>(fd);
        }
        const char* path = std::getenv("PLUMOS_INPUT_EVENT");
        const auto pad_path = path && *path ? std::string(path) : FindInput("ANBERNIC-rk3568-keys");
        pad = open(pad_path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (pad < 0)
            throw std::runtime_error("Could not open the RGDS controller");
        touch = open(FindInput("gt9xx-0").c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        // The lower Goodix panel reports position through the multitouch axes.
        touch_x.Open(touch, touch_x_code);
        touch_y.Open(touch, touch_y_code);
        Axis tracking_id;
        tracking_id.Open(touch, ABS_MT_TRACKING_ID);
        touch_uses_slots = touch_x.available && touch_y.available && tracking_id.available;
        input_absinfo touch_slots{};
        if (touch_uses_slots && ioctl(touch, EVIOCGABS(ABS_MT_SLOT), &touch_slots) == 0 &&
            touch_slots.maximum >= 0) {
            touch_slot_values.resize(static_cast<std::size_t>(touch_slots.maximum) + 2);
        }
        if (!touch_x.available || !touch_y.available) {
            touch_x_code = ABS_X;
            touch_y_code = ABS_Y;
            touch_x.Open(touch, touch_x_code);
            touch_y.Open(touch, touch_y_code);
        }
        for (unsigned i = 0; i < axes.size(); ++i)
            sticks[i / 2][i % 2].Open(pad, axes[i]);
        Input::RegisterFactory<Input::ButtonDevice>("keyboard", keyboard);
        Input::RegisterFactory<Input::AnalogDevice>("rgds", std::make_shared<AnalogFactory>(sticks));
    }

    ~RgdsWindow() override {
        Input::UnregisterFactory<Input::AnalogDevice>("rgds");
        Input::UnregisterFactory<Input::ButtonDevice>("keyboard");
        Input::UnregisterFactory<Input::TouchDevice>("emu_window");
        close(pad);
        if (touch >= 0)
            close(touch);
        if (control >= 0)
            close(control);
    }

    std::string_view GetFpsOverlayText() const override {
        if (!notice.empty())
            return notice;
        return fps_text.data();
    }

    bool IsThirtyFpsPresentation() const override {
        return thirty_fps;
    }

    bool IsRgdsIntegerScaling() const override {
        return integer_scaling.load(std::memory_order_relaxed);
    }

    u64 GetThirtyFpsSlot() const override {
        static const auto get_slot = reinterpret_cast<u64 (*)()>(
            dlsym(RTLD_DEFAULT, "plumos_rgds_3ds_half_rate_slot"));
        return get_slot ? get_slot() : 0;
    }

    void UpdateFps(Core::System& system) {
        if (!fps_visible && notice.empty() && !thirty_fps)
            return;
        const auto now = std::chrono::steady_clock::now();
        if (!notice.empty() && now >= notice_until)
            notice = {};
        if (!fps_visible && !thirty_fps)
            return;
        if (fps_sample_start == std::chrono::steady_clock::time_point{}) {
            (void)system.GetAndResetPerfStats();
            fps_sample_start = now;
            return;
        }
        const auto elapsed = now - fps_sample_start;
        if (elapsed < std::chrono::seconds{1})
            return;
        const auto stats = system.GetAndResetPerfStats();
        fps_sample_start = now;
        if (fps_visible && elapsed <= std::chrono::seconds{2} && std::isfinite(stats.game_fps) &&
            std::isfinite(stats.emulation_speed)) {
            const auto fps = std::clamp(stats.game_fps, 0.0, 999.9);
            const auto speed = std::clamp(stats.emulation_speed * 100.0, 0.0, 999.0);
            std::snprintf(fps_text.data(), fps_text.size(), "GAME %.1f FPS %.0f%%", fps, speed);
        }
    }

    void PollControls(Core::System& system) {
        if (control < 0)
            return;
        const auto now = std::chrono::steady_clock::now();
        if (now < next_control_poll)
            return;
        next_control_poll = now + std::chrono::milliseconds{20};

        u8 command{};
        while (recv(control, &command, sizeof(command), MSG_DONTWAIT) == sizeof(command)) {
            switch (command) {
            case RGDS_PRESENT_30_FPS:
                SetThirtyFps(true);
                SavePreference(RGDS_AZAHAR_LCD_30_MARKER, true);
                ShowNotice("LCD 30 FPS ON");
                break;
            case RGDS_PRESENT_FULL_RATE:
                SetThirtyFps(false);
                SavePreference(RGDS_AZAHAR_LCD_30_MARKER, false);
                ShowNotice("LCD 30 FPS OFF");
                break;
            case RGDS_TOGGLE_FPS_OVERLAY:
                ToggleFpsOverlay();
                break;
            case RGDS_INTEGER_SCALING_ON:
            case RGDS_INTEGER_SCALING_OFF:
                SetIntegerScaling(command == RGDS_INTEGER_SCALING_ON);
                SavePreference(RGDS_AZAHAR_INTEGER_MARKER, IsRgdsIntegerScaling());
                break;
            default:
                QueueState(command);
                break;
            }
        }
        if (state_command && !state_dispatched) {
            const auto signal = state_command == RGDS_SAVE_SLOT_ONE ? Core::System::Signal::Save
                                                                    : Core::System::Signal::Load;
            state_dispatched = system.SendSignal(signal, state_slot);
            if (!state_dispatched) {
                state_command = 0;
                ShowNotice("STATE BUSY");
            }
        }
    }

    Core::System::ResultStatus CheckStateResult(Core::System& system,
                                                 Core::System::ResultStatus result) {
        using Status = Core::System::ResultStatus;
        if (!state_dispatched || system.IsSaveStateRequestPending())
            return result;
        const bool saving = state_command == RGDS_SAVE_SLOT_ONE;
        state_command = 0;
        state_dispatched = false;
        if (result == Status::Success) {
            std::snprintf(state_notice.data(), state_notice.size(), "SLOT %02u %s", state_slot,
                          saving ? "SAVED" : "LOADED");
            ShowNotice(state_notice.data());
            std::fprintf(stderr, "Azahar RGDS slot %02u %s\n", state_slot,
                         saving ? "saved" : "loaded");
            return result;
        }
        if (result == Status::ErrorSavestate || result == Status::ErrorSavestateBuildMismatch) {
            std::snprintf(state_notice.data(), state_notice.size(), "SLOT %02u %s FAILED", state_slot,
                          saving ? "SAVE" : "LOAD");
            ShowNotice(state_notice.data());
            std::fprintf(stderr, "Azahar RGDS state: %s\n", system.GetStatusDetails().c_str());
            // Once deserialization starts, a failure can leave the core only partly restored.
            if (system.IsPoweredOn() && system.GetSaveStateStatus() == Core::System::SaveStateStatus::NONE)
                return Status::Success;
        }
        return result;
    }

    void PollEvents() override {
        input_event event;
        while (read(pad, &event, sizeof(event)) == sizeof(event)) {
            if (event.type == EV_KEY && event.value != 2) {
                Key(event.code, event.value);
                if (event.code == select_key)
                    select = event.value;
                if (event.code == start_key)
                    start = event.value;
                if (select && start)
                    stop_requested = 1;
                if (event.code == left_stick_click || event.code == right_stick_click) {
                    const bool was_pressed = left_click && right_click;
                    (event.code == left_stick_click ? left_click : right_click) = event.value != 0;
                    if (!was_pressed && left_click && right_click)
                        ToggleFpsOverlay();
                }
            } else if (event.type == EV_ABS) {
                if (event.code == ABS_HAT0X) {
                    Key(BTN_DPAD_LEFT, event.value < 0);
                    Key(BTN_DPAD_RIGHT, event.value > 0);
                } else if (event.code == ABS_HAT0Y) {
                    Key(BTN_DPAD_UP, event.value < 0);
                    Key(BTN_DPAD_DOWN, event.value > 0);
                } else {
                    for (unsigned i = 0; i < axes.size(); ++i) {
                        if (event.code == axes[i])
                            sticks[i / 2][i % 2].info.value = event.value;
                    }
                }
            } else if (event.type == EV_SYN && event.code == SYN_DROPPED) {
                keyboard->ReleaseAllKeys();
                start = select = false;
                left_click = right_click = false;
            }
        }

        if (touch < 0 || !touch_x.available || !touch_y.available)
            return;
        while (read(touch, &event, sizeof(event)) == sizeof(event)) {
            if (event.type == EV_SYN && event.code == SYN_DROPPED) {
                touch_sync_lost = true;
                TouchReleased();
                touching = false;
                primary_touch_slot = -1;
            }
            if (touch_sync_lost) {
                if (event.type == EV_SYN && event.code == SYN_REPORT)
                    touch_sync_lost = false;
                continue;
            }
            if (event.type == EV_ABS) {
                if (touch_uses_slots) {
                    if (event.code == ABS_MT_SLOT)
                        touch_slot = event.value;
                    if (event.code == ABS_MT_TRACKING_ID) {
                        if (event.value >= 0 && primary_touch_slot < 0) {
                            primary_touch_slot = touch_slot;
                            touch_needs_x = touch_needs_y = true;
                        } else if (event.value < 0 && primary_touch_slot == touch_slot) {
                            primary_touch_slot = -1;
                        }
                        touching = primary_touch_slot >= 0;
                    }
                    if (touch_slot != primary_touch_slot)
                        continue;
                }
                if (event.code == touch_x_code) {
                    touch_x.info.value = event.value;
                    touch_needs_x = false;
                }
                if (event.code == touch_y_code) {
                    touch_y.info.value = event.value;
                    touch_needs_y = false;
                }
            }
            if (!touch_uses_slots && event.type == EV_KEY && event.code == BTN_TOUCH)
                touching = event.value;
            if (event.type == EV_SYN && event.code == SYN_REPORT)
                UpdateTouch();
        }
    }

private:
    void QueueState(u8 command) {
        u8 action = command;
        u32 slot = 1;
        if (command >= RGDS_SAVE_SLOT_FIRST && command < RGDS_SAVE_SLOT_FIRST + RGDS_AZAHAR_SLOT_COUNT) {
            action = RGDS_SAVE_SLOT_ONE;
            slot = command - RGDS_SAVE_SLOT_FIRST + 1;
        } else if (command >= RGDS_LOAD_SLOT_FIRST && command < RGDS_LOAD_SLOT_FIRST + RGDS_AZAHAR_SLOT_COUNT) {
            action = RGDS_LOAD_SLOT_ONE;
            slot = command - RGDS_LOAD_SLOT_FIRST + 1;
        }
        if (action != RGDS_SAVE_SLOT_ONE && action != RGDS_LOAD_SLOT_ONE)
            return;
        if (state_command) {
            ShowNotice("STATE BUSY");
            return;
        }
        state_slot = slot;
        state_command = action;
    }

    void SetIntegerScaling(bool enabled) {
        integer_scaling.store(enabled, std::memory_order_relaxed);
        TouchReleased();
    }

    void SavePreference(const char* name, bool enabled) {
        const auto* directory = std::getenv(RGDS_AZAHAR_STATES_DIR);
        if (!directory || !*directory)
            return;
        const auto marker = std::filesystem::path{directory} / name;
        bool saved = false;
        if (enabled) {
            FileUtil::IOFile file{marker.string(), "wb"};
            saved = file && file.Close();
        } else {
            std::error_code error;
            std::filesystem::remove(marker, error);
            saved = !error;
        }
        if (!saved)
            std::fprintf(stderr, "Azahar RGDS could not save preference %s\n", name);
    }

    void UpdateTouch() {
        if (!touching) {
            TouchReleased();
            return;
        }
        // evdev omits unchanged MT positions on a new contact in the same slot.
        if (touch_needs_x)
            ReadTouchSlotAxis(touch_x_code, touch_x);
        if (touch_needs_y)
            ReadTouchSlotAxis(touch_y_code, touch_y);
        touch_needs_x = touch_needs_y = false;
        // Both presentation modes fill the lower LCD, which is twice the guest size.
        const unsigned x = std::min(RGDS_3DS_BOTTOM_WIDTH - 1U,
                                    unsigned(touch_x.Position() * RGDS_3DS_BOTTOM_WIDTH));
        const unsigned y = std::min(RGDS_3DS_SCREEN_HEIGHT - 1U,
                                    unsigned(touch_y.Position() * RGDS_3DS_SCREEN_HEIGHT));
        TouchPressed(bottom_left + x, RGDS_3DS_SCREEN_HEIGHT + y);
    }

    void ReadTouchSlotAxis(int code, Axis& axis) {
        if (primary_touch_slot < 0 ||
            static_cast<std::size_t>(primary_touch_slot) + 1 >= touch_slot_values.size())
            return;
        touch_slot_values[0] = code;
        if (ioctl(touch, EVIOCGMTSLOTS(touch_slot_values.size() * sizeof(int)),
                  touch_slot_values.data()) == 0) {
            axis.info.value = touch_slot_values[primary_touch_slot + 1];
        }
    }

    void ToggleFpsOverlay() {
        fps_visible = !fps_visible;
        SavePreference(RGDS_AZAHAR_HIDE_FPS_MARKER, !fps_visible);
        fps_text[0] = '\0';
        fps_sample_start = {};
    }

    void SetThirtyFps(bool enabled) {
        thirty_fps = enabled;
        static const auto set_rate = reinterpret_cast<void (*)(bool)>(
            dlsym(RTLD_DEFAULT, "plumos_rgds_3ds_set_half_rate"));
        if (set_rate)
            set_rate(enabled);
    }

    void ShowNotice(std::string_view text) {
        notice = text;
        notice_until = std::chrono::steady_clock::now() + std::chrono::seconds{2};
    }

    void Key(int code, bool pressed) {
        if (pressed)
            keyboard->PressKey(code);
        else
            keyboard->ReleaseKey(code);
    }

    int pad{-1}, touch{-1};
    int control{-1};
    u8 state_command{};
    u32 state_slot{1};
    bool state_dispatched{};
    bool thirty_fps{};
    std::atomic_bool integer_scaling{};
    std::string_view notice;
    std::array<char, 32> state_notice{};
    std::chrono::steady_clock::time_point notice_until{}, next_control_poll{};
    bool select{}, start{}, touching{}, touch_sync_lost{}, touch_uses_slots{};
    bool touch_needs_x{}, touch_needs_y{};
    bool left_click{}, right_click{}, fps_visible{true};
    std::chrono::steady_clock::time_point fps_sample_start{};
    std::array<char, 40> fps_text{};
    int touch_x_code{ABS_MT_POSITION_X}, touch_y_code{ABS_MT_POSITION_Y};
    int touch_slot{}, primary_touch_slot{-1};
    std::vector<int> touch_slot_values;
    Axis touch_x, touch_y;
    Sticks sticks;
    std::shared_ptr<InputCommon::Keyboard> keyboard = std::make_shared<InputCommon::Keyboard>();
    static constexpr unsigned bottom_left = (RGDS_3DS_TOP_WIDTH - RGDS_3DS_BOTTOM_WIDTH) / 2;
    // RGDS ADC axes in left X/Y, right X/Y order.
    static constexpr std::array axes{ABS_Z, ABS_RX, ABS_RY, ABS_RZ};
};

void Configure() {
    auto& cfg = Settings::values;
    for (const auto& module : Service::service_module_map)
        cfg.lle_modules.emplace(module.name, false);
    cfg.graphics_api = Settings::GraphicsAPI::Vulkan;
    cfg.layout_option = Settings::LayoutOption::Default;
    cfg.resolution_factor = 1;
    cfg.use_cpu_jit = true;
    cfg.is_new_3ds = false;
    cfg.region_value = Settings::REGION_VALUE_AUTO_SELECT;
    cfg.use_hw_shader = true;
    cfg.use_shader_jit = true;
    cfg.use_disk_shader_cache = true;
    cfg.async_shader_compilation = true;
    cfg.async_presentation = true;
    cfg.use_vsync = true;
    cfg.use_skip_duplicate_frames = false;
    cfg.use_limit_frames_ahead_of_gpu = false;
    cfg.frame_limit = 100;
    cfg.output_type = AudioCore::SinkType::SDL2;
    cfg.enable_audio_stretching = true;
    cfg.current_input_profile = {};
    cfg.current_input_profile.touch_device = "engine:emu_window";
    using namespace Settings::NativeButton;
    constexpr std::pair<Values, int> keys[]{
        {A, BTN_SOUTH}, {B, BTN_EAST}, {X, BTN_NORTH}, {Y, BTN_C},
        {Up, BTN_DPAD_UP}, {Down, BTN_DPAD_DOWN},
        {Left, BTN_DPAD_LEFT}, {Right, BTN_DPAD_RIGHT},
        {L, BTN_WEST}, {R, BTN_Z}, {Start, start_key}, {Select, select_key},
        {ZL, BTN_SELECT}, {ZR, BTN_START},
    };
    for (const auto& [button, code] : keys)
        cfg.current_input_profile.buttons[button] = InputCommon::GenerateKeyboardParam(code);
    cfg.current_input_profile.analogs = {"engine:rgds,stick:0", "engine:rgds,stick:1"};
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 3 || !std::filesystem::is_regular_file(argv[1])) {
        std::fprintf(stderr, "Usage: azahar-rgds ROM STATE_DIRECTORY\n");
        return 2;
    }
    std::signal(SIGINT, RequestStop);
    std::signal(SIGTERM, RequestStop);
    std::signal(SIGHUP, RequestStop);

    FileUtil::SetUserPath(std::string(argv[2]) + "/");
    if (const auto* states = std::getenv(RGDS_AZAHAR_STATES_DIR))
        FileUtil::UpdateUserPath(FileUtil::UserPath::StatesDir, states);
    Common::Log::Initialize();
    Common::Log::SetColorConsoleBackendEnabled(true);
    Common::Log::Start();
    auto& system = Core::System::GetInstance();
    int result = 0;
    std::unique_ptr<RgdsWindow> window;
    try {
        Configure();
        window = std::make_unique<RgdsWindow>();
        Frontend::RegisterDefaultApplets(system);
        using Status = Core::System::ResultStatus;
        auto status = system.Load(*window, argv[1]);
        if (status == Status::Success) {
            system.GPU().Renderer().Rasterizer()->LoadDefaultDiskResources(false, nullptr);
            system.RegisterCoreLoopThreadId();
            while (!stop_requested && status == Status::Success) {
                window->PollEvents();
                window->PollControls(system);
                window->UpdateFps(system);
                status = window->CheckStateResult(system, system.RunLoop());
            }
        }
        if (status != Status::Success && status != Status::ShutdownRequested) {
            std::fprintf(stderr, "Azahar stopped with status %d: %s\n",
                         static_cast<int>(status), system.GetStatusDetails().c_str());
            result = 1;
        }
        if (system.IsPoweredOn())
            system.Shutdown();
    } catch (const std::exception& error) {
        std::fprintf(stderr, "Azahar RGDS: %s\n", error.what());
        if (system.IsPoweredOn())
            system.Shutdown();
        result = 1;
    }
    window.reset();
    Common::Log::Stop();
    return result;
}
