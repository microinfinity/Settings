#include "settings/views/bluetooth_view.hpp"
#include "settings/vaxp_ui.hpp"
#include "settings/vector_icons.hpp"
#include "nisaba/canvas/paint.hpp"
#include <algorithm>
#include <cmath>

namespace settings {

BluetoothView::BluetoothView() {
    auto& bt = services::BluetoothService::instance();
    bt.init();
    bt_enabled_ = bt.is_powered();
}

void BluetoothView::update(float dt) {
    pulse_anim_ += dt * 1.15f;
    if (pulse_anim_ >= 1.0f) {
        pulse_anim_ -= std::floor(pulse_anim_);
    }
    if (scan_feedback_timer_ > 0.0f) {
        scan_feedback_timer_ = std::max(0.0f, scan_feedback_timer_ - dt);
    }
}

std::string BluetoothView::get_status_badge() const {
    auto& bt = services::BluetoothService::instance();
    if (!bt.is_powered()) return "Off";
    auto devs = bt.get_devices();
    int connected_count = 0;
    for (const auto& d : devs) {
        if (d.connected) connected_count++;
    }
    if (connected_count > 0) {
        return std::to_string(connected_count) + (connected_count == 1 ? " Device" : " Devices");
    }
    return "On";
}

void BluetoothView::render(nisaba::gpu::GpuCanvas& canvas, const nisaba::Rect& content_rect, const Palette& pal, const UnitScale& scale) {
    hit_devices_.clear();
    auto& bt = services::BluetoothService::instance();
    bt_enabled_ = bt.is_powered();

    const float u = scale.u;
    auto col = vaxp::compute_column(content_rect, u);
    const float cx = col.x;
    const float avail_w = col.w;
    float cy = content_rect.top() + 12.0f * u;

    nisaba::Paint title_p(pal.ink);
    nisaba::Paint sub_p(pal.faint);

    // 1. VAXP Bluetooth Header Card
    const bool has_adapter = bt.has_adapter();
    const float hdr_row_h = 64.0f * u;
    const float disc_row_h = 48.0f * u;
    const float top_card_h = (has_adapter && bt_enabled_) ? (hdr_row_h + disc_row_h) : hdr_row_h;
    auto top_card = *nisaba::Rect::from_xywh(cx, cy, avail_w, top_card_h);
    vaxp::draw_group_box(canvas, top_card, pal, u);

    float badge_sz = 36.0f * u;
    float bx = cx + 16.0f * u;
    float by = cy + (hdr_row_h - badge_sz) * 0.5f;
    vaxp::draw_icon_badge(canvas, bx, by, badge_sz, nisaba::Color::from_rgba8(0x00, 0x67, 0xFF, 255), u);
    VectorIcons::draw_bluetooth(canvas, bx + badge_sz * 0.5f, by + badge_sz * 0.5f, 10.5f * u, nisaba::Color::WHITE);

    std::string adapter_sub = "No Bluetooth adapter detected";
    if (has_adapter) {
        std::string aname = bt.adapter_name();
        if (!bt_enabled_) {
            adapter_sub = "Bluetooth is turned off";
        } else if (!aname.empty()) {
            adapter_sub = "Adapter: " + aname;
        } else {
            adapter_sub = "Bluetooth radio active";
        }
    }

    canvas.draw_text(bx + badge_sz + 14.0f * u, cy + 28.0f * u, "Bluetooth", title_p, 14.5f * u, "sans");
    canvas.draw_text(bx + badge_sz + 14.0f * u, cy + 46.0f * u, adapter_sub, sub_p, 11.5f * u, "sans");

    if (has_adapter) {
        float tog_w = 38.0f * u;
        float tog_h = 20.0f * u;
        float tog_x = cx + avail_w - tog_w - 16.0f * u;
        float tog_y = cy + (hdr_row_h - tog_h) * 0.5f;
        rect_master_toggle_ = *nisaba::Rect::from_xywh(tog_x, tog_y, tog_w, tog_h);
        vaxp::draw_switch(canvas, tog_x, tog_y, bt_enabled_, pal, u, "sw:bt_master");
    } else {
        rect_master_toggle_ = {};
    }

    if (!has_adapter || !bt_enabled_) {
        rect_discovery_btn_ = {};
        cy += top_card_h + 16.0f * u;
        auto off_card = *nisaba::Rect::from_xywh(cx, cy, avail_w, 96.0f * u);
        vaxp::draw_group_box(canvas, off_card, pal, u);
        VectorIcons::draw_bluetooth(canvas, cx + avail_w * 0.5f, cy + 36.0f * u, 14.0f * u, pal.muted);
        const char* empty_msg = has_adapter ? "Bluetooth is turned off" : "No Bluetooth adapter available";
        float mw = static_cast<float>(std::string_view(empty_msg).size()) * 6.4f * u;
        canvas.draw_text(cx + (avail_w - mw) * 0.5f, cy + 68.0f * u, empty_msg, sub_p, 13.0f * u, "sans");
        return;
    }

    // Divider + Discovery Action Row
    vaxp::draw_row_divider(canvas, cx, avail_w, cy + hdr_row_h, pal, u);
    float ry = cy + hdr_row_h;
    const bool discovering = bt.is_discovering();
    const bool show_spinner = discovering || (scan_feedback_timer_ > 0.0f);

    if (show_spinner) {
        vaxp::draw_activity_spinner(canvas, cx + 24.0f * u, ry + disc_row_h * 0.5f,
                                    6.8f * u, pulse_anim_, pal.faint, u);
        canvas.draw_text(cx + 39.0f * u, ry + disc_row_h * 0.5f + 4.5f * u,
                         "Scanning for nearby Bluetooth devices...",
                         nisaba::Paint(pal.faint), 12.5f * u, "sans");
    } else {
        canvas.draw_text(cx + 16.0f * u, ry + disc_row_h * 0.5f + 4.5f * u,
                         "Bluetooth Radio Ready", sub_p, 12.5f * u, "sans");
    }

    float disc_btn_w = show_spinner ? 108.0f * u : 88.0f * u;
    float disc_btn_h = 28.0f * u;
    float disc_btn_x = cx + avail_w - disc_btn_w - 16.0f * u;
    float disc_btn_y = ry + (disc_row_h - disc_btn_h) * 0.5f;
    rect_discovery_btn_ = *nisaba::Rect::from_xywh(disc_btn_x, disc_btn_y, disc_btn_w, disc_btn_h);
    bool btn_hov = rect_contains(rect_discovery_btn_, mouse_x_, mouse_y_);
    if (show_spinner) {
        float rad = std::min(10.0f * u, disc_btn_h * 0.36f);
        canvas.fill_round_rect(rect_discovery_btn_, rad, rad, nisaba::Paint(vaxp::button_fill(pal, btn_hov)));
        vaxp::draw_activity_spinner(canvas, disc_btn_x + 17.0f * u, disc_btn_y + disc_btn_h * 0.5f,
                                    6.2f * u, pulse_anim_, pal.faint, u);
        canvas.draw_text(disc_btn_x + 31.0f * u, disc_btn_y + disc_btn_h * 0.5f + 4.2f * u,
                         discovering ? "Stop Scan" : "Scanning", nisaba::Paint(pal.ink), 12.2f * u, "sans");
    } else {
        vaxp::draw_button(canvas, rect_discovery_btn_, "Rescan", btn_hov, false, pal, u);
    }

    cy += top_card_h + 24.0f * u;

    // 2. VAXP List Card: My Devices (real BlueZ devices only)
    float sec_y = cy;
    cy += vaxp::draw_section_header(canvas, cx, cy, "Devices", pal, u);
    if (show_spinner) {
        vaxp::draw_activity_spinner(canvas, cx + 82.0f * u, sec_y + 13.0f * u,
                                    6.2f * u, pulse_anim_, pal.faint, u);
    }

    auto devs = bt.get_devices();
    if (devs.empty()) {
        const float empty_h = 44.0f * u;
        vaxp::draw_group_box(canvas, *nisaba::Rect::from_xywh(cx, cy, avail_w, empty_h), pal, u);
        canvas.draw_text(cx + 16.0f * u, cy + empty_h * 0.5f + 4.5f * u,
                         discovering ? "Searching for nearby devices..." : "No Bluetooth devices found",
                         nisaba::Paint(pal.muted), 12.8f * u, "sans");
        return;
    }

    const size_t count = std::min<size_t>(devs.size(), 12);
    const float row_h = 54.0f * u;
    auto list_card = *nisaba::Rect::from_xywh(cx, cy, avail_w, static_cast<float>(count) * row_h);
    vaxp::draw_group_box(canvas, list_card, pal, u);

    for (size_t i = 0; i < count; ++i) {
        const auto& d = devs[i];
        auto item_rect = *nisaba::Rect::from_xywh(cx, cy, avail_w, row_h);
        hit_devices_.push_back({item_rect, d.object_path, d.connected});

        bool is_hov = rect_contains(item_rect, mouse_x_, mouse_y_);
        if (is_hov) {
            auto hov_r = *nisaba::Rect::from_xywh(cx + 4.0f * u, cy + 2.0f * u, avail_w - 8.0f * u, row_h - 4.0f * u);
            canvas.fill_round_rect(hov_r, 10.0f * u, 10.0f * u, nisaba::Paint(vaxp::hover_fill(pal)));
        }

        float ic_cx = cx + 28.0f * u;
        float ic_cy = cy + row_h * 0.5f;
        canvas.fill_circle(ic_cx, ic_cy, 14.0f * u, nisaba::Paint(vaxp::recessed_fill(pal)));
        VectorIcons::draw_bluetooth(canvas, ic_cx, ic_cy, 7.8f * u, d.connected ? pal.mint : pal.faint);

        const std::string& disp_name = !d.name.empty() ? d.name : d.address;
        canvas.draw_text(cx + 52.0f * u, cy + 23.0f * u, disp_name, title_p, 13.0f * u, "sans");
        const char* sub_status = d.connected ? "Connected" : (d.paired ? "Paired" : "Available");
        canvas.draw_text(cx + 52.0f * u, cy + 40.0f * u, sub_status,
                         d.connected ? nisaba::Paint(pal.mint) : sub_p, 11.2f * u, "sans");

        if (is_hov) {
            float act_w = 88.0f * u;
            float act_h = 26.0f * u;
            auto act_r = *nisaba::Rect::from_xywh(cx + avail_w - act_w - 16.0f * u, cy + (row_h - act_h) * 0.5f, act_w, act_h);
            vaxp::draw_button(canvas, act_r, d.connected ? "Disconnect" : "Connect", true, false, pal, u);
        } else {
            const char* st_txt = d.connected ? "Connected" : "Connect";
            float tw = static_cast<float>(std::string_view(st_txt).size()) * 6.2f * u;
            canvas.draw_text(cx + avail_w - tw - 16.0f * u, cy + row_h * 0.5f + 4.0f * u, st_txt,
                             d.connected ? nisaba::Paint(pal.mint) : sub_p, 12.0f * u, "sans");
        }

        if (i + 1 < count) {
            vaxp::draw_row_divider(canvas, cx, avail_w, cy + row_h, pal, u, 52.0f);
        }
        cy += row_h;
    }
}

bool BluetoothView::handle_pointer_down(float x, float y) {
    if (rect_master_toggle_.width() > 0.0f && rect_contains(rect_master_toggle_, x, y)) {
        auto& bt = services::BluetoothService::instance();
        bt.set_powered(!bt_enabled_);
        bt_enabled_ = !bt_enabled_;
        return true;
    }

    if (rect_discovery_btn_.width() > 0.0f && rect_contains(rect_discovery_btn_, x, y)) {
        auto& bt = services::BluetoothService::instance();
        if (bt.is_discovering()) {
            scan_feedback_timer_ = 0.0f;
            bt.stop_discovery();
        } else {
            scan_feedback_timer_ = 3.5f;
            bt.start_discovery();
        }
        return true;
    }

    for (const auto& hit : hit_devices_) {
        if (rect_contains(hit.rect, x, y)) {
            auto& bt = services::BluetoothService::instance();
            if (hit.connected) {
                bt.disconnect_device(hit.object_path);
            } else {
                bt.connect_device(hit.object_path);
            }
            return true;
        }
    }
    return false;
}

void BluetoothView::handle_pointer_move(float x, float y) {
    mouse_x_ = x;
    mouse_y_ = y;
}

} // namespace settings
