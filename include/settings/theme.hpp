#pragma once
/// @file theme.hpp
/// @brief Sovereign Dark Glassmorphism, Retro, & Live Monet Dynamic Theme Engine for Obsidian Settings.
/// Reads live theme states exported by Obsidian Shell (~/.config/obsidian/theme_state.conf)
/// and provides smooth transitions with Palette::lerp.

#include "nisaba/color/color.hpp"
#include "nisaba/math/rect.hpp"
#include <algorithm>
#include <cmath>
#include <string>
#include <string_view>
#include <fstream>
#include <unordered_map>
#include <filesystem>
#include <cstdlib>

namespace settings {

namespace detail {

inline void rgb_to_hsl(uint8_t r8, uint8_t g8, uint8_t b8, float& h_deg, float& s, float& l) noexcept {
    float r = static_cast<float>(r8) / 255.0f;
    float g = static_cast<float>(g8) / 255.0f;
    float b = static_cast<float>(b8) / 255.0f;
    float mx = std::max({r, g, b});
    float mn = std::min({r, g, b});
    l = (mx + mn) * 0.5f;
    float d = mx - mn;
    if (d <= 0.0001f) {
        h_deg = 0.0f;
        s = 0.0f;
        return;
    }
    s = (l > 0.5f) ? (d / (2.0f - mx - mn)) : (d / (mx + mn));
    float h = 0.0f;
    if (mx == r) {
        h = std::fmod((g - b) / d, 6.0f);
        if (h < 0.0f) h += 6.0f;
    } else if (mx == g) {
        h = (b - r) / d + 2.0f;
    } else {
        h = (r - g) / d + 4.0f;
    }
    h_deg = h * 60.0f;
}

inline nisaba::Color hsl_to_color(float h_deg, float s, float l, uint8_t a8) noexcept {
    h_deg = std::fmod(h_deg, 360.0f);
    if (h_deg < 0.0f) h_deg += 360.0f;
    s = std::clamp(s, 0.0f, 1.0f);
    l = std::clamp(l, 0.0f, 1.0f);

    float c = (1.0f - std::abs(2.0f * l - 1.0f)) * s;
    float hp = h_deg / 60.0f;
    float x = c * (1.0f - std::abs(std::fmod(hp, 2.0f) - 1.0f));
    float r1 = 0.0f, g1 = 0.0f, b1 = 0.0f;

    if (hp < 1.0f)      { r1 = c; g1 = x; b1 = 0.0f; }
    else if (hp < 2.0f) { r1 = x; g1 = c; b1 = 0.0f; }
    else if (hp < 3.0f) { r1 = 0.0f; g1 = c; b1 = x; }
    else if (hp < 4.0f) { r1 = 0.0f; g1 = x; b1 = c; }
    else if (hp < 5.0f) { r1 = x; g1 = 0.0f; b1 = c; }
    else                { r1 = c; g1 = 0.0f; b1 = x; }

    float m = l - c * 0.5f;
    auto to_u8 = [](float v) -> uint8_t {
        return static_cast<uint8_t>(std::clamp(v * 255.0f + 0.5f, 0.0f, 255.0f));
    };
    return nisaba::Color::from_rgba8(to_u8(r1 + m), to_u8(g1 + m), to_u8(b1 + m), a8);
}

inline nisaba::Color lerp_color(const nisaba::Color& a, const nisaba::Color& b, float t) noexcept {
    t = std::clamp(t, 0.0f, 1.0f);
    auto ca = a.to_color_u8();
    auto cb = b.to_color_u8();
    auto mix = [t](uint8_t x, uint8_t y) -> uint8_t {
        float v = static_cast<float>(x) + (static_cast<float>(y) - static_cast<float>(x)) * t;
        return static_cast<uint8_t>(std::clamp(v + 0.5f, 0.0f, 255.0f));
    };
    return nisaba::Color::from_rgba8(mix(ca.r, cb.r), mix(ca.g, cb.g), mix(ca.b, cb.b), mix(ca.a, cb.a));
}

inline std::string color_to_hex(const nisaba::Color& c) noexcept {
    auto u = c.to_color_u8();
    char buf[16];
    std::snprintf(buf, sizeof(buf), "#%02x%02x%02x%02x", u.r, u.g, u.b, u.a);
    return std::string(buf);
}

inline nisaba::Color hex_to_color(std::string_view hex, const nisaba::Color& def = nisaba::Color::WHITE) noexcept {
    if (hex.starts_with('#')) hex.remove_prefix(1);
    if (hex.length() == 8) {
        uint32_t val = 0;
        for (char ch : hex) {
            uint8_t d = 0;
            if (ch >= '0' && ch <= '9') d = ch - '0';
            else if (ch >= 'a' && ch <= 'f') d = ch - 'a' + 10;
            else if (ch >= 'A' && ch <= 'F') d = ch - 'A' + 10;
            else return def;
            val = (val << 4) | d;
        }
        return nisaba::Color::from_rgba8((val >> 24) & 0xFF, (val >> 16) & 0xFF, (val >> 8) & 0xFF, val & 0xFF);
    } else if (hex.length() == 6) {
        uint32_t val = 0;
        for (char ch : hex) {
            uint8_t d = 0;
            if (ch >= '0' && ch <= '9') d = ch - '0';
            else if (ch >= 'a' && ch <= 'f') d = ch - 'a' + 10;
            else if (ch >= 'A' && ch <= 'F') d = ch - 'A' + 10;
            else return def;
            val = (val << 4) | d;
        }
        return nisaba::Color::from_rgba8((val >> 16) & 0xFF, (val >> 8) & 0xFF, val & 0xFF, 255);
    }
    return def;
}

[[nodiscard]] inline nisaba::Color apply_surface_opacity(const nisaba::Color& base, float opacity) noexcept {
    float op = std::clamp(opacity, 0.0f, 1.0f);
    auto u = base.to_color_u8();
    return nisaba::Color::from_rgba8(
        u.r, u.g, u.b,
        static_cast<uint8_t>(std::clamp(op * 255.0f + 0.5f, 0.0f, 255.0f)));
}

[[nodiscard]] inline nisaba::Color scale_rim_with_opacity(const nisaba::Color& rim,
                                                          float opacity,
                                                          float reference_opacity = 0.30f) noexcept {
    float op = std::clamp(opacity, 0.0f, 1.0f);
    float s = std::clamp(op / std::max(0.01f, reference_opacity), 0.0f, 1.0f);
    auto u = rim.to_color_u8();
    return nisaba::Color::from_rgba8(
        u.r, u.g, u.b,
        static_cast<uint8_t>(std::clamp(static_cast<float>(u.a) * s + 0.5f, 0.0f, 255.0f)));
}

[[nodiscard]] inline nisaba::Color island_window_surface(const nisaba::Color& glass_body,
                                                         float opacity) noexcept {
    return apply_surface_opacity(glass_body, opacity);
}

} // namespace detail

struct Palette {
    // VAXP Dark Mode defaults (exact tokens from vaxp-ui Theme::dark)
    nisaba::Color ink{nisaba::Color::from_rgba8(255, 255, 255, 255)};          // #FFFFFF
    nisaba::Color faint{nisaba::Color::from_rgba8(136, 136, 136, 255)};        // #888888
    nisaba::Color muted{nisaba::Color::from_rgba8(116, 116, 122, 255)};

