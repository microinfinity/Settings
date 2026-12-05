#pragma once
/// @file windows_view.hpp
/// @brief Niflheim compositor Window Management: Layouts, Animations, Opacity, Snapping,
///        Focus Policies (all 10 focus.*), Gaps, Dwindle, Scroller, Scratchpad, Overview & Previews.

#include "settings/views/view_base.hpp"
#include "settings/services/asgard_config_service.hpp"
#include <array>
#include <chrono>
#include <functional>
#include <string>
#include <vector>

namespace settings {

class WindowsView : public ISettingView {
public:
    explicit WindowsView(std::function<void(SectionId)> navigate_cb = nullptr);
    ~WindowsView() override = default;

    void update(float dt) override;
    void render(nisaba::gpu::GpuCanvas& canvas, const nisaba::Rect& content_rect, const Palette& pal, const UnitScale& scale) override;
    bool handle_pointer_down(float x, float y) override;
    void handle_pointer_move(float x, float y) override;
    void handle_pointer_up(float x, float y) override;
    bool handle_scroll(float x, float y, float dy) override;
    [[nodiscard]] std::string get_status_badge() const override;

private:
    void sync_from_config();
    void commit_slider(int idx, bool force);

    std::function<void(SectionId)> navigate_cb_;
    services::AsgardConfig cfg_{};

    // 29 sliders covering every numeric window.* & focus.* property
    static constexpr int kSliderCount = 29;
    std::array<float, kSliderCount> sliders_{};
    std::array<nisaba::Rect, kSliderCount> rect_sliders_{};
    int dragging_slider_{-1};
    std::chrono::steady_clock::time_point last_commit_{};

    struct PillHit { nisaba::Rect rect; std::string value; };
    struct IntPillHit { nisaba::Rect rect; int value; };

    std::vector<PillHit> rects_layout_;
    std::vector<PillHit> rects_anim_open_;
    std::vector<PillHit> rects_anim_close_;
    std::vector<IntPillHit> rects_hotarea_corner_;

    nisaba::Rect rect_nav_rules_{};

    // Toggles
    nisaba::Rect rect_tog_animations_{};
    nisaba::Rect rect_tog_anim_fade_in_{};
    nisaba::Rect rect_tog_anim_fade_out_{};
    nisaba::Rect rect_tog_edge_snap_{};
    nisaba::Rect rect_tog_floating_snap_{};
    nisaba::Rect rect_tog_drag_tile_{};
    nisaba::Rect rect_tog_drag_small_{};

    // Focus toggles (9 bools)
    nisaba::Rect rect_tog_sloppyfocus_{};
    nisaba::Rect rect_tog_warp_cursor_{};
    nisaba::Rect rect_tog_drag_warp_{};
    nisaba::Rect rect_tog_focus_cross_mon_{};
    nisaba::Rect rect_tog_exchange_cross_mon_{};
    nisaba::Rect rect_tog_focus_cross_tag_{};
    nisaba::Rect rect_tog_view_back_{};
    nisaba::Rect rect_tog_edge_scroller_focus_{};
    nisaba::Rect rect_tog_focus_activate_{};

    // Gaps & Tiling toggles
    nisaba::Rect rect_tog_enable_gaps_{};
    nisaba::Rect rect_tog_smartgaps_{};
    nisaba::Rect rect_tog_new_master_{};
    nisaba::Rect rect_tog_dwindle_smart_{};
    nisaba::Rect rect_tog_dwindle_preserve_{};
    nisaba::Rect rect_tog_dwindle_resize_{};
    nisaba::Rect rect_tog_dwindle_drop_{};
    nisaba::Rect rect_tog_scroller_focus_{};
    nisaba::Rect rect_tog_scroller_prefer_{};
    nisaba::Rect rect_tog_scroller_overspread_{};
    nisaba::Rect rect_tog_scroller_ignore_single_{};

    // Overview, Scratchpad & Preview toggles
    nisaba::Rect rect_tog_hotarea_{};
    nisaba::Rect rect_tog_ov_tab_{};
    nisaba::Rect rect_tog_single_scratch_{};
    nisaba::Rect rect_tog_cross_scratch_{};
    nisaba::Rect rect_tog_preview_enabled_{};
    nisaba::Rect rect_tog_preview_min_only_{};

    float scroll_y_{0.0f};
    float max_scroll_{0.0f};
    nisaba::Rect last_content_rect_{};
    float mouse_x_{-1.0f};
    float mouse_y_{-1.0f};
};

} // namespace settings
