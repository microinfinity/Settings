#pragma once
/// @file config_service.hpp
/// @brief Sovereign Configuration & Settings Engine for Obsidian Desktop Shell.
/// Manages user settings, wallpaper persistence, themes, widgets, and live inotify reload.

#include <string>
#include <vector>
#include <functional>
#include <mutex>
#include <atomic>
#include <thread>

namespace settings::services {

struct WallpaperConfig {
    std::string path;
    std::string mode{"crop"};
    bool slideshow{false};
    int slideshow_interval_min{15};
};

struct AppearanceConfig {
    std::string bar_style{"frame"}; // "frame" or "island"
    std::string theme{"dark"};       // "dark", "light", or "live"
    bool audio_visualizer{true};
    float border_radius{18.0f};
    std::string accent_color{"#50e3c2"};
    float island_panel_opacity{0.30f};
    float island_capsule_opacity{0.30f};
    float island_window_opacity{0.65f};
    float island_dock_opacity{0.30f};
    float apps_opacity{0.85f};
    float launcher_blur_strength{0.50f};
};

struct WidgetsConfig {
    bool show_fraction_clock{true};
    bool clock_24h{true};
    bool show_sysmon{true};
    std::string sysmon_position{"bottom-right"};
};

struct ControlCenterConfig {
    bool caffeine{false};
    bool night_light{false};
    bool dnd{false};
};

struct DrawerPlacementConfig {
    std::string edge{"left"};
    float anchor{-1.0f};
};

struct DrawersConfig {
    DrawerPlacementConfig launcher{"left", -1.0f};
    DrawerPlacementConfig control_center{"left", -1.0f};
    DrawerPlacementConfig calendar{"left", -1.0f};
    DrawerPlacementConfig notifications{"left", -1.0f};
    DrawerPlacementConfig wallpaper{"left", -1.0f};
};

struct DockConfig {
    bool enabled{true};
    bool auto_hide{true};
    bool intelli_hide{true};
    float scale{1.0f};
    float icon_scale{1.0f};
    float hover_scale{1.0f};
    std::string position{"bottom"};
    std::vector<std::string> pinned_apps{"kitty", "firefox", "nautilus", "code"};
};

struct IdleConfig {
    bool enabled{true};
    int dim_timeout_sec{180};
    int dim_percent{15};
    int lock_timeout_sec{300};
    int suspend_timeout_sec{900};
    bool lock_before_sleep{true};
};

struct NotificationsConfig {
    int max_visible{6};
};

struct CaptureConfig {
    std::string screenshot_dir;          // empty => ~/Pictures/Screenshots
    std::string screenshot_format{"png"}; // "png", "jpg", "webp"
    int screenshot_quality{92};           // 50..100
    bool screenshot_cursor{false};
    bool screenshot_auto_copy{true};

    std::string video_dir;               // empty => ~/Videos/Recordings
    int video_fps{0};                    // 0 = Auto (Match Display Hz)
    std::string video_quality{"high"};   // "low", "medium", "high", "ultra"
    std::string video_codec{"auto"};     // "auto", "hevc", "h264", "av1"
    bool video_cursor{true};
};

struct ShellConfig {
    WallpaperConfig wallpaper;
    AppearanceConfig appearance;
    WidgetsConfig widgets;
    ControlCenterConfig control_center;
    DrawersConfig drawers;
    DockConfig dock;
    IdleConfig idle;
    NotificationsConfig notifications;
    CaptureConfig capture;
};

class ConfigService {
public:
    static ConfigService& instance() {
        static ConfigService s_instance;
        return s_instance;
    }

    ConfigService(const ConfigService&) = delete;
    ConfigService& operator=(const ConfigService&) = delete;

    /// Initializes config directory, loads settings from shell.conf, and starts watcher
    bool init();

    /// Graceful shutdown of watcher thread
    void shutdown();

    /// Reloads configuration from disk
    bool reload();

    /// Saves current in-memory configuration to shell.conf
    bool save();

    /// Access current configuration snapshot
    [[nodiscard]] ShellConfig get() const;

