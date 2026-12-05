#pragma once
/// @file bluetooth_view.hpp
/// @brief Bluetooth settings view with paired devices and scan management.

#include "settings/views/view_base.hpp"
#include "settings/services/bluetooth_service.hpp"
#include <vector>

namespace settings {

class BluetoothView : public ISettingView {
public:
    BluetoothView();
    ~BluetoothView() override = default;

    void update(float dt) override;
    void render(nisaba::gpu::GpuCanvas& canvas, const nisaba::Rect& content_rect, const Palette& pal, const UnitScale& scale) override;
    bool handle_pointer_down(float x, float y) override;
    void handle_pointer_move(float x, float y) override;
    [[nodiscard]] std::string get_status_badge() const override;

private:
    float pulse_anim_{0.0f};
    float scan_feedback_timer_{0.0f};
    bool bt_enabled_{true};
    float mouse_x_{-1.0f};
    float mouse_y_{-1.0f};

    nisaba::Rect rect_master_toggle_;
    nisaba::Rect rect_discovery_btn_;

    struct DeviceHit {
        nisaba::Rect rect;
        std::string object_path;
        bool connected;
    };
    std::vector<DeviceHit> hit_devices_;
};

} // namespace settings

