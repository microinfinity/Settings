#include "settings/services/asgard_config_service.hpp"

#include <sys/socket.h>
#include <sys/time.h>
#include <sys/un.h>
#include <unistd.h>

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <sstream>
#include <unordered_map>

namespace settings::services {

namespace {

std::string trim(std::string_view s) {
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.remove_prefix(1);
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.remove_suffix(1);
    return std::string(s);
}

std::string to_lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

bool parse_bool(const std::string& v, bool def = false) {
    std::string s = to_lower(trim(v));
    if (s == "true" || s == "1" || s == "yes" || s == "on") return true;
    if (s == "false" || s == "0" || s == "no" || s == "off") return false;
    return def;
}

int parse_int(const std::string& v, int def = 0) {
    try {
        std::string s = trim(v);
        if (!s.empty()) return std::stoi(s);
    } catch (...) {}
    return def;
}

float parse_float(const std::string& v, float def = 0.0f) {
    try {
        std::string s = trim(v);
        if (!s.empty()) return std::stof(s);
    } catch (...) {}
    return def;
}

std::string json_escape(std::string_view s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (unsigned char c : s) {
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\b': out += "\\b"; break;
        case '\f': out += "\\f"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default: out.push_back(static_cast<char>(c)); break;
        }
    }
    return out;
}

std::string canonical_socket_key(const std::string& section, const std::string& key) {
    std::string sec = to_lower(trim(section));
    std::string k = to_lower(trim(key));
    if (k == "taskbar_preview_enabled" || k == "taskbar_preview_minimized_only") {
        return "window." + k;
    }
    if (sec == "autostart" && k == "autostart_shell") {
        return "general.autostart_shell";
    }
    return sec + "." + k;
}

// Minimal JSON parser for flat maps & string arrays returned by Niflheim ControlSocket.
struct MiniJson {
    std::string_view s;
    size_t pos{0};

    void skip_ws() {
        while (pos < s.size() && std::isspace(static_cast<unsigned char>(s[pos]))) ++pos;
    }

    bool consume(char c) {
        skip_ws();
        if (pos < s.size() && s[pos] == c) {
            ++pos;
            return true;
        }
        return false;
    }

    bool parse_string(std::string& out) {
        skip_ws();
        if (pos >= s.size() || s[pos] != '"') return false;
        ++pos;
        out.clear();
        while (pos < s.size()) {
            char c = s[pos++];
            if (c == '"') return true;
            if (c == '\\') {
                if (pos >= s.size()) return false;
                char esc = s[pos++];
                switch (esc) {
                case '"': out.push_back('"'); break;
                case '\\': out.push_back('\\'); break;
                case '/': out.push_back('/'); break;
                case 'b': out.push_back('\b'); break;
                case 'f': out.push_back('\f'); break;
                case 'n': out.push_back('\n'); break;
                case 'r': out.push_back('\r'); break;
                case 't': out.push_back('\t'); break;
                default: out.push_back(esc); break;
                }
            } else {
                out.push_back(c);
            }
        }
        return false;
    }

    bool parse_flat_map(std::unordered_map<std::string, std::string>& out) {
        if (!consume('{')) return false;
        skip_ws();
        if (consume('}')) return true;
        while (true) {
            std::string k, v;
            if (!parse_string(k)) return false;
            if (!consume(':')) return false;
            if (!parse_string(v)) return false;
            out.emplace(std::move(k), std::move(v));
            skip_ws();
            if (consume('}')) return true;
            if (!consume(',')) return false;
        }
    }

    bool parse_string_array(std::vector<std::string>& out) {
        if (!consume('[')) return false;
        skip_ws();
        if (consume(']')) return true;
        while (true) {
            std::string item;
            if (!parse_string(item)) return false;
            out.push_back(std::move(item));
            skip_ws();
            if (consume(']')) return true;
            if (!consume(',')) return false;
        }
    }
};

bool extract_json_string_field(std::string_view json, std::string_view field, std::string& out) {
    const std::string needle = "\"" + std::string(field) + "\":";
    const size_t idx = json.find(needle);
    if (idx == std::string_view::npos) return false;
    MiniJson parser{json, idx + needle.size()};
    return parser.parse_string(out);
}

bool extract_properties_map(std::string_view json, std::unordered_map<std::string, std::string>& out) {
    const std::string_view needle = "\"properties\":";
    const size_t idx = json.find(needle);
    if (idx == std::string_view::npos) return false;
    MiniJson parser{json, idx + needle.size()};
    return parser.parse_flat_map(out);
}

bool extract_items_array(std::string_view json, std::vector<std::string>& out) {
    const std::string_view needle = "\"items\":";
    const size_t idx = json.find(needle);
    if (idx == std::string_view::npos) return false;
    MiniJson parser{json, idx + needle.size()};
    return parser.parse_string_array(out);
}

} // namespace

