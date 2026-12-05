#include "settings/views/ethernet_view.hpp"
#include "settings/vaxp_ui.hpp"
#include "settings/vector_icons.hpp"
#include "nisaba/canvas/paint.hpp"

#include <arpa/inet.h>
#include <ifaddrs.h>
#include <netinet/in.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <vector>

namespace settings {

namespace {

std::string read_trimmed_file(const std::filesystem::path& p) {
    std::ifstream f(p);
    if (!f.is_open()) return {};
    std::string line;
    std::getline(f, line);
    while (!line.empty() && (line.back() == '\n' || line.back() == '\r' || line.back() == ' ')) {
        line.pop_back();
    }
    return line;
}

std::string read_default_gateway(const std::string& iface) {
    std::ifstream f("/proc/net/route");
    if (!f.is_open()) return {};
    std::string line;
    std::getline(f, line); // header
    while (std::getline(f, line)) {
        std::istringstream iss(line);
        std::string dev;
        unsigned long dest = 0, gw = 0;
        if (!(iss >> dev >> std::hex >> dest >> gw)) continue;
        if (dev == iface && dest == 0 && gw != 0) {
            struct in_addr addr{};
            addr.s_addr = static_cast<uint32_t>(gw);
            char buf[INET_ADDRSTRLEN]{};
            if (inet_ntop(AF_INET, &addr, buf, sizeof(buf))) {
                return buf;
            }
        }
    }
    return {};
}

std::string read_dns_servers() {
    std::ifstream f("/etc/resolv.conf");
    if (!f.is_open()) return {};
    std::string line;
    std::vector<std::string> servers;
    while (std::getline(f, line)) {
        std::istringstream iss(line);
        std::string kw, ip;
        if (iss >> kw >> ip && kw == "nameserver") {
            if (std::find(servers.begin(), servers.end(), ip) == servers.end()) {
                servers.push_back(ip);
                if (servers.size() >= 2) break;
            }
        }
    }
    std::string out;
    for (size_t i = 0; i < servers.size(); ++i) {
        if (i > 0) out += ", ";
        out += servers[i];
    }
    return out;
}

} // namespace

EthernetView::EthernetView() {
    refresh_link_info();
}

void EthernetView::update(float dt) {
    refresh_timer_ += dt;
    if (refresh_timer_ >= 1.5f) {
        refresh_timer_ = 0.0f;
        refresh_link_info();
    }
}

void EthernetView::refresh_link_info() {
    LinkInfo best{};
    const std::filesystem::path sys_net("/sys/class/net");
    std::error_code ec;

    if (std::filesystem::exists(sys_net, ec)) {
        for (const auto& entry : std::filesystem::directory_iterator(sys_net, ec)) {
            const auto& dir = entry.path();
            const std::string name = dir.filename().string();
            if (name == "lo") continue;
            // Must be backed by a real hardware device and not wireless
            if (!std::filesystem::exists(dir / "device", ec)) continue;
            if (std::filesystem::exists(dir / "wireless", ec)) continue;
            if (read_trimmed_file(dir / "type") != "1") continue; // ARPHRD_ETHER

            LinkInfo cand{};
            cand.has_adapter = true;
            cand.iface_name = name;
            cand.mac = read_trimmed_file(dir / "address");
            std::transform(cand.mac.begin(), cand.mac.end(), cand.mac.begin(),
                           [](unsigned char c) { return static_cast<char>(std::toupper(c)); });

            std::string oper = read_trimmed_file(dir / "operstate");
            std::string carrier = read_trimmed_file(dir / "carrier");
            cand.link_up = (oper == "up" || carrier == "1");

            std::string spd = read_trimmed_file(dir / "speed");
            if (!spd.empty()) {
                try {
                    int s = std::stoi(spd);
                    if (s > 0) cand.speed_mbps = s;
                } catch (...) {}
            }
            std::string dup = read_trimmed_file(dir / "duplex");
            if (dup == "full") cand.duplex = "Full Duplex";
            else if (dup == "half") cand.duplex = "Half Duplex";

            if (!best.has_adapter || (cand.link_up && !best.link_up)) {
                best = std::move(cand);
            }
        }
    }

    if (best.has_adapter) {
        struct ifaddrs* ifa_list = nullptr;
        if (getifaddrs(&ifa_list) == 0 && ifa_list) {
            for (struct ifaddrs* ifa = ifa_list; ifa != nullptr; ifa = ifa->ifa_next) {
                if (!ifa->ifa_name || !ifa->ifa_addr) continue;
                if (best.iface_name != ifa->ifa_name) continue;
                if (ifa->ifa_addr->sa_family == AF_INET) {
                    char ip_buf[INET_ADDRSTRLEN]{};
                    auto* sin = reinterpret_cast<struct sockaddr_in*>(ifa->ifa_addr);
                    if (inet_ntop(AF_INET, &sin->sin_addr, ip_buf, sizeof(ip_buf))) {
                        best.ipv4 = ip_buf;
                    }
                    if (ifa->ifa_netmask && ifa->ifa_netmask->sa_family == AF_INET) {
                        char mask_buf[INET_ADDRSTRLEN]{};
                        auto* msin = reinterpret_cast<struct sockaddr_in*>(ifa->ifa_netmask);
                        if (inet_ntop(AF_INET, &msin->sin_addr, mask_buf, sizeof(mask_buf))) {
                            best.netmask = mask_buf;
                        }
                    }
                    break;
                }
            }
            freeifaddrs(ifa_list);
        }

        if (best.link_up) {
            best.gateway = read_default_gateway(best.iface_name);
            best.dns = read_dns_servers();
        }
    }

    link_ = std::move(best);
}

std::string EthernetView::get_status_badge() const {
    if (!link_.has_adapter) return "Unavailable";
    if (!link_.link_up) return "Disconnected";
    if (link_.speed_mbps >= 1000) {
        return std::to_string(link_.speed_mbps / 1000) + " Gbps";
    }
    if (link_.speed_mbps > 0) {
        return std::to_string(link_.speed_mbps) + " Mbps";
    }
    return "Connected";
}

void EthernetView::render(nisaba::gpu::GpuCanvas& canvas, const nisaba::Rect& content_rect, const Palette& pal, const UnitScale& scale) {
    const float u = scale.u;
    auto col = vaxp::compute_column(content_rect, u);
    const float cx = col.x;
    const float avail_w = col.w;
    float cy = content_rect.top() + 12.0f * u;

    nisaba::Paint title_p(pal.ink);
    nisaba::Paint sub_p(pal.faint);

    // 1. VAXP Ethernet Header Card (live sysfs adapter status)
    const float hdr_h = 64.0f * u;
    auto hdr_card = *nisaba::Rect::from_xywh(cx, cy, avail_w, hdr_h);
    vaxp::draw_group_box(canvas, hdr_card, pal, u);

    float badge_sz = 36.0f * u;
    float bx = cx + 16.0f * u;
    float by = cy + (hdr_h - badge_sz) * 0.5f;
    vaxp::draw_icon_badge(canvas, bx, by, badge_sz, nisaba::Color::from_rgba8(0x00, 0x67, 0xFF, 255), u);
    VectorIcons::draw_ethernet(canvas, bx + badge_sz * 0.5f, by + badge_sz * 0.5f, 10.5f * u, nisaba::Color::WHITE);

    if (!link_.has_adapter) {
        canvas.draw_text(bx + badge_sz + 14.0f * u, cy + 28.0f * u, "Ethernet", title_p, 14.5f * u, "sans");
        canvas.draw_text(bx + badge_sz + 14.0f * u, cy + 46.0f * u, "No wired Ethernet adapter detected", sub_p, 11.5f * u, "sans");
        return;
    }

    std::string hdr_title = "Ethernet (" + link_.iface_name + ")";
    std::string hdr_sub = "Cable unplugged";
    if (link_.link_up) {
        hdr_sub = "Hardware Link Active";
        if (link_.speed_mbps > 0) {
            hdr_sub = std::to_string(link_.speed_mbps) + " Mb/s";
            if (!link_.duplex.empty()) hdr_sub += "  •  " + link_.duplex;
            hdr_sub += "  •  Link Active";
        }
    }

    canvas.draw_text(bx + badge_sz + 14.0f * u, cy + 28.0f * u, hdr_title, title_p, 14.5f * u, "sans");
    canvas.draw_text(bx + badge_sz + 14.0f * u, cy + 46.0f * u, hdr_sub, sub_p, 11.5f * u, "sans");

    const char* status_lbl = link_.link_up ? "Connected" : "Disconnected";
    nisaba::Color status_col = link_.link_up ? pal.success : pal.muted;
    float sw = static_cast<float>(std::string_view(status_lbl).size()) * 6.8f * u;
    canvas.fill_circle(cx + avail_w - sw - 26.0f * u, cy + hdr_h * 0.5f, 4.0f * u, nisaba::Paint(status_col));
    canvas.draw_text(cx + avail_w - sw - 16.0f * u, cy + hdr_h * 0.5f + 4.0f * u, status_lbl,
                     nisaba::Paint(status_col), 12.2f * u, "sans");

    cy += hdr_h + 24.0f * u;

    // 2. Network Details VAXP InfoRow List (real live values only)
    cy += vaxp::draw_section_header(canvas, cx, cy, "Network Details", pal, u);

    auto or_dash = [](const std::string& s) -> std::string { return s.empty() ? "—" : s; };
    const std::pair<const char*, std::string> rows[] = {
        {"IPv4 Address", or_dash(link_.ipv4)},
        {"Subnet Mask",  or_dash(link_.netmask)},
        {"Router",       or_dash(link_.gateway)},
        {"DNS Server",   or_dash(link_.dns)},
        {"MAC Address",  or_dash(link_.mac)},
    };
    const float row_h = 44.0f * u;
    auto det_card = *nisaba::Rect::from_xywh(cx, cy, avail_w, 5.0f * row_h);
    vaxp::draw_group_box(canvas, det_card, pal, u);

    for (size_t i = 0; i < 5; ++i) {
        float ry = cy + static_cast<float>(i) * row_h;
        canvas.draw_text(cx + 16.0f * u, ry + row_h * 0.5f + 4.5f * u, rows[i].first, title_p, 13.0f * u, "sans");
        float vw = static_cast<float>(rows[i].second.size()) * 6.5f * u;
        canvas.draw_text(cx + avail_w - vw - 16.0f * u, ry + row_h * 0.5f + 4.5f * u, rows[i].second, sub_p, 12.5f * u, "sans");
        if (i + 1 < 5) {
            vaxp::draw_row_divider(canvas, cx, avail_w, ry + row_h, pal, u);
        }
    }
}

bool EthernetView::handle_pointer_down(float /*x*/, float /*y*/) {
    return false;
}

} // namespace settings
