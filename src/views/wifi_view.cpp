#include "settings/views/wifi_view.hpp"
#include "settings/vaxp_ui.hpp"
#include "settings/vector_icons.hpp"
#include "nisaba/canvas/paint.hpp"
#include <algorithm>
#include <cmath>

namespace settings {

WifiView::WifiView() {
    auto& net = services::NetworkService::instance();
    net.init();
    wifi_enabled_ = net.is_wifi_enabled();
}

void WifiView::update(float dt) {
    radar_anim_ += dt * 1.15f;
    if (radar_anim_ >= 1.0f) {
        radar_anim_ -= std::floor(radar_anim_);
    }
    if (scan_timer_ > 0.0f) {
        scan_timer_ = std::max(0.0f, scan_timer_ - dt);
    }
}

std::string WifiView::get_status_badge() const {
    auto& net = services::NetworkService::instance();
    if (!net.is_wifi_enabled()) return "Off";
    if (net.is_wifi() && net.is_connected()) {
        std::string name = net.active_connection_name();
        return name.empty() ? "Connected" : name;
    }
    return "Disconnected";
}

void WifiView::render(nisaba::gpu::GpuCanvas& canvas, const nisaba::Rect& content_rect, const Palette& pal, const UnitScale& scale) {
    hit_aps_.clear();
    auto& net = services::NetworkService::instance();
    wifi_enabled_ = net.is_wifi_enabled();

    const float u = scale.u;
    auto col = vaxp::compute_column(content_rect, u);
    const float cx = col.x;
    const float avail_w = col.w;
    float cy = content_rect.top() + 12.0f * u;

    nisaba::Paint title_p(pal.ink);
    nisaba::Paint sub_p(pal.faint);

    // 1. VAXP Wi-Fi Header Card (Icon + Title + Master Switch + Active Network)
    const float hdr_row_h = 64.0f * u;
    const float conn_row_h = 56.0f * u;
    const float top_card_h = wifi_enabled_ ? (hdr_row_h + conn_row_h) : hdr_row_h;
    auto top_card = *nisaba::Rect::from_xywh(cx, cy, avail_w, top_card_h);
    vaxp::draw_group_box(canvas, top_card, pal, u);

    float badge_sz = 36.0f * u;
    float bx = cx + 16.0f * u;
    float by = cy + (hdr_row_h - badge_sz) * 0.5f;
    vaxp::draw_icon_badge(canvas, bx, by, badge_sz, nisaba::Color::from_rgba8(0x00, 0x67, 0xFF, 255), u);
    VectorIcons::draw_wifi(canvas, bx + badge_sz * 0.5f, by + badge_sz * 0.5f, 10.5f * u, nisaba::Color::WHITE);

    canvas.draw_text(bx + badge_sz + 14.0f * u, cy + 28.0f * u, "Wi-Fi", title_p, 14.5f * u, "sans");
    canvas.draw_text(bx + badge_sz + 14.0f * u, cy + 46.0f * u,
                     "Set up Wi-Fi to wirelessly connect to nearby networks.", sub_p, 11.5f * u, "sans");

    float tog_w = 38.0f * u;
    float tog_h = 20.0f * u;
    float tog_x = cx + avail_w - tog_w - 16.0f * u;
    float tog_y = cy + (hdr_row_h - tog_h) * 0.5f;
    rect_master_toggle_ = *nisaba::Rect::from_xywh(tog_x, tog_y, tog_w, tog_h);
    vaxp::draw_switch(canvas, tog_x, tog_y, wifi_enabled_, pal, u, "sw:wifi_master");

    if (!wifi_enabled_) {
        rect_rescan_btn_ = {};
        cy += top_card_h + 16.0f * u;
        auto off_card = *nisaba::Rect::from_xywh(cx, cy, avail_w, 96.0f * u);
        vaxp::draw_group_box(canvas, off_card, pal, u);
        VectorIcons::draw_wifi(canvas, cx + avail_w * 0.5f, cy + 36.0f * u, 14.0f * u, pal.muted);
        canvas.draw_text(cx + avail_w * 0.5f - 50.0f * u, cy + 68.0f * u, "Wi-Fi is turned off", sub_p, 13.0f * u, "sans");
        return;
    }

    // Divider + Active Network Row
    vaxp::draw_row_divider(canvas, cx, avail_w, cy + hdr_row_h, pal, u);
    float ry = cy + hdr_row_h;

    auto aps = net.get_access_points();
    const bool is_conn = net.is_wifi() && net.is_connected();
    std::string ssid = is_conn ? net.active_connection_name() : "";
    if (ssid.empty()) ssid = is_conn ? "Connected" : "Not Connected";

    nisaba::Color dot_col = is_conn ? pal.success : pal.muted;
    canvas.fill_circle(cx + 22.0f * u, ry + 22.0f * u, 4.0f * u, nisaba::Paint(dot_col));
    canvas.draw_text(cx + 36.0f * u, ry + 26.0f * u, ssid, title_p, 13.5f * u, "sans");

    std::string detail_line = "No active wireless connection";
    if (is_conn) {
        uint32_t active_freq = 0;
        uint8_t active_sig = net.wifi_signal_strength();
        for (const auto& ap : aps) {
            if (ap.connected || (!ssid.empty() && ap.ssid == ssid)) {
                active_freq = ap.frequency;
                if (ap.strength > 0) active_sig = ap.strength;
                break;
            }
        }
        detail_line = "Connected";
        if (active_freq > 0) {
            detail_line += (active_freq >= 4900) ? "  •  5 GHz" : "  •  2.4 GHz";
        }
        if (active_sig > 0) {
            detail_line += "  •  " + std::to_string(active_sig) + "%";
        }
    }
    canvas.draw_text(cx + 36.0f * u, ry + 43.0f * u, detail_line, sub_p, 11.2f * u, "sans");

    const bool scanning = (scan_timer_ > 0.0f);
    float scan_btn_w = scanning ? 98.0f * u : 82.0f * u;
    float scan_btn_h = 28.0f * u;
    float scan_btn_x = cx + avail_w - scan_btn_w - 16.0f * u;
    float scan_btn_y = ry + (conn_row_h - scan_btn_h) * 0.5f;
    rect_rescan_btn_ = *nisaba::Rect::from_xywh(scan_btn_x, scan_btn_y, scan_btn_w, scan_btn_h);
    bool btn_hov = !scanning && rect_contains(rect_rescan_btn_, mouse_x_, mouse_y_);
    if (scanning) {
        float rad = std::min(10.0f * u, scan_btn_h * 0.36f);
        canvas.fill_round_rect(rect_rescan_btn_, rad, rad, nisaba::Paint(vaxp::button_fill(pal, false)));
        vaxp::draw_activity_spinner(canvas, scan_btn_x + 17.0f * u, scan_btn_y + scan_btn_h * 0.5f,
                                    6.5f * u, radar_anim_, pal.faint, u);
        canvas.draw_text(scan_btn_x + 30.0f * u, scan_btn_y + scan_btn_h * 0.5f + 4.2f * u,
                         "Scanning", nisaba::Paint(pal.faint), 12.2f * u, "sans");
    } else {
        vaxp::draw_button(canvas, rect_rescan_btn_, "Rescan", btn_hov, false, pal, u);
    }

    cy += top_card_h + 24.0f * u;

    // 2. VAXP List Card: Available Networks (real NetworkManager scan results only)
    float sec_y = cy;
    cy += vaxp::draw_section_header(canvas, cx, cy, "Available Networks", pal, u);
    if (scanning) {
        vaxp::draw_activity_spinner(canvas, cx + 150.0f * u, sec_y + 13.0f * u,
                                    6.2f * u, radar_anim_, pal.faint, u);
    }

    const float row_h = 44.0f * u;
    if (aps.empty()) {
        auto empty_card = *nisaba::Rect::from_xywh(cx, cy, avail_w, row_h);
        vaxp::draw_group_box(canvas, empty_card, pal, u);
        canvas.draw_text(cx + 16.0f * u, cy + row_h * 0.5f + 4.5f * u,
                         "No wireless networks found", nisaba::Paint(pal.muted), 12.8f * u, "sans");
        return;
    }

    const size_t count = std::min<size_t>(aps.size(), 12);
    auto list_card = *nisaba::Rect::from_xywh(cx, cy, avail_w, static_cast<float>(count) * row_h);
    vaxp::draw_group_box(canvas, list_card, pal, u);

    for (size_t i = 0; i < count; ++i) {
        const auto& ap = aps[i];
        auto item_rect = *nisaba::Rect::from_xywh(cx, cy, avail_w, row_h);
        hit_aps_.push_back({item_rect, ap.ssid, ap.bssid});

        bool is_hov = rect_contains(item_rect, mouse_x_, mouse_y_);
        if (is_hov) {
            auto hov_r = *nisaba::Rect::from_xywh(cx + 4.0f * u, cy + 2.0f * u, avail_w - 8.0f * u, row_h - 4.0f * u);
            canvas.fill_round_rect(hov_r, 10.0f * u, 10.0f * u, nisaba::Paint(vaxp::hover_fill(pal)));
        }

        if (ap.connected) {
            vaxp::draw_checkmark(canvas, cx + 24.0f * u, cy + row_h * 0.5f, 6.0f * u, pal.mint, u);
        }

        canvas.draw_text(cx + 42.0f * u, cy + row_h * 0.5f + 4.5f * u, ap.ssid, title_p, 13.0f * u, "sans");

        float right_x = cx + avail_w - 16.0f * u;
        vaxp::draw_info_circle(canvas, right_x - 7.0f * u, cy + row_h * 0.5f, 6.2f * u, pal.faint, u);
        right_x -= 24.0f * u;

        VectorIcons::draw_wifi(canvas, right_x - 6.0f * u, cy + row_h * 0.5f, 7.8f * u, ap.connected ? pal.mint : pal.faint);
        right_x -= 24.0f * u;

        if (ap.secured) {
            VectorIcons::draw_lock(canvas, right_x - 4.0f * u, cy + row_h * 0.5f, 5.2f * u, pal.muted);
            right_x -= 18.0f * u;
        }

        if (ap.connected) {
            canvas.draw_text(right_x - 64.0f * u, cy + row_h * 0.5f + 4.0f * u, "Connected", nisaba::Paint(pal.mint), 11.5f * u, "sans");
        } else if (is_hov) {
            canvas.draw_text(right_x - 50.0f * u, cy + row_h * 0.5f + 4.0f * u, "Connect", sub_p, 11.5f * u, "sans");
        }

        if (i + 1 < count) {
            vaxp::draw_row_divider(canvas, cx, avail_w, cy + row_h, pal, u, 42.0f);
        }
        cy += row_h;
    }
}

bool WifiView::handle_pointer_down(float x, float y) {
    if (rect_contains(rect_master_toggle_, x, y)) {
        auto& net = services::NetworkService::instance();
        net.set_wifi_enabled(!wifi_enabled_);
        wifi_enabled_ = !wifi_enabled_;
        return true;
    }

    if (rect_rescan_btn_.width() > 0.0f && rect_contains(rect_rescan_btn_, x, y)) {
        scan_timer_ = 3.5f;
        services::NetworkService::instance().scan_wifi();
        return true;
    }

    for (const auto& hit : hit_aps_) {
        if (rect_contains(hit.rect, x, y)) {
            services::NetworkService::instance().connect_network(hit.ssid);
            return true;
        }
    }
    return false;
}

void WifiView::handle_pointer_move(float x, float y) {
    mouse_x_ = x;
    mouse_y_ = y;
}

} // namespace settings