    nisaba::Color cyan{nisaba::Color::from_rgba8(51, 133, 255, 255)};          // #3385FF
    nisaba::Color mint{nisaba::Color::from_rgba8(51, 133, 255, 255)};          // #3385FF
    nisaba::Color mint_glow{nisaba::Color::from_rgba8(90, 158, 255, 255)};     // #5A9EFF
    nisaba::Color on_mint{nisaba::Color::from_rgba8(255, 255, 255, 255)};      // #FFFFFF

    // VAXP Dark Canvas & Card Surfaces
    nisaba::Color win_bg{nisaba::Color::from_rgba8(28, 28, 29, 255)};          // #1C1C1D
    nisaba::Color sidebar_bg{nisaba::Color::from_rgba8(42, 42, 44, 255)};      // #2A2A2C (lighter 1.5x)
    nisaba::Color glass_card{nisaba::Color::from_rgba8(44, 44, 45, 255)};      // #2C2C2D
    nisaba::Color glass_card_hover{nisaba::Color::from_rgba8(60, 60, 61, 255)};// #3C3C3D
    nisaba::Color active_tab{nisaba::Color::from_rgba8(255, 255, 255, 26)};    // Text @ 10%

    // Borders & Specular
    nisaba::Color rim{nisaba::Color::from_rgba8(255, 255, 255, 30)};           // HeaderSeparator @ 12%
    nisaba::Color rim_bright{nisaba::Color::from_rgba8(255, 255, 255, 110)};
    nisaba::Color separator{nisaba::Color::from_rgba8(136, 136, 136, 77)};     // disabledText @ 30%

