#pragma once
/// @file effects_view.hpp
/// @brief Niflheim compositor Visual Effects: Window Borders, Shadows, Backdrop Blur Materials,
///        3D Workspace Cube & Custom GLSL Shaders.

#include "settings/views/view_base.hpp"
#include "settings/services/asgard_config_service.hpp"
#include <array>
#include <atomic>
#include <chrono>
#include <string>
#include <vector>

namespace settings {

class EffectsView : public ISettingView {
public:
    EffectsView();
    ~EffectsView() override = default;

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
    void pick_shader_file(const std::string& section, const std::string& key);

    services::AsgardConfig cfg_{};
    std::atomic<bool> picking_file_{false};

    // Sliders (20 total):
    // 0: border.thickness (0..10)
    // 1: border.top_thickness (0..48)
    // 2: border.border_radius (0..32)
    // 3: border.squircle_power (1.0..5.0)
    // 4: border.pixel_scale (1.0..8.0)
    // 5: border.shadows_size (0..64)
    // 6: border.shadows_blur (0.0..64.0)
    // 7: border.shadows_position_x (-32..32)
    // 8: border.shadows_position_y (-32..32)
    // 9: blur.radius (0.0..16.0)
    // 10: blur.passes (1..6)
    // 11: blur.brightness (0.40..1.60)
    // 12: blur.contrast (0.40..1.60)
    // 13: blur.noise (0.00..0.20)
    // 14: blur.vibrancy (0.00..1.50)
    // 15: effects.workspace_transition_ms (150..900)
    // 16: effects.workspace_cube_zoom (1.00..1.60)
    // 17: effects.workspace_cube_tilt (0.0..20.0)
    // 18: effects.workspace_cube_deform (0.0..1.0)
    // 19: effects.workspace_cube_shading (0.0..0.95)
    static constexpr int kSliderCount = 20;
    std::array<float, kSliderCount> sliders_{};
    std::array<nisaba::Rect, kSliderCount> rect_sliders_{};
    int dragging_slider_{-1};
    std::chrono::steady_clock::time_point last_commit_{};

    struct PillHit {
        nisaba::Rect rect;
        std::string value;
    };
    std::vector<PillHit> rects_border_style_;
    std::vector<PillHit> rects_blur_material_;
    std::vector<PillHit> rects_active_colors_;
    std::vector<PillHit> rects_inactive_colors_;
    std::vector<PillHit> rects_accent_colors_;
    std::vector<PillHit> rects_urgent_colors_;
    std::vector<PillHit> rects_shadow_colors_;
    std::vector<PillHit> rects_transition_;

    // Toggles
    nisaba::Rect rect_tog_border_enabled_{};
    nisaba::Rect rect_tog_no_radius_single_{};
    nisaba::Rect rect_tog_no_border_single_{};
    nisaba::Rect rect_tog_shadows_{};
    nisaba::Rect rect_tog_shadow_floating_{};
    nisaba::Rect rect_tog_layer_shadows_{};
    nisaba::Rect rect_tog_blur_enabled_{};
    nisaba::Rect rect_tog_blur_layer_{};
    nisaba::Rect rect_tog_blur_opt_{};
    nisaba::Rect rect_tog_blur_fp16_{};
    nisaba::Rect rect_tog_window_shader_{};
    nisaba::Rect rect_tog_screen_shader_{};
    nisaba::Rect rect_tog_open_shader_{};
    nisaba::Rect rect_tog_close_shader_{};

    // Shader file pickers
    nisaba::Rect rect_pick_window_shader_{};
    nisaba::Rect rect_pick_screen_shader_{};
    nisaba::Rect rect_pick_open_shader_{};
    nisaba::Rect rect_pick_close_shader_{};
    nisaba::Rect rect_pick_border_shader_{};

    float scroll_y_{0.0f};
    float max_scroll_{0.0f};
    nisaba::Rect last_content_rect_{};
    float mouse_x_{-1.0f};
    float mouse_y_{-1.0f};
};

} // namespace settings