AsgardConfigService::~AsgardConfigService() {
    shutdown();
}

void AsgardConfigService::resolve_socket_path_locked() {
    if (const char* env_sock = std::getenv("NIFLHEIM_SOCKET"); env_sock && env_sock[0] != '\0') {
        socket_path_ = env_sock;
        return;
    }

    const char* runtime_dir = std::getenv("XDG_RUNTIME_DIR");
    std::string dir = (runtime_dir && runtime_dir[0] != '\0')
                          ? std::string(runtime_dir)
                          : ("/tmp/niflheim-" + std::to_string(static_cast<unsigned int>(getuid())));

    std::error_code ec;
    if (const char* wl_disp = std::getenv("WAYLAND_DISPLAY"); wl_disp && wl_disp[0] != '\0') {
        std::string candidate = dir + "/niflheim-" + std::string(wl_disp) + ".sock";
        if (std::filesystem::exists(candidate, ec)) {
            socket_path_ = std::move(candidate);
            return;
        }
    }

    if (std::filesystem::exists(dir, ec)) {
        for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
            const std::string name = entry.path().filename().string();
            if (name.starts_with("niflheim") && name.ends_with(".sock")) {
                socket_path_ = entry.path().string();
                return;
            }
        }
    }

    socket_path_ = dir + "/niflheim.sock";
}

bool AsgardConfigService::send_request_locked(const std::string& json_line, std::string& out_response) {
    if (socket_path_.empty()) {
        resolve_socket_path_locked();
    }

    int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) {
        connected_ = false;
        return false;
    }

    struct timeval tv{};
    tv.tv_sec = 1;
    tv.tv_usec = 0;
    ::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    ::setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

    struct sockaddr_un addr{};
    if (socket_path_.size() >= sizeof(addr.sun_path)) {
        ::close(fd);
        connected_ = false;
        return false;
    }
    addr.sun_family = AF_UNIX;
    std::strncpy(addr.sun_path, socket_path_.c_str(), sizeof(addr.sun_path) - 1);

    if (::connect(fd, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) < 0) {
        ::close(fd);
        std::string prev = socket_path_;
        resolve_socket_path_locked();
        if (socket_path_ == prev) {
            connected_ = false;
            return false;
        }
        fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
        if (fd < 0) {
            connected_ = false;
            return false;
        }
        ::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
        ::setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
        std::memset(&addr, 0, sizeof(addr));
        addr.sun_family = AF_UNIX;
        std::strncpy(addr.sun_path, socket_path_.c_str(), sizeof(addr.sun_path) - 1);
        if (::connect(fd, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) < 0) {
            ::close(fd);
            connected_ = false;
            return false;
        }
    }

    std::string wire = json_line;
    if (wire.empty() || wire.back() != '\n') wire.push_back('\n');

    size_t sent = 0;
    while (sent < wire.size()) {
        ssize_t n = ::send(fd, wire.data() + sent, wire.size() - sent, MSG_NOSIGNAL);
        if (n < 0) {
            if (errno == EINTR) continue;
            ::close(fd);
            connected_ = false;
            return false;
        }
        sent += static_cast<size_t>(n);
    }

    out_response.clear();
    char buf[8192];
    while (true) {
        ssize_t n = ::recv(fd, buf, sizeof(buf), 0);
        if (n > 0) {
            out_response.append(buf, static_cast<size_t>(n));
            if (out_response.find('\n') != std::string::npos) break;
            if (out_response.size() > 512 * 1024) break;
        } else if (n == 0) {
            break;
        } else {
            if (errno == EINTR) continue;
            ::close(fd);
            connected_ = false;
            return false;
        }
    }

    ::close(fd);
    const bool ok = out_response.find("\"ok\":true") != std::string::npos;
    connected_ = ok;
    if (!ok) {
        std::cerr << "[-] [AsgardConfigService] ControlSocket error: " << out_response;
    }
    return ok;
}