    // State Colors
    nisaba::Color switch_off{nisaba::Color::from_rgba8(255, 255, 255, 51)};    // Text @ 20%
    nisaba::Color alert{nisaba::Color::from_rgba8(255, 69, 58, 255)};          // #FF453A
    nisaba::Color success{nisaba::Color::from_rgba8(46, 195, 71, 255)};        // #2EC347

    /// Official VAXP Dark Mode Theme (`Theme::dark()`)
    static constexpr Palette dark() noexcept {
        Palette p;
        p.ink = nisaba::Color::from_rgba8(255, 255, 255, 255);                 // #FFFFFF
        p.faint = nisaba::Color::from_rgba8(136, 136, 136, 255);               // #888888
        p.muted = nisaba::Color::from_rgba8(116, 116, 122, 255);

        p.cyan = nisaba::Color::from_rgba8(51, 133, 255, 255);                 // #3385FF
        p.mint = nisaba::Color::from_rgba8(51, 133, 255, 255);                 // #3385FF
        p.mint_glow = nisaba::Color::from_rgba8(90, 158, 255, 255);            // #5A9EFF
        p.on_mint = nisaba::Color::from_rgba8(255, 255, 255, 255);             // #FFFFFF

        p.win_bg = nisaba::Color::from_rgba8(28, 28, 29, 255);                 // #1C1C1D
        p.sidebar_bg = nisaba::Color::from_rgba8(42, 42, 44, 255);             // #2A2A2C
        p.glass_card = nisaba::Color::from_rgba8(44, 44, 45, 255);             // #2C2C2D
        p.glass_card_hover = nisaba::Color::from_rgba8(60, 60, 61, 255);       // #3C3C3D
        p.active_tab = nisaba::Color::from_rgba8(255, 255, 255, 26);           // Text @ 10%

        p.rim = nisaba::Color::from_rgba8(255, 255, 255, 30);
        p.rim_bright = nisaba::Color::from_rgba8(255, 255, 255, 110);
        p.separator = nisaba::Color::from_rgba8(136, 136, 136, 77);            // disabledText @ 30%

        p.switch_off = nisaba::Color::from_rgba8(255, 255, 255, 51);           // Text @ 20%
        p.alert = nisaba::Color::from_rgba8(255, 69, 58, 255);                 // #FF453A
        p.success = nisaba::Color::from_rgba8(46, 195, 71, 255);               // #2EC347
        return p;
    }

    /// Official VAXP Light Mode Theme (`Theme::light()`)
    static constexpr Palette light() noexcept {
        Palette p;
        p.ink = nisaba::Color::from_rgba8(50, 50, 56, 255);                    // #323238
        p.faint = nisaba::Color::from_rgba8(100, 100, 110, 255);               // #64646E
        p.muted = nisaba::Color::from_rgba8(134, 134, 144, 255);

        p.cyan = nisaba::Color::from_rgba8(51, 133, 255, 255);                 // #3385FF
        p.mint = nisaba::Color::from_rgba8(51, 133, 255, 255);                 // #3385FF
        p.mint_glow = nisaba::Color::from_rgba8(51, 133, 255, 255);            // #3385FF
        p.on_mint = nisaba::Color::from_rgba8(255, 255, 255, 255);             // #FFFFFF

        p.win_bg = nisaba::Color::from_rgba8(245, 246, 250, 255);              // #F5F6FA
        p.sidebar_bg = nisaba::Color::from_rgba8(236, 237, 242, 255);          // #ECEDF2 (darker 1.05x)
        p.glass_card = nisaba::Color::from_rgba8(255, 255, 255, 255);          // #FFFFFF
        p.glass_card_hover = nisaba::Color::from_rgba8(242, 244, 245, 255);    // #F2F4F5
        p.active_tab = nisaba::Color::from_rgba8(50, 50, 56, 23);              // Text @ ~9%

        p.rim = nisaba::Color::from_rgba8(50, 50, 56, 20);                     // HeaderSeparator @ 8%
        p.rim_bright = nisaba::Color::from_rgba8(51, 133, 255, 110);
        p.separator = nisaba::Color::from_rgba8(100, 100, 110, 26);            // disabledText @ 10%

        p.switch_off = nisaba::Color::from_rgba8(50, 50, 56, 51);              // Text @ 20%
        p.alert = nisaba::Color::from_rgba8(217, 45, 32, 255);                 // #D92D20
        p.success = nisaba::Color::from_rgba8(46, 195, 71, 255);               // #2EC347
        return p;
    }

    static constexpr Palette glass() noexcept { return dark(); }
    static constexpr Palette retro() noexcept { return light(); }

