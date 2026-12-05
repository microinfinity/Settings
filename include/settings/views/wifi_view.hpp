#pragma once
/// @file wifi_view.hpp
/// @brief Wi-Fi settings view with Bento grid, radar visualizer, and network list.

#include "settings/views/view_base.hpp"
#include "settings/services/network_service.hpp"
#include <vector>

namespace settings {

class WifiView : public ISettingView {
public:
    WifiView();
    ~WifiView() override = default;

    void update(float dt) override;
    void render(nisaba::gpu::GpuCanvas& canvas, const nisaba::Rect& content_rect, const Palette& pal, const UnitScale& scale) override;
    bool handle_pointer_down(float x, float y) override;
    void handle_pointer_move(float x, float y) override;
    [[nodiscard]] std::string get_status_badge() const override;

private:
    float radar_anim_{0.0f};
    float scan_timer_{0.0f};
    bool wifi_enabled_{true};
    float mouse_x_{-1.0f};
    float mouse_y_{-1.0f};

    nisaba::Rect rect_master_toggle_;
    nisaba::Rect rect_rescan_btn_;

    struct ApHit {
        nisaba::Rect rect;
        std::string ssid;
        std::string bssid;
    };
    std::vector<ApHit> hit_aps_;
};

} // namespace settings