void AsgardConfigService::apply_local_property_locked(const std::string& canonical_key, const std::string& val) {
    const std::string k = to_lower(canonical_key);

    // Keyboard
    if (k == "keyboard.layout") config_.keyboard.layout = val;
    else if (k == "keyboard.options") config_.keyboard.options = val;
    else if (k == "keyboard.model") config_.keyboard.model = val;
    else if (k == "keyboard.variant") config_.keyboard.variant = val;
    else if (k == "keyboard.rules") config_.keyboard.rules = val;
    else if (k == "keyboard.repeat_rate") config_.keyboard.repeat_rate = parse_int(val, 18);
    else if (k == "keyboard.repeat_delay") config_.keyboard.repeat_delay = parse_int(val, 600);
    else if (k == "window.taskbar_preview_enabled") config_.keyboard.taskbar_preview_enabled = parse_bool(val, true);
    else if (k == "window.taskbar_preview_minimized_only") config_.keyboard.taskbar_preview_minimized_only = parse_bool(val, true);

    // Touchpad
    else if (k == "touchpad.tap_to_click" || k == "touchpad.tap") config_.touchpad.tap_to_click = parse_bool(val, true);
    else if (k == "touchpad.tap_button_map") config_.touchpad.tap_button_map = to_lower(val);
    else if (k == "touchpad.tap_and_drag" || k == "touchpad.tap_drag") config_.touchpad.tap_and_drag = parse_bool(val, true);
    else if (k == "touchpad.tap_drag_lock" || k == "touchpad.drag_lock") config_.touchpad.drag_lock = parse_bool(val, false);
    else if (k == "touchpad.natural_scroll" || k == "touchpad.natural_scrolling") config_.touchpad.natural_scroll = parse_bool(val, false);
    else if (k == "touchpad.disable_while_typing" || k == "touchpad.dwt") config_.touchpad.disable_while_typing = parse_bool(val, true);
    else if (k == "touchpad.middle_emulation") config_.touchpad.middle_emulation = parse_bool(val, false);
    else if (k == "touchpad.click_method") config_.touchpad.click_method = to_lower(val);
    else if (k == "touchpad.scroll_method") config_.touchpad.scroll_method = to_lower(val);
    else if (k == "touchpad.accel_profile") config_.touchpad.accel_profile = to_lower(val);
    else if (k == "touchpad.accel_speed") config_.touchpad.accel_speed = std::clamp(parse_float(val, 0.0f), -1.0f, 1.0f);
    else if (k == "touchpad.send_events_mode") config_.touchpad.send_events_mode = to_lower(val);
    else if (k == "touchpad.swipe_gestures" || k == "touchpad.workspace_swipe") config_.touchpad.swipe_gestures = parse_bool(val, true);
    else if (k == "touchpad.swipe_threshold" || k == "touchpad.gesture_threshold") config_.touchpad.swipe_threshold = parse_float(val, 100.0f);
    else if (k == "touchpad.swipe_continuous") config_.touchpad.swipe_continuous = parse_bool(val, false);
    else if (k == "touchpad.edge_swipes") config_.touchpad.edge_swipes = parse_bool(val, false);
    else if (k == "touchpad.edge_left_brightness") config_.touchpad.edge_left_brightness = parse_bool(val, true);
    else if (k == "touchpad.edge_right_volume") config_.touchpad.edge_right_volume = parse_bool(val, true);
    else if (k == "touchpad.edge_width" || k == "touchpad.edge_width_ratio") config_.touchpad.edge_width = parse_float(val, 0.08f);
    else if (k == "touchpad.edge_sensitivity") config_.touchpad.edge_sensitivity = parse_float(val, 1.0f);
    else if (k == "touchpad.edge_step" || k == "touchpad.edge_step_granularity") config_.touchpad.edge_step = parse_float(val, 2.0f);

    // Audio
    else if (k == "audio.enabled") config_.audio.enabled = parse_bool(val, true);
    else if (k == "audio.step_percent" || k == "audio.step") config_.audio.step_percent = parse_float(val, 5.0f);
    else if (k == "audio.max_volume_percent" || k == "audio.max_volume") config_.audio.max_volume = parse_float(val, 100.0f);
    else if (k == "audio.allow_boost") config_.audio.allow_boost = parse_bool(val, false);
    else if (k == "audio.unmute_on_volume_change" || k == "audio.unmute_on_change") config_.audio.unmute_on_change = parse_bool(val, true);
    else if (k == "audio.backend") config_.audio.backend = to_lower(val);
    else if (k == "audio.sink" || k == "audio.default_sink") config_.audio.sink = val;
    else if (k == "audio.source" || k == "audio.default_source") config_.audio.source = val;

    // Brightness
    else if (k == "brightness.enabled") config_.brightness.enabled = parse_bool(val, true);
    else if (k == "brightness.step_percent" || k == "brightness.step") config_.brightness.step_percent = parse_float(val, 5.0f);
    else if (k == "brightness.min_brightness_percent" || k == "brightness.min_brightness") config_.brightness.min_brightness = parse_float(val, 5.0f);
    else if (k == "brightness.gamma_fallback") config_.brightness.gamma_fallback = parse_bool(val, true);
    else if (k == "brightness.backend") config_.brightness.backend = to_lower(val);
    else if (k == "brightness.device" || k == "brightness.backlight_device") config_.brightness.device = val;

    // Border & Shadows
    else if (k == "border.enabled") config_.border.enabled = parse_bool(val, true);
    else if (k == "border.style") config_.border.style = to_lower(val);
    else if (k == "border.pixel_scale") config_.border.pixel_scale = parse_float(val, 3.0f);
    else if (k == "border.thickness" || k == "border.borderpx") config_.border.thickness = parse_int(val, 1);
    else if (k == "border.top_thickness" || k == "border.titlebar_height") config_.border.top_thickness = parse_int(val, 0);
    else if (k == "border.corner_radius" || k == "border.border_radius" || k == "border.radius") config_.border.border_radius = parse_int(val, 15);
    else if (k == "border.no_radius_when_single" || k == "border.no_rounding_when_single") config_.border.no_radius_when_single = parse_bool(val, false);
    else if (k == "border.no_border_when_single") config_.border.no_border_when_single = parse_bool(val, false);
    else if (k == "border.squircle_power" || k == "border.rounding_power") config_.border.squircle_power = parse_float(val, 2.0f);
    else if (k == "border.shadows") config_.border.shadows = parse_bool(val, true);
    else if (k == "border.shadow_only_floating") config_.border.shadow_only_floating = parse_bool(val, false);
    else if (k == "border.layer_shadows") config_.border.layer_shadows = parse_bool(val, false);
    else if (k == "border.shadows_size") config_.border.shadows_size = parse_int(val, 16);
    else if (k == "border.shadows_blur") config_.border.shadows_blur = parse_float(val, 18.0f);
    else if (k == "border.shadows_position_x") config_.border.shadows_position_x = parse_int(val, 0);
    else if (k == "border.shadows_position_y") config_.border.shadows_position_y = parse_int(val, 4);
    else if (k == "border.active_color" || k == "border.focuscolor") config_.border.active_color = val;
    else if (k == "border.inactive_color" || k == "border.bordercolor") config_.border.inactive_color = val;
    else if (k == "border.accent_color") config_.border.accent_color = val;
    else if (k == "border.shadows_color" || k == "border.shadowscolor") config_.border.shadows_color = val;
    else if (k == "border.scratchpad_color" || k == "border.scratchpadcolor") config_.border.scratchpad_color = val;
    else if (k == "border.global_color" || k == "border.globalcolor") config_.border.global_color = val;
    else if (k == "border.overlay_color" || k == "border.overlaycolor") config_.border.overlay_color = val;
    else if (k == "border.urgent_color" || k == "border.urgentcolor") config_.border.urgent_color = val;
    else if (k == "border.maximize_screen_color" || k == "border.maximizescreencolor") config_.border.maximize_screen_color = val;
    else if (k == "border.drop_color" || k == "border.dropcolor") config_.border.drop_color = val;
    else if (k == "border.custom_shader" || k == "border.shader") config_.border.custom_shader = val;

    // Blur
    else if (k == "blur.enabled") config_.blur.enabled = parse_bool(val, true);
    else if (k == "blur.blur_layer") config_.blur.blur_layer = parse_bool(val, true);
    else if (k == "blur.blur_optimized") config_.blur.blur_optimized = parse_bool(val, true);
    else if (k == "blur.radius") config_.blur.radius = parse_float(val, 3.0f);
    else if (k == "blur.passes") config_.blur.passes = parse_int(val, 2);
    else if (k == "blur.brightness") config_.blur.brightness = parse_float(val, 1.0f);
    else if (k == "blur.contrast") config_.blur.contrast = parse_float(val, 1.0f);
    else if (k == "blur.noise") config_.blur.noise = parse_float(val, 0.02f);
    else if (k == "blur.vibrancy") config_.blur.vibrancy = parse_float(val, 0.0f);
    else if (k == "blur.fp16_backdrop" || k == "blur.fp16") config_.blur.fp16_backdrop = parse_bool(val, false);
    else if (k == "blur.material" || k == "blur.style") config_.blur.material = to_lower(val);

    // Window
    else if (k == "window.animations") config_.window.animations = parse_bool(val, true);
    else if (k == "window.default_layout") config_.window.default_layout = to_lower(val);
    else if (k == "window.edge_snap" || k == "window.enable_edge_snap") config_.window.edge_snap = parse_bool(val, true);
    else if (k == "window.enable_floating_snap") config_.window.enable_floating_snap = parse_bool(val, true);
    else if (k == "window.snap_distance") config_.window.snap_distance = parse_int(val, 20);
    else if (k == "window.edge_snap_threshold") config_.window.edge_snap_threshold = parse_int(val, 16);
    else if (k == "window.edge_snap_corner_size") config_.window.edge_snap_corner_size = parse_int(val, 60);
    else if (k == "window.edge_snap_preview_alpha") config_.window.edge_snap_preview_alpha = parse_float(val, 0.25f);
    else if (k == "window.taskbar_preview_width") config_.window.taskbar_preview_width = parse_int(val, 260);
    else if (k == "window.taskbar_preview_height") config_.window.taskbar_preview_height = parse_int(val, 160);
    else if (k == "window.taskbar_preview_delay_ms") config_.window.taskbar_preview_delay_ms = parse_int(val, 200);
    else if (k == "window.drag_tile_to_tile") config_.window.drag_tile_to_tile = parse_bool(val, true);
    else if (k == "window.drag_tile_small") config_.window.drag_tile_small = parse_bool(val, true);
    else if (k == "window.drag_corner") config_.window.drag_corner = parse_int(val, 0);
    else if (k == "window.gaps_enabled" || k == "window.enable_gaps") config_.window.enable_gaps = parse_bool(val, true);
    else if (k == "window.smart_gaps" || k == "window.smartgaps") config_.window.smartgaps = parse_bool(val, false);
    else if (k == "window.gap_outer_left") config_.window.gap_outer_left = parse_int(val, 10);
    else if (k == "window.gap_outer_right") config_.window.gap_outer_right = parse_int(val, 10);
    else if (k == "window.gap_outer_top") config_.window.gap_outer_top = parse_int(val, 40);
    else if (k == "window.gap_outer_bottom") config_.window.gap_outer_bottom = parse_int(val, 50);
    else if (k == "window.gap_inner_h" || k == "window.gappih") config_.window.gappih = parse_int(val, 5);
    else if (k == "window.gap_inner_v" || k == "window.gappiv") config_.window.gappiv = parse_int(val, 5);
    else if (k == "window.new_is_master") config_.window.new_is_master = parse_bool(val, true);
    else if (k == "window.default_nmaster") config_.window.default_nmaster = parse_int(val, 1);
    else if (k == "window.default_mfact") config_.window.default_mfact = parse_float(val, 0.55f);
    else if (k == "window.dwindle_vsplit") config_.window.dwindle_vsplit = parse_int(val, 0);
    else if (k == "window.dwindle_hsplit") config_.window.dwindle_hsplit = parse_int(val, 0);
    else if (k == "window.dwindle_smart_split") config_.window.dwindle_smart_split = parse_bool(val, true);
    else if (k == "window.dwindle_preserve_split") config_.window.dwindle_preserve_split = parse_bool(val, true);
    else if (k == "window.dwindle_smart_resize") config_.window.dwindle_smart_resize = parse_bool(val, true);
    else if (k == "window.dwindle_drop_simple_split") config_.window.dwindle_drop_simple_split = parse_bool(val, false);
    else if (k == "window.dwindle_split_ratio") config_.window.dwindle_split_ratio = parse_float(val, 0.5f);
    else if (k == "window.circle_layout") config_.window.circle_layout = val;
    else if (k == "window.scroller_structs") config_.window.scroller_structs = parse_int(val, 20);
    else if (k == "window.scroller_default_proportion") config_.window.scroller_default_proportion = parse_float(val, 0.5f);
    else if (k == "window.scroller_default_proportion_single") config_.window.scroller_default_proportion_single = parse_float(val, 1.0f);
    else if (k == "window.scroller_ignore_proportion_single") config_.window.scroller_ignore_proportion_single = parse_bool(val, false);
    else if (k == "window.scroller_focus_center") config_.window.scroller_focus_center = parse_bool(val, false);
    else if (k == "window.scroller_prefer_center") config_.window.scroller_prefer_center = parse_bool(val, false);
    else if (k == "window.scroller_prefer_overspread") config_.window.scroller_prefer_overspread = parse_bool(val, true);
    else if (k == "window.scroller_proportion_preset") config_.window.scroller_proportion_preset = val;
    else if (k == "window.focused_opacity") config_.window.focused_opacity = parse_float(val, 1.0f);
    else if (k == "window.unfocused_opacity") config_.window.unfocused_opacity = parse_float(val, 1.0f);
    else if (k == "window.overview_gappi" || k == "window.overviewgappi") config_.window.overview_gappi = parse_int(val, 8);
    else if (k == "window.overview_gappo" || k == "window.overviewgappo") config_.window.overview_gappo = parse_int(val, 24);
    else if (k == "window.ov_tab_mode") config_.window.ov_tab_mode = parse_bool(val, false);
    else if (k == "window.enable_hotarea") config_.window.enable_hotarea = parse_bool(val, true);
    else if (k == "window.hotarea_corner") config_.window.hotarea_corner = parse_int(val, 2);
    else if (k == "window.hotarea_size") config_.window.hotarea_size = parse_int(val, 10);
    else if (k == "window.scratchpad_width_ratio") config_.window.scratchpad_width_ratio = parse_float(val, 0.8f);
    else if (k == "window.scratchpad_height_ratio") config_.window.scratchpad_height_ratio = parse_float(val, 0.8f);
    else if (k == "window.single_scratchpad") config_.window.single_scratchpad = parse_bool(val, true);
    else if (k == "window.scratchpad_cross_monitor") config_.window.scratchpad_cross_monitor = parse_bool(val, true);
    else if (k == "window.anim_open_ms" || k == "window.open_ms" || k == "window.animation_duration_open") config_.window.anim_open_ms = parse_int(val, 220);
    else if (k == "window.anim_close_ms" || k == "window.close_ms" || k == "window.animation_duration_close") config_.window.anim_close_ms = parse_int(val, 180);
    else if (k == "window.anim_morph_ms" || k == "window.morph_ms" || k == "window.animation_duration_morph") config_.window.anim_morph_ms = parse_int(val, 200);
    else if (k == "window.animation_duration_focus") config_.window.animation_duration_focus = parse_int(val, 150);
    else if (k == "window.animation_fade_in") config_.window.animation_fade_in = parse_bool(val, true);
    else if (k == "window.animation_fade_out") config_.window.animation_fade_out = parse_bool(val, true);
    else if (k == "window.fadein_begin_opacity") config_.window.fadein_begin_opacity = parse_float(val, 0.0f);
    else if (k == "window.fadeout_begin_opacity") config_.window.fadeout_begin_opacity = parse_float(val, 1.0f);
    else if (k == "window.animation_type_open") config_.window.animation_type_open = to_lower(val);
    else if (k == "window.animation_type_close") config_.window.animation_type_close = to_lower(val);

    // Focus
    else if (k == "focus.sloppy_focus" || k == "focus.sloppyfocus") {
        bool v = parse_bool(val, false);
        config_.focus.sloppy_focus = v;
        config_.sloppyfocus = v;
    }
    else if (k == "focus.warp_cursor" || k == "focus.warpcursor") config_.focus.warp_cursor = parse_bool(val, false);
    else if (k == "focus.drag_warp_cursor") config_.focus.drag_warp_cursor = parse_bool(val, false);
    else if (k == "focus.focus_cross_monitor") config_.focus.focus_cross_monitor = parse_bool(val, true);
    else if (k == "focus.exchange_cross_monitor") config_.focus.exchange_cross_monitor = parse_bool(val, true);
    else if (k == "focus.focus_cross_tag") config_.focus.focus_cross_tag = parse_bool(val, false);
    else if (k == "focus.view_current_to_back") config_.focus.view_current_to_back = parse_bool(val, true);
    else if (k == "focus.edge_scroller_pointer_focus") config_.focus.edge_scroller_pointer_focus = parse_bool(val, false);
    else if (k == "focus.focus_on_activate") config_.focus.focus_on_activate = parse_bool(val, true);
    else if (k == "focus.axis_bind_apply_timeout_ms" || k == "focus.axis_bind_apply_timeout") config_.focus.axis_bind_apply_timeout_ms = parse_int(val, 100);

    // Effects
    else if (k == "effects.workspace_transition") config_.effects.workspace_transition = to_lower(val);
    else if (k == "effects.workspace_transition_ms" || k == "effects.workspace_cube_ms" || k == "effects.cube_ms") config_.effects.workspace_transition_ms = parse_int(val, 420);
    else if (k == "effects.workspace_cube_zoom" || k == "effects.cube_zoom") config_.effects.workspace_cube_zoom = parse_float(val, 1.15f);
    else if (k == "effects.workspace_cube_tilt" || k == "effects.cube_tilt" || k == "effects.workspace_cube_tilt_deg") config_.effects.workspace_cube_tilt = parse_float(val, 5.5f);
    else if (k == "effects.workspace_cube_deform" || k == "effects.cube_deform") config_.effects.workspace_cube_deform = parse_float(val, 0.0f);
    else if (k == "effects.workspace_cube_shading" || k == "effects.cube_shading") config_.effects.workspace_cube_shading = parse_float(val, 0.48f);
    else if (k == "effects.window_shader_enabled") config_.effects.window_shader_enabled = parse_bool(val, false);
    else if (k == "effects.window_shader") config_.effects.window_shader = val;
    else if (k == "effects.screen_shader_enabled") config_.effects.screen_shader_enabled = parse_bool(val, false);
    else if (k == "effects.screen_shader") config_.effects.screen_shader = val;
    else if (k == "effects.open_shader_enabled") config_.effects.open_shader_enabled = parse_bool(val, false);
    else if (k == "effects.open_shader") config_.effects.open_shader = val;
    else if (k == "effects.close_shader_enabled") config_.effects.close_shader_enabled = parse_bool(val, false);
    else if (k == "effects.close_shader") config_.effects.close_shader = val;

    // Display
    else if (k == "display.width") config_.display.width = parse_int(val, 1920);
    else if (k == "display.height") config_.display.height = parse_int(val, 1080);
    else if (k == "display.scale") config_.display.scale = parse_float(val, 1.0f);
    else if (k == "display.wallpaper" || k == "display.wallpaper_path" || k == "wallpaper.path") config_.display.wallpaper = val;
    else if (k == "display.wallpaper_mode" || k == "wallpaper.mode") config_.display.wallpaper_mode = to_lower(val);

    // General
    else if (k == "general.autostart_shell" || k == "autostart.autostart_shell") config_.autostart_shell = parse_bool(val, true);
}

