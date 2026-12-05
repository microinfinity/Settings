#include "settings/services/config_service.hpp"
#include <iostream>
#include <fstream>
#include <sstream>
#include <filesystem>
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <unistd.h>
#include <fcntl.h>
#include <poll.h>
#include <sys/inotify.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <cerrno>

namespace settings::services {

namespace {

std::string trim(std::string_view s) {
    while (!s.empty() && (std::isspace(static_cast<unsigned char>(s.front())) || s.front() == '"' || s.front() == '\'')) {
        s.remove_prefix(1);
    }
    while (!s.empty() && (std::isspace(static_cast<unsigned char>(s.back())) || s.back() == '"' || s.back() == '\'')) {
        s.remove_suffix(1);
    }
    return std::string(s);
}

bool parse_bool(std::string_view v, bool def = false) {
    std::string s = trim(v);
    std::transform(s.begin(), s.end(), s.begin(), ::tolower);
    if (s == "true" || s == "1" || s == "yes" || s == "on") return true;
    if (s == "false" || s == "0" || s == "no" || s == "off") return false;
    return def;
}

int parse_int(std::string_view v, int def = 0) {
    try {
        std::string s = trim(v);
        if (!s.empty()) return std::stoi(s);
    } catch (...) {}
    return def;
}

float parse_float(std::string_view v, float def = 0.0f) {
    try {
        std::string s = trim(v);
        if (!s.empty()) return std::stof(s);
    } catch (...) {}
    return def;
}

std::string default_shell_socket_path() {
    const char* rt = std::getenv("XDG_RUNTIME_DIR");
    if (rt && rt[0] != '\0') {
        return std::string(rt) + "/obsidian-shell.sock";
    }
    return "/tmp/obsidian-shell-" + std::to_string(getuid()) + ".sock";
}

int connect_shell_socket() {
    std::string path = default_shell_socket_path();
    int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return -1;

    struct sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    if (path.size() >= sizeof(addr.sun_path)) {
        ::close(fd);
        return -1;
    }
    std::strncpy(addr.sun_path, path.c_str(), sizeof(addr.sun_path) - 1);

    if (::connect(fd, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) < 0) {
        ::close(fd);
        return -1;
    }
    return fd;
}

bool send_all_fd(int fd, const std::string& s) {
    const char* p = s.data();
    size_t left = s.size();
    while (left > 0) {
        ssize_t n = ::send(fd, p, left, MSG_NOSIGNAL);
        if (n > 0) {
            p += n;
            left -= static_cast<size_t>(n);
        } else if (n < 0 && errno == EINTR) {
            continue;
        } else {
            return false;
        }
    }
    return true;
}

std::string fmt_f2(float v) {
    char b[32];
    std::snprintf(b, sizeof(b), "%.2f", v);
    return std::string(b);
}

} // namespace

ConfigService::~ConfigService() {
    shutdown();
}

bool ConfigService::init() {
    ensure_config_dir_exists();
    if (!ipc_fetch_all()) {
        if (!std::filesystem::exists(config_file_)) {
            write_default_config(config_file_);
        }
        parse_config_file(config_file_);
    }
    start_ipc_subscriber();
    return true;
}

void ConfigService::shutdown() {
    stop_ipc_subscriber();
    stop_watcher();
}

bool ConfigService::apply_key_value_locked(const std::string& key, const std::string& val) {
    if (key == "wallpaper.path") config_.wallpaper.path = val;
    else if (key == "wallpaper.mode") config_.wallpaper.mode = val;
    else if (key == "wallpaper.slideshow") config_.wallpaper.slideshow = parse_bool(val, false);
    else if (key == "wallpaper.slideshow_interval") config_.wallpaper.slideshow_interval_min = std::max(1, parse_int(val, 15));
    else if (key == "appearance.bar_style") config_.appearance.bar_style = val;
    else if (key == "appearance.theme") config_.appearance.theme = val;
    else if (key == "appearance.audio_visualizer") config_.appearance.audio_visualizer = parse_bool(val, true);
    else if (key == "appearance.border_radius") config_.appearance.border_radius = parse_float(val, 18.0f);
    else if (key == "appearance.accent_color") config_.appearance.accent_color = val;
    else if (key == "appearance.island_panel_opacity") config_.appearance.island_panel_opacity = std::clamp(parse_float(val, 0.30f), 0.0f, 1.0f);
    else if (key == "appearance.island_capsule_opacity") config_.appearance.island_capsule_opacity = std::clamp(parse_float(val, 0.30f), 0.0f, 1.0f);
    else if (key == "appearance.island_window_opacity") config_.appearance.island_window_opacity = std::clamp(parse_float(val, 0.65f), 0.0f, 1.0f);
    else if (key == "appearance.island_dock_opacity") config_.appearance.island_dock_opacity = std::clamp(parse_float(val, 0.30f), 0.0f, 1.0f);
    else if (key == "appearance.apps_opacity") config_.appearance.apps_opacity = std::clamp(parse_float(val, 0.85f), 0.0f, 1.0f);
    else if (key == "appearance.launcher_blur_strength") config_.appearance.launcher_blur_strength = std::clamp(parse_float(val, 0.50f), 0.0f, 1.0f);
    else if (key == "widgets.show_fraction_clock") config_.widgets.show_fraction_clock = parse_bool(val, true);
    else if (key == "widgets.clock_24h") config_.widgets.clock_24h = parse_bool(val, true);
    else if (key == "widgets.show_sysmon") config_.widgets.show_sysmon = parse_bool(val, true);
    else if (key == "widgets.sysmon_position") config_.widgets.sysmon_position = val;
    else if (key == "control_center.caffeine") config_.control_center.caffeine = parse_bool(val, false);
    else if (key == "control_center.night_light") config_.control_center.night_light = parse_bool(val, false);
    else if (key == "control_center.dnd") config_.control_center.dnd = parse_bool(val, false);
    else if (key == "drawers.launcher_edge") config_.drawers.launcher.edge = val;
    else if (key == "drawers.launcher_anchor") config_.drawers.launcher.anchor = parse_float(val, -1.0f);
    else if (key == "drawers.control_center_edge") config_.drawers.control_center.edge = val;
    else if (key == "drawers.control_center_anchor") config_.drawers.control_center.anchor = parse_float(val, -1.0f);
    else if (key == "drawers.calendar_edge") config_.drawers.calendar.edge = val;
    else if (key == "drawers.calendar_anchor") config_.drawers.calendar.anchor = parse_float(val, -1.0f);
    else if (key == "drawers.notifications_edge") config_.drawers.notifications.edge = val;
    else if (key == "drawers.notifications_anchor") config_.drawers.notifications.anchor = parse_float(val, -1.0f);
    else if (key == "drawers.wallpaper_edge") config_.drawers.wallpaper.edge = val;
    else if (key == "drawers.wallpaper_anchor") config_.drawers.wallpaper.anchor = parse_float(val, -1.0f);
    else if (key == "dock.enabled") config_.dock.enabled = parse_bool(val, true);
    else if (key == "dock.auto_hide") config_.dock.auto_hide = parse_bool(val, true);
    else if (key == "dock.intelli_hide") config_.dock.intelli_hide = parse_bool(val, true);
    else if (key == "dock.scale") config_.dock.scale = std::clamp(parse_float(val, 1.0f), 0.70f, 1.40f);
    else if (key == "dock.icon_scale") config_.dock.icon_scale = std::clamp(parse_float(val, 1.0f), 0.60f, 1.35f);
    else if (key == "dock.hover_scale") config_.dock.hover_scale = std::clamp(parse_float(val, 1.0f), 0.00f, 2.00f);
    else if (key == "dock.position") {
        if (val == "left" || val == "right" || val == "bottom") config_.dock.position = val;
    }
    else if (key == "dock.pinned_apps") {
        config_.dock.pinned_apps.clear();
        std::stringstream ss(val);
        std::string item;
        while (std::getline(ss, item, ',')) {
            std::string t = trim(item);
            if (!t.empty()) config_.dock.pinned_apps.push_back(t);
        }
    }
    else if (key == "idle.enabled") config_.idle.enabled = parse_bool(val, true);
    else if (key == "idle.dim_timeout_sec") config_.idle.dim_timeout_sec = std::max(0, parse_int(val, 180));
    else if (key == "idle.dim_percent") config_.idle.dim_percent = std::clamp(parse_int(val, 15), 5, 50);
    else if (key == "idle.lock_timeout_sec") config_.idle.lock_timeout_sec = std::max(0, parse_int(val, 300));
    else if (key == "idle.suspend_timeout_sec") config_.idle.suspend_timeout_sec = std::max(0, parse_int(val, 900));
    else if (key == "idle.lock_before_sleep") config_.idle.lock_before_sleep = parse_bool(val, true);
    else if (key == "notifications.max_visible") config_.notifications.max_visible = std::clamp(parse_int(val, 6), 1, 10);
    else if (key == "capture.screenshot_dir") config_.capture.screenshot_dir = val;
    else if (key == "capture.screenshot_format") {
        if (val == "png" || val == "jpg" || val == "webp") config_.capture.screenshot_format = val;
    }
    else if (key == "capture.screenshot_quality") config_.capture.screenshot_quality = std::clamp(parse_int(val, 92), 50, 100);
    else if (key == "capture.screenshot_cursor") config_.capture.screenshot_cursor = parse_bool(val, false);
    else if (key == "capture.screenshot_auto_copy") config_.capture.screenshot_auto_copy = parse_bool(val, true);
    else if (key == "capture.video_dir") config_.capture.video_dir = val;
    else if (key == "capture.video_fps") config_.capture.video_fps = std::clamp(parse_int(val, 0), 0, 240);
    else if (key == "capture.video_quality") {
        if (val == "low" || val == "medium" || val == "high" || val == "ultra") config_.capture.video_quality = val;
    }
    else if (key == "capture.video_codec") {
        if (val == "auto" || val == "hevc" || val == "h264" || val == "av1") config_.capture.video_codec = val;
    }
    else if (key == "capture.video_cursor") config_.capture.video_cursor = parse_bool(val, true);
    else return false;
    return true;
}

bool ConfigService::ipc_fetch_all() {
    int fd = connect_shell_socket();
    if (fd < 0) return false;
    if (!send_all_fd(fd, "GET\n")) {
        ::close(fd);
        return false;
    }

    std::string buf;
    char tmp[4096];
    bool got_end = false;
    while (!got_end) {
        struct pollfd pfd{fd, POLLIN, 0};
        if (::poll(&pfd, 1, 500) <= 0) break;
        ssize_t n = ::recv(fd, tmp, sizeof(tmp), 0);
        if (n <= 0) break;
        buf.append(tmp, static_cast<size_t>(n));
        if (buf.find("\nEND\n") != std::string::npos || buf == "END\n") {
            got_end = true;
        }
    }
    ::close(fd);
    if (!got_end) return false;

    std::lock_guard<std::mutex> lock(mutex_);
    std::istringstream iss(buf);
    std::string line;
    while (std::getline(iss, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line == "END") break;
        size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        apply_key_value_locked(line.substr(0, eq), line.substr(eq + 1));
    }
    return true;
}

bool ConfigService::ipc_send_command(const std::string& cmd) {
    int fd = connect_shell_socket();
    if (fd < 0) return false;

    bool ok = send_all_fd(fd, cmd + "\n");
    if (ok) {
        struct pollfd pfd{fd, POLLIN, 0};
        if (::poll(&pfd, 1, 250) > 0) {
            char resp[64];
            ssize_t n = ::recv(fd, resp, sizeof(resp) - 1, 0);
            if (n > 0) {
                resp[n] = '\0';
                ok = (std::strncmp(resp, "OK", 2) == 0 || std::strncmp(resp, "PONG", 4) == 0);
            }
        }
    }
    ::close(fd);
    return ok;
}

bool ConfigService::ipc_send_set(const std::string& key, const std::string& value) {
    return ipc_send_command("SET " + key + " " + value);
}

void ConfigService::start_ipc_subscriber() {
    if (ipc_sub_running_.exchange(true)) return;
    if (::pipe(ipc_sub_stop_pipe_) != 0) {
        ipc_sub_stop_pipe_[0] = ipc_sub_stop_pipe_[1] = -1;
    }
    ipc_sub_thread_ = std::thread([this]() {
        while (ipc_sub_running_.load()) {
            int fd = connect_shell_socket();
            if (fd < 0) {
                struct pollfd pfd{ipc_sub_stop_pipe_[0], POLLIN, 0};
                if (ipc_sub_stop_pipe_[0] >= 0 && ::poll(&pfd, 1, 1000) > 0) break;
                continue;
            }
            if (!send_all_fd(fd, "SUB\n")) {
                ::close(fd);
                continue;
            }

            std::string buf;
            char tmp[2048];
            while (ipc_sub_running_.load()) {
                struct pollfd pfds[2] = {
                    {ipc_sub_stop_pipe_[0], POLLIN, 0},
                    {fd, POLLIN, 0}
                };
                int r = ::poll(pfds, 2, 1000);
                if (r < 0 && errno == EINTR) continue;
                if (r > 0 && (pfds[0].revents & POLLIN)) {
                    ::close(fd);
                    return;
                }
                if (r > 0 && (pfds[1].revents & (POLLERR | POLLHUP | POLLNVAL))) {
                    break;
                }
                if (r > 0 && (pfds[1].revents & POLLIN)) {
                    ssize_t n = ::recv(fd, tmp, sizeof(tmp), 0);
                    if (n <= 0) break;
                    buf.append(tmp, static_cast<size_t>(n));
                    size_t nl = 0;
                    while ((nl = buf.find('\n')) != std::string::npos) {
                        std::string line = buf.substr(0, nl);
                        buf.erase(0, nl + 1);
                        if (!line.empty() && line.back() == '\r') line.pop_back();
                        if (line.rfind("EVT ", 0) == 0) {
                            std::string kv = line.substr(4);
                            size_t eq = kv.find('=');
                            if (eq != std::string::npos) {
                                ShellConfig snap;
                                ConfigChangedCallback cb;
                                {
                                    std::lock_guard<std::mutex> lock(mutex_);
                                    if (apply_key_value_locked(kv.substr(0, eq), kv.substr(eq + 1))) {
                                        snap = config_;
                                        cb = on_changed_cb_;
                                    }
                                }
                                if (cb) cb(snap);
                            }
                        }
                    }
                }
            }
            ::close(fd);
        }
    });
}

void ConfigService::stop_ipc_subscriber() {
    if (!ipc_sub_running_.exchange(false)) return;
    if (ipc_sub_stop_pipe_[1] >= 0) {
        char b = 1;
        ssize_t _ = ::write(ipc_sub_stop_pipe_[1], &b, 1);
        (void)_;
    }
    if (ipc_sub_thread_.joinable()) {
        ipc_sub_thread_.join();
    }
    if (ipc_sub_stop_pipe_[0] >= 0) { ::close(ipc_sub_stop_pipe_[0]); ipc_sub_stop_pipe_[0] = -1; }
    if (ipc_sub_stop_pipe_[1] >= 0) { ::close(ipc_sub_stop_pipe_[1]); ipc_sub_stop_pipe_[1] = -1; }
}

void ConfigService::ensure_config_dir_exists() {
    const char* xdg_config = std::getenv("XDG_CONFIG_HOME");
    std::string base;
    if (xdg_config && xdg_config[0] != '\0') {
        base = xdg_config;
    } else {
        const char* home = std::getenv("HOME");
        base = (home && home[0] != '\0') ? (std::string(home) + "/.config") : "/tmp";
    }

    config_dir_ = base + "/obsidian";
    config_file_ = config_dir_ + "/shell.conf";

    std::error_code ec;
    std::filesystem::create_directories(config_dir_, ec);
    if (ec) {
        std::cerr << "[-] [ConfigService] Could not create config dir " << config_dir_ 
                  << ": " << ec.message() << "\n";
    }
}

void ConfigService::write_default_config(const std::string& filepath) {
    std::ofstream out(filepath);
    if (!out.is_open()) return;

    out << "# ===================================================================\n"
        << "# Obsidian Desktop Shell Configuration\n"
        << "# Path: " << filepath << "\n"
        << "# ===================================================================\n\n"
        << "[wallpaper]\n"
        << "# Full path to the active wallpaper image\n"
        << "path = \n\n"
        << "# Wallpaper scaling mode: crop | fit | stretch | center\n"
        << "mode = crop\n\n"
        << "# Automatic slideshow rotation\n"
        << "slideshow = false\n\n"
        << "# Slideshow interval in minutes (5, 10, 15, 30, 60)\n"
        << "slideshow_interval = 15\n\n"
        << "[appearance]\n"
        << "# Shell bar style: frame (surrounding screen frame) | island (floating top bar)\n"
        << "bar_style = frame\n\n"
        << "# UI theme palette: glass | retro\n"
        << "theme = glass\n\n"
        << "# Enable live audio FFT spectrum visualizer\n"
        << "audio_visualizer = true\n\n"
        << "# Corner border radius for cards and frames\n"
        << "border_radius = 18.0\n\n"
        << "# Primary accent color hex\n"
        << "accent_color = #50e3c2\n\n"
        << "island_panel_opacity = 0.30\n"
        << "island_capsule_opacity = 0.30\n"
        << "island_window_opacity = 0.65\n"
        << "island_dock_opacity = 0.30\n"
        << "apps_opacity = 0.85\n"
        << "launcher_blur_strength = 0.50\n\n"
        << "[widgets]\n"
        << "# Show dynamic desktop fraction clock widget\n"
        << "show_fraction_clock = true\n\n"
        << "# Use 24-hour time format (true) or 12-hour AM/PM (false)\n"
        << "clock_24h = true\n\n"
        << "# Show live system monitoring card widget\n"
        << "show_sysmon = true\n\n"
        << "# Desktop anchor position for system monitor: bottom-right | bottom-left\n"
        << "sysmon_position = bottom-right\n\n"
        << "[control_center]\n"
        << "# Keep system awake without screen dimming or sleep\n"
        << "caffeine = false\n\n"
        << "# Blue light reduction warm display filter\n"
        << "night_light = false\n\n"
        << "# Do Not Disturb (mute toast notification popups)\n"
        << "dnd = false\n\n"
        << "[drawers]\n"
        << "# Preferred edge for each window drawer: left | right | top | bottom\n"
        << "launcher_edge = left\n"
        << "launcher_anchor = -1.0\n"
        << "control_center_edge = left\n"
        << "control_center_anchor = -1.0\n"
        << "calendar_edge = left\n"
        << "calendar_anchor = -1.0\n"
        << "notifications_edge = left\n"
        << "notifications_anchor = -1.0\n"
        << "wallpaper_edge = left\n"
        << "wallpaper_anchor = -1.0\n\n"
        << "[dock]\n"
        << "# Enable bottom frame liquid application dock\n"
        << "enabled = true\n\n"
        << "# Auto-hide dock into bottom bezel until mouse hovers near bottom edge\n"
        << "auto_hide = true\n\n"
        << "# Comma-separated list of pinned desktop applications\n"
        << "pinned_apps = kitty, firefox, nautilus, code\n";

    std::cout << "[+] [ConfigService] Generated default configuration at: " << filepath << "\n";
}

void ConfigService::parse_config_file(const std::string& filepath) {
    std::ifstream in(filepath);
    if (!in.is_open()) return;

    std::lock_guard<std::mutex> lock(mutex_);
    std::string line;
    std::string current_section;

    while (std::getline(in, line)) {
        std::string s = trim(line);
        if (s.empty() || s[0] == '#' || s[0] == ';') continue;

        // Section header: [section]
        if (s.front() == '[' && s.back() == ']') {
            current_section = trim(s.substr(1, s.size() - 2));
            std::transform(current_section.begin(), current_section.end(), current_section.begin(), ::tolower);
            continue;
        }

        // Key = Value
        auto eq_pos = s.find('=');
        if (eq_pos == std::string::npos) continue;

        std::string key = trim(s.substr(0, eq_pos));
        std::string val = trim(s.substr(eq_pos + 1));
        std::transform(key.begin(), key.end(), key.begin(), ::tolower);

        if (current_section == "wallpaper") {
            if (key == "path") config_.wallpaper.path = val;
            else if (key == "mode") config_.wallpaper.mode = val;
            else if (key == "slideshow") config_.wallpaper.slideshow = parse_bool(val, false);
            else if (key == "slideshow_interval") config_.wallpaper.slideshow_interval_min = parse_int(val, 15);
        } else if (current_section == "appearance") {
            if (key == "bar_style") config_.appearance.bar_style = val;
            else if (key == "theme") config_.appearance.theme = val;
            else if (key == "audio_visualizer") config_.appearance.audio_visualizer = parse_bool(val, true);
            else if (key == "border_radius") config_.appearance.border_radius = parse_float(val, 18.0f);
            else if (key == "accent_color") config_.appearance.accent_color = val;
            else if (key == "island_panel_opacity") config_.appearance.island_panel_opacity = std::clamp(parse_float(val, 0.30f), 0.0f, 1.0f);
            else if (key == "island_capsule_opacity") config_.appearance.island_capsule_opacity = std::clamp(parse_float(val, 0.30f), 0.0f, 1.0f);
            else if (key == "island_window_opacity") config_.appearance.island_window_opacity = std::clamp(parse_float(val, 0.65f), 0.0f, 1.0f);
            else if (key == "island_dock_opacity") config_.appearance.island_dock_opacity = std::clamp(parse_float(val, 0.30f), 0.0f, 1.0f);
            else if (key == "apps_opacity") config_.appearance.apps_opacity = std::clamp(parse_float(val, 0.85f), 0.0f, 1.0f);
            else if (key == "launcher_blur_strength") config_.appearance.launcher_blur_strength = std::clamp(parse_float(val, 0.50f), 0.0f, 1.0f);
        } else if (current_section == "widgets") {
            if (key == "show_fraction_clock") config_.widgets.show_fraction_clock = parse_bool(val, true);
            else if (key == "clock_24h") config_.widgets.clock_24h = parse_bool(val, true);
            else if (key == "show_sysmon") config_.widgets.show_sysmon = parse_bool(val, true);
            else if (key == "sysmon_position") config_.widgets.sysmon_position = val;
        } else if (current_section == "control_center") {
            if (key == "caffeine") config_.control_center.caffeine = parse_bool(val, false);
            else if (key == "night_light") config_.control_center.night_light = parse_bool(val, false);
            else if (key == "dnd") config_.control_center.dnd = parse_bool(val, false);
        } else if (current_section == "drawers") {
            if (key == "launcher_edge") config_.drawers.launcher.edge = val;
            else if (key == "launcher_anchor") config_.drawers.launcher.anchor = parse_float(val, -1.0f);
            else if (key == "control_center_edge") config_.drawers.control_center.edge = val;
            else if (key == "control_center_anchor") config_.drawers.control_center.anchor = parse_float(val, -1.0f);
            else if (key == "calendar_edge") config_.drawers.calendar.edge = val;
            else if (key == "calendar_anchor") config_.drawers.calendar.anchor = parse_float(val, -1.0f);
            else if (key == "notifications_edge") config_.drawers.notifications.edge = val;
            else if (key == "notifications_anchor") config_.drawers.notifications.anchor = parse_float(val, -1.0f);
            else if (key == "wallpaper_edge") config_.drawers.wallpaper.edge = val;
            else if (key == "wallpaper_anchor") config_.drawers.wallpaper.anchor = parse_float(val, -1.0f);
        } else if (current_section == "dock") {
            if (key == "enabled") config_.dock.enabled = parse_bool(val, true);
            else if (key == "auto_hide") config_.dock.auto_hide = parse_bool(val, true);
            else if (key == "intelli_hide") config_.dock.intelli_hide = parse_bool(val, true);
            else if (key == "scale") {
                try { config_.dock.scale = std::clamp(std::stof(val), 0.70f, 1.40f); } catch (...) {}
            }
            else if (key == "icon_scale") {
                try { config_.dock.icon_scale = std::clamp(std::stof(val), 0.60f, 1.35f); } catch (...) {}
            }
            else if (key == "hover_scale") {
                try { config_.dock.hover_scale = std::clamp(std::stof(val), 0.00f, 2.00f); } catch (...) {}
            }
            else if (key == "position") {
                if (val == "left" || val == "right" || val == "bottom") config_.dock.position = val;
            }
            else if (key == "pinned_apps") {
                config_.dock.pinned_apps.clear();
                std::stringstream ss(val);
                std::string item;
                while (std::getline(ss, item, ',')) {
                    std::string t = trim(item);
                    if (!t.empty()) config_.dock.pinned_apps.push_back(t);
                }
            }
        } else if (current_section == "idle") {
            if (key == "enabled") config_.idle.enabled = parse_bool(val, true);
            else if (key == "dim_timeout_sec") config_.idle.dim_timeout_sec = std::max(0, parse_int(val, 180));
            else if (key == "dim_percent") config_.idle.dim_percent = std::clamp(parse_int(val, 15), 5, 50);
            else if (key == "lock_timeout_sec") config_.idle.lock_timeout_sec = std::max(0, parse_int(val, 300));
            else if (key == "suspend_timeout_sec") config_.idle.suspend_timeout_sec = std::max(0, parse_int(val, 900));
            else if (key == "lock_before_sleep") config_.idle.lock_before_sleep = parse_bool(val, true);
        } else if (current_section == "notifications") {
            if (key == "max_visible") config_.notifications.max_visible = std::clamp(parse_int(val, 6), 1, 10);
        } else if (current_section == "capture") {
            if (key == "screenshot_dir") config_.capture.screenshot_dir = val;
            else if (key == "screenshot_format") {
                if (val == "png" || val == "jpg" || val == "webp") config_.capture.screenshot_format = val;
            }
            else if (key == "screenshot_quality") config_.capture.screenshot_quality = std::clamp(parse_int(val, 92), 50, 100);
            else if (key == "screenshot_cursor") config_.capture.screenshot_cursor = parse_bool(val, false);
            else if (key == "screenshot_auto_copy") config_.capture.screenshot_auto_copy = parse_bool(val, true);
            else if (key == "video_dir") config_.capture.video_dir = val;
            else if (key == "video_fps") config_.capture.video_fps = std::clamp(parse_int(val, 0), 0, 240);
            else if (key == "video_quality") {
                if (val == "low" || val == "medium" || val == "high" || val == "ultra") config_.capture.video_quality = val;
            }
            else if (key == "video_codec") {
                if (val == "auto" || val == "hevc" || val == "h264" || val == "av1") config_.capture.video_codec = val;
            }
            else if (key == "video_cursor") config_.capture.video_cursor = parse_bool(val, true);
        }
    }
}

void ConfigService::serialize_config_file(const std::string& filepath) {
    std::string tmp_file = filepath + ".tmp";
    std::ofstream out(tmp_file);
    if (!out.is_open()) return;

    out << "# ===================================================================\n"
        << "# Obsidian Desktop Shell Configuration\n"
        << "# Path: " << filepath << "\n"
        << "# ===================================================================\n\n"
        << "[wallpaper]\n"
        << "path = " << config_.wallpaper.path << "\n"
        << "mode = " << config_.wallpaper.mode << "\n"
        << "slideshow = " << (config_.wallpaper.slideshow ? "true" : "false") << "\n"
        << "slideshow_interval = " << config_.wallpaper.slideshow_interval_min << "\n\n"
        << "[appearance]\n"
        << "bar_style = " << config_.appearance.bar_style << "\n"
        << "theme = " << config_.appearance.theme << "\n"
        << "audio_visualizer = " << (config_.appearance.audio_visualizer ? "true" : "false") << "\n"
        << "border_radius = " << config_.appearance.border_radius << "\n"
        << "accent_color = " << config_.appearance.accent_color << "\n"
        << "island_panel_opacity = " << std::clamp(config_.appearance.island_panel_opacity, 0.0f, 1.0f) << "\n"
        << "island_capsule_opacity = " << std::clamp(config_.appearance.island_capsule_opacity, 0.0f, 1.0f) << "\n"
        << "island_window_opacity = " << std::clamp(config_.appearance.island_window_opacity, 0.0f, 1.0f) << "\n"
        << "island_dock_opacity = " << std::clamp(config_.appearance.island_dock_opacity, 0.0f, 1.0f) << "\n"
        << "apps_opacity = " << std::clamp(config_.appearance.apps_opacity, 0.0f, 1.0f) << "\n"
        << "launcher_blur_strength = " << std::clamp(config_.appearance.launcher_blur_strength, 0.0f, 1.0f) << "\n\n"
        << "[widgets]\n"
        << "show_fraction_clock = " << (config_.widgets.show_fraction_clock ? "true" : "false") << "\n"
        << "clock_24h = " << (config_.widgets.clock_24h ? "true" : "false") << "\n"
        << "show_sysmon = " << (config_.widgets.show_sysmon ? "true" : "false") << "\n"
        << "sysmon_position = " << config_.widgets.sysmon_position << "\n\n"
        << "[control_center]\n"
        << "caffeine = " << (config_.control_center.caffeine ? "true" : "false") << "\n"
        << "night_light = " << (config_.control_center.night_light ? "true" : "false") << "\n"
        << "dnd = " << (config_.control_center.dnd ? "true" : "false") << "\n\n"
        << "[drawers]\n"
        << "launcher_edge = " << config_.drawers.launcher.edge << "\n"
        << "launcher_anchor = " << config_.drawers.launcher.anchor << "\n"
        << "control_center_edge = " << config_.drawers.control_center.edge << "\n"
        << "control_center_anchor = " << config_.drawers.control_center.anchor << "\n"
        << "calendar_edge = " << config_.drawers.calendar.edge << "\n"
        << "calendar_anchor = " << config_.drawers.calendar.anchor << "\n"
        << "notifications_edge = " << config_.drawers.notifications.edge << "\n"
        << "notifications_anchor = " << config_.drawers.notifications.anchor << "\n"
        << "wallpaper_edge = " << config_.drawers.wallpaper.edge << "\n"
        << "wallpaper_anchor = " << config_.drawers.wallpaper.anchor << "\n\n"
        << "[dock]\n"
        << "enabled = " << (config_.dock.enabled ? "true" : "false") << "\n"
        << "auto_hide = " << (config_.dock.auto_hide ? "true" : "false") << "\n"
        << "intelli_hide = " << (config_.dock.intelli_hide ? "true" : "false") << "\n"
        << "scale = " << std::clamp(config_.dock.scale, 0.70f, 1.40f) << "\n"
        << "icon_scale = " << std::clamp(config_.dock.icon_scale, 0.60f, 1.35f) << "\n"
        << "hover_scale = " << std::clamp(config_.dock.hover_scale, 0.00f, 2.00f) << "\n"
        << "position = " << config_.dock.position << "\n"
        << "pinned_apps = ";
    for (size_t i = 0; i < config_.dock.pinned_apps.size(); ++i) {
        if (i > 0) out << ", ";
        out << config_.dock.pinned_apps[i];
    }
    out << "\n\n"
        << "[idle]\n"
        << "enabled = " << (config_.idle.enabled ? "true" : "false") << "\n"
        << "dim_timeout_sec = " << config_.idle.dim_timeout_sec << "\n"
        << "dim_percent = " << config_.idle.dim_percent << "\n"
        << "lock_timeout_sec = " << config_.idle.lock_timeout_sec << "\n"
        << "suspend_timeout_sec = " << config_.idle.suspend_timeout_sec << "\n"
        << "lock_before_sleep = " << (config_.idle.lock_before_sleep ? "true" : "false") << "\n\n"
        << "[notifications]\n"
        << "max_visible = " << std::clamp(config_.notifications.max_visible, 1, 10) << "\n\n"
        << "[capture]\n"
        << "screenshot_dir = " << config_.capture.screenshot_dir << "\n"
        << "screenshot_format = " << config_.capture.screenshot_format << "\n"
        << "screenshot_quality = " << std::clamp(config_.capture.screenshot_quality, 50, 100) << "\n"
        << "screenshot_cursor = " << (config_.capture.screenshot_cursor ? "true" : "false") << "\n"
        << "screenshot_auto_copy = " << (config_.capture.screenshot_auto_copy ? "true" : "false") << "\n"
        << "video_dir = " << config_.capture.video_dir << "\n"
        << "video_fps = " << std::clamp(config_.capture.video_fps, 0, 240) << "\n"
        << "video_quality = " << config_.capture.video_quality << "\n"
        << "video_codec = " << config_.capture.video_codec << "\n"
        << "video_cursor = " << (config_.capture.video_cursor ? "true" : "false") << "\n";

    out.close();
    std::error_code ec;
    std::filesystem::rename(tmp_file, filepath, ec);
    if (ec) {
        std::filesystem::copy_file(tmp_file, filepath, std::filesystem::copy_options::overwrite_existing, ec);
        std::filesystem::remove(tmp_file, ec);
    }
}

bool ConfigService::reload() {
    parse_config_file(config_file_);
    ShellConfig snap;
    ConfigChangedCallback cb;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        snap = config_;
        cb = on_changed_cb_;
    }
    if (cb) cb(snap);
    return true;
}

