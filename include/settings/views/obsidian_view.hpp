#pragma once
/// @file obsidian_view.hpp
/// @brief Dedicated Obsidian Shell settings view: Shell layout (Frame/Island), Theme Engine,
///        Glass Opacity & Blur studio, Application Dock, Desktop Widgets, and Wallpaper Slideshow.

#include "settings/views/view_base.hpp"
#include <chrono>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace settings {

class ObsidianView : public ISettingView {
public:
    ObsidianView();
    ~ObsidianView() override = default;

    void update(float dt) override;
    void render(nisaba::gpu::GpuCanvas& canvas, const nisaba::Rect& content_rect, const Palette& pal, const UnitScale& scale) override;
    bool handle_pointer_down(float x, float y) override;
    void handle_pointer_move(float x, float y) override;
    void handle_pointer_up(float x, float y) override;
    bool handle_scroll(float x, float y, float dy) override;
    [[nodiscard]] std::string get_status_badge() const override;

    void set_current_theme(const std::string& theme) { theme_mode_ = theme; }
    void set_on_theme_changed(std::function<void(const std::string&)> cb) { on_theme_changed_ = std::move(cb); }
    void set_on_window_opacity_preview(std::function<void(float)> cb) { on_window_opacity_preview_ = std::move(cb); }

private:
    void sync_from_config();
    void apply_slider_drag(int idx, float x, bool force_commit);
    void commit_slider(int idx, float val);

    std::string bar_style_{"frame"};
    std::string theme_mode_{"dark"};

    // Sliders: 0: panel, 1: capsule, 2: window, 3: dock opacity, 4: apps opacity, 5: launcher blur, 6: dock size, 7: dock icon size, 8: dock hover zoom
    float sliders_[9]{0.30f, 0.30f, 0.65f, 0.30f, 0.85f, 0.50f, 0.4286f, 0.5333f, 0.50f};
    int dragging_slider_{-1};
    std::chrono::steady_clock::time_point last_commit_time_{};

    // Dock, Widgets, Visualizer, Slideshow
    bool dock_enabled_{true};
    bool dock_auto_hide_{true};
    bool dock_intelli_hide_{true};
    std::string dock_position_{"bottom"};
    bool show_fraction_clock_{true};
    bool show_sysmon_{true};
    bool audio_visualizer_{true};
    bool slideshow_enabled_{false};
    int slideshow_interval_min_{15};
    int max_visible_notifications_{6};

    std::function<void(const std::string&)> on_theme_changed_{nullptr};
    std::function<void(float)> on_window_opacity_preview_{nullptr};

    // Scroll state
    float scroll_y_{0.0f};
    float max_scroll_{0.0f};
    nisaba::Rect last_content_rect_{};

    float mouse_x_{-1.0f};
    float mouse_y_{-1.0f};

    // Hit-test geometries
    std::vector<std::pair<nisaba::Rect, std::string>> rects_bar_style_;
    std::vector<std::pair<nisaba::Rect, std::string>> rects_theme_;
    nisaba::Rect rects_sliders_[9]{};
    nisaba::Rect rect_reset_opacity_{};

    nisaba::Rect rect_dock_enabled_{};
    nisaba::Rect rect_dock_autohide_{};
    nisaba::Rect rect_dock_intellihide_{};
    std::vector<std::pair<nisaba::Rect, std::string>> rects_dock_positions_;
    nisaba::Rect rect_clock_widget_{};
    nisaba::Rect rect_sysmon_widget_{};
    nisaba::Rect rect_visualizer_{};
    nisaba::Rect rect_slideshow_toggle_{};
    std::vector<std::pair<nisaba::Rect, int>> rects_slideshow_intervals_;
    std::vector<std::pair<nisaba::Rect, int>> rects_notif_max_;
};

} // namespace settings