bool AsgardConfigService::sync_from_compositor_locked() {
    std::string info_resp;
    if (send_request_locked("{\"cmd\":\"info\"}", info_resp)) {
        std::string cfg_path;
        if (extract_json_string_field(info_resp, "config_path", cfg_path)) {
            config_file_ = std::move(cfg_path);
        }
    }

    std::string resp;
    if (!send_request_locked("{\"cmd\":\"get\"}", resp)) {
        return false;
    }

    std::unordered_map<std::string, std::string> props;
    if (!extract_properties_map(resp, props)) {
        return false;
    }

    config_ = AsgardConfig{};
    for (const auto& [k, v] : props) {
        apply_local_property_locked(k, v);
    }
    return true;
}

bool AsgardConfigService::init() {
    if (initialized_.exchange(true)) return true;

    std::lock_guard<std::mutex> lock(mutex_);
    resolve_socket_path_locked();
    if (sync_from_compositor_locked()) {
        std::cout << "[+] [AsgardConfigService] Connected live to Niflheim ControlSocket: "
                  << socket_path_ << "\n";
    } else {
        std::cerr << "[!] [AsgardConfigService] Niflheim ControlSocket unavailable at "
                  << socket_path_ << " (will retry on write/reload)\n";
    }
    return true;
}

void AsgardConfigService::shutdown() {
    initialized_.store(false);
}