bool ConfigService::save() {
    std::lock_guard<std::mutex> lock(mutex_);
    serialize_config_file(config_file_);
    return true;
}

ShellConfig ConfigService::get() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return config_;
}

std::string ConfigService::config_path() const {
    return config_file_;
}

void ConfigService::set_wallpaper_path(const std::string& path) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (config_.wallpaper.path == path) return;
        config_.wallpaper.path = path;
    }
    if (!ipc_send_set("wallpaper.path", path)) save();
}

void ConfigService::set_wallpaper_slideshow(bool enabled) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (config_.wallpaper.slideshow == enabled) return;
        config_.wallpaper.slideshow = enabled;
    }
    if (!ipc_send_set("wallpaper.slideshow", enabled ? "true" : "false")) save();
}

void ConfigService::set_wallpaper_slideshow_interval(int minutes) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (config_.wallpaper.slideshow_interval_min == minutes) return;
        config_.wallpaper.slideshow_interval_min = minutes;
    }
    if (!ipc_send_set("wallpaper.slideshow_interval", std::to_string(minutes))) save();
}

void ConfigService::set_bar_style(const std::string& style) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (config_.appearance.bar_style == style) return;
        config_.appearance.bar_style = style;
    }
    if (!ipc_send_set("appearance.bar_style", style)) save();
}

