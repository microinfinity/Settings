#pragma once
/// @file mouse_view.hpp
/// @brief Mouse & touchpad configuration view wired to all 21 Niflheim [touchpad] properties.

#include "settings/views/view_base.hpp"
#include "settings/services/asgard_config_service.hpp"
#include <array>
#include <chrono>
#include <string>
#include <vector>

namespace settings {

class MouseView : public ISettingView {
public:
    MouseView();
    ~MouseView() override = default;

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

    services::AsgardTouchpadConfig cfg_{};

    // 0: accel_speed (-1.0..1.0), 1: swipe_threshold (20..250),
    // 2: edge_width (0.02..0.25), 3: edge_sensitivity (0.2..5.0), 4: edge_step (0.5..20.0)
    static constexpr int kSliderCount = 5;
    std::array<float, kSliderCount> sliders_{0.5f, 0.35f, 0.26f, 0.17f, 0.08f};
    std::array<nisaba::Rect, kSliderCount> rect_sliders_{};
    int dragging_slider_{-1};
    std::chrono::steady_clock::time_point last_commit_{};

    struct PillHit {
        nisaba::Rect rect;
        std::string value;
    };
    std::vector<PillHit> rects_accel_profile_;
    std::vector<PillHit> rects_scroll_method_;
    std::vector<PillHit> rects_click_method_;
    std::vector<PillHit> rects_tap_map_;
    std::vector<PillHit> rects_send_events_;

    nisaba::Rect rect_natural_tog_{};
    nisaba::Rect rect_tap_tog_{};
    nisaba::Rect rect_tap_drag_tog_{};
    nisaba::Rect rect_drag_lock_tog_{};
    nisaba::Rect rect_dwt_tog_{};
    nisaba::Rect rect_mid_emul_tog_{};
    nisaba::Rect rect_swipe_tog_{};
    nisaba::Rect rect_swipe_cont_tog_{};
    nisaba::Rect rect_edge_swipes_tog_{};
    nisaba::Rect rect_edge_left_tog_{};
    nisaba::Rect rect_edge_right_tog_{};

    float scroll_y_{0.0f};
    float max_scroll_{0.0f};
    nisaba::Rect last_content_rect_{};
    float mouse_x_{-1.0f};
    float mouse_y_{-1.0f};
};

} // namespace settings
