#pragma once
/// @file power_view.hpp
/// @brief Sovereign Power, Battery Health, Performance Profiles, and Power Actions view.

#include "settings/views/view_base.hpp"
#include "settings/services/power_service.hpp"
#include <vector>
#include <string>

namespace settings {

enum class PowerActionId {
    None,
    Lock,
    Sleep,
    Restart,
    PowerOff,
    Logout
};

class PowerView : public ISettingView {
public:
    PowerView();
    ~PowerView() override = default;

    void update(float dt) override;
    void render(nisaba::gpu::GpuCanvas& canvas, const nisaba::Rect& content_rect, const Palette& pal, const UnitScale& scale) override;
    bool handle_pointer_down(float x, float y) override;
    void handle_pointer_move(float x, float y) override { mouse_x_ = x; mouse_y_ = y; }
    void handle_pointer_up(float x, float y) override { (void)x; (void)y; }
    bool handle_scroll(float x, float y, float dy) override;
    [[nodiscard]] std::string get_status_badge() const override;

private:
    float mouse_x_{-1.0f};
    float mouse_y_{-1.0f};
    float scroll_y_{0.0f};
    float target_scroll_y_{0.0f};
    float max_scroll_y_{0.0f};

    // Profiles click rects
    std::vector<std::pair<nisaba::Rect, std::string>> rects_profiles_;

    // Action buttons click rects
    struct ActionButton {
        nisaba::Rect rect;
        PowerActionId action{PowerActionId::None};
        std::string label;
    };
    std::vector<ActionButton> rects_actions_;

    // Idle & Sleep Management click rects (synced live with obsidian-shell.sock)
    nisaba::Rect rect_idle_enabled_tog_{};
    nisaba::Rect rect_caffeine_tog_{};
    nisaba::Rect rect_lock_before_sleep_tog_{};
    std::vector<std::pair<nisaba::Rect, int>> rects_dim_timeouts_;
    std::vector<std::pair<nisaba::Rect, int>> rects_dim_percents_;
    std::vector<std::pair<nisaba::Rect, int>> rects_lock_timeouts_;
    std::vector<std::pair<nisaba::Rect, int>> rects_suspend_timeouts_;

    // Confirmation state for destructive actions (Restart, Power Off, Logout)
    PowerActionId pending_action_{PowerActionId::None};
    nisaba::Rect rect_confirm_btn_;
    nisaba::Rect rect_cancel_btn_;
    std::string action_status_feedback_;
    float status_feedback_timer_{0.0f};
};

} // namespace settings