void ConfigService::set_theme(const std::string& theme) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (config_.appearance.theme == theme) return;
        config_.appearance.theme = theme;
    }
    if (!ipc_send_set("appearance.theme", theme)) save();
}

void ConfigService::set_audio_visualizer(bool enabled) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (config_.appearance.audio_visualizer == enabled) return;
        config_.appearance.audio_visualizer = enabled;
    }
    if (!ipc_send_set("appearance.audio_visualizer", enabled ? "true" : "false")) save();
}

void ConfigService::set_show_fraction_clock(bool show) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (config_.widgets.show_fraction_clock == show) return;
        config_.widgets.show_fraction_clock = show;
    }
    if (!ipc_send_set("widgets.show_fraction_clock", show ? "true" : "false")) save();
}

void ConfigService::set_clock_24h(bool is_24h) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (config_.widgets.clock_24h == is_24h) return;
        config_.widgets.clock_24h = is_24h;
    }
    if (!ipc_send_set("widgets.clock_24h", is_24h ? "true" : "false")) save();
}

void ConfigService::set_show_sysmon(bool show) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (config_.widgets.show_sysmon == show) return;
        config_.widgets.show_sysmon = show;
    }
    if (!ipc_send_set("widgets.show_sysmon", show ? "true" : "false")) save();
}

