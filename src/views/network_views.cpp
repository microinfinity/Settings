#include "settings/views/network_views.hpp"
#include "settings/vaxp_ui.hpp"
#include "settings/vector_icons.hpp"
#include "nisaba/canvas/paint.hpp"

#include <unistd.h>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <random>
#include <sstream>
#include <thread>

namespace settings {

namespace {

std::string run_cmd_out(const std::string& cmd, int* out_rc = nullptr) {
    FILE* pipe = popen(cmd.c_str(), "r");
    if (!pipe) {
        if (out_rc) *out_rc = -1;
        return {};
    }
    std::string res;
    char buf[512];
    while (std::fgets(buf, sizeof(buf), pipe)) {
        res += buf;
        if (res.size() > 64 * 1024) break;
    }
    int rc = pclose(pipe);
    if (out_rc) *out_rc = rc;
    return res;
}

std::string trim_copy(std::string s) {
    while (!s.empty() && (s.back() == '\n' || s.back() == '\r' || s.back() == ' ' || s.back() == '\t')) s.pop_back();
    size_t i = 0;
    while (i < s.size() && (s[i] == ' ' || s[i] == '\t')) ++i;
    return s.substr(i);
}

std::string unquote_gsetting(std::string s) {
    s = trim_copy(s);
    if (s.size() >= 2 && s.front() == '\'' && s.back() == '\'') {
        return s.substr(1, s.size() - 2);
    }
    return s;
}

std::string shell_quote(const std::string& s) {
    std::string out = "'";
    for (char c : s) {
        if (c == '\'') out += "'\\''";
        else out.push_back(c);
    }
    out += "'";
    return out;
}

std::filesystem::path obsidian_config_dir() {
    const char* home = std::getenv("HOME");
    std::filesystem::path dir = home ? (std::filesystem::path(home) / ".config/obsidian") : std::filesystem::path("/tmp/obsidian");
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    return dir;
}

bool is_backspace_key(int key) noexcept {
    return key == 8 || key == 14 || key == 127 || key == 259 || key == 65288;
}
bool is_enter_key(int key) noexcept {
    return key == 13 || key == 28 || key == 257 || key == 65293;
}
bool is_escape_key(int key) noexcept {
    return key == 27 || key == 1 || key == 65307;
}

} // namespace

// =============================================================================
// 1. NetworkView — 1:1 VAXP networkpage.cpp
// =============================================================================

NetworkView::NetworkView(std::function<void(SectionId)> on_push_page)
    : on_push_page_(std::move(on_push_page)) {}

void NetworkView::render(nisaba::gpu::GpuCanvas& canvas, const nisaba::Rect& content_rect, const Palette& pal, const UnitScale& scale) {
    last_content_rect_ = content_rect;
    nav_hits_.clear();

    const float u = scale.u;
    auto col = vaxp::compute_column(content_rect, u);
    const float cx = col.x;
    const float avail_w = col.w;
    const float cy = content_rect.top() + 12.0f * u;

    const float row_h = 44.0f * u;
    const float icon_sz = 24.0f * u;

    // Exact networkpage.cpp: ONE Card::Style::List with VPN, Proxy, Hotspot NavigationItems
    vaxp::draw_group_box(canvas, *nisaba::Rect::from_xywh(cx, cy, avail_w, row_h * 3.0f), pal, u);

    struct NetRow {
        const char* title;
        SectionId target;
        nisaba::Color color;
        int icon_id;
    };
    const NetRow rows[3] = {
        {"VPN",     SectionId::NetworkVpn,     nisaba::Color::from_rgba8(0x48, 0x48, 0x4C, 255), 0},
        {"Proxy",   SectionId::NetworkProxy,   nisaba::Color::from_rgba8(0x00, 0x67, 0xFF, 255), 1},
        {"Hotspot", SectionId::NetworkHotspot, nisaba::Color::from_rgba8(0x2E, 0xBC, 0x6B, 255), 2},
    };

    for (int i = 0; i < 3; ++i) {
        float ry = cy + static_cast<float>(i) * row_h;
        auto hit = vaxp::draw_navigation_row(
            canvas, cx, avail_w, ry, row_h, rows[i].title, "", true,
            mouse_x_, mouse_y_, pal, u, i < 2);
        nav_hits_.emplace_back(hit, rows[i].target);

        float bx = cx + 16.0f * u;
        float by = ry + (row_h - icon_sz) * 0.5f;
        vaxp::draw_icon_badge(canvas, bx, by, icon_sz, rows[i].color, u);

        float icx = bx + icon_sz * 0.5f;
        float icy = by + icon_sz * 0.5f;
        float ir = 6.6f * u;
        if (rows[i].icon_id == 0) VectorIcons::draw_vpn_shield(canvas, icx, icy, ir, nisaba::Color::WHITE);
        else if (rows[i].icon_id == 1) VectorIcons::draw_proxy(canvas, icx, icy, ir, nisaba::Color::WHITE);
        else VectorIcons::draw_hotspot(canvas, icx, icy, ir, nisaba::Color::WHITE);
    }
}

bool NetworkView::handle_pointer_down(float x, float y) {
    if (last_content_rect_.width() > 0.0f && !rect_contains(last_content_rect_, x, y)) return false;
    for (const auto& [r, target] : nav_hits_) {
        if (rect_contains(r, x, y)) {
            if (on_push_page_) on_push_page_(target);
            return true;
        }
    }
    return false;
}

// =============================================================================
// 2. NetworkVpnView — 1:1 VAXP vpnpage.cpp + Real nmcli Backend
// =============================================================================

NetworkVpnView::NetworkVpnView() {
    refresh_async();
}

void NetworkVpnView::update(float dt) {
    refresh_timer_ += dt;
    if (refresh_timer_ >= 4.0f) {
        refresh_timer_ = 0.0f;
        refresh_async();
    }
}

void NetworkVpnView::refresh_async() {
    if (busy_.exchange(true)) return;
    std::thread([this]() {
        std::vector<VpnEntry> list;
        int rc = 0;
        std::string out = run_cmd_out("nmcli -t -f NAME,TYPE,UUID,ACTIVE connection show 2>/dev/null", &rc);
        if (rc == 0) {
            std::istringstream iss(out);
            std::string line;
            while (std::getline(iss, line)) {
                std::vector<std::string> parts;
                std::string cur;
                for (size_t i = 0; i < line.size(); ++i) {
                    if (line[i] == '\\' && i + 1 < line.size() && line[i + 1] == ':') {
                        cur.push_back(':');
                        ++i;
                    } else if (line[i] == ':') {
                        parts.push_back(cur);
                        cur.clear();
                    } else {
                        cur.push_back(line[i]);
                    }
                }
                parts.push_back(cur);
                if (parts.size() >= 4) {
                    const std::string& type = parts[1];
                    if (type == "vpn" || type == "wireguard") {
                        VpnEntry e;
                        e.name = parts[0];
                        e.type = (type == "wireguard") ? "WireGuard" : "VPN";
                        e.uuid = parts[2];
                        e.active = (parts[3] == "yes");
                        list.push_back(std::move(e));
                    }
                }
            }
        }
        {
            std::lock_guard<std::mutex> lock(data_mutex_);
            vpns_ = std::move(list);
        }
        busy_.store(false);
    }).detach();
}

void NetworkVpnView::toggle_vpn_async(const std::string& uuid, bool enable) {
    if (busy_.exchange(true)) return;
    std::thread([this, uuid, enable]() {
        std::string cmd = std::string("nmcli connection ") + (enable ? "up" : "down") +
                          " uuid " + shell_quote(uuid) + " 2>&1";
        int rc = 0;
        std::string out = trim_copy(run_cmd_out(cmd, &rc));
        {
            std::lock_guard<std::mutex> lock(data_mutex_);
            status_error_ = (rc != 0);
            status_msg_ = (rc == 0) ? (enable ? "VPN connected" : "VPN disconnected")
                                    : (out.empty() ? "Could not change VPN state" : out);
        }
        busy_.store(false);
        refresh_async();
    }).detach();
}

void NetworkVpnView::render(nisaba::gpu::GpuCanvas& canvas, const nisaba::Rect& content_rect, const Palette& pal, const UnitScale& scale) {
    last_content_rect_ = content_rect;
    vpn_hits_.clear();

    std::vector<VpnEntry> snap;
    std::string status;
    bool is_err = false;
    {
        std::lock_guard<std::mutex> lock(data_mutex_);
        snap = vpns_;
        status = status_msg_;
        is_err = status_error_;
    }

    const float u = scale.u;
    auto col = vaxp::compute_column(content_rect, u);
    const float cx = col.x;
    const float avail_w = col.w;
    const float start_y = content_rect.top() + 12.0f * u;
    float cy = start_y - scroll_y_;

    const float vpn_row_h = 56.0f * u;
    const float act_row_h = 44.0f * u;
    const float list_h = snap.empty() ? act_row_h : (static_cast<float>(snap.size()) * vpn_row_h);
    const float card_h = list_h + act_row_h;
    vaxp::draw_group_box(canvas, *nisaba::Rect::from_xywh(cx, cy, avail_w, card_h), pal, u);

    float ry = cy;
    if (snap.empty()) {
        canvas.draw_text(cx + 16.0f * u, ry + act_row_h * 0.5f + 4.5f * u,
                         "No VPN connections configured", nisaba::Paint(pal.muted), 13.0f * u, "sans");
        ry += act_row_h;
    } else {
        for (size_t i = 0; i < snap.size(); ++i) {
            const auto& v = snap[i];
            float mid_y = ry + vpn_row_h * 0.5f;
            VectorIcons::draw_vpn_shield(canvas, cx + 26.0f * u, mid_y, 8.2f * u, v.active ? pal.mint : pal.faint);
            canvas.draw_text(cx + 46.0f * u, ry + 24.0f * u, v.name, nisaba::Paint(pal.ink), 13.0f * u, "sans");
            canvas.draw_text(cx + 46.0f * u, ry + 41.0f * u,
                             v.active ? (v.type + "  •  Connected") : v.type,
                             nisaba::Paint(v.active ? pal.mint : pal.faint), 11.4f * u, "sans");

            float tw = 38.0f * u, th = 20.0f * u;
            auto tr = *nisaba::Rect::from_xywh(cx + avail_w - 16.0f * u - tw, mid_y - th * 0.5f, tw, th);
            vaxp::draw_switch(canvas, tr.left(), tr.top(), v.active, pal, u, "sw:vpn:" + v.uuid);
            vpn_hits_.push_back({tr, v.uuid, v.active});

            ry += vpn_row_h;
            if (i + 1 < snap.size()) {
                vaxp::draw_row_divider(canvas, cx, avail_w, ry, pal, u, 46.0f);
            }
        }
    }

    vaxp::draw_row_divider(canvas, cx, avail_w, ry, pal, u);
    rect_refresh_row_ = *nisaba::Rect::from_xywh(cx, ry, avail_w, act_row_h);
    if (rect_contains(rect_refresh_row_, mouse_x_, mouse_y_)) {
        auto hr = *nisaba::Rect::from_xywh(cx + 4.0f * u, ry + 2.0f * u, avail_w - 8.0f * u, act_row_h - 4.0f * u);
        canvas.fill_round_rect(hr, 10.0f * u, 10.0f * u, nisaba::Paint(vaxp::hover_fill(pal)));
    }
    canvas.draw_text(cx + 16.0f * u, ry + act_row_h * 0.5f + 4.5f * u,
                     busy_.load() ? "Refreshing VPN connections..." : "Refresh VPN connections",
                     nisaba::Paint(pal.mint), 13.0f * u, "sans");

    cy += card_h;
    if (!status.empty()) {
        canvas.draw_text(cx + 16.0f * u, cy + 17.0f * u, status,
                         nisaba::Paint(is_err ? pal.alert : pal.faint), 11.4f * u, "sans");
        cy += 24.0f * u;
    } else {
        canvas.draw_text(cx + 16.0f * u, cy + 17.0f * u,
                         "Manage OpenVPN and WireGuard connections configured in NetworkManager.",
                         nisaba::Paint(pal.faint), 11.4f * u, "sans");
        cy += 24.0f * u;
    }

    const float total_h = (cy + scroll_y_) - start_y + 16.0f * u;
    max_scroll_ = std::max(0.0f, total_h - content_rect.height());
    scroll_y_ = std::clamp(scroll_y_, 0.0f, max_scroll_);
    vaxp::draw_scrollbar(canvas, content_rect, scroll_y_, max_scroll_, total_h, pal, u);
}

bool NetworkVpnView::handle_pointer_down(float x, float y) {
    if (last_content_rect_.width() > 0.0f && !rect_contains(last_content_rect_, x, y)) return false;
    for (const auto& h : vpn_hits_) {
        if (rect_contains(h.toggle_rect, x, y)) {
            toggle_vpn_async(h.uuid, !h.active);
            return true;
        }
    }
    if (rect_contains(rect_refresh_row_, x, y)) {
        refresh_async();
        return true;
    }
    return false;
}

bool NetworkVpnView::handle_scroll(float x, float y, float dy) {
    if (last_content_rect_.width() > 0.0f && !rect_contains(last_content_rect_, x, y)) return false;
    if (max_scroll_ <= 0.0f) return false;
    float step = (std::abs(dy) > 10.0f) ? (dy * 2.5f) : (dy * 36.0f);
    scroll_y_ = std::clamp(scroll_y_ - step, 0.0f, max_scroll_);
    return true;
}

// =============================================================================
// 3. NetworkProxyView — 1:1 VAXP proxypage.cpp + Real System Persistence
// =============================================================================

NetworkProxyView::NetworkProxyView() {
    load_settings();
}

void NetworkProxyView::load_settings() {
    // 1. Try reading GNOME/system gsettings proxy schema
    int rc = 0;
    std::string mode = unquote_gsetting(run_cmd_out("gsettings get org.gnome.system.proxy mode 2>/dev/null", &rc));
    if (rc == 0 && !mode.empty()) {
        manual_mode_ = (mode == "manual");
        http_host_  = unquote_gsetting(run_cmd_out("gsettings get org.gnome.system.proxy.http host 2>/dev/null"));
        http_port_  = trim_copy(run_cmd_out("gsettings get org.gnome.system.proxy.http port 2>/dev/null"));
        ftp_host_   = unquote_gsetting(run_cmd_out("gsettings get org.gnome.system.proxy.ftp host 2>/dev/null"));
        ftp_port_   = trim_copy(run_cmd_out("gsettings get org.gnome.system.proxy.ftp port 2>/dev/null"));
        socks_host_ = unquote_gsetting(run_cmd_out("gsettings get org.gnome.system.proxy.socks host 2>/dev/null"));
        socks_port_ = trim_copy(run_cmd_out("gsettings get org.gnome.system.proxy.socks port 2>/dev/null"));
        if (http_port_ == "0") http_port_.clear();
        if (ftp_port_ == "0") ftp_port_.clear();
        if (socks_port_ == "0") socks_port_.clear();
        same_for_ftp_ = (!http_host_.empty() && http_host_ == ftp_host_ && http_port_ == ftp_port_);
        return;
    }

    // 2. Fallback to ~/.config/obsidian/proxy.conf
    std::ifstream f(obsidian_config_dir() / "proxy.conf");
    if (!f.is_open()) return;
    std::string line;
    while (std::getline(f, line)) {
        auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string k = trim_copy(line.substr(0, eq));
        std::string v = trim_copy(line.substr(eq + 1));
        if (k == "mode") manual_mode_ = (v == "manual");
        else if (k == "same_for_ftp") same_for_ftp_ = (v == "1" || v == "true");
        else if (k == "http_host") http_host_ = v;
        else if (k == "http_port") http_port_ = v;
        else if (k == "ftp_host") ftp_host_ = v;
        else if (k == "ftp_port") ftp_port_ = v;
        else if (k == "socks_host") socks_host_ = v;
        else if (k == "socks_port") socks_port_ = v;
    }
}

void NetworkProxyView::apply_mode_only() {
    bool manual = manual_mode_;
    std::thread([manual]() {
        std::string cmd = std::string("gsettings set org.gnome.system.proxy mode ") +
                          (manual ? "'manual'" : "'none'") + " >/dev/null 2>&1";
        int rc = std::system(cmd.c_str());
        (void)rc;
    }).detach();
}

void NetworkProxyView::save_settings() {
    if (same_for_ftp_) {
        ftp_host_ = http_host_;
        ftp_port_ = http_port_;
    }

    // Persist to ~/.config/obsidian/proxy.conf
    {
        std::ofstream f(obsidian_config_dir() / "proxy.conf");
        if (f.is_open()) {
            f << "mode=" << (manual_mode_ ? "manual" : "none") << "\n"
              << "same_for_ftp=" << (same_for_ftp_ ? "1" : "0") << "\n"
              << "http_host=" << http_host_ << "\n"
              << "http_port=" << http_port_ << "\n"
              << "ftp_host=" << ftp_host_ << "\n"
              << "ftp_port=" << ftp_port_ << "\n"
              << "socks_host=" << socks_host_ << "\n"
              << "socks_port=" << socks_port_ << "\n";
        }
    }

    bool manual = manual_mode_;
    std::string hh = http_host_, hp = http_port_.empty() ? "0" : http_port_;
    std::string fh = ftp_host_,  fp = ftp_port_.empty()  ? "0" : ftp_port_;
    std::string sh = socks_host_, sp = socks_port_.empty() ? "0" : socks_port_;

    std::thread([manual, hh, hp, fh, fp, sh, sp]() {
        auto gset = [](const std::string& schema, const std::string& key, const std::string& val) {
            std::string cmd = "gsettings set " + schema + " " + key + " " + val + " >/dev/null 2>&1";
            int rc = std::system(cmd.c_str());
        (void)rc;
        };
        gset("org.gnome.system.proxy", "mode", manual ? "'manual'" : "'none'");
        gset("org.gnome.system.proxy.http", "host", shell_quote(hh));
        gset("org.gnome.system.proxy.http", "port", hp);
        gset("org.gnome.system.proxy.https", "host", shell_quote(hh));
        gset("org.gnome.system.proxy.https", "port", hp);
        gset("org.gnome.system.proxy.ftp", "host", shell_quote(fh));
        gset("org.gnome.system.proxy.ftp", "port", fp);
        gset("org.gnome.system.proxy.socks", "host", shell_quote(sh));
        gset("org.gnome.system.proxy.socks", "port", sp);
    }).detach();

    status_msg_ = "Proxy configuration saved";
}

std::string* NetworkProxyView::active_field_ptr() {
    switch (focused_field_) {
        case FieldId::HttpHost:  return &http_host_;
        case FieldId::HttpPort:  return &http_port_;
        case FieldId::FtpHost:   return same_for_ftp_ ? nullptr : &ftp_host_;
        case FieldId::FtpPort:   return same_for_ftp_ ? nullptr : &ftp_port_;
        case FieldId::SocksHost: return &socks_host_;
        case FieldId::SocksPort: return &socks_port_;
        case FieldId::None:      return nullptr;
    }
    return nullptr;
}

bool NetworkProxyView::is_port_field(FieldId f) const noexcept {
    return f == FieldId::HttpPort || f == FieldId::FtpPort || f == FieldId::SocksPort;
}

void NetworkProxyView::update(float dt) {
    caret_phase_ += dt;
    if (caret_phase_ > 1.0f) caret_phase_ -= 1.0f;
}

void NetworkProxyView::render(nisaba::gpu::GpuCanvas& canvas, const nisaba::Rect& content_rect, const Palette& pal, const UnitScale& scale) {
    last_content_rect_ = content_rect;

    const float u = scale.u;
    auto col = vaxp::compute_column(content_rect, u);
    const float cx = col.x;
    const float avail_w = col.w;
    const float start_y = content_rect.top() + 12.0f * u;
    float cy = start_y - scroll_y_;

    const float row_h = 44.0f * u;

    // Card 1: Mode radios (`proxypage.cpp` lines 58-64)
    {
        vaxp::draw_group_box(canvas, *nisaba::Rect::from_xywh(cx, cy, avail_w, row_h * 2.0f), pal, u);
        rect_radio_none_ = vaxp::draw_radio_row(
            canvas, cx, avail_w, cy, row_h, "No proxy", !manual_mode_,
            mouse_x_, mouse_y_, pal, u, "radio:proxy:none", true);
        rect_radio_manual_ = vaxp::draw_radio_row(
            canvas, cx, avail_w, cy + row_h, row_h, "Use manually specified proxy configuration", manual_mode_,
            mouse_x_, mouse_y_, pal, u, "radio:proxy:manual", false);
        cy += row_h * 2.0f + 16.0f * u;
    }

    // Card 2: Manual proxy servers grid (`proxypage.cpp` lines 66-123)
    if (manual_mode_) {
        const float field_h = 32.0f * u;
        const float grid_row_h = 48.0f * u;
        const float chk_row_h = 36.0f * u;
        const float save_row_h = 54.0f * u;
        const float card_h = 16.0f * u + grid_row_h * 3.0f + chk_row_h + save_row_h;
        vaxp::draw_group_box(canvas, *nisaba::Rect::from_xywh(cx, cy, avail_w, card_h), pal, u);

        const float lx = cx + 16.0f * u;
        const float label_w = 96.0f * u;
        const float port_lbl_w = 38.0f * u;
        const float port_w = 82.0f * u;
        const float gap = 10.0f * u;
        const float host_x = lx + label_w;
        const float port_x = cx + avail_w - 16.0f * u - port_w;
        const float port_lbl_x = port_x - port_lbl_w - 6.0f * u;
        const float host_w = std::max(100.0f * u, port_lbl_x - gap - host_x);

        auto draw_server_row = [&](float ry, const char* lbl,
                                   const std::string& host, const std::string& port,
                                   FieldId hf, FieldId pf, bool enabled,
                                   nisaba::Rect& out_hr, nisaba::Rect& out_pr) {
            float mid_y = ry + grid_row_h * 0.5f;
            canvas.draw_text(lx, mid_y + 4.5f * u, lbl, nisaba::Paint(pal.ink), 13.0f * u, "sans");
            out_hr = *nisaba::Rect::from_xywh(host_x, mid_y - field_h * 0.5f, host_w, field_h);
            vaxp::draw_text_field(canvas, out_hr, host, "127.0.0.1",
                                   focused_field_ == hf, enabled, caret_phase_, pal, u);

            canvas.draw_text(port_lbl_x, mid_y + 4.5f * u, "Port", nisaba::Paint(pal.faint), 12.5f * u, "sans");
            out_pr = *nisaba::Rect::from_xywh(port_x, mid_y - field_h * 0.5f, port_w, field_h);
            vaxp::draw_text_field(canvas, out_pr, port, "8080",
                                   focused_field_ == pf, enabled, caret_phase_, pal, u);
        };

        float ry = cy + 8.0f * u;
        draw_server_row(ry, "HTTP proxy", http_host_, http_port_,
                        FieldId::HttpHost, FieldId::HttpPort, true, rect_http_host_, rect_http_port_);
        ry += grid_row_h;

        rect_same_ftp_ = vaxp::draw_checkbox_inline(
            canvas, host_x, ry + chk_row_h * 0.5f, avail_w - label_w - 32.0f * u,
            "Also use this proxy for FTP", same_for_ftp_, pal, u, "chk:proxy:ftp");
        ry += chk_row_h;

        const std::string& disp_ftp_host = same_for_ftp_ ? http_host_ : ftp_host_;
        const std::string& disp_ftp_port = same_for_ftp_ ? http_port_ : ftp_port_;
        draw_server_row(ry, "FTP proxy", disp_ftp_host, disp_ftp_port,
                        FieldId::FtpHost, FieldId::FtpPort, !same_for_ftp_, rect_ftp_host_, rect_ftp_port_);
        ry += grid_row_h;

        draw_server_row(ry, "SOCKS proxy", socks_host_, socks_port_,
                        FieldId::SocksHost, FieldId::SocksPort, true, rect_socks_host_, rect_socks_port_);
        ry += grid_row_h + 8.0f * u;

        vaxp::draw_row_divider(canvas, cx, avail_w, ry, pal, u);

        float bw = 88.0f * u, bh = 32.0f * u;
        rect_save_btn_ = *nisaba::Rect::from_xywh(cx + avail_w - 16.0f * u - bw, ry + (save_row_h - bh) * 0.5f, bw, bh);
        vaxp::draw_button(canvas, rect_save_btn_, "Save",
                           rect_contains(rect_save_btn_, mouse_x_, mouse_y_), true, pal, u);

        if (!status_msg_.empty()) {
            canvas.draw_text(lx, ry + save_row_h * 0.5f + 4.5f * u, status_msg_,
                             nisaba::Paint(pal.mint), 12.0f * u, "sans");
        }

        cy += card_h + 24.0f * u;
    } else {
        rect_http_host_ = rect_http_port_ = {};
        rect_same_ftp_ = {};
        rect_ftp_host_ = rect_ftp_port_ = {};
        rect_socks_host_ = rect_socks_port_ = {};
        rect_save_btn_ = {};
    }

    const float total_h = (cy + scroll_y_) - start_y + 16.0f * u;
    max_scroll_ = std::max(0.0f, total_h - content_rect.height());
    scroll_y_ = std::clamp(scroll_y_, 0.0f, max_scroll_);
    vaxp::draw_scrollbar(canvas, content_rect, scroll_y_, max_scroll_, total_h, pal, u);
}

bool NetworkProxyView::handle_pointer_down(float x, float y) {
    if (last_content_rect_.width() > 0.0f && !rect_contains(last_content_rect_, x, y)) {
        focused_field_ = FieldId::None;
        return false;
    }

    if (rect_contains(rect_radio_none_, x, y)) {
        focused_field_ = FieldId::None;
        if (manual_mode_) {
            manual_mode_ = false;
            status_msg_.clear();
            apply_mode_only();
        }
        return true;
    }
    if (rect_contains(rect_radio_manual_, x, y)) {
        focused_field_ = FieldId::None;
        if (!manual_mode_) {
            manual_mode_ = true;
            status_msg_.clear();
            apply_mode_only();
        }
        return true;
    }

    if (!manual_mode_) return false;

    if (rect_contains(rect_http_host_, x, y))  { focused_field_ = FieldId::HttpHost;  caret_phase_ = 0.0f; return true; }
    if (rect_contains(rect_http_port_, x, y))  { focused_field_ = FieldId::HttpPort;  caret_phase_ = 0.0f; return true; }
    if (rect_contains(rect_same_ftp_, x, y)) {
        focused_field_ = FieldId::None;
        same_for_ftp_ = !same_for_ftp_;
        if (same_for_ftp_) { ftp_host_ = http_host_; ftp_port_ = http_port_; }
        status_msg_.clear();
        return true;
    }
    if (!same_for_ftp_ && rect_contains(rect_ftp_host_, x, y)) { focused_field_ = FieldId::FtpHost; caret_phase_ = 0.0f; return true; }
    if (!same_for_ftp_ && rect_contains(rect_ftp_port_, x, y)) { focused_field_ = FieldId::FtpPort; caret_phase_ = 0.0f; return true; }
    if (rect_contains(rect_socks_host_, x, y)) { focused_field_ = FieldId::SocksHost; caret_phase_ = 0.0f; return true; }
    if (rect_contains(rect_socks_port_, x, y)) { focused_field_ = FieldId::SocksPort; caret_phase_ = 0.0f; return true; }

    if (rect_contains(rect_save_btn_, x, y)) {
        focused_field_ = FieldId::None;
        save_settings();
        return true;
    }

    focused_field_ = FieldId::None;
    return false;
}

bool NetworkProxyView::handle_text_input(std::string_view text) {
    std::string* dst = active_field_ptr();
    if (!dst) return false;
    const bool digits_only = is_port_field(focused_field_);
    const size_t max_len = digits_only ? 5 : 64;
    bool changed = false;
    for (char c : text) {
        if (dst->size() >= max_len) break;
        if (digits_only) {
            if (c >= '0' && c <= '9') { dst->push_back(c); changed = true; }
        } else if (static_cast<unsigned char>(c) >= 33 && c != 127) {
            dst->push_back(c);
            changed = true;
        }
    }
    if (changed) {
        caret_phase_ = 0.0f;
        status_msg_.clear();
    }
    return true;
}

bool NetworkProxyView::handle_key_down(int key, int /*mods*/) {
    std::string* dst = active_field_ptr();
    if (!dst) return false;
    if (is_backspace_key(key)) {
        if (!dst->empty()) { dst->pop_back(); status_msg_.clear(); }
        caret_phase_ = 0.0f;
        return true;
    }
    if (is_enter_key(key)) {
        focused_field_ = FieldId::None;
        save_settings();
        return true;
    }
    if (is_escape_key(key)) {
        focused_field_ = FieldId::None;
        return true;
    }
    return false;
}

bool NetworkProxyView::handle_scroll(float x, float y, float dy) {
    if (last_content_rect_.width() > 0.0f && !rect_contains(last_content_rect_, x, y)) return false;
    if (max_scroll_ <= 0.0f) return false;
    float step = (std::abs(dy) > 10.0f) ? (dy * 2.5f) : (dy * 36.0f);
    scroll_y_ = std::clamp(scroll_y_ - step, 0.0f, max_scroll_);
    return true;
}

// =============================================================================
// 4. NetworkHotspotView — 1:1 VAXP hotspotpage.cpp + Real nmcli Backend
// =============================================================================

NetworkHotspotView::NetworkHotspotView() {
    load_config();
    poll_state_async();
}

std::string NetworkHotspotView::generate_password() {
    static constexpr char kAlphabet[] = "abcdefghijkmnpqrstuvwxyzABCDEFGHJKLMNPQRSTUVWXYZ23456789";
    std::random_device rd;
    std::mt19937 gen(rd());
    std::uniform_int_distribution<size_t> dist(0, sizeof(kAlphabet) - 2);
    std::string pass;
    pass.reserve(12);
    for (int i = 0; i < 12; ++i) pass.push_back(kAlphabet[dist(gen)]);
    return pass;
}

void NetworkHotspotView::load_config() {
    std::ifstream f(obsidian_config_dir() / "hotspot.conf");
    if (f.is_open()) {
        std::string line;
        while (std::getline(f, line)) {
            auto eq = line.find('=');
            if (eq == std::string::npos) continue;
            std::string k = trim_copy(line.substr(0, eq));
            std::string v = trim_copy(line.substr(eq + 1));
            if (k == "ssid") ssid_ = v;
            else if (k == "password") password_ = v;
        }
    }
    if (ssid_.empty()) {
        char host[128]{};
        if (gethostname(host, sizeof(host) - 1) == 0 && host[0] != '\0') {
            ssid_ = host;
        } else {
            ssid_ = "Linux-Hotspot";
        }
    }
    if (password_.empty()) {
        password_ = generate_password();
    }
}

void NetworkHotspotView::save_config() {
    std::ofstream f(obsidian_config_dir() / "hotspot.conf");
    if (f.is_open()) {
        f << "ssid=" << ssid_ << "\n"
          << "password=" << password_ << "\n";
    }
}

void NetworkHotspotView::poll_state_async() {
    if (busy_.exchange(true)) return;
    std::thread([this]() {
        bool is_up = false;
        std::string found_uuid;
        int rc = 0;
        std::string out = run_cmd_out("nmcli -t -f NAME,UUID,TYPE connection show --active 2>/dev/null", &rc);
        if (rc == 0) {
            std::istringstream iss(out);
            std::string line;
            while (std::getline(iss, line)) {
                auto p1 = line.find(':');
                auto p2 = (p1 != std::string::npos) ? line.find(':', p1 + 1) : std::string::npos;
                if (p1 == std::string::npos || p2 == std::string::npos) continue;
                std::string name = line.substr(0, p1);
                std::string uuid = line.substr(p1 + 1, p2 - p1 - 1);
                std::string type = line.substr(p2 + 1);
                if (type == "802-11-wireless" && (name == "Hotspot" || name == ssid_)) {
                    std::string mode = trim_copy(run_cmd_out("nmcli -g 802-11-wireless.mode connection show uuid " + shell_quote(uuid) + " 2>/dev/null"));
                    if (mode == "ap") {
                        is_up = true;
                        found_uuid = uuid;
                        break;
                    }
                }
            }
        }
        active_.store(is_up);
        {
            std::lock_guard<std::mutex> lock(data_mutex_);
            hotspot_uuid_ = found_uuid;
        }
        busy_.store(false);
    }).detach();
}

void NetworkHotspotView::set_hotspot_async(bool enable) {
    if (busy_.exchange(true)) return;
    std::string cur_ssid, cur_pass, cur_uuid;
    {
        std::lock_guard<std::mutex> lock(data_mutex_);
        cur_ssid = ssid_;
        cur_pass = password_;
        cur_uuid = hotspot_uuid_;
    }

    if (enable && (cur_ssid.empty() || cur_pass.size() < 8)) {
        busy_.store(false);
        return;
    }
    save_config();

    std::thread([this, enable, cur_ssid, cur_pass, cur_uuid]() {
        int rc = 0;
        std::string out;
        if (enable) {
            std::string cmd = "nmcli device wifi hotspot ssid " + shell_quote(cur_ssid) +
                              " password " + shell_quote(cur_pass) + " 2>&1";
            out = trim_copy(run_cmd_out(cmd, &rc));
        } else {
            std::string target = !cur_uuid.empty() ? ("uuid " + shell_quote(cur_uuid)) : "id Hotspot";
            std::string cmd = "nmcli connection down " + target + " 2>&1";
            out = trim_copy(run_cmd_out(cmd, &rc));
        }
        {
            std::lock_guard<std::mutex> lock(data_mutex_);
            status_error_ = (rc != 0);
            status_msg_ = (rc == 0)
                ? (enable ? ("Sharing Wi-Fi as \"" + cur_ssid + "\"") : "Wi-Fi hotspot stopped")
                : (out.empty() ? "Could not toggle Wi-Fi hotspot" : out);
        }
        busy_.store(false);
        poll_state_async();
    }).detach();
}

void NetworkHotspotView::update(float dt) {
    caret_phase_ += dt;
    if (caret_phase_ > 1.0f) caret_phase_ -= 1.0f;

    poll_timer_ += dt;
    if (poll_timer_ >= 4.0f) {
        poll_timer_ = 0.0f;
        poll_state_async();
    }
}

void NetworkHotspotView::render(nisaba::gpu::GpuCanvas& canvas, const nisaba::Rect& content_rect, const Palette& pal, const UnitScale& scale) {
    last_content_rect_ = content_rect;

    std::string status;
    bool is_err = false;
    {
        std::lock_guard<std::mutex> lock(data_mutex_);
        status = status_msg_;
        is_err = status_error_;
    }
    const bool is_active = active_.load();

    const float u = scale.u;
    auto col = vaxp::compute_column(content_rect, u);
    const float cx = col.x;
    const float avail_w = col.w;
    const float start_y = content_rect.top() + 12.0f * u;
    float cy = start_y - scroll_y_;

    const float row_h = 44.0f * u;
    const float ctrl_row_h = 52.0f * u; // metrics::controlRowHeight = 52

    // Card 1: Wi-Fi hotspot SwitchRow (`hotspotpage.cpp` lines 79-89)
    {
        vaxp::draw_group_box(canvas, *nisaba::Rect::from_xywh(cx, cy, avail_w, row_h), pal, u);
        rect_hotspot_switch_ = vaxp::draw_inline_toggle_row(
            canvas, cx, avail_w, cy, row_h, "Wi-Fi hotspot", is_active, pal, u, false);
        cy += row_h;

        std::string note = !status.empty()
            ? status
            : (is_active ? ("Active hotspot: " + ssid_) : "Share this computer's internet connection over Wi-Fi.");
        canvas.draw_text(cx + 16.0f * u, cy + 17.0f * u, note,
                         nisaba::Paint(is_err ? pal.alert : pal.faint), 11.4f * u, "sans");
        cy += 38.0f * u;
    }

    // Card 2: Network name & Password (`hotspotpage.cpp` lines 95-131)
    {
        vaxp::draw_group_box(canvas, *nisaba::Rect::from_xywh(cx, cy, avail_w, ctrl_row_h * 2.0f), pal, u);

        const float field_w = 240.0f * u;
        const float field_h = 32.0f * u;
        const float fx = cx + avail_w - 16.0f * u - field_w;

        // Row 1: Network name
        canvas.draw_text(cx + 16.0f * u, cy + ctrl_row_h * 0.5f + 4.5f * u, "Network name",
                         nisaba::Paint(pal.ink), 13.0f * u, "sans");
        rect_name_field_ = *nisaba::Rect::from_xywh(fx, cy + (ctrl_row_h - field_h) * 0.5f, field_w, field_h);
        vaxp::draw_text_field(canvas, rect_name_field_, ssid_, "Hotspot name",
                               focused_field_ == FieldId::Name, !is_active, caret_phase_, pal, u);

        vaxp::draw_row_divider(canvas, cx, avail_w, cy + ctrl_row_h, pal, u);

        // Row 2: Password + Generate button
        float r2y = cy + ctrl_row_h;
        canvas.draw_text(cx + 16.0f * u, r2y + ctrl_row_h * 0.5f + 4.5f * u, "Password",
                         nisaba::Paint(pal.ink), 13.0f * u, "sans");
        float gen_w = 78.0f * u;
        float pass_w = field_w - gen_w - 8.0f * u;
        rect_pass_field_ = *nisaba::Rect::from_xywh(fx, r2y + (ctrl_row_h - field_h) * 0.5f, pass_w, field_h);
        vaxp::draw_text_field(canvas, rect_pass_field_, password_, "Min 8 chars",
                               focused_field_ == FieldId::Password, !is_active, caret_phase_, pal, u);

        rect_gen_btn_ = *nisaba::Rect::from_xywh(rect_pass_field_.right() + 8.0f * u,
                                                 r2y + (ctrl_row_h - field_h) * 0.5f, gen_w, field_h);
        vaxp::draw_button(canvas, rect_gen_btn_, "Generate",
                           !is_active && rect_contains(rect_gen_btn_, mouse_x_, mouse_y_), false, pal, u);

        cy += ctrl_row_h * 2.0f;

        if (ssid_.empty()) {
            canvas.draw_text(cx + 16.0f * u, cy + 17.0f * u, "Network name cannot be empty.",
                             nisaba::Paint(pal.alert), 11.4f * u, "sans");
            cy += 24.0f * u;
        } else if (password_.size() < 8) {
            canvas.draw_text(cx + 16.0f * u, cy + 17.0f * u, "Password must be at least 8 characters.",
                             nisaba::Paint(pal.alert), 11.4f * u, "sans");
            cy += 24.0f * u;
        }
        cy += 20.0f * u;
    }

    const float total_h = (cy + scroll_y_) - start_y + 16.0f * u;
    max_scroll_ = std::max(0.0f, total_h - content_rect.height());
    scroll_y_ = std::clamp(scroll_y_, 0.0f, max_scroll_);
    vaxp::draw_scrollbar(canvas, content_rect, scroll_y_, max_scroll_, total_h, pal, u);
}

bool NetworkHotspotView::handle_pointer_down(float x, float y) {
    if (last_content_rect_.width() > 0.0f && !rect_contains(last_content_rect_, x, y)) {
        focused_field_ = FieldId::None;
        return false;
    }

    if (rect_contains(rect_hotspot_switch_, x, y)) {
        focused_field_ = FieldId::None;
        set_hotspot_async(!active_.load());
        return true;
    }

    if (!active_.load()) {
        if (rect_contains(rect_name_field_, x, y)) {
            focused_field_ = FieldId::Name;
            caret_phase_ = 0.0f;
            return true;
        }
        if (rect_contains(rect_pass_field_, x, y)) {
            focused_field_ = FieldId::Password;
            caret_phase_ = 0.0f;
            return true;
        }
        if (rect_contains(rect_gen_btn_, x, y)) {
            focused_field_ = FieldId::None;
            password_ = generate_password();
            save_config();
            return true;
        }
    }

    focused_field_ = FieldId::None;
    return false;
}

bool NetworkHotspotView::handle_text_input(std::string_view text) {
    if (active_.load() || focused_field_ == FieldId::None) return false;
    std::string* dst = (focused_field_ == FieldId::Name) ? &ssid_ : &password_;
    size_t max_len = (focused_field_ == FieldId::Name) ? 32 : 63;
    bool changed = false;
    for (char c : text) {
        if (dst->size() >= max_len) break;
        if (static_cast<unsigned char>(c) >= 32 && c != 127) {
            dst->push_back(c);
            changed = true;
        }
    }
    if (changed) caret_phase_ = 0.0f;
    return true;
}

bool NetworkHotspotView::handle_key_down(int key, int /*mods*/) {
    if (active_.load() || focused_field_ == FieldId::None) return false;
    std::string* dst = (focused_field_ == FieldId::Name) ? &ssid_ : &password_;
    if (is_backspace_key(key)) {
        if (!dst->empty()) dst->pop_back();
        caret_phase_ = 0.0f;
        return true;
    }
    if (is_enter_key(key) || is_escape_key(key)) {
        focused_field_ = FieldId::None;
        save_config();
        return true;
    }
    return false;
}

bool NetworkHotspotView::handle_scroll(float x, float y, float dy) {
    if (last_content_rect_.width() > 0.0f && !rect_contains(last_content_rect_, x, y)) return false;
    if (max_scroll_ <= 0.0f) return false;
    float step = (std::abs(dy) > 10.0f) ? (dy * 2.5f) : (dy * 36.0f);
    scroll_y_ = std::clamp(scroll_y_ - step, 0.0f, max_scroll_);
    return true;
}

} // namespace settings

