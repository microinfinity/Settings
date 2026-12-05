#pragma once
/// @file output_manager_service.hpp
/// @brief Sovereign Wayland Output Management Service using wlr-output-management-unstable-v1.
/// Provides real-time monitor enumeration, resolution switching, refresh rate control,
/// fractional scaling, display rotation/transform, and multi-monitor layouts.

#include <string>
#include <vector>
#include <memory>
#include <functional>
#include <mutex>
#include <atomic>
#include <thread>
#include <optional>
#include <cmath>

#include <wayland-client.h>
extern "C" {
#include "wlr-output-management-unstable-v1-client-protocol.h"
}

namespace settings::services {

enum class DisplayTransform : int32_t {
    Normal     = 0,  // 0° standard
    Rotate90   = 1,  // 90° clockwise
    Rotate180  = 2,  // 180° inverted
    Rotate270  = 3,  // 270° counter-clockwise
    Flipped    = 4,
    Flipped90  = 5,
    Flipped180 = 6,
    Flipped270 = 7
};

inline const char* display_transform_name(DisplayTransform t) noexcept {
    switch (t) {
        case DisplayTransform::Normal:     return "Standard (0°)";
        case DisplayTransform::Rotate90:   return "Rotated 90°";
        case DisplayTransform::Rotate180:  return "Inverted 180°";
        case DisplayTransform::Rotate270:  return "Rotated 270°";
        default:                           return "Custom";
    }
}

struct DisplayModeInfo {
    struct zwlr_output_mode_v1* proxy{nullptr};
    int32_t width{0};
    int32_t height{0};
    int32_t refresh_mHz{0};
    bool is_preferred{false};

    [[nodiscard]] double refresh_hz() const noexcept {
        return static_cast<double>(refresh_mHz) / 1000.0;
    }

    [[nodiscard]] std::string resolution_str() const {
        return std::to_string(width) + "×" + std::to_string(height);
    }

    [[nodiscard]] std::string refresh_hz_str() const {
        char buf[32];
        std::snprintf(buf, sizeof(buf), "%.2f Hz", refresh_hz());
        return std::string(buf);
    }
};

struct DisplayHeadInfo {
    struct zwlr_output_head_v1* proxy{nullptr};
    std::string name;          // "HDMI-A-1", "eDP-1", "DP-1"
    std::string description;   // "XEC MF27C1 (HDMI-A-1)"
    std::string make;
    std::string model;
    std::string serial_number;
    int32_t phys_width_mm{0};
    int32_t phys_height_mm{0};
    bool enabled{true};
    int32_t x{0};
    int32_t y{0};
    DisplayTransform transform{DisplayTransform::Normal};
    double scale{1.0};
    bool adaptive_sync{false};

    struct zwlr_output_mode_v1* current_mode_proxy{nullptr};
    std::vector<DisplayModeInfo> modes;

    [[nodiscard]] const DisplayModeInfo* current_mode() const {
        for (const auto& m : modes) {
            if (m.proxy == current_mode_proxy) return &m;
        }
        return modes.empty() ? nullptr : &modes.front();
    }
};

class OutputManagerService {
public:
    static OutputManagerService& instance() {
        static OutputManagerService s_instance;
        return s_instance;
    }

    OutputManagerService(const OutputManagerService&) = delete;
    OutputManagerService& operator=(const OutputManagerService&) = delete;

    /// Connects to Wayland display and starts background event dispatcher
    bool init();

    /// Graceful shutdown of Wayland connection and worker thread
    void shutdown();

    /// Check if compositor advertises zwlr_output_manager_v1
    [[nodiscard]] bool is_supported() const;

    /// Update call invoked from main render thread to dispatch UI callbacks
    void update();

    /// Retrieve thread-safe copy of all active monitors
    [[nodiscard]] std::vector<DisplayHeadInfo> get_heads() const;

    /// Get head by name (e.g. "HDMI-A-1")
    [[nodiscard]] std::optional<DisplayHeadInfo> get_head(const std::string& name) const;

    /// Get the primary / first enabled head
    [[nodiscard]] std::optional<DisplayHeadInfo> get_primary_head() const;

    /// Get unique resolutions available for a given head sorted from highest to lowest
    [[nodiscard]] std::vector<std::pair<int32_t, int32_t>> get_available_resolutions(const std::string& head_name) const;

