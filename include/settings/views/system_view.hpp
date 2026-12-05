#pragma once
/// @file system_view.hpp
/// @brief System specifications, OS version, hardware info, and About view.

#include "settings/views/view_base.hpp"
#include "settings/services/system_service.hpp"
#include <string>
#include <vector>

namespace settings {

class SystemView : public ISettingView {
public:
    SystemView();
    ~SystemView() override = default;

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

    services::SystemDetails details_;
    int hovered_row_{-1};
    std::vector<nisaba::Rect> row_rects_;
};

} // namespace settings
