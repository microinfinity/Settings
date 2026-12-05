#pragma once
/// @file ethernet_view.hpp
/// @brief Live Linux Ethernet network status view (sysfs, getifaddrs, /proc/net/route, /etc/resolv.conf).

#include "settings/views/view_base.hpp"
#include "settings/services/network_service.hpp"
#include <string>

namespace settings {

class EthernetView : public ISettingView {
public:
    EthernetView();
    ~EthernetView() override = default;

    void update(float dt) override;
    void render(nisaba::gpu::GpuCanvas& canvas, const nisaba::Rect& content_rect, const Palette& pal, const UnitScale& scale) override;
    bool handle_pointer_down(float x, float y) override;
    void handle_pointer_move(float x, float y) override { mouse_x_ = x; mouse_y_ = y; }
    [[nodiscard]] std::string get_status_badge() const override;

private:
    struct LinkInfo {
        bool has_adapter{false};
        bool link_up{false};
        std::string iface_name;
        int speed_mbps{-1};
        std::string duplex;
        std::string ipv4;
        std::string netmask;
        std::string gateway;
        std::string dns;
        std::string mac;
    };

    void refresh_link_info();

    LinkInfo link_{};
    float refresh_timer_{0.0f};
    float mouse_x_{-1.0f};
    float mouse_y_{-1.0f};
};

} // namespace settings