    /// Path to current configuration file
    [[nodiscard]] std::string config_path() const;

    // Direct setters (automatically persist to disk)
    void set_wallpaper_path(const std::string& path);
    void set_wallpaper_slideshow(bool enabled);
    void set_wallpaper_slideshow_interval(int minutes);
    void set_bar_style(const std::string& style);
    void set_theme(const std::string& theme);
    void set_audio_visualizer(bool enabled);
    void set_island_panel_opacity(float opacity);
    void set_island_capsule_opacity(float opacity);
    void set_island_window_opacity(float opacity);
    void set_island_dock_opacity(float opacity);
    void set_apps_opacity(float opacity);
    void set_launcher_blur_strength(float strength);
    void set_show_fraction_clock(bool show);
    void set_clock_24h(bool is_24h);
    void set_show_sysmon(bool show);
    void set_caffeine(bool enabled);
    void set_night_light(bool enabled);
    void set_dnd(bool enabled);
    void set_drawer_placement(const std::string& name, const std::string& edge, float anchor);
    void set_dock_enabled(bool enabled);
    void set_dock_auto_hide(bool auto_hide);
    void set_dock_intelli_hide(bool intelli_hide);
    void set_dock_scale(float scale);
    void set_dock_icon_scale(float icon_scale);
    void set_dock_hover_scale(float hover_scale);
    void set_dock_position(const std::string& position);
    void set_dock_pinned_apps(const std::vector<std::string>& apps);

    // Idle & Power Management (live via obsidian-shell.sock)
    void set_idle_enabled(bool enabled);
    void set_idle_dim_timeout(int sec);
    void set_idle_dim_percent(int pct);
    void set_idle_lock_timeout(int sec);
    void set_idle_suspend_timeout(int sec);
    void set_idle_lock_before_sleep(bool enabled);
    void set_notifications_max_visible(int count);

    // Screenshot & Screen Recording (live via obsidian-shell.sock)
    void set_capture_screenshot_dir(const std::string& dir);
    void set_capture_screenshot_format(const std::string& fmt);
    void set_capture_screenshot_quality(int quality);
    void set_capture_screenshot_cursor(bool show);
    void set_capture_screenshot_auto_copy(bool enabled);
    void set_capture_video_dir(const std::string& dir);
    void set_capture_video_fps(int fps);
    void set_capture_video_quality(const std::string& quality);
    void set_capture_video_codec(const std::string& codec);
    void set_capture_video_cursor(bool show);

    /// Callback fired whenever config changes (either via setter or external disk edit)
    using ConfigChangedCallback = std::function<void(const ShellConfig&)>;
    void set_on_changed(ConfigChangedCallback cb);

    /// Send a direct action command (e.g. "LOCK", "UNLOCK", "SAVE", "PING") to obsidian_shell IPC socket
    bool ipc_send_command(const std::string& cmd);

private:
    ConfigService() = default;
    ~ConfigService();

    void ensure_config_dir_exists();
    void write_default_config(const std::string& filepath);
    void parse_config_file(const std::string& filepath);
    void serialize_config_file(const std::string& filepath);
    void start_watcher(const std::string& dir_path, const std::string& filename);
    void stop_watcher();

    // Direct Unix Socket IPC client ($XDG_RUNTIME_DIR/obsidian-shell.sock)
    bool ipc_fetch_all();
    bool ipc_send_set(const std::string& key, const std::string& value);
    bool apply_key_value_locked(const std::string& key, const std::string& value);
    void start_ipc_subscriber();
    void stop_ipc_subscriber();

    mutable std::mutex mutex_;
    ShellConfig config_;
    std::string config_dir_;
    std::string config_file_;
    ConfigChangedCallback on_changed_cb_{nullptr};

    std::atomic<bool> ipc_sub_running_{false};
    std::thread ipc_sub_thread_;
    int ipc_sub_stop_pipe_[2]{-1, -1};

    std::atomic<bool> watcher_running_{false};
    std::thread watcher_thread_;
    int inotify_fd_{-1};
    int inotify_wd_{-1};
    int stop_pipe_[2]{-1, -1};
};

} // namespace settings::services