bool AsgardConfigService::reload() {
    std::lock_guard<std::mutex> lock(mutex_);
    return sync_from_compositor_locked();
}

AsgardConfig AsgardConfigService::get() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return config_;
}

std::string AsgardConfigService::config_path() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return config_file_;
}

std::string AsgardConfigService::socket_path() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return socket_path_;
}

bool AsgardConfigService::is_connected() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return connected_;
}

bool AsgardConfigService::exists() const {
    std::lock_guard<std::mutex> lock(mutex_);
    if (connected_) return true;
    std::error_code ec;
    return !socket_path_.empty() && std::filesystem::exists(socket_path_, ec);
}

bool AsgardConfigService::set_keys(const std::string& section,
                                   const std::vector<std::pair<std::string, std::string>>& updates) {
    if (updates.empty()) return true;

    std::lock_guard<std::mutex> lock(mutex_);
    std::string resp;
    bool ok = false;

    if (updates.size() == 1) {
        const std::string full_key = canonical_socket_key(section, updates[0].first);
        const std::string req = "{\"cmd\":\"set\",\"key\":\"" + json_escape(full_key) +
                                "\",\"value\":\"" + json_escape(updates[0].second) +
                                "\",\"save\":true}";
        ok = send_request_locked(req, resp);
        if (ok) {
            std::string canonical_val;
            if (extract_json_string_field(resp, "value", canonical_val)) {
                apply_local_property_locked(full_key, canonical_val);
            } else {
                apply_local_property_locked(full_key, updates[0].second);
            }
        }
        return ok;
    }

    std::ostringstream ss;
    ss << "{\"cmd\":\"set_batch\",\"save\":true,\"items\":{";
    for (size_t i = 0; i < updates.size(); ++i) {
        if (i > 0) ss << ",";
        const std::string full_key = canonical_socket_key(section, updates[i].first);
        ss << "\"" << json_escape(full_key) << "\":\"" << json_escape(updates[i].second) << "\"";
    }
    ss << "}}";

    ok = send_request_locked(ss.str(), resp);
    if (ok) {
        for (const auto& [k, v] : updates) {
            apply_local_property_locked(canonical_socket_key(section, k), v);
        }
    }
    return ok;
}