void ConfigService::set_caffeine(bool enabled) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (config_.control_center.caffeine == enabled) return;
        config_.control_center.caffeine = enabled;
    }
    if (!ipc_send_set("control_center.caffeine", enabled ? "true" : "false")) save();
}

void ConfigService::set_night_light(bool enabled) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (config_.control_center.night_light == enabled) return;
        config_.control_center.night_light = enabled;
    }
    if (!ipc_send_set("control_center.night_light", enabled ? "true" : "false")) save();
}

void ConfigService::set_dnd(bool enabled) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (config_.control_center.dnd == enabled) return;
        config_.control_center.dnd = enabled;
    }
    if (!ipc_send_set("control_center.dnd", enabled ? "true" : "false")) save();
}

void ConfigService::set_on_changed(ConfigChangedCallback cb) {
    std::lock_guard<std::mutex> lock(mutex_);
    on_changed_cb_ = std::move(cb);
}

void ConfigService::start_watcher(const std::string& dir_path, const std::string& filename) {
    if (watcher_running_) return;

    if (pipe(stop_pipe_) != 0) {
        stop_pipe_[0] = stop_pipe_[1] = -1;
    }

    inotify_fd_ = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    if (inotify_fd_ < 0) return;

    inotify_wd_ = inotify_add_watch(inotify_fd_, dir_path.c_str(), IN_CLOSE_WRITE | IN_MOVED_TO);
    if (inotify_wd_ < 0) {
        close(inotify_fd_);
        inotify_fd_ = -1;
        return;
    }

    watcher_running_ = true;
    watcher_thread_ = std::thread([this, filename]() {
        struct pollfd pfd[2];
        pfd[0].fd = inotify_fd_;
        pfd[0].events = POLLIN;
        pfd[1].fd = stop_pipe_[0];
        pfd[1].events = POLLIN;

        char buf[4096] __attribute__((aligned(__alignof__(struct inotify_event))));

        while (watcher_running_) {
            int ret = poll(pfd, 2, -1);
            if (ret <= 0) continue;

            if (pfd[1].revents & POLLIN) {
                break; // Stop signal received
            }

            if (pfd[0].revents & POLLIN) {
                bool matched = false;
                ssize_t len = read(inotify_fd_, buf, sizeof(buf));
                if (len > 0) {
                    ssize_t i = 0;
                    while (i < len) {
                        auto* event = reinterpret_cast<struct inotify_event*>(&buf[i]);
                        if (event->len > 0) {
                            if (filename == event->name) {
                                matched = true;
                            }
                        }
                        i += sizeof(struct inotify_event) + event->len;
                    }
                }

                if (matched) {
                    // Slight sleep to allow disk buffers to settle
                    std::this_thread::sleep_for(std::chrono::milliseconds(50));
                    reload();
                }
            }
        }
    });
}

