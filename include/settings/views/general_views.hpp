#pragma once
/// @file general_views.hpp
/// @brief 1:1 VAXP Default Apps and Software Update views.

#include "settings/views/view_base.hpp"
#include <atomic>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace settings {

// -----------------------------------------------------------------------------
// 1. Default Apps View (matches VAXP UI spec)
// -----------------------------------------------------------------------------
class DefaultAppsView : public ISettingView {
public:
    static constexpr int kKindCount = 7;

    DefaultAppsView();
    ~DefaultAppsView() override = default;

    void update(float dt) override { (void)dt; }
    void render(nisaba::gpu::GpuCanvas& canvas, const nisaba::Rect& content_rect, const Palette& pal, const UnitScale& scale) override;
    bool handle_pointer_down(float x, float y) override;
    void handle_pointer_move(float x, float y) override { mouse_x_ = x; mouse_y_ = y; }
    bool handle_scroll(float x, float y, float dy) override;

private:
    struct AppEntry {
        std::string desktop_id; // e.g. "firefox.desktop"
        std::string name;       // e.g. "Firefox"
    };

    void scan_async();
    void apply_default(int kind, int index);

    mutable std::mutex data_mutex_;
    std::vector<AppEntry> apps_[kKindCount];
    int defaults_[kKindCount]{-1, -1, -1, -1, -1, -1, -1};
    std::atomic<bool> loading_{false};

    int open_kind_{-1};
    float dropdown_scroll_{0.0f};
    float dropdown_max_scroll_{0.0f};
    nisaba::Rect dropdown_menu_rect_{};
    std::vector<std::pair<nisaba::Rect, int>> dropdown_item_rects_;
    nisaba::Rect trigger_rects_[kKindCount]{};

    float scroll_y_{0.0f};
    float max_scroll_{0.0f};
    nisaba::Rect last_content_rect_{};
    float mouse_x_{-1.0f};
    float mouse_y_{-1.0f};
};

// -----------------------------------------------------------------------------
// 2. Software Update View (matches VAXP UI spec)
// -----------------------------------------------------------------------------
class SoftwareUpdateView : public ISettingView {
public:
    SoftwareUpdateView();
    ~SoftwareUpdateView() override = default;

    void update(float dt) override;
    void render(nisaba::gpu::GpuCanvas& canvas, const nisaba::Rect& content_rect, const Palette& pal, const UnitScale& scale) override;
    bool handle_pointer_down(float x, float y) override;
    void handle_pointer_move(float x, float y) override { mouse_x_ = x; mouse_y_ = y; }
    bool handle_scroll(float x, float y, float dy) override;

private:
    struct UpdatePkg {
        std::string name;
        std::string version;
        std::string summary;
        bool is_security{false};
    };

    void check_updates_async(bool refresh_remote);
    void install_updates_async();

    mutable std::mutex data_mutex_;
    std::vector<UpdatePkg> packages_;
    std::string backend_name_;
    std::string detail_text_{"Press Check to scan for system package updates"};
    std::string error_text_;
    std::atomic<bool> checking_{false};
    std::atomic<bool> installing_{false};
    std::atomic<bool> has_checked_{false};
    std::atomic<int> progress_pct_{-1}; // -1 = indeterminate, 0..100 = live percentage
    float smooth_progress_{0.0f};
    float spin_phase_{0.0f};

    nisaba::Rect rect_check_btn_{};
    nisaba::Rect rect_install_btn_{};
    float scroll_y_{0.0f};
    float max_scroll_{0.0f};
    nisaba::Rect last_content_rect_{};
    float mouse_x_{-1.0f};
    float mouse_y_{-1.0f};
};

} // namespace settings