bool AsgardConfigService::set_key(const std::string& section, const std::string& key, const std::string& value) {
    return set_keys(section, {{key, value}});
}

std::vector<std::string> AsgardConfigService::list_collection(const std::string& collection) {
    std::lock_guard<std::mutex> lock(mutex_);
    const std::string req = "{\"cmd\":\"list_collection\",\"collection\":\"" + json_escape(collection) + "\"}";
    std::string resp;
    std::vector<std::string> items;
    if (send_request_locked(req, resp)) {
        extract_items_array(resp, items);
    }
    return items;
}

bool AsgardConfigService::add_collection_item(const std::string& collection, const std::string& value) {
    std::lock_guard<std::mutex> lock(mutex_);
    const std::string req = "{\"cmd\":\"add\",\"collection\":\"" + json_escape(collection) +
                            "\",\"value\":\"" + json_escape(value) + "\",\"save\":true}";
    std::string resp;
    return send_request_locked(req, resp);
}

bool AsgardConfigService::remove_collection_item(const std::string& collection, int index) {
    std::lock_guard<std::mutex> lock(mutex_);
    const std::string req = "{\"cmd\":\"remove\",\"collection\":\"" + json_escape(collection) +
                            "\",\"index\":" + std::to_string(index) + ",\"save\":true}";
    std::string resp;
    return send_request_locked(req, resp);
}