void ConfigService::stop_watcher() {
    if (!watcher_running_) return;
    watcher_running_ = false;

    if (stop_pipe_[1] >= 0) {
        char b = 1;
        ssize_t ret = write(stop_pipe_[1], &b, 1);
        (void)ret;
    }

    if (watcher_thread_.joinable()) {
        watcher_thread_.join();
    }

    if (inotify_wd_ >= 0 && inotify_fd_ >= 0) {
        inotify_rm_watch(inotify_fd_, inotify_wd_);
        inotify_wd_ = -1;
    }

    if (inotify_fd_ >= 0) {
        close(inotify_fd_);
        inotify_fd_ = -1;
    }

    if (stop_pipe_[0] >= 0) close(stop_pipe_[0]);
    if (stop_pipe_[1] >= 0) close(stop_pipe_[1]);
    stop_pipe_[0] = stop_pipe_[1] = -1;
}

void ConfigService::set_drawer_placement(const std::string& name, const std::string& edge, float anchor) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (name == "launcher") {
            config_.drawers.launcher.edge = edge;
            config_.drawers.launcher.anchor = anchor;
        } else if (name == "control_center") {
            config_.drawers.control_center.edge = edge;
            config_.drawers.control_center.anchor = anchor;
        } else if (name == "calendar") {
            config_.drawers.calendar.edge = edge;
            config_.drawers.calendar.anchor = anchor;
        } else if (name == "notifications") {
            config_.drawers.notifications.edge = edge;
            config_.drawers.notifications.anchor = anchor;
        } else if (name == "wallpaper") {
            config_.drawers.wallpaper.edge = edge;
            config_.drawers.wallpaper.anchor = anchor;
        } else {
            return;
        }
    }
    bool ok1 = ipc_send_set("drawers." + name + "_edge", edge);
    bool ok2 = ipc_send_set("drawers." + name + "_anchor", fmt_f2(anchor));
    if (!ok1 || !ok2) save();
}

