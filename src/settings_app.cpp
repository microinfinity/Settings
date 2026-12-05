#include "settings/settings_app.hpp"
#include "settings/vaxp_ui.hpp"
#include "settings/vector_icons.hpp"
#include "settings/services/config_service.hpp"
#include "nisaba/canvas/paint.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <sstream>

namespace settings {

namespace {

std::string to_lower_ascii(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (unsigned char c : s) {
        out.push_back(static_cast<char>(std::tolower(c)));
    }
    return out;
}

bool tab_matches_query(const NavTab& tab, std::string_view query) {
    std::string q = to_lower_ascii(query);
    std::istringstream iss(q);
    std::string word;
    std::string hay = to_lower_ascii(tab.name) + " " + to_lower_ascii(tab.group) + " " + to_lower_ascii(tab.keywords);
    while (iss >> word) {
        if (hay.find(word) == std::string::npos) {
            return false;
        }
    }
    return true;
}

} // namespace

SettingsApp::SettingsApp(float width, float height)
    : width_(width), height_(height) {
    scale_ = UnitScale::compute(width, height);

    current_user_ = query_current_user_info();

    // Exact VAXP Sidebar hierarchy & RowIcon colors (plus VAXP profile Users profile card at top)
    nav_tabs_ = {
        // Users / Accounts lives in the VAXP profile profile card at top of sidebar (also searchable)
        {SectionId::Accounts,    "Users",     "Accounts", "users accounts profile password administrator login user",
         current_user_.avatar_color, {}, true, SectionId::Accounts},

        {SectionId::Wifi,        "Wi-Fi",     "Network", "wireless wlan wifi internet ssid password",
         nisaba::Color::from_rgba8(0x00, 0x67, 0xFF, 255), {}},
        {SectionId::Bluetooth,   "Bluetooth", "Network", "bluetooth wireless devices pairing headphones",
         nisaba::Color::from_rgba8(0x00, 0x67, 0xFF, 255), {}},
        {SectionId::Ethernet,    "Ethernet",  "Network", "wired lan network cable ip dhcp dns",
         nisaba::Color::from_rgba8(0x00, 0x67, 0xFF, 255), {}},
        {SectionId::Network,     "Network",   "Network", "vpn proxy hotspot tethering wireguard openvpn internet",
         nisaba::Color::from_rgba8(0x00, 0x67, 0xFF, 255), {}},

        {SectionId::Obsidian,    "Appearance","Desktop", "obsidian appearance theme dark light auto live dock opacity blur wallpaper widgets clock notifications",
         nisaba::Color::from_rgba8(0x03, 0xB4, 0xCB, 255), {}},
        {SectionId::Windows,     "Windows",   "Desktop", "window layout tiling gaps floating dwindle scroller hot corner focus animations",
         nisaba::Color::from_rgba8(0x85, 0x85, 0xFC, 255), {}},
        {SectionId::Effects,     "Effects",   "Desktop", "borders corners radius blur kawase 3d cube transitions shaders accent color",
         nisaba::Color::from_rgba8(0x34, 0xB4, 0xA7, 255), {}},
        {SectionId::Capture,     "Capture",   "Desktop", "screenshot recording video fps codec quality folder cursor clipboard",
         nisaba::Color::from_rgba8(0xF1, 0x68, 0x84, 255), {}},

        {SectionId::Display,     "Display",   "Devices", "monitor screen resolution refresh rate hz scale brightness rotation gamma",
         nisaba::Color::from_rgba8(0x00, 0x87, 0xED, 255), {}},
        {SectionId::Sound,       "Sound",     "Devices", "audio volume speakers headphones microphone input output balance boost visualizer",
         nisaba::Color::from_rgba8(0xF1, 0x68, 0x84, 255), {}},
        {SectionId::Keyboard,    "Keyboard",  "Devices", "keyboard layout input source repeat rate delay model variant xkb",
         nisaba::Color::from_rgba8(0x5E, 0x6A, 0xD2, 255), {}},
        {SectionId::Shortcuts,   "Shortcuts", "Devices", "shortcuts keybinds hotkeys bind bindr mousebind axisbind gesturebind keys",
         nisaba::Color::from_rgba8(0x7C, 0x5C, 0xFA, 255), {}},
        {SectionId::Mouse,       "Mouse",     "Devices", "mouse touchpad pointer speed acceleration natural scrolling tap click edge swipe gestures",
         nisaba::Color::from_rgba8(0x33, 0x85, 0xFF, 255), {}},

        {SectionId::Power,          "Power",           "System",  "battery power energy performance profile sleep suspend lock caffeine idle",
         nisaba::Color::from_rgba8(0x2E, 0xC3, 0x47, 255), {}},
        {SectionId::SystemPrefs,    "Date & Region",   "System",  "date time clock timezone ntp language region locale 24-hour",
         nisaba::Color::from_rgba8(0x41, 0x8C, 0xFF, 255), {}},
        {SectionId::DefaultApps,    "Default Apps",    "System",  "default apps web browser email terminal editor player viewer",
         nisaba::Color::from_rgba8(0x41, 0x8C, 0xFF, 255), {}},
        {SectionId::StartupApps,    "Startup Apps",    "System",  "startup autostart exec exec-once env environment session boot launch",
         nisaba::Color::from_rgba8(0x2E, 0xBC, 0x6B, 255), {}},
        {SectionId::SoftwareUpdate, "Software Update", "System",  "updates upgrade packages pacman apt dnf security",
         nisaba::Color::from_rgba8(0x99, 0x99, 0x99, 255), {}},
        {SectionId::System,         "About",           "System",  "about system hardware memory ram storage gpu kernel os distribution",
         nisaba::Color::from_rgba8(0x24, 0xA7, 0xFD, 255), {}},

        // Sub-pages (hidden in sidebar, discoverable in search & pushed from parent views)
        {SectionId::WindowRules,    "Window Rules",    "Desktop", "windowrule tagrule layerrule floating noblur noshadow opacity workspace layout rules",
         nisaba::Color::from_rgba8(0x85, 0x85, 0xFC, 255), {}, true, SectionId::Windows},
        {SectionId::NetworkVpn,     "VPN",             "Network", "vpn wireguard openvpn tunnel network",
         nisaba::Color::from_rgba8(0x48, 0x48, 0x4C, 255), {}, true, SectionId::Network},
        {SectionId::NetworkProxy,   "Proxy",           "Network", "proxy http https socks ftp network",
         nisaba::Color::from_rgba8(0x00, 0x67, 0xFF, 255), {}, true, SectionId::Network},
        {SectionId::NetworkHotspot, "Hotspot",         "Network", "hotspot tethering share internet access point wifi",
         nisaba::Color::from_rgba8(0x2E, 0xBC, 0x6B, 255), {}, true, SectionId::Network},
    };
    update_filtered_tabs();

    auto push_cb = [this](SectionId target) { push_subpage(target); };

    accounts_view_        = std::make_unique<AccountsView>();
    accounts_view_->set_on_current_user_changed([this]() {
        current_user_ = query_current_user_info();
    });
    wifi_view_            = std::make_unique<WifiView>();
    bluetooth_view_       = std::make_unique<BluetoothView>();
    ethernet_view_        = std::make_unique<EthernetView>();
    network_view_         = std::make_unique<NetworkView>(push_cb);
    network_vpn_view_     = std::make_unique<NetworkVpnView>();
    network_proxy_view_   = std::make_unique<NetworkProxyView>();
    network_hotspot_view_ = std::make_unique<NetworkHotspotView>();
    display_view_         = std::make_unique<DisplayView>();
    obsidian_view_        = std::make_unique<ObsidianView>();
    capture_view_         = std::make_unique<CaptureView>();
    windows_view_         = std::make_unique<WindowsView>(push_cb);
    window_rules_view_    = std::make_unique<WindowRulesView>();
    effects_view_         = std::make_unique<EffectsView>();
    sound_view_           = std::make_unique<SoundView>();
    mouse_view_           = std::make_unique<MouseView>();
    keyboard_view_        = std::make_unique<KeyboardView>(push_cb);
    shortcuts_view_       = std::make_unique<ShortcutsView>();
    default_apps_view_    = std::make_unique<DefaultAppsView>();
    startup_apps_view_    = std::make_unique<StartupAppsView>();
    software_update_view_ = std::make_unique<SoftwareUpdateView>();
    system_region_view_   = std::make_unique<SystemRegionView>();
    system_view_          = std::make_unique<SystemView>();
    power_view_           = std::make_unique<PowerView>();

    theme_state_path_ = get_theme_state_file_path();
    check_theme_update();
    palette_ = target_palette_;

    auto initial_cfg = services::ConfigService::instance().get();
    window_opacity_ = std::clamp(initial_cfg.appearance.apps_opacity, 0.0f, 1.0f);
    target_window_opacity_.store(window_opacity_, std::memory_order_relaxed);

    obsidian_view_->set_current_theme(theme_mode_);
    obsidian_view_->set_on_theme_changed([this](const std::string& mode) {
        apply_theme(mode);
    });
    obsidian_view_->set_on_window_opacity_preview([this](float op) {
        target_window_opacity_.store(std::clamp(op, 0.0f, 1.0f), std::memory_order_relaxed);
    });

    services::ConfigService::instance().set_on_changed([this](const services::ShellConfig& cfg) {
        target_window_opacity_.store(std::clamp(cfg.appearance.apps_opacity, 0.0f, 1.0f),
                                     std::memory_order_relaxed);
        if (!cfg.appearance.theme.empty() && cfg.appearance.theme != theme_mode_) {
            apply_theme(cfg.appearance.theme);
        }
    });

    global_menu_.start(build_global_menu_state());
}

SettingsApp::~SettingsApp() {
    global_menu_.stop();
}

GlobalMenuState SettingsApp::build_global_menu_state() const {
    GlobalMenuState st;
    st.current_section = current_section_;
    st.theme_mode = theme_mode_;
    st.can_go_back = (nav_history_idx_ > 0);
    st.can_go_forward = (nav_history_idx_ + 1 < nav_history_.size());
    st.has_search_query = !search_query_.empty();
    return st;
}

void SettingsApp::handle_global_menu_action(const GlobalMenuDispatch& act) {
    using K = GlobalMenuActionKind;
    switch (act.kind) {
        case K::OpenSection:
            navigate_to(act.section, true);
            break;
        case K::FocusSearch:
            search_focused_ = true;
            caret_timer_ = 0.0f;
            break;
        case K::ClearSearch:
            search_query_.clear();
            update_filtered_tabs();
            break;
        case K::GoBack:
            if (nav_history_idx_ > 0) {
                --nav_history_idx_;
                start_page_transition(nav_history_[nav_history_idx_], PageTransitionMode::SlideBack);
            }
            break;
        case K::GoForward:
            if (nav_history_idx_ + 1 < nav_history_.size()) {
                ++nav_history_idx_;
                start_page_transition(nav_history_[nav_history_idx_], PageTransitionMode::SlideForward);
            }
            break;
        case K::SetThemeDark:
            apply_theme("dark");
            break;
        case K::SetThemeLive:
            apply_theme("live");
            break;
        case K::SetThemeLight:
            apply_theme("light");
            break;
        case K::QuitApp:
            should_quit_ = true;
            break;
        case K::None:
            break;
    }
}

void SettingsApp::update_filtered_tabs() {
    visible_tab_indices_.clear();
    for (size_t i = 0; i < nav_tabs_.size(); ++i) {
        if (search_query_.empty()) {
            if (!nav_tabs_[i].is_subpage) {
                visible_tab_indices_.push_back(i);
            }
        } else if (tab_matches_query(nav_tabs_[i], search_query_)) {
            visible_tab_indices_.push_back(i);
        }
    }
    sidebar_scroll_y_ = 0.0f;
}

void SettingsApp::check_theme_update() {
    std::error_code ec;
    if (std::filesystem::exists(theme_state_path_, ec)) {
        auto mtime = std::filesystem::last_write_time(theme_state_path_, ec);
        if (!ec && mtime != last_theme_mtime_) {
            Palette loaded;
            std::string mode;
            nisaba::Color seed;
            if (load_theme_state(theme_state_path_, loaded, mode, seed)) {
                target_palette_ = loaded;
                theme_mode_ = mode;
                theme_seed_ = seed;
                last_theme_mtime_ = mtime;
                if (obsidian_view_) {
                    obsidian_view_->set_current_theme(theme_mode_);
                }
            }
        }
    } else {
        auto cfg = services::ConfigService::instance().get();
        if (!cfg.appearance.theme.empty() && cfg.appearance.theme != theme_mode_) {
            apply_theme(cfg.appearance.theme);
        }
    }
}

void SettingsApp::apply_theme(const std::string& mode) {
    theme_mode_ = mode;
    if (obsidian_view_) {
        obsidian_view_->set_current_theme(theme_mode_);
    }

    services::ConfigService::instance().set_theme(theme_mode_);

    if (mode == "retro" || mode == "light") {
        target_palette_ = Palette::light();
    } else if (mode == "live") {
        target_palette_ = Palette::live(theme_seed_);
    } else {
        target_palette_ = Palette::dark();
    }
}

void SettingsApp::set_window_and_platform(nisaba::backend_os::Window* win, nisaba::backend_os::Platform* plat) {
    csd_frame_.set_window_and_platform(win, plat);
}

void SettingsApp::resize(float width, float height) {
    width_ = width;
    height_ = height;
    scale_ = UnitScale::compute(width, height);
}

ISettingView* SettingsApp::get_view(SectionId id) {
    switch (id) {
        case SectionId::Accounts:       return accounts_view_.get();
        case SectionId::Wifi:           return wifi_view_.get();
        case SectionId::Bluetooth:      return bluetooth_view_.get();
        case SectionId::Ethernet:       return ethernet_view_.get();
        case SectionId::Network:        return network_view_.get();
        case SectionId::NetworkVpn:     return network_vpn_view_.get();
        case SectionId::NetworkProxy:   return network_proxy_view_.get();
        case SectionId::NetworkHotspot: return network_hotspot_view_.get();
        case SectionId::Display:        return display_view_.get();
        case SectionId::Obsidian:       return obsidian_view_.get();
        case SectionId::Capture:        return capture_view_.get();
        case SectionId::Windows:        return windows_view_.get();
        case SectionId::WindowRules:    return window_rules_view_.get();
        case SectionId::Effects:        return effects_view_.get();
        case SectionId::Sound:          return sound_view_.get();
        case SectionId::Mouse:          return mouse_view_.get();
        case SectionId::Keyboard:       return keyboard_view_.get();
        case SectionId::Shortcuts:      return shortcuts_view_.get();
        case SectionId::DefaultApps:    return default_apps_view_.get();
        case SectionId::StartupApps:    return startup_apps_view_.get();
        case SectionId::SoftwareUpdate: return software_update_view_.get();
        case SectionId::SystemPrefs:    return system_region_view_.get();
        case SectionId::System:         return system_view_.get();
        case SectionId::Power:          return power_view_.get();
    }
    return nullptr;
}

ISettingView* SettingsApp::get_active_view() {
    return get_view(current_section_);
}

SectionId SettingsApp::sidebar_highlight_section() const noexcept {
    for (const auto& tab : nav_tabs_) {
        if (tab.id == current_section_) {
            return tab.is_subpage ? tab.parent_id : tab.id;
        }
    }
    return current_section_;
}

void SettingsApp::push_subpage(SectionId id) {
    if (current_section_ == id) return;
    start_page_transition(id, PageTransitionMode::SlideForward);
    if (nav_history_idx_ + 1 < nav_history_.size()) {
        nav_history_.resize(nav_history_idx_ + 1);
    }
    nav_history_.push_back(id);
    nav_history_idx_ = nav_history_.size() - 1;
}

int SettingsApp::tab_order_index(SectionId id) const noexcept {
    for (size_t i = 0; i < nav_tabs_.size(); ++i) {
        if (nav_tabs_[i].id == id) return static_cast<int>(i);
    }
    return 0;
}

std::string SettingsApp::title_for(SectionId id) const {
    for (const auto& tab : nav_tabs_) {
        if (tab.id == id) return tab.name;
    }
    return "Settings";
}

void SettingsApp::start_page_transition(SectionId target, PageTransitionMode mode) {
    if (current_section_ == target) return;
    prev_section_ = current_section_;
    current_section_ = target;
    transition_mode_ = mode;
    page_anim_.set_tolerance(1e-3f, 1e-2f);
    page_anim_.snap_to(0.0f);
    page_anim_.animate_to(1.0f);
}

void SettingsApp::update(float dt) {
    for (const auto& act : global_menu_.take_pending_actions()) {
        handle_global_menu_action(act);
    }
    global_menu_.sync_state(build_global_menu_state());

    theme_check_timer_ += dt;
    if (theme_check_timer_ >= 0.1f) {
        theme_check_timer_ = 0.0f;
        check_theme_update();
    }

    caret_timer_ += dt;
    if (caret_timer_ > 1.0f) caret_timer_ -= 1.0f;

    palette_ = Palette::lerp(palette_, target_palette_, std::min(1.0f, dt * 10.0f));
    float target_op = target_window_opacity_.load(std::memory_order_relaxed);
    window_opacity_ += (target_op - window_opacity_) * std::min(1.0f, dt * 10.0f);
    csd_frame_.update(dt);

    if (!page_anim_.is_animating() && prev_section_ != current_section_) {
        prev_section_ = current_section_;
        transition_mode_ = PageTransitionMode::None;
    }

    if (auto* v = get_active_view()) {
        v->update(dt);
    }
    if (page_anim_.is_animating() && prev_section_ != current_section_) {
        if (auto* pv = get_view(prev_section_)) {
            pv->update(dt);
        }
    }
}

void SettingsApp::open_section(SectionId id) {
    current_section_ = id;
    nav_history_.assign(1, id);
    nav_history_idx_ = 0;
}

void SettingsApp::navigate_to(SectionId id, bool push_history) {
    if (current_section_ == id) return;
    int old_idx = tab_order_index(current_section_);
    int new_idx = tab_order_index(id);
    PageTransitionMode mode = (new_idx >= old_idx) ? PageTransitionMode::SlideUp : PageTransitionMode::SlideDown;
    start_page_transition(id, mode);

    if (push_history) {
        if (nav_history_idx_ + 1 < nav_history_.size()) {
            nav_history_.resize(nav_history_idx_ + 1);
        }
        nav_history_.push_back(id);
        nav_history_idx_ = nav_history_.size() - 1;
    }
}

void SettingsApp::render(nisaba::gpu::GpuCanvas& canvas) {
    const auto& scale = scale_;
    const float u = scale.u;
    const float sidebar_w = 216.0f * u; // metrics::sidebarWidth = 216
    const float tb_h = csd_frame_.get_titlebar_height(scale); // 40px
    const bool dark = vaxp::is_dark(palette_);

    // 1. VAXP Window Shell Background (14px rounded corners, synced opacity)
    csd_frame_.render_frame_background(canvas, width_, height_, palette_, scale, window_opacity_);

    // 2. VAXP Frosted Left Sidebar Surface (`SettingsColor::SidebarBackground`)
    auto sidebar_rect = *nisaba::Rect::from_xywh(0.0f, 0.0f, sidebar_w, height_);
    nisaba::Color sb_col = detail::apply_surface_opacity(palette_.sidebar_bg, std::clamp(window_opacity_ * 0.92f, 0.0f, 1.0f));
    {
        const float cr = csd_frame_.get_corner_radius(scale);
        canvas.save();
        canvas.clip_rect(sidebar_rect);
        if (cr > 0.5f) {
            auto win_r = *nisaba::Rect::from_xywh(0.0f, 0.0f, width_, height_);
            canvas.fill_round_rect(win_r, cr, cr, nisaba::Paint(sb_col));
        } else {
            canvas.fill_rect(sidebar_rect, nisaba::Paint(sb_col));
        }
        canvas.restore();
    }

    // VAXP Sidebar Right Edge Hairline (`ColorId::HeaderSeparator`: Text @ 8% light / 12% dark)
    nisaba::Color edge_sep = dark
        ? nisaba::Color::from_rgba8(255, 255, 255, 26)
        : nisaba::Color::from_rgba8(50, 50, 56, 20);
    canvas.stroke_line(sidebar_w, 0.0f, sidebar_w, height_, nisaba::Paint(edge_sep), nisaba::Stroke{1.0f});

    // 3. VAXP Full-Pill Sidebar Search Field (aligned in top-left of 40px header)
    const float search_x = 12.0f * u;
    const float search_h = 28.0f * u;
    const float search_y = std::round((tb_h - search_h) * 0.5f);
    const float search_w = sidebar_w - 24.0f * u;
    const float search_r = search_h * 0.5f;
    rect_search_bar_ = *nisaba::Rect::from_xywh(search_x, search_y, search_w, search_h);

    nisaba::Color search_fill = dark
        ? nisaba::Color::from_rgba8(255, 255, 255, 20)
        : nisaba::Color::WHITE;
    if (search_focused_) {
        auto focus_ring = *nisaba::Rect::from_xywh(search_x - 2.0f * u, search_y - 2.0f * u,
                                                   search_w + 4.0f * u, search_h + 4.0f * u);
        auto mc = palette_.mint.to_color_u8();
        canvas.stroke_round_rect(focus_ring, search_r + 2.0f * u, search_r + 2.0f * u,
                                 nisaba::Paint(nisaba::Color::from_rgba8(mc.r, mc.g, mc.b, 64)),
                                 nisaba::Stroke{2.0f * u});
    }
    canvas.fill_round_rect(rect_search_bar_, search_r, search_r, nisaba::Paint(search_fill));
    if (search_focused_) {
        canvas.stroke_round_rect(rect_search_bar_, search_r, search_r,
                                 nisaba::Paint(palette_.mint), nisaba::Stroke{1.0f});
    } else if (!dark) {
        canvas.stroke_round_rect(rect_search_bar_, search_r, search_r,
                                 nisaba::Paint(nisaba::Color::from_rgba8(0, 0, 0, 12)), nisaba::Stroke{0.75f});
    }

    nisaba::Color ph_col = dark
        ? nisaba::Color::from_rgba8(255, 255, 255, 108)
        : nisaba::Color::from_rgba8(50, 50, 56, 110);
    VectorIcons::draw_search(canvas, search_x + 15.0f * u, search_y + search_h * 0.5f, 5.8f * u, ph_col);

    if (search_query_.empty()) {
        canvas.draw_text(search_x + 28.0f * u, search_y + 18.2f * u, "Search",
                         nisaba::Paint(ph_col), 12.2f * u, "sans");
        rect_search_clear_ = {};
    } else {
        std::string shown = search_query_;
        if (shown.size() > 18) shown = shown.substr(shown.size() - 18);
        canvas.draw_text(search_x + 28.0f * u, search_y + 18.2f * u, shown,
                         nisaba::Paint(palette_.ink), 12.2f * u, "sans");

        // Clear (×) button inside right end of search pill
        float clr_sz = 16.0f * u;
        float clr_x = search_x + search_w - clr_sz - 6.0f * u;
        float clr_y = search_y + (search_h - clr_sz) * 0.5f;
        rect_search_clear_ = *nisaba::Rect::from_xywh(clr_x, clr_y, clr_sz, clr_sz);
        float ccx = clr_x + clr_sz * 0.5f;
        float ccy = clr_y + clr_sz * 0.5f;
        canvas.fill_circle(ccx, ccy, 6.8f * u, nisaba::Paint(vaxp::hover_fill(palette_)));
        nisaba::Stroke xst{1.3f * u};
        xst.line_cap = nisaba::LineCap::Round;
        canvas.stroke_line(ccx - 2.6f * u, ccy - 2.6f * u, ccx + 2.6f * u, ccy + 2.6f * u, nisaba::Paint(palette_.faint), xst);
        canvas.stroke_line(ccx + 2.6f * u, ccy - 2.6f * u, ccx - 2.6f * u, ccy + 2.6f * u, nisaba::Paint(palette_.faint), xst);
    }

    if (search_focused_ && caret_timer_ < 0.55f) {
        std::string shown = search_query_.size() > 18 ? search_query_.substr(search_query_.size() - 18) : search_query_;
        float caret_x = std::min(search_x + search_w - 26.0f * u,
                                 search_x + 28.0f * u + static_cast<float>(shown.size()) * 6.5f * u);
        canvas.stroke_line(caret_x, search_y + 6.5f * u, caret_x, search_y + search_h - 6.5f * u,
                           nisaba::Paint(palette_.mint), nisaba::Stroke{1.2f * u});
    }

    // 3b. VAXP Profile User Profile Card at Top of Sidebar (opens Users / Accounts page)
    float list_top = search_y + search_h + 10.0f * u;
    if (search_query_.empty()) {
        const float card_h = 54.0f * u;
        rect_account_card_ = *nisaba::Rect::from_xywh(search_x, list_top, search_w, card_h);
        const bool acc_active = (current_section_ == SectionId::Accounts);
        const bool acc_hov = rect_contains(rect_account_card_, mouse_x_, mouse_y_);

        nisaba::Color card_bg = acc_active
            ? palette_.active_tab
            : (acc_hov ? vaxp::hover_fill(palette_)
                       : (dark ? nisaba::Color::from_rgba8(255, 255, 255, 13)
                               : nisaba::Color::from_rgba8(255, 255, 255, 185)));
        canvas.fill_round_rect(rect_account_card_, 12.0f * u, 12.0f * u, nisaba::Paint(card_bg));

        nisaba::Color card_rim = acc_active
            ? (dark ? nisaba::Color::from_rgba8(255, 255, 255, 28) : nisaba::Color::from_rgba8(0, 0, 0, 22))
            : (dark ? nisaba::Color::from_rgba8(255, 255, 255, 16) : nisaba::Color::from_rgba8(0, 0, 0, 12));
        canvas.stroke_round_rect(rect_account_card_, 12.0f * u, 12.0f * u, nisaba::Paint(card_rim), nisaba::Stroke{0.75f});

        const float av_sz = 36.0f * u;
        const float av_cx = rect_account_card_.left() + 10.0f * u + av_sz * 0.5f;
        const float av_cy = rect_account_card_.top() + card_h * 0.5f;
        const std::string& disp = current_user_.real_name.empty() ? current_user_.username : current_user_.real_name;
        draw_user_avatar(canvas, av_cx, av_cy, av_sz, disp, current_user_.avatar_color, u, current_user_.icon_path);

        const float tx = rect_account_card_.left() + 10.0f * u + av_sz + 10.0f * u;
        std::string shown_name = disp.size() > 16 ? (disp.substr(0, 14) + "..") : disp;
        canvas.draw_text(tx, rect_account_card_.top() + 24.5f * u, shown_name,
                         nisaba::Paint(palette_.ink), 13.0f * u, "sans");
        const char* role_sub = current_user_.is_admin ? "Administrator" : "Standard User";
        canvas.draw_text(tx, rect_account_card_.top() + 40.5f * u, role_sub,
                         nisaba::Paint(palette_.faint), 11.0f * u, "sans");

        list_top = rect_account_card_.bottom() + 8.0f * u;
    } else {
        rect_account_card_ = {};
    }

    // 4. VAXP Grouped Sidebar Navigation List
    rect_sidebar_list_ = *nisaba::Rect::from_xywh(0.0f, list_top, sidebar_w, std::max(0.0f, height_ - list_top));

    std::string active_title = "Settings";
    for (const auto& t : nav_tabs_) {
        if (t.id == current_section_) {
            active_title = t.name;
            break;
        }
    }

    // Reset hit rects before laying out visible entries
    for (auto& t : nav_tabs_) t.rect = {};

    canvas.save();
    canvas.clip_rect(rect_sidebar_list_);

    const float tab_x = 12.0f * u;
    const float tab_w = sidebar_w - 24.0f * u;
    const float tab_h = 34.0f * u; // metrics::sidebarItemHeight = 34
    const float badge_sz = 24.0f * u; // kIconTile = 24
    const float badge_pad = 5.0f * u; // (34 - 24) / 2 = 5

    float cursor_y = list_top + 6.0f * u - sidebar_scroll_y_;
    const float start_cursor_y = cursor_y;

    if (visible_tab_indices_.empty()) {
        canvas.draw_text(tab_x + 48.0f * u, list_top + 36.0f * u, "No results",
                         nisaba::Paint(palette_.faint), 12.5f * u, "sans");
    } else {
        std::string last_group;
        const bool show_groups = search_query_.empty();

        // First pass: compute tab rects and locate active tab's scroll-independent content Y
        const SectionId hl_sec = show_groups ? sidebar_highlight_section() : current_section_;
        float active_content_y = -1.0f;
        float layout_y = list_top + 6.0f * u;
        std::vector<std::pair<std::string, float>> group_headers;
        for (size_t vi = 0; vi < visible_tab_indices_.size(); ++vi) {
            size_t idx = visible_tab_indices_[vi];
            auto& tab = nav_tabs_[idx];
            if (show_groups && tab.group != last_group) {
                if (!last_group.empty()) layout_y += 12.0f * u;
                last_group = tab.group;
                group_headers.push_back({tab.group, layout_y - sidebar_scroll_y_});
                layout_y += 20.0f * u;
            }
            tab.rect = *nisaba::Rect::from_xywh(tab_x, layout_y - sidebar_scroll_y_, tab_w, tab_h);
            if (hl_sec == tab.id) {
                active_content_y = layout_y;
            }
            layout_y += tab_h + 2.0f * u; // metrics::sidebarItemSpacing = 2
        }
        cursor_y = layout_y - sidebar_scroll_y_;

        // Draw group labels
        for (const auto& [gname, gy] : group_headers) {
            canvas.draw_text(tab_x + 6.0f * u, gy + 12.0f * u, gname,
                             nisaba::Paint(palette_.faint), 11.2f * u, "sans");
        }

        // Draw hover tint on non-active hovered tab
        for (size_t idx : visible_tab_indices_) {
            const auto& tab = nav_tabs_[idx];
            if (hl_sec != tab.id && hovered_tab_ == static_cast<int>(idx)) {
                canvas.fill_round_rect(tab.rect, 10.0f * u, 10.0f * u, nisaba::Paint(vaxp::hover_fill(palette_)));
            }
        }

        // Physics-gliding VAXP active sidebar pill (`nisaba::animation::SpringController`)
        if (active_content_y >= 0.0f) {
            auto& sb_ctrl = vaxp::SpringPool::instance().sample(
                "sidebar:active_y", active_content_y, vaxp::vaxp_switch_spring(), !show_groups);
            float pill_y = sb_ctrl.value() - sidebar_scroll_y_;
            auto pill_r = *nisaba::Rect::from_xywh(tab_x, pill_y, tab_w, tab_h);
            canvas.fill_round_rect(pill_r, 10.0f * u, 10.0f * u, nisaba::Paint(palette_.active_tab));
        }

        // Second pass: draw icons and labels crisp on top of gliding active pill
        for (size_t idx : visible_tab_indices_) {
            const auto& tab = nav_tabs_[idx];
            float iy = tab.rect.top();
            float badge_x = tab_x + badge_pad;
            float badge_y = iy + badge_pad;
            vaxp::draw_icon_badge(canvas, badge_x, badge_y, badge_sz, tab.icon_color, u);

            float icon_cx = badge_x + badge_sz * 0.5f;
            float icon_cy = badge_y + badge_sz * 0.5f;
            float icon_r = 6.6f * u;
            nisaba::Color icon_col = nisaba::Color::WHITE;

            switch (tab.id) {
                case SectionId::Accounts:       VectorIcons::draw_system(canvas, icon_cx, icon_cy, icon_r, icon_col); break;
                case SectionId::Wifi:           VectorIcons::draw_wifi(canvas, icon_cx, icon_cy, icon_r, icon_col); break;
                case SectionId::Bluetooth:      VectorIcons::draw_bluetooth(canvas, icon_cx, icon_cy, icon_r, icon_col); break;
                case SectionId::Ethernet:       VectorIcons::draw_ethernet(canvas, icon_cx, icon_cy, icon_r, icon_col); break;
                case SectionId::Network:        VectorIcons::draw_globe(canvas, icon_cx, icon_cy, icon_r, icon_col); break;
                case SectionId::NetworkVpn:     VectorIcons::draw_vpn_shield(canvas, icon_cx, icon_cy, icon_r, icon_col); break;
                case SectionId::NetworkProxy:   VectorIcons::draw_proxy(canvas, icon_cx, icon_cy, icon_r, icon_col); break;
                case SectionId::NetworkHotspot: VectorIcons::draw_hotspot(canvas, icon_cx, icon_cy, icon_r, icon_col); break;
                case SectionId::Display:        VectorIcons::draw_display(canvas, icon_cx, icon_cy, icon_r, icon_col); break;
                case SectionId::Obsidian:       VectorIcons::draw_obsidian(canvas, icon_cx, icon_cy, icon_r, icon_col); break;
                case SectionId::Capture:        VectorIcons::draw_camera(canvas, icon_cx, icon_cy, icon_r, icon_col); break;
                case SectionId::Windows:        VectorIcons::draw_windows(canvas, icon_cx, icon_cy, icon_r, icon_col); break;
                case SectionId::WindowRules:    VectorIcons::draw_windows(canvas, icon_cx, icon_cy, icon_r, icon_col); break;
                case SectionId::Effects:        VectorIcons::draw_effects(canvas, icon_cx, icon_cy, icon_r, icon_col); break;
                case SectionId::Sound:          VectorIcons::draw_sound(canvas, icon_cx, icon_cy, icon_r, icon_col); break;
                case SectionId::Mouse:          VectorIcons::draw_mouse(canvas, icon_cx, icon_cy, icon_r, icon_col); break;
                case SectionId::Keyboard:       VectorIcons::draw_keyboard(canvas, icon_cx, icon_cy, icon_r, icon_col); break;
                case SectionId::Shortcuts:      VectorIcons::draw_keyboard(canvas, icon_cx, icon_cy, icon_r, icon_col); break;
                case SectionId::DefaultApps:    VectorIcons::draw_apps_grid(canvas, icon_cx, icon_cy, icon_r, icon_col); break;
                case SectionId::StartupApps:    VectorIcons::draw_power(canvas, icon_cx, icon_cy, icon_r, icon_col); break;
                case SectionId::SoftwareUpdate: VectorIcons::draw_update_arrows(canvas, icon_cx, icon_cy, icon_r, icon_col); break;
                case SectionId::SystemPrefs:    VectorIcons::draw_globe(canvas, icon_cx, icon_cy, icon_r, icon_col); break;
                case SectionId::System:         VectorIcons::draw_system(canvas, icon_cx, icon_cy, icon_r, icon_col); break;
                case SectionId::Power:          VectorIcons::draw_power(canvas, icon_cx, icon_cy, icon_r, icon_col); break;
            }

            canvas.draw_text(badge_x + badge_sz + 9.0f * u, iy + 21.5f * u, tab.name,
                             nisaba::Paint(palette_.ink), 12.6f * u, "sans");
        }
    }

    const float sb_total_h = (cursor_y - start_cursor_y) + 16.0f * u;
    sidebar_max_scroll_ = std::max(0.0f, sb_total_h - rect_sidebar_list_.height());
    sidebar_scroll_y_ = std::clamp(sidebar_scroll_y_, 0.0f, sidebar_max_scroll_);
    canvas.restore();

    // 5. Right Content Area: Physics-Animated Page Transition (clipped below 40px floating header)
    auto content_rect = *nisaba::Rect::from_xywh(sidebar_w, tb_h,
                                                 std::max(0.0f, width_ - sidebar_w),
                                                 std::max(0.0f, height_ - tb_h));
    const bool transitioning = page_anim_.is_animating() && prev_section_ != current_section_;
    const float page_t = transitioning ? std::clamp(page_anim_.value(), 0.0f, 1.0f) : 1.0f;

    canvas.save();
    canvas.clip_rect(content_rect);

    if (transitioning) {
        // Directional offset vectors (vertical for sidebar switches, horizontal for Back/Forward)
        float in_dx = 0.0f, in_dy = 0.0f;
        float out_dx = 0.0f, out_dy = 0.0f;
        const float v_in  = 22.0f * u;
        const float v_out = 16.0f * u;
        const float h_in  = 34.0f * u;
        const float h_out = 26.0f * u;

        switch (transition_mode_) {
            case PageTransitionMode::SlideUp:
                in_dy  =  v_in * (1.0f - page_t);
                out_dy = -v_out * page_t;
                break;
            case PageTransitionMode::SlideDown:
                in_dy  = -v_in * (1.0f - page_t);
                out_dy =  v_out * page_t;
                break;
            case PageTransitionMode::SlideForward:
                in_dx  =  h_in * (1.0f - page_t);
                out_dx = -h_out * page_t;
                break;
            case PageTransitionMode::SlideBack:
                in_dx  = -h_in * (1.0f - page_t);
                out_dx =  h_out * page_t;
                break;
            case PageTransitionMode::None:
                break;
        }

        // Outgoing page fades out smoothly in first ~65% so overlapping content never looks muddy
        const float out_alpha = std::clamp(1.0f - page_t * 1.55f, 0.0f, 1.0f);
        if (out_alpha > 0.01f) {
            if (auto* pv = get_view(prev_section_)) {
                uint8_t a8 = static_cast<uint8_t>(std::lround(out_alpha * 255.0f));
                nisaba::Paint lp(nisaba::Color::from_rgba8(255, 255, 255, a8));
                canvas.save_layer_bounds(content_rect, lp);
                canvas.translate(out_dx, out_dy);
                pv->render(canvas, content_rect, palette_, scale_);
                canvas.restore();
            }
        }

        // Incoming page smoothly glides into place & fades in
        const float in_alpha = std::clamp(page_t * 1.35f, 0.0f, 1.0f);
        if (in_alpha > 0.01f) {
            if (auto* v = get_active_view()) {
                uint8_t a8 = static_cast<uint8_t>(std::lround(in_alpha * 255.0f));
                nisaba::Paint lp(nisaba::Color::from_rgba8(255, 255, 255, a8));
                canvas.save_layer_bounds(content_rect, lp);
                canvas.translate(in_dx, in_dy);
                v->render(canvas, content_rect, palette_, scale_);
                canvas.restore();
            }
        }
    } else {
        if (auto* v = get_active_view()) {
            v->render(canvas, content_rect, palette_, scale_);
        }
    }

    canvas.restore();

    // 6. VAXP Floating Right Header Bar (NavigationButtons Glass Pill + Bold Page Title, NO bottom hairline!)
    {
        const float seg_sz = 26.0f * u; // HeaderButtonGroup::kSegment = 26
        const float pill_w = seg_sz * 2.0f;
        const float pill_h = seg_sz;
        const float pill_x = sidebar_w + 14.0f * u;
        const float pill_y = std::round((tb_h - pill_h) * 0.5f);

        rect_nav_pill_ = *nisaba::Rect::from_xywh(pill_x, pill_y, pill_w, pill_h);
        rect_nav_back_ = *nisaba::Rect::from_xywh(pill_x, pill_y, seg_sz, pill_h);
        rect_nav_fwd_  = *nisaba::Rect::from_xywh(pill_x + seg_sz, pill_y, seg_sz, pill_h);

        CsdFrame::paint_group_plate(canvas, rect_nav_pill_, dark, u);

        const bool can_back = (nav_history_idx_ > 0);
        const bool can_fwd  = (nav_history_idx_ + 1 < nav_history_.size());
        const bool hov_back = can_back && rect_contains(rect_nav_back_, mouse_x_, mouse_y_);
        const bool hov_fwd  = can_fwd && rect_contains(rect_nav_fwd_, mouse_x_, mouse_y_);

        if (hov_back || hov_fwd) {
            canvas.save();
            canvas.clip_rrect(rect_nav_pill_, nisaba::BorderRadius::all(pill_h * 0.5f));
            nisaba::Color ov = dark ? nisaba::Color::from_rgba8(255, 255, 255, 16)
                                    : nisaba::Color::from_rgba8(0, 0, 0, 12);
            if (hov_back) canvas.fill_rect(rect_nav_back_, nisaba::Paint(ov));
            if (hov_fwd)  canvas.fill_rect(rect_nav_fwd_, nisaba::Paint(ov));
            canvas.restore();
        }

        // Inner vertical divider (`kDividerInset = 6`)
        nisaba::Color div_col = dark
            ? nisaba::Color::from_rgba8(255, 255, 255, 36)
            : nisaba::Color::from_rgba8(0, 0, 0, 30);
        canvas.stroke_line(pill_x + seg_sz, pill_y + 6.0f * u,
                           pill_x + seg_sz, pill_y + pill_h - 6.0f * u,
                           nisaba::Paint(div_col), nisaba::Stroke{1.0f});

        auto chevron_col = [dark](bool enabled, bool focused) -> nisaba::Color {
            float a = enabled ? (focused ? 0.90f : 0.55f) : 0.28f;
            uint8_t a8 = static_cast<uint8_t>(std::round(a * 255.0f));
            return dark ? nisaba::Color::from_rgba8(255, 255, 255, a8)
                        : nisaba::Color::from_rgba8(12, 12, 12, a8);
        };

        vaxp::draw_chevron_left(canvas, rect_nav_back_.left() + seg_sz * 0.5f,
                                 pill_y + pill_h * 0.5f, 5.2f * u,
                                 chevron_col(can_back, csd_frame_.is_focused()), u);
        vaxp::draw_chevron_right(canvas, rect_nav_fwd_.left() + seg_sz * 0.5f,
                                  pill_y + pill_h * 0.5f, 5.2f * u,
                                  chevron_col(can_fwd, csd_frame_.is_focused()), u);

        // Page title right beside the pill (smoothly crossfades & slides in sync with page transition)
        nisaba::Color title_col = csd_frame_.is_focused()
            ? vaxp::section_label_color(palette_)
            : palette_.faint;
        const float title_x = rect_nav_pill_.right() + 12.0f * u;
        const float title_y = pill_y + 18.0f * u;
        if (transitioning) {
            auto tcu = title_col.to_color_u8();
            float out_a = std::clamp(1.0f - page_t * 1.8f, 0.0f, 1.0f);
            float in_a  = std::clamp((page_t - 0.12f) / 0.72f, 0.0f, 1.0f);
            float dir_y = (transition_mode_ == PageTransitionMode::SlideUp) ? 1.0f
                        : (transition_mode_ == PageTransitionMode::SlideDown) ? -1.0f : 0.0f;
            float dir_x = (transition_mode_ == PageTransitionMode::SlideForward) ? 1.0f
                        : (transition_mode_ == PageTransitionMode::SlideBack) ? -1.0f : 0.0f;

            if (out_a > 0.01f) {
                nisaba::Color oc = nisaba::Color::from_rgba8(
                    tcu.r, tcu.g, tcu.b, static_cast<uint8_t>(std::lround(tcu.a * out_a)));
                canvas.draw_text(title_x - dir_x * 10.0f * u * page_t,
                                 title_y - dir_y * 6.0f * u * page_t,
                                 title_for(prev_section_), nisaba::Paint(oc), 14.0f * u, "sans");
            }
            if (in_a > 0.01f) {
                nisaba::Color ic = nisaba::Color::from_rgba8(
                    tcu.r, tcu.g, tcu.b, static_cast<uint8_t>(std::lround(tcu.a * in_a)));
                canvas.draw_text(title_x + dir_x * 12.0f * u * (1.0f - page_t),
                                 title_y + dir_y * 8.0f * u * (1.0f - page_t),
                                 active_title, nisaba::Paint(ic), 14.0f * u, "sans");
            }
        } else {
            canvas.draw_text(title_x, title_y, active_title,
                             nisaba::Paint(title_col), 14.0f * u, "sans");
        }
    }

    // 7. Topmost Layer: VAXP Top-Left Circular Window Controls (Close, Minimize, Maximize)
    csd_frame_.render_titlebar(canvas, width_, height_, palette_, scale, "");
}

bool SettingsApp::handle_mouse_down(float x, float y, int button) {
    // 0. Check header interactive controls (Back/Forward pill & Search field) before CSD titlebar drag
    if (button == 1 && rect_contains(rect_nav_pill_, x, y)) {
        search_focused_ = false;
        if (rect_contains(rect_nav_back_, x, y) && nav_history_idx_ > 0) {
            nav_history_idx_--;
            start_page_transition(nav_history_[nav_history_idx_], PageTransitionMode::SlideBack);
        } else if (rect_contains(rect_nav_fwd_, x, y) && nav_history_idx_ + 1 < nav_history_.size()) {
            nav_history_idx_++;
            start_page_transition(nav_history_[nav_history_idx_], PageTransitionMode::SlideForward);
        }
        return true;
    }

    if (button == 1) {
        if (rect_search_clear_.width() > 0.0f && rect_contains(rect_search_clear_, x, y)) {
            search_query_.clear();
            update_filtered_tabs();
            search_focused_ = true;
            caret_timer_ = 0.0f;
            return true;
        }
        if (rect_contains(rect_search_bar_, x, y)) {
            search_focused_ = true;
            caret_timer_ = 0.0f;
            return true;
        }
    }

    // 1. CSD Window Controls, TitleBar Drag & 8-Direction Resize Handles
    if (csd_frame_.handle_mouse_down(x, y, button)) {
        search_focused_ = false;
        return true;
    }

    if (button == 1) {
        search_focused_ = false;

        // 2. VAXP Profile Top User Account Card click
        if (rect_account_card_.width() > 0.0f && rect_contains(rect_account_card_, x, y)) {
            navigate_to(SectionId::Accounts);
            return true;
        }

        // 3. Check Sidebar Tab clicks (inside clipped list rect)
        if (rect_contains(rect_sidebar_list_, x, y)) {
            for (size_t idx : visible_tab_indices_) {
                if (nav_tabs_[idx].rect.width() > 0.0f && rect_contains(nav_tabs_[idx].rect, x, y)) {
                    navigate_to(nav_tabs_[idx].id);
                    return true;
                }
            }
        }

        // 4. Delegate to Active View
        if (auto* v = get_active_view()) {
            return v->handle_pointer_down(x, y);
        }
    }
    return false;
}

void SettingsApp::handle_mouse_move(float x, float y) {
    mouse_x_ = x;
    mouse_y_ = y;

    csd_frame_.handle_mouse_move(x, y, width_, height_, scale_);

    hovered_tab_ = -1;
    if (rect_contains(rect_sidebar_list_, x, y)) {
        for (size_t idx : visible_tab_indices_) {
            if (nav_tabs_[idx].rect.width() > 0.0f && rect_contains(nav_tabs_[idx].rect, x, y)) {
                hovered_tab_ = static_cast<int>(idx);
                break;
            }
        }
    }

    if (auto* v = get_active_view()) {
        v->handle_pointer_move(x, y);
    }
}

void SettingsApp::handle_mouse_up(float x, float y, int button) {
    csd_frame_.handle_mouse_up(x, y, button);
    if (auto* v = get_active_view()) {
        v->handle_pointer_up(x, y);
    }
}

bool SettingsApp::handle_scroll(float x, float y, float dy) {
    if (rect_contains(rect_sidebar_list_, x, y) && sidebar_max_scroll_ > 0.0f) {
        float step = (std::abs(dy) > 10.0f) ? (dy * 2.0f) : (dy * 32.0f);
        sidebar_scroll_y_ = std::clamp(sidebar_scroll_y_ - step, 0.0f, sidebar_max_scroll_);
        return true;
    }
    if (auto* v = get_active_view()) {
        return v->handle_scroll(x, y, dy);
    }
    return false;
}

bool SettingsApp::handle_text_input(std::string_view text) {
    if (!search_focused_) {
        if (auto* v = get_active_view()) {
            return v->handle_text_input(text);
        }
        return false;
    }
    bool changed = false;
    for (char c : text) {
        if (static_cast<unsigned char>(c) >= 32 && c != 127 && search_query_.size() < 48) {
            search_query_.push_back(c);
            changed = true;
        }
    }
    if (changed) {
        caret_timer_ = 0.0f;
        update_filtered_tabs();
    }
    return changed;
}

bool SettingsApp::handle_key_down(int key, int mods) {
    // Ctrl+F focuses search (matches VAXP UI; supports XKB keysym & Linux evdev KEY_F=33)
    const bool has_ctrl = (mods & static_cast<int>(nisaba::backend_os::KeyMod::Ctrl)) != 0;
    if (has_ctrl && (key == 'f' || key == 'F' || key == 33)) {
        search_focused_ = true;
        caret_timer_ = 0.0f;
        return true;
    }

    if (!search_focused_) {
        if (auto* v = get_active_view()) {
            return v->handle_key_down(key, mods);
        }
        return false;
    }

    // Backspace (ASCII 8, X11 65288, Linux/Wayland 14, GLFW 259)
    if (key == 8 || key == 14 || key == 127 || key == 259 || key == 65288) {
        if (!search_query_.empty()) {
            search_query_.pop_back();
            caret_timer_ = 0.0f;
            update_filtered_tabs();
        }
        return true;
    }

    // Enter / Return (ASCII 13, Linux 28, GLFW 257, X11 65293)
    if (key == 13 || key == 28 || key == 257 || key == 65293) {
        if (!visible_tab_indices_.empty()) {
            navigate_to(nav_tabs_[visible_tab_indices_.front()].id);
        }
        search_focused_ = false;
        return true;
    }

    // Escape clears search or unfocuses
    if (key == 27 || key == 1 || key == 65307) {
        if (!search_query_.empty()) {
            search_query_.clear();
            update_filtered_tabs();
        } else {
            search_focused_ = false;
        }
        return true;
    }

    return false;
}

} // namespace settings
