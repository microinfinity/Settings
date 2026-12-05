#pragma once
/// @file network_views.hpp
/// @brief 1:1 VAXP Network hub page and real sub-pages: VPN, Proxy, and Hotspot.

#include "settings/views/view_base.hpp"
#include <atomic>
#include <functional>
#include <mutex>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace settings {

// -----------------------------------------------------------------------------
// 1. Network Hub Page (matches VAXP UI spec)
// -----------------------------------------------------------------------------
class NetworkView : public ISettingView {
public:
    explicit NetworkView(std::function<void(SectionId)> on_push_page);
    ~NetworkView() override = default;

    void update(float dt) override { (void)dt; }
    void render(nisaba::gpu::GpuCanvas& canvas, const nisaba::Rect& content_rect, const Palette& pal, const UnitScale& scale) override;
    bool handle_pointer_down(float x, float y) override;
    void handle_pointer_move(float x, float y) override { mouse_x_ = x; mouse_y_ = y; }

private:
    std::function<void(SectionId)> on_push_page_;
    std::vector<std::pair<nisaba::Rect, SectionId>> nav_hits_;
    nisaba::Rect last_content_rect_{};
    float mouse_x_{-1.0f};
    float mouse_y_{-1.0f};
};

// -----------------------------------------------------------------------------
// 2. VPN Sub-Page (matches VAXP UI spec)
// -----------------------------------------------------------------------------
class NetworkVpnView : public ISettingView {
public:
    NetworkVpnView();
    ~NetworkVpnView() override = default;

    void update(float dt) override;
    void render(nisaba::gpu::GpuCanvas& canvas, const nisaba::Rect& content_rect, const Palette& pal, const UnitScale& scale) override;
    bool handle_pointer_down(float x, float y) override;
    void handle_pointer_move(float x, float y) override { mouse_x_ = x; mouse_y_ = y; }
    bool handle_scroll(float x, float y, float dy) override;

private:
    struct VpnEntry {
        std::string name;
        std::string type;
        std::string uuid;
        bool active{false};
    };

    struct VpnHit {
        nisaba::Rect toggle_rect;
        std::string uuid;
        bool active{false};
    };

    void refresh_async();
    void toggle_vpn_async(const std::string& uuid, bool enable);

    mutable std::mutex data_mutex_;
    std::vector<VpnEntry> vpns_;
    std::string status_msg_;
    bool status_error_{false};
    std::atomic<bool> busy_{false};
    float refresh_timer_{0.0f};

    std::vector<VpnHit> vpn_hits_;
    nisaba::Rect rect_refresh_row_{};
    float scroll_y_{0.0f};
    float max_scroll_{0.0f};
    nisaba::Rect last_content_rect_{};
    float mouse_x_{-1.0f};
    float mouse_y_{-1.0f};
};

// -----------------------------------------------------------------------------
// 3. Proxy Sub-Page (matches VAXP UI spec)
// -----------------------------------------------------------------------------
class NetworkProxyView : public ISettingView {
public:
    NetworkProxyView();
    ~NetworkProxyView() override = default;

    void update(float dt) override;
    void render(nisaba::gpu::GpuCanvas& canvas, const nisaba::Rect& content_rect, const Palette& pal, const UnitScale& scale) override;
    bool handle_pointer_down(float x, float y) override;
    void handle_pointer_move(float x, float y) override { mouse_x_ = x; mouse_y_ = y; }
    bool handle_scroll(float x, float y, float dy) override;
    bool handle_text_input(std::string_view text) override;
    bool handle_key_down(int key, int mods) override;

private:
    enum class FieldId { None, HttpHost, HttpPort, FtpHost, FtpPort, SocksHost, SocksPort };

    void load_settings();
    void save_settings();
    void apply_mode_only();
    std::string* active_field_ptr();
    bool is_port_field(FieldId f) const noexcept;

    bool manual_mode_{false};
    bool same_for_ftp_{false};
    std::string http_host_;
    std::string http_port_;
    std::string ftp_host_;
    std::string ftp_port_;
    std::string socks_host_;
    std::string socks_port_;
    std::string status_msg_;

    FieldId focused_field_{FieldId::None};
    float caret_phase_{0.0f};

    nisaba::Rect rect_radio_none_{};
    nisaba::Rect rect_radio_manual_{};
    nisaba::Rect rect_http_host_{}, rect_http_port_{};
    nisaba::Rect rect_same_ftp_{};
    nisaba::Rect rect_ftp_host_{}, rect_ftp_port_{};
    nisaba::Rect rect_socks_host_{}, rect_socks_port_{};
    nisaba::Rect rect_save_btn_{};

    float scroll_y_{0.0f};
    float max_scroll_{0.0f};
    nisaba::Rect last_content_rect_{};
    float mouse_x_{-1.0f};
    float mouse_y_{-1.0f};
};

// -----------------------------------------------------------------------------
// 4. Hotspot Sub-Page (matches VAXP UI spec)
// -----------------------------------------------------------------------------
class NetworkHotspotView : public ISettingView {
public:
    NetworkHotspotView();
    ~NetworkHotspotView() override = default;

    void update(float dt) override;
    void render(nisaba::gpu::GpuCanvas& canvas, const nisaba::Rect& content_rect, const Palette& pal, const UnitScale& scale) override;
    bool handle_pointer_down(float x, float y) override;
    void handle_pointer_move(float x, float y) override { mouse_x_ = x; mouse_y_ = y; }
    bool handle_scroll(float x, float y, float dy) override;
    bool handle_text_input(std::string_view text) override;
    bool handle_key_down(int key, int mods) override;

private:
    enum class FieldId { None, Name, Password };

    void load_config();
    void save_config();
    void poll_state_async();
    void set_hotspot_async(bool enable);
    static std::string generate_password();

    mutable std::mutex data_mutex_;
    std::string ssid_;
    std::string password_;
    std::string hotspot_uuid_;
    std::string status_msg_;
    bool status_error_{false};
    std::atomic<bool> active_{false};
    std::atomic<bool> busy_{false};
    float poll_timer_{0.0f};

    FieldId focused_field_{FieldId::None};
    float caret_phase_{0.0f};

    nisaba::Rect rect_hotspot_switch_{};
    nisaba::Rect rect_name_field_{};
    nisaba::Rect rect_pass_field_{};
    nisaba::Rect rect_gen_btn_{};

    float scroll_y_{0.0f};
    float max_scroll_{0.0f};
    nisaba::Rect last_content_rect_{};
    float mouse_x_{-1.0f};
    float mouse_y_{-1.0f};
};

} // namespace settings

