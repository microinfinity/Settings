#pragma once
/// @file view_base.hpp
/// @brief Base interface for settings section views.

#include "nisaba/gpu/gpu_canvas.hpp"
#include "settings/theme.hpp"
#include <string>
#include <string_view>

namespace settings {

enum class SectionId {
    Accounts,
    Wifi,
    Bluetooth,
    Ethernet,
    Network,
    NetworkVpn,
    NetworkProxy,
    NetworkHotspot,
    Display,
    Obsidian,
    Capture,
    Windows,
    WindowRules,
    Effects,
    Sound,
    Mouse,
    Keyboard,
    Shortcuts,
    DefaultApps,
    StartupApps,
    SoftwareUpdate,
    SystemPrefs,
    System,
    Power
};

class ISettingView {
public:
    virtual ~ISettingView() = default;
    virtual void update(float dt) = 0;
    virtual void render(nisaba::gpu::GpuCanvas& canvas, const nisaba::Rect& content_rect, const Palette& pal, const UnitScale& scale) = 0;
    virtual bool handle_pointer_down(float x, float y) { (void)x; (void)y; return false; }
    virtual void handle_pointer_move(float x, float y) { (void)x; (void)y; }
    virtual void handle_pointer_up(float x, float y) { (void)x; (void)y; }
    virtual bool handle_scroll(float x, float y, float dy) { (void)x; (void)y; (void)dy; return false; }
    virtual bool handle_text_input(std::string_view text) { (void)text; return false; }
    virtual bool handle_key_down(int key, int mods) { (void)key; (void)mods; return false; }
    [[nodiscard]] virtual std::string get_status_badge() const { return ""; }
};

} // namespace settings