void ConfigService::set_dock_enabled(bool enabled) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (config_.dock.enabled == enabled) return;
        config_.dock.enabled = enabled;
    }
    if (!ipc_send_set("dock.enabled", enabled ? "true" : "false")) save();
}

void ConfigService::set_island_panel_opacity(float opacity) {
    float v = std::clamp(opacity, 0.0f, 1.0f);
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (std::abs(config_.appearance.island_panel_opacity - v) < 0.005f) return;
        config_.appearance.island_panel_opacity = v;
    }
    if (!ipc_send_set("appearance.island_panel_opacity", fmt_f2(v))) save();
}

void ConfigService::set_island_capsule_opacity(float opacity) {
    float v = std::clamp(opacity, 0.0f, 1.0f);
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (std::abs(config_.appearance.island_capsule_opacity - v) < 0.005f) return;
        config_.appearance.island_capsule_opacity = v;
    }
    if (!ipc_send_set("appearance.island_capsule_opacity", fmt_f2(v))) save();
}

void ConfigService::set_island_window_opacity(float opacity) {
    float v = std::clamp(opacity, 0.0f, 1.0f);
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (std::abs(config_.appearance.island_window_opacity - v) < 0.005f) return;
        config_.appearance.island_window_opacity = v;
    }
    if (!ipc_send_set("appearance.island_window_opacity", fmt_f2(v))) save();
}