    static Palette live(const nisaba::Color& seed) noexcept {
        auto cu8 = seed.to_color_u8();
        float h = 190.0f, s = 0.0f, l = 0.5f;
        detail::rgb_to_hsl(cu8.r, cu8.g, cu8.b, h, s, l);

        bool is_achromatic = (s < 0.07f);
        float accent_h = is_achromatic ? 205.0f : h;
        float sec_h    = is_achromatic ? 215.0f : std::fmod(h + 15.0f, 360.0f);
        float glow_h   = is_achromatic ? 198.0f : std::fmod(h + 352.0f, 360.0f);

        float accent_s = is_achromatic ? 0.24f : std::clamp(s * 1.18f, 0.72f, 0.92f);
        float sec_s    = is_achromatic ? 0.20f : std::clamp(s * 1.08f, 0.65f, 0.86f);
        float surf_s   = is_achromatic ? 0.06f : std::clamp(s * 0.48f, 0.24f, 0.45f);

        Palette p;
        p.ink          = detail::hsl_to_color(accent_h, is_achromatic ? 0.04f : 0.16f, 0.96f, 255);
        p.faint        = detail::hsl_to_color(accent_h, is_achromatic ? 0.06f : 0.20f, 0.72f, 255);
        p.muted        = detail::hsl_to_color(accent_h, is_achromatic ? 0.08f : 0.22f, 0.52f, 255);

        p.cyan         = detail::hsl_to_color(accent_h, accent_s, 0.64f, 255);
        p.mint         = detail::hsl_to_color(sec_h,    sec_s,    0.68f, 255);
        p.mint_glow    = detail::hsl_to_color(glow_h,   std::min(0.95f, accent_s * 1.06f), 0.66f, 255);
        p.on_mint      = detail::hsl_to_color(accent_h, 0.42f, 0.08f, 255);

        p.win_bg       = detail::hsl_to_color(accent_h, surf_s, 0.045f, 248);
        p.sidebar_bg   = detail::hsl_to_color(accent_h, surf_s, 0.065f, 230);
        p.glass_card   = detail::hsl_to_color(accent_h, surf_s, 0.09f, 180);
        p.glass_card_hover = detail::hsl_to_color(accent_h, surf_s, 0.13f, 210);
        p.active_tab   = detail::hsl_to_color(accent_h, surf_s * 1.4f, 0.16f, 230);

        p.rim          = detail::hsl_to_color(accent_h, std::min(0.75f, sec_s), 0.65f, 40);
        p.rim_bright   = detail::hsl_to_color(accent_h, std::min(0.78f, accent_s), 0.76f, 110);
        p.separator    = detail::hsl_to_color(accent_h, sec_s, 0.65f, 20);

        p.switch_off   = detail::hsl_to_color(accent_h, 0.12f, 0.38f, 255);
        p.alert        = nisaba::Color::from_rgba8(239, 68, 68, 255);
        p.success      = p.mint;
        return p;
    }

    static Palette lerp(const Palette& a, const Palette& b, float t) noexcept {
        Palette p;
        p.ink          = detail::lerp_color(a.ink,          b.ink,          t);
        p.faint        = detail::lerp_color(a.faint,        b.faint,        t);
        p.muted        = detail::lerp_color(a.muted,        b.muted,        t);
        p.cyan         = detail::lerp_color(a.cyan,         b.cyan,         t);
        p.mint         = detail::lerp_color(a.mint,         b.mint,         t);
        p.mint_glow    = detail::lerp_color(a.mint_glow,    b.mint_glow,    t);
        p.on_mint      = detail::lerp_color(a.on_mint,      b.on_mint,      t);
        p.win_bg       = detail::lerp_color(a.win_bg,       b.win_bg,       t);
        p.sidebar_bg   = detail::lerp_color(a.sidebar_bg,   b.sidebar_bg,   t);
        p.glass_card   = detail::lerp_color(a.glass_card,   b.glass_card,   t);
        p.glass_card_hover = detail::lerp_color(a.glass_card_hover, b.glass_card_hover, t);
        p.active_tab   = detail::lerp_color(a.active_tab,   b.active_tab,   t);
        p.rim          = detail::lerp_color(a.rim,          b.rim,          t);
        p.rim_bright   = detail::lerp_color(a.rim_bright,   b.rim_bright,   t);
        p.separator    = detail::lerp_color(a.separator,    b.separator,    t);
        p.switch_off   = detail::lerp_color(a.switch_off,   b.switch_off,   t);
        p.alert        = detail::lerp_color(a.alert,        b.alert,        t);
        p.success      = detail::lerp_color(a.success,      b.success,      t);
        return p;
    }

