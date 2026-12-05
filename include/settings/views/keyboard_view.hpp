#pragma once
/// @file keyboard_view.hpp
/// @brief Keyboard layouts, XKB model/variant/options, repeat rate/delay & Shortcuts entry.

#include "settings/views/view_base.hpp"
#include "settings/services/asgard_config_service.hpp"
#include <chrono>
#include <functional>
#include <string>
#include <vector>

namespace settings {

class KeyboardView : public ISettingView {
public:
    explicit KeyboardView(std::function<void(SectionId)> navigate_cb = nullptr);
    ~KeyboardView() override = default;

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
    void toggle_layout(const std::string& code);

    std::function<void(SectionId)> navigate_cb_;
    services::AsgardKeyboardConfig cfg_{};
    std::vector<std::string> active_layouts_;

    // 0: repeat_rate (5..60), 1: repeat_delay (150..1000)
    float sliders_[2]{0.24f, 0.53f};
    nisaba::Rect rect_sliders_[2]{};
    int dragging_slider_{-1};
    std::chrono::steady_clock::time_point last_commit_{};

    struct PillHit {
        nisaba::Rect rect;
        std::string value;
    };
    std::vector<PillHit> rects_layouts_;
    std::vector<PillHit> rects_shortcuts_;
    std::vector<PillHit> rects_models_;
    std::vector<PillHit> rects_variants_;
    nisaba::Rect rect_nav_shortcuts_{};

    float scroll_y_{0.0f};
    float max_scroll_{0.0f};
    nisaba::Rect last_content_rect_{};
    float mouse_x_{-1.0f};
    float mouse_y_{-1.0f};
};

} // namespace settings