void ConfigService::set_island_dock_opacity(float opacity) {
    float v = std::clamp(opacity, 0.0f, 1.0f);
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (std::abs(config_.appearance.island_dock_opacity - v) < 0.005f) return;
        config_.appearance.island_dock_opacity = v;
    }
    if (!ipc_send_set("appearance.island_dock_opacity", fmt_f2(v))) save();
}

void ConfigService::set_apps_opacity(float opacity) {
    float v = std::clamp(opacity, 0.0f, 1.0f);
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (std::abs(config_.appearance.apps_opacity - v) < 0.005f) return;
        config_.appearance.apps_opacity = v;
    }
    if (!ipc_send_set("appearance.apps_opacity", fmt_f2(v))) save();
}

void ConfigService::set_launcher_blur_strength(float strength) {
    float v = std::clamp(strength, 0.0f, 1.0f);
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (std::abs(config_.appearance.launcher_blur_strength - v) < 0.005f) return;
        config_.appearance.launcher_blur_strength = v;
    }
    if (!ipc_send_set("appearance.launcher_blur_strength", fmt_f2(v))) save();
}

void ConfigService::set_dock_auto_hide(bool auto_hide) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (config_.dock.auto_hide == auto_hide) return;
        config_.dock.auto_hide = auto_hide;
    }
    if (!ipc_send_set("dock.auto_hide", auto_hide ? "true" : "false")) save();
}

void ConfigService::set_dock_intelli_hide(bool intelli_hide) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (config_.dock.intelli_hide == intelli_hide) return;
        config_.dock.intelli_hide = intelli_hide;
    }
    if (!ipc_send_set("dock.intelli_hide", intelli_hide ? "true" : "false")) save();
}

void ConfigService::set_dock_scale(float scale) {
    float clamped = std::clamp(scale, 0.70f, 1.40f);
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (std::abs(config_.dock.scale - clamped) < 0.005f) return;
        config_.dock.scale = clamped;
    }
    if (!ipc_send_set("dock.scale", fmt_f2(clamped))) save();
}