    static constexpr Palette stock() noexcept {
        return glass();
    }
};

struct UnitScale {
    float u = 1.0f;
    float screen_w = 1020.0f;
    float screen_h = 680.0f;

    static UnitScale compute(float width, float height, float dpi_scale = 1.0f) noexcept {
        UnitScale s;
        s.screen_w = width;
        s.screen_h = height;
        s.u = std::clamp(dpi_scale, 0.5f, 3.0f);
        return s;
    }
};

inline bool rect_contains(const nisaba::Rect& r, float px, float py) noexcept {
    return px >= r.left() && px <= r.right() && py >= r.top() && py <= r.bottom();
}

inline std::string get_theme_state_file_path() {
    const char* xdg_config = std::getenv("XDG_CONFIG_HOME");
    std::string base;
    if (xdg_config && xdg_config[0] != '\0') {
        base = xdg_config;
    } else {
        const char* home = std::getenv("HOME");
        base = (home && home[0] != '\0') ? (std::string(home) + "/.config") : "/tmp";
    }
    return base + "/obsidian/theme_state.conf";
}

inline bool load_theme_state(const std::string& filepath, Palette& out_pal, std::string& out_mode, nisaba::Color& out_seed) {
    std::ifstream in(filepath);
    if (!in.is_open()) return false;

    std::string line;
    std::string current_sec;
    std::string mode = "dark";
    nisaba::Color seed = nisaba::Color::from_rgba8(80, 227, 194, 255);

    std::unordered_map<std::string, std::string> colors;

    while (std::getline(in, line)) {
        auto start = line.find_first_not_of(" \t\r\n");
        if (start == std::string::npos) continue;
        auto end = line.find_last_not_of(" \t\r\n");
        std::string s = line.substr(start, end - start + 1);
        if (s.empty() || s[0] == '#' || s[0] == ';') continue;

        if (s.front() == '[' && s.back() == ']') {
            current_sec = s.substr(1, s.length() - 2);
            std::transform(current_sec.begin(), current_sec.end(), current_sec.begin(), ::tolower);
            continue;
        }

        auto eq = s.find('=');
        if (eq == std::string::npos) continue;
        std::string k = s.substr(0, eq);
        std::string v = s.substr(eq + 1);

        auto k_start = k.find_first_not_of(" \t\r\n");
        auto k_end = k.find_last_not_of(" \t\r\n");
        if (k_start != std::string::npos) k = k.substr(k_start, k_end - k_start + 1);
        std::transform(k.begin(), k.end(), k.begin(), ::tolower);

        auto v_start = v.find_first_not_of(" \t\r\n");
        auto v_end = v.find_last_not_of(" \t\r\n");
        if (v_start != std::string::npos) v = v.substr(v_start, v_end - v_start + 1);

        if (current_sec == "theme") {
            if (k == "mode") mode = v;
            else if (k == "seed") seed = detail::hex_to_color(v, seed);
        } else if (current_sec == "colors") {
            colors[k] = v;
        }
    }

    out_mode = mode;
    out_seed = seed;

    if (mode == "retro" || mode == "light") {
        out_pal = Palette::light();
    } else if (mode == "live") {
        out_pal = Palette::live(seed);
    } else {
        out_pal = Palette::dark();
    }

    auto get_col = [&](const std::string& key, const nisaba::Color& def) -> nisaba::Color {
        auto it = colors.find(key);
        if (it != colors.end()) return detail::hex_to_color(it->second, def);
        return def;
    };

    out_pal.ink = get_col("ink", out_pal.ink);
    out_pal.faint = get_col("faint", out_pal.faint);
    out_pal.cyan = get_col("cyan", out_pal.cyan);
    out_pal.mint = get_col("mint", out_pal.mint);
    out_pal.mint_glow = get_col("mint_glow", out_pal.mint_glow);
    out_pal.on_mint = get_col("on_mint", out_pal.on_mint);
    out_pal.switch_off = get_col("switch_off", out_pal.switch_off);
    out_pal.alert = get_col("alert", out_pal.alert);

    if (colors.count("win_bg")) {
        out_pal.win_bg = detail::hex_to_color(colors["win_bg"], out_pal.win_bg);
    }
    if (colors.count("sidebar_bg")) {
        out_pal.sidebar_bg = detail::hex_to_color(colors["sidebar_bg"], out_pal.sidebar_bg);
    }
    if (colors.count("glass_card")) {
        out_pal.glass_card = detail::hex_to_color(colors["glass_card"], out_pal.glass_card);
    }

    return true;
}

} // namespace settings
