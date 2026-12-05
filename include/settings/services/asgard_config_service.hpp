#pragma once
/// @file asgard_config_service.hpp
/// @brief Live UNIX Domain Socket IPC client for Niflheim Wayland Compositor (ControlSocket v1).
/// Supports all 174+ scalar properties, batch updates, dispatch, and all 10 live collections.

#include <atomic>
#include <functional>
#include <mutex>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace settings::services {

struct AsgardKeyboardConfig {
    std::string layout{"us,ara"};
    std::string options{"grp:win_space_toggle"};
    std::string model;
    std::string variant;
    std::string rules;
    int repeat_rate{18};
    int repeat_delay{600};
    bool taskbar_preview_enabled{true};
    bool taskbar_preview_minimized_only{true};
};

struct AsgardTouchpadConfig {
    bool tap_to_click{true};
    std::string tap_button_map{"lrm"};
    bool tap_and_drag{true};
    bool drag_lock{false};
    bool natural_scroll{false};
    bool disable_while_typing{true};
    bool middle_emulation{false};
    std::string click_method{"default"};
    std::string scroll_method{"two_finger"};
    std::string accel_profile{"default"};
    float accel_speed{0.0f};
    std::string send_events_mode{"enabled"};
    bool swipe_gestures{true};
    float swipe_threshold{100.0f};
    bool swipe_continuous{false};
    bool edge_swipes{false};
    bool edge_left_brightness{true};
    bool edge_right_volume{true};
    float edge_width{0.08f};
    float edge_sensitivity{1.0f};
    float edge_step{2.0f};
};

struct AsgardAudioConfig {
    bool enabled{true};
    float step_percent{5.0f};
    float max_volume{100.0f};
    bool allow_boost{false};
    bool unmute_on_change{true};
    std::string backend{"auto"};
    std::string sink;
    std::string source;
};

struct AsgardBrightnessConfig {
    bool enabled{true};
    float step_percent{5.0f};
    float min_brightness{5.0f};
    bool gamma_fallback{true};
    std::string backend{"auto"};
    std::string device;
};

struct AsgardBorderConfig {
    bool enabled{true};
    std::string style{"none"};
    float pixel_scale{3.0f};
    int thickness{1};
    int top_thickness{0};
    int border_radius{15};
    bool no_radius_when_single{false};
    bool no_border_when_single{false};
    float squircle_power{2.0f};
    bool shadows{true};
    bool shadow_only_floating{false};
    bool layer_shadows{false};
    int shadows_size{16};
    float shadows_blur{18.0f};
    int shadows_position_x{0};
    int shadows_position_y{4};
    std::string active_color{"#408cf2"};
    std::string inactive_color{"#2e2930"};
    std::string accent_color{"#8c59f2"};
    std::string shadows_color{"#00000080"};
    std::string scratchpad_color{"#50e3c2"};
    std::string global_color{"#5e6ad2"};
    std::string overlay_color{"#03b4cb"};
    std::string urgent_color{"#f16884"};
    std::string maximize_screen_color{"#2ec347"};
    std::string drop_color{"#3385ff"};
    std::string custom_shader;
};

struct AsgardBlurConfig {
    bool enabled{true};
    bool blur_layer{true};
    bool blur_optimized{true};
    float radius{3.0f};
    int passes{2};
    float brightness{1.0f};
    float contrast{1.0f};
    float noise{0.02f};
    float vibrancy{0.0f};
    bool fp16_backdrop{false};
    std::string material{"kawase"}; // kawase | glass | frosted | crystal
};

struct AsgardWindowConfig {
    bool animations{true};
    std::string default_layout{"floating"};
    bool edge_snap{true};
    bool enable_floating_snap{true};
    int snap_distance{20};
    int edge_snap_threshold{16};
    int edge_snap_corner_size{60};
    float edge_snap_preview_alpha{0.25f};
    int taskbar_preview_width{260};
    int taskbar_preview_height{160};
    int taskbar_preview_delay_ms{200};
    bool drag_tile_to_tile{true};
    bool drag_tile_small{true};
    int drag_corner{0};
    bool enable_gaps{true};
    bool smartgaps{false};
    int gap_outer_left{10};
    int gap_outer_right{10};
    int gap_outer_top{40};
    int gap_outer_bottom{50};
    int gappih{5};
    int gappiv{5};
    bool new_is_master{true};
    int default_nmaster{1};
    float default_mfact{0.55f};
    int dwindle_vsplit{0};
    int dwindle_hsplit{0};
    bool dwindle_smart_split{true};
    bool dwindle_preserve_split{true};
    bool dwindle_smart_resize{true};
    bool dwindle_drop_simple_split{false};
    float dwindle_split_ratio{0.5f};
    std::string circle_layout;
    int scroller_structs{20};
    float scroller_default_proportion{0.5f};
    float scroller_default_proportion_single{1.0f};
    bool scroller_ignore_proportion_single{false};
    bool scroller_focus_center{false};
    bool scroller_prefer_center{false};
    bool scroller_prefer_overspread{true};
    std::string scroller_proportion_preset;
    float focused_opacity{1.0f};
    float unfocused_opacity{1.0f};
    int overview_gappi{8};
    int overview_gappo{24};
    bool ov_tab_mode{false};
    bool enable_hotarea{true};
    int hotarea_corner{2};
    int hotarea_size{10};
    float scratchpad_width_ratio{0.8f};
    float scratchpad_height_ratio{0.8f};
    bool single_scratchpad{true};
    bool scratchpad_cross_monitor{true};
    int anim_open_ms{220};
    int anim_close_ms{180};
    int anim_morph_ms{200};
    int animation_duration_focus{150};
    bool animation_fade_in{true};
    bool animation_fade_out{true};
    float fadein_begin_opacity{0.0f};
    float fadeout_begin_opacity{1.0f};
    std::string animation_type_open{"slide"};
    std::string animation_type_close{"fade"};
};