    /// Get available refresh rates (in mHz) for a specific resolution on a head
    [[nodiscard]] std::vector<int32_t> get_refresh_rates_for_resolution(const std::string& head_name, int32_t width, int32_t height) const;

    /// Set resolution and refresh rate
    bool apply_mode(const std::string& head_name, int32_t width, int32_t height, int32_t refresh_mHz);

    /// Set fractional scale (e.g. 1.0, 1.25, 1.5, 2.0)
    bool apply_scale(const std::string& head_name, double scale);

    /// Set display transform / rotation (Normal, 90, 180, 270)
    bool apply_transform(const std::string& head_name, DisplayTransform transform);

    /// Set all display parameters atomically
    bool apply_configuration(const std::string& head_name,
                             int32_t width, int32_t height, int32_t refresh_mHz,
                             double scale,
                             DisplayTransform transform);

    /// Register change listener callback (fired on main thread when configuration changes)
    void set_on_changed(std::function<void()> cb) {
        std::lock_guard<std::mutex> lock(mutex_);
        on_changed_cb_ = std::move(cb);
    }

private:
    OutputManagerService();
    ~OutputManagerService();

    void worker_loop();

    // Internal Wayland handlers
    void handle_global(struct wl_registry* registry, uint32_t name, const char* interface, uint32_t version);
    void handle_head(struct zwlr_output_head_v1* head);
    void handle_done(uint32_t serial);

    // Head-level event handlers
    void on_head_name(struct zwlr_output_head_v1* head, const char* name);
    void on_head_description(struct zwlr_output_head_v1* head, const char* description);
    void on_head_physical_size(struct zwlr_output_head_v1* head, int32_t width, int32_t height);
    void on_head_mode(struct zwlr_output_head_v1* head, struct zwlr_output_mode_v1* mode);
    void on_head_enabled(struct zwlr_output_head_v1* head, int32_t enabled);
    void on_head_current_mode(struct zwlr_output_head_v1* head, struct zwlr_output_mode_v1* mode);
    void on_head_position(struct zwlr_output_head_v1* head, int32_t x, int32_t y);
    void on_head_transform(struct zwlr_output_head_v1* head, int32_t transform);
    void on_head_scale(struct zwlr_output_head_v1* head, wl_fixed_t scale);
    void on_head_finished(struct zwlr_output_head_v1* head);
    void on_head_make(struct zwlr_output_head_v1* head, const char* make);
    void on_head_model(struct zwlr_output_head_v1* head, const char* model);
    void on_head_serial_number(struct zwlr_output_head_v1* head, const char* serial_number);
    void on_head_adaptive_sync(struct zwlr_output_head_v1* head, uint32_t state);

    // Mode-level event handlers
    void on_mode_size(struct zwlr_output_mode_v1* mode, int32_t width, int32_t height);
    void on_mode_refresh(struct zwlr_output_mode_v1* mode, int32_t refresh);
    void on_mode_preferred(struct zwlr_output_mode_v1* mode);
    void on_mode_finished(struct zwlr_output_mode_v1* mode);

    DisplayHeadInfo* find_head_locked(struct zwlr_output_head_v1* head);
    DisplayHeadInfo* find_head_by_name_locked(const std::string& name);

    mutable std::mutex mutex_;
    struct wl_display* display_{nullptr};
    struct wl_registry* registry_{nullptr};
    struct zwlr_output_manager_v1* manager_{nullptr};
    uint32_t manager_version_{0};
    uint32_t current_serial_{0};
    bool supported_{false};

    std::vector<DisplayHeadInfo> heads_;

    std::atomic<bool> running_{false};
    std::atomic<bool> dirty_{false};
    std::thread worker_thread_;
    int stop_pipe_[2]{-1, -1};

    std::function<void()> on_changed_cb_{nullptr};

    // Static listener thunks
    static const struct wl_registry_listener s_registry_listener;
    static const struct zwlr_output_manager_v1_listener s_manager_listener;
    static const struct zwlr_output_head_v1_listener s_head_listener;
    static const struct zwlr_output_mode_v1_listener s_mode_listener;
    static const struct zwlr_output_configuration_v1_listener s_config_listener;
};

} // namespace settings::services