void ConfigService::set_dock_icon_scale(float icon_scale) {
    float clamped = std::clamp(icon_scale, 0.60f, 1.35f);
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (std::abs(config_.dock.icon_scale - clamped) < 0.005f) return;
        config_.dock.icon_scale = clamped;
    }
    if (!ipc_send_set("dock.icon_scale", fmt_f2(clamped))) save();
}

void ConfigService::set_dock_hover_scale(float hover_scale) {
    float clamped = std::clamp(hover_scale, 0.00f, 2.00f);
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (std::abs(config_.dock.hover_scale - clamped) < 0.005f) return;
        config_.dock.hover_scale = clamped;
    }
    if (!ipc_send_set("dock.hover_scale", fmt_f2(clamped))) save();
}

void ConfigService::set_dock_position(const std::string& position) {
    std::string p = (position == "left" || position == "right") ? position : "bottom";
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (config_.dock.position == p) return;
        config_.dock.position = p;
    }
    if (!ipc_send_set("dock.position", p)) save();
}

void ConfigService::set_dock_pinned_apps(const std::vector<std::string>& apps) {
    std::string joined;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (config_.dock.pinned_apps == apps) return;
        config_.dock.pinned_apps = apps;
        for (size_t i = 0; i < apps.size(); ++i) {
            if (i > 0) joined += ", ";
            joined += apps[i];
        }
    }
    if (!ipc_send_set("dock.pinned_apps", joined)) save();
}

void ConfigService::set_idle_enabled(bool enabled) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (config_.idle.enabled == enabled) return;
        config_.idle.enabled = enabled;
    }
    if (!ipc_send_set("idle.enabled", enabled ? "true" : "false")) save();
}

void ConfigService::set_idle_dim_timeout(int sec) {
    int v = std::max(0, sec);
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (config_.idle.dim_timeout_sec == v) return;
        config_.idle.dim_timeout_sec = v;
    }
    if (!ipc_send_set("idle.dim_timeout_sec", std::to_string(v))) save();
}

void ConfigService::set_idle_dim_percent(int pct) {
    int v = std::clamp(pct, 5, 50);
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (config_.idle.dim_percent == v) return;
        config_.idle.dim_percent = v;
    }
    if (!ipc_send_set("idle.dim_percent", std::to_string(v))) save();
}

void ConfigService::set_notifications_max_visible(int count) {
    int v = std::clamp(count, 1, 10);
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (config_.notifications.max_visible == v) return;
        config_.notifications.max_visible = v;
    }
    if (!ipc_send_set("notifications.max_visible", std::to_string(v))) save();
}

void ConfigService::set_idle_lock_timeout(int sec) {
    int v = std::max(0, sec);
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (config_.idle.lock_timeout_sec == v) return;
        config_.idle.lock_timeout_sec = v;
    }
    if (!ipc_send_set("idle.lock_timeout_sec", std::to_string(v))) save();
}

void ConfigService::set_idle_suspend_timeout(int sec) {
    int v = std::max(0, sec);
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (config_.idle.suspend_timeout_sec == v) return;
        config_.idle.suspend_timeout_sec = v;
    }
    if (!ipc_send_set("idle.suspend_timeout_sec", std::to_string(v))) save();
}

void ConfigService::set_idle_lock_before_sleep(bool enabled) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (config_.idle.lock_before_sleep == enabled) return;
        config_.idle.lock_before_sleep = enabled;
    }
    if (!ipc_send_set("idle.lock_before_sleep", enabled ? "true" : "false")) save();
}

void ConfigService::set_capture_screenshot_dir(const std::string& dir) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (config_.capture.screenshot_dir == dir) return;
        config_.capture.screenshot_dir = dir;
    }
    if (!ipc_send_set("capture.screenshot_dir", dir)) save();
}

void ConfigService::set_capture_screenshot_format(const std::string& fmt) {
    std::string f = (fmt == "jpg" || fmt == "webp") ? fmt : "png";
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (config_.capture.screenshot_format == f) return;
        config_.capture.screenshot_format = f;
    }
    if (!ipc_send_set("capture.screenshot_format", f)) save();
}

void ConfigService::set_capture_screenshot_quality(int quality) {
    int q = std::clamp(quality, 50, 100);
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (config_.capture.screenshot_quality == q) return;
        config_.capture.screenshot_quality = q;
    }
    if (!ipc_send_set("capture.screenshot_quality", std::to_string(q))) save();
}

void ConfigService::set_capture_screenshot_cursor(bool show) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (config_.capture.screenshot_cursor == show) return;
        config_.capture.screenshot_cursor = show;
    }
    if (!ipc_send_set("capture.screenshot_cursor", show ? "true" : "false")) save();
}

void ConfigService::set_capture_screenshot_auto_copy(bool enabled) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (config_.capture.screenshot_auto_copy == enabled) return;
        config_.capture.screenshot_auto_copy = enabled;
    }
    if (!ipc_send_set("capture.screenshot_auto_copy", enabled ? "true" : "false")) save();
}

void ConfigService::set_capture_video_dir(const std::string& dir) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (config_.capture.video_dir == dir) return;
        config_.capture.video_dir = dir;
    }
    if (!ipc_send_set("capture.video_dir", dir)) save();
}

void ConfigService::set_capture_video_fps(int fps) {
    int f = std::clamp(fps, 0, 240);
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (config_.capture.video_fps == f) return;
        config_.capture.video_fps = f;
    }
    if (!ipc_send_set("capture.video_fps", std::to_string(f))) save();
}

void ConfigService::set_capture_video_quality(const std::string& quality) {
    std::string q = (quality == "low" || quality == "medium" || quality == "ultra") ? quality : "high";
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (config_.capture.video_quality == q) return;
        config_.capture.video_quality = q;
    }
    if (!ipc_send_set("capture.video_quality", q)) save();
}

void ConfigService::set_capture_video_codec(const std::string& codec) {
    std::string c = (codec == "hevc" || codec == "h264" || codec == "av1") ? codec : "auto";
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (config_.capture.video_codec == c) return;
        config_.capture.video_codec = c;
    }
    if (!ipc_send_set("capture.video_codec", c)) save();
}

void ConfigService::set_capture_video_cursor(bool show) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (config_.capture.video_cursor == show) return;
        config_.capture.video_cursor = show;
    }
    if (!ipc_send_set("capture.video_cursor", show ? "true" : "false")) save();
}

} // namespace settings::services