struct AsgardFocusConfig {
    bool sloppy_focus{false};
    bool warp_cursor{false};
    bool drag_warp_cursor{false};
    bool focus_cross_monitor{true};
    bool exchange_cross_monitor{true};
    bool focus_cross_tag{false};
    bool view_current_to_back{true};
    bool edge_scroller_pointer_focus{false};
    bool focus_on_activate{true};
    int axis_bind_apply_timeout_ms{100};
};

struct AsgardEffectsConfig {
    std::string workspace_transition{"cube"};
    int workspace_transition_ms{420};
    float workspace_cube_zoom{1.15f};
    float workspace_cube_tilt{5.5f};
    float workspace_cube_deform{0.0f};
    float workspace_cube_shading{0.48f};
    bool window_shader_enabled{false};
    std::string window_shader;
    bool screen_shader_enabled{false};
    std::string screen_shader;
    bool open_shader_enabled{false};
    std::string open_shader;
    bool close_shader_enabled{false};
    std::string close_shader;
};

struct AsgardDisplayConfig {
    int width{1920};
    int height{1080};
    float scale{1.0f};
    std::string wallpaper;
    std::string wallpaper_mode{"fill"};
};

struct AsgardConfig {
    AsgardKeyboardConfig keyboard;
    AsgardTouchpadConfig touchpad;
    AsgardAudioConfig audio;
    AsgardBrightnessConfig brightness;
    AsgardBorderConfig border;
    AsgardBlurConfig blur;
    AsgardWindowConfig window;
    AsgardFocusConfig focus;
    AsgardEffectsConfig effects;
    AsgardDisplayConfig display;
    bool sloppyfocus{false}; // mirrors focus.sloppy_focus
    bool autostart_shell{true};
};

class AsgardConfigService {
public:
    static AsgardConfigService& instance() {
        static AsgardConfigService s_instance;
        return s_instance;
    }

    AsgardConfigService(const AsgardConfigService&) = delete;
    AsgardConfigService& operator=(const AsgardConfigService&) = delete;

    bool init();
    void shutdown();
    bool reload();

    [[nodiscard]] AsgardConfig get() const;
    [[nodiscard]] std::string config_path() const;
    [[nodiscard]] std::string socket_path() const;
    [[nodiscard]] bool is_connected() const;
    [[nodiscard]] bool exists() const;

    /// Direct live single-property update over Niflheim ControlSocket.
    bool set_key(const std::string& section, const std::string& key, const std::string& value);
    /// Direct live batched multi-property update over Niflheim ControlSocket (single frame).
    bool set_keys(const std::string& section, const std::vector<std::pair<std::string, std::string>>& updates);

    /// Live collection operations (`bind`, `bindr`, `mousebind`, `axisbind`, `gesturebind`,
    /// `windowrule`, `tagrule`, `layerrule`, `env`, `exec`, `exec-once`).
    [[nodiscard]] std::vector<std::string> list_collection(const std::string& collection);
    bool add_collection_item(const std::string& collection, const std::string& value);
    bool remove_collection_item(const std::string& collection, int index);
    bool clear_collection(const std::string& collection);

    /// Invokes a live compositor action (e.g. "toggle_blur", "workspace", "set_layout").
    bool dispatch(const std::string& action, const std::string& arg = "");
    /// Requests an immediate atomic save from the compositor.
    bool save_now();

    // Typed helpers
    bool set_bool(const std::string& section, const std::string& key, bool value);
    bool set_int(const std::string& section, const std::string& key, int value);
    bool set_float(const std::string& section, const std::string& key, float value, int decimals = 2);

private:
    AsgardConfigService() = default;
    ~AsgardConfigService();

    void resolve_socket_path_locked();
    bool send_request_locked(const std::string& json_line, std::string& out_response);
    bool sync_from_compositor_locked();
    void apply_local_property_locked(const std::string& canonical_key, const std::string& val);

    mutable std::mutex mutex_;
    AsgardConfig config_;
    std::string socket_path_;
    std::string config_file_;
    bool connected_{false};
    std::atomic<bool> initialized_{false};
};

} // namespace settings::services
