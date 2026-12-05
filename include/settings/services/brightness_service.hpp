#pragma once
/// @file brightness_service.hpp
/// @brief Native Niflheim Compositor Brightness Service.
/// Dispatches display brightness changes directly over Niflheim ControlSocket (`brightness_set`).

#include <functional>
#include <memory>
#include <string>

namespace settings::services {

class BrightnessService {
public:
    static BrightnessService& instance() {
        static BrightnessService s_instance;
        return s_instance;
    }

    BrightnessService(const BrightnessService&) = delete;
    BrightnessService& operator=(const BrightnessService&) = delete;

    /// Initializes brightness state bound to Niflheim ControlSocket
    bool init();

    /// Graceful shutdown
    void shutdown();

    /// True if Niflheim ControlSocket is available
    [[nodiscard]] bool has_device() const;

    /// Backend identifier ("niflheim")
    [[nodiscard]] std::string device_name() const;

    /// Current display brightness (1..100%)
    [[nodiscard]] int brightness() const;

    /// Sets brightness (1..100%) directly via Niflheim ControlSocket (`brightness_set`)
    void set_brightness(int percent);

    /// Callback invoked when brightness changes
    void set_on_changed(std::function<void(int)> cb);

private:
    BrightnessService();
    ~BrightnessService();

    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace settings::services
