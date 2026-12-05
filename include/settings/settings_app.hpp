#pragma once
/// @file settings_app.hpp
/// @brief Main Settings application coordinator, VAXP window layout, sidebar navigation, and live search.

#include "nisaba/gpu/gpu_canvas.hpp"
#include "nisaba/animation/spring_controller.hpp"
#include "settings/theme.hpp"
#include "settings/csd_frame.hpp"
#include "settings/global_menu_exporter.hpp"
#include "settings/views/view_base.hpp"
#include "settings/views/accounts_view.hpp"
#include "settings/views/wifi_view.hpp"
#include "settings/views/bluetooth_view.hpp"
#include "settings/views/ethernet_view.hpp"
#include "settings/views/network_views.hpp"
#include "settings/views/display_view.hpp"
#include "settings/views/obsidian_view.hpp"
#include "settings/views/capture_view.hpp"
#include "settings/views/windows_view.hpp"
#include "settings/views/effects_view.hpp"
#include "settings/views/sound_view.hpp"
#include "settings/views/mouse_view.hpp"
#include "settings/views/keyboard_view.hpp"
#include "settings/views/compositor_collections_views.hpp"
#include "settings/views/general_views.hpp"
#include "settings/views/system_region_view.hpp"
#include "settings/views/system_view.hpp"
#include "settings/views/power_view.hpp"

#include <atomic>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace settings {

struct NavTab {
    SectionId id;
    std::string name;
    std::string group;
    std::string keywords;
    nisaba::Color icon_color;
    nisaba::Rect rect;
    bool is_subpage{false};
    SectionId parent_id{SectionId::Wifi};
};

class SettingsApp {
public:
    SettingsApp(float width = 1020.0f, float height = 680.0f);
    ~SettingsApp();

    void set_window_and_platform(nisaba::backend_os::Window* win, nisaba::backend_os::Platform* plat);

    void update(float dt);
    void render(nisaba::gpu::GpuCanvas& canvas);
    void resize(float width, float height);

    bool handle_mouse_down(float x, float y, int button = 1);
    void handle_mouse_move(float x, float y);
    void handle_mouse_up(float x, float y, int button = 1);
    bool handle_scroll(float x, float y, float dy);
    bool handle_text_input(std::string_view text);
    bool handle_key_down(int key, int mods);

    [[nodiscard]] float width() const noexcept { return width_; }
    [[nodiscard]] float height() const noexcept { return height_; }
    [[nodiscard]] SectionId current_section() const noexcept { return current_section_; }
    void open_section(SectionId id);
    [[nodiscard]] bool is_search_active() const noexcept { return search_focused_ || !search_query_.empty(); }
    [[nodiscard]] bool should_quit() const noexcept { return should_quit_; }

private:
    CsdFrame csd_frame_;
    GlobalMenuExporter global_menu_;
    bool should_quit_{false};
    [[nodiscard]] GlobalMenuState build_global_menu_state() const;
    void handle_global_menu_action(const GlobalMenuDispatch& act);
    float width_{1020.0f};
    float height_{680.0f};
    UnitScale scale_;
    Palette palette_{Palette::stock()};
    Palette target_palette_{Palette::stock()};
    std::string theme_mode_{"dark"};
    nisaba::Color theme_seed_{nisaba::Color::from_rgba8(80, 227, 194, 255)};
    std::string theme_state_path_;
    std::filesystem::file_time_type last_theme_mtime_{};
    float theme_check_timer_{0.0f};
    float window_opacity_{0.85f};
    std::atomic<float> target_window_opacity_{0.85f};

    void check_theme_update();
    void apply_theme(const std::string& mode);

    enum class PageTransitionMode {
        None,
        SlideUp,      // Sidebar moved downward (new page enters from bottom)
        SlideDown,    // Sidebar moved upward (new page enters from top)
        SlideForward, // Header '>' Forward (new page enters from right)
        SlideBack     // Header '<' Back (new page enters from left)
    };

    SectionId current_section_{SectionId::Wifi};
    SectionId prev_section_{SectionId::Wifi};
    PageTransitionMode transition_mode_{PageTransitionMode::None};
    nisaba::animation::SpringController page_anim_{
        nisaba::animation::SpringDescription::from_ratio_and_frequency(1.0f, 22.0f, 1.0f), 1.0f};
    std::vector<SectionId> nav_history_{SectionId::Wifi};
    size_t nav_history_idx_{0};
    int hovered_tab_{-1};
    float mouse_x_{-1.0f};
    float mouse_y_{-1.0f};

    // Sidebar navigation & live search
    std::vector<NavTab> nav_tabs_;
    std::vector<size_t> visible_tab_indices_;
    nisaba::Rect rect_sidebar_list_;
    nisaba::Rect rect_account_card_;
    nisaba::Rect rect_search_bar_;
    nisaba::Rect rect_search_clear_;
    UserAccountInfo current_user_;
    nisaba::Rect rect_nav_pill_;
    nisaba::Rect rect_nav_back_;
    nisaba::Rect rect_nav_fwd_;

    std::string search_query_;
    bool search_focused_{false};
    float caret_timer_{0.0f};
    float sidebar_scroll_y_{0.0f};
    float sidebar_max_scroll_{0.0f};

    void navigate_to(SectionId id, bool push_history = true);
    void push_subpage(SectionId id);
    void start_page_transition(SectionId target, PageTransitionMode mode);
    [[nodiscard]] SectionId sidebar_highlight_section() const noexcept;
    [[nodiscard]] int tab_order_index(SectionId id) const noexcept;
    [[nodiscard]] std::string title_for(SectionId id) const;
    void update_filtered_tabs();

    // Views
    std::unique_ptr<AccountsView> accounts_view_;
    std::unique_ptr<WifiView> wifi_view_;
    std::unique_ptr<BluetoothView> bluetooth_view_;
    std::unique_ptr<EthernetView> ethernet_view_;
    std::unique_ptr<NetworkView> network_view_;
    std::unique_ptr<NetworkVpnView> network_vpn_view_;
    std::unique_ptr<NetworkProxyView> network_proxy_view_;
    std::unique_ptr<NetworkHotspotView> network_hotspot_view_;
    std::unique_ptr<DisplayView> display_view_;
    std::unique_ptr<ObsidianView> obsidian_view_;
    std::unique_ptr<CaptureView> capture_view_;
    std::unique_ptr<WindowsView> windows_view_;
    std::unique_ptr<WindowRulesView> window_rules_view_;
    std::unique_ptr<EffectsView> effects_view_;
    std::unique_ptr<SoundView> sound_view_;
    std::unique_ptr<MouseView> mouse_view_;
    std::unique_ptr<KeyboardView> keyboard_view_;
    std::unique_ptr<ShortcutsView> shortcuts_view_;
    std::unique_ptr<DefaultAppsView> default_apps_view_;
    std::unique_ptr<StartupAppsView> startup_apps_view_;
    std::unique_ptr<SoftwareUpdateView> software_update_view_;
    std::unique_ptr<SystemRegionView> system_region_view_;
    std::unique_ptr<SystemView> system_view_;
    std::unique_ptr<PowerView> power_view_;

    ISettingView* get_view(SectionId id);
    ISettingView* get_active_view();
};

} // namespace settings