bool AsgardConfigService::clear_collection(const std::string& collection) {
    std::lock_guard<std::mutex> lock(mutex_);
    const std::string req = "{\"cmd\":\"clear\",\"collection\":\"" + json_escape(collection) +
                            "\",\"save\":true}";
    std::string resp;
    return send_request_locked(req, resp);
}

bool AsgardConfigService::dispatch(const std::string& action, const std::string& arg) {
    std::lock_guard<std::mutex> lock(mutex_);
    std::string req = "{\"cmd\":\"dispatch\",\"action\":\"" + json_escape(action) +
                      "\",\"arg\":\"" + json_escape(arg) + "\"}";
    std::string resp;
    return send_request_locked(req, resp);
}

bool AsgardConfigService::save_now() {
    std::lock_guard<std::mutex> lock(mutex_);
    std::string resp;
    return send_request_locked("{\"cmd\":\"save\"}", resp);
}

bool AsgardConfigService::set_bool(const std::string& section, const std::string& key, bool value) {
    return set_key(section, key, value ? "true" : "false");
}

bool AsgardConfigService::set_int(const std::string& section, const std::string& key, int value) {
    return set_key(section, key, std::to_string(value));
}

bool AsgardConfigService::set_float(const std::string& section, const std::string& key, float value, int decimals) {
    char fmt[16];
    std::snprintf(fmt, sizeof(fmt), "%%.%df", std::clamp(decimals, 0, 4));
    char buf[32];
    std::snprintf(buf, sizeof(buf), fmt, static_cast<double>(value));
    return set_key(section, key, buf);
}

} // namespace settings::services
