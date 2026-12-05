#pragma once
/// @file global_menu_exporter.hpp
/// @brief Sovereign D-Bus Global Menu exporter (com.canonical.dbusmenu + com.canonical.AppMenu.Registrar)
///        directly over raw libdbus (dbus-1) for Obsidian Settings.

#include "settings/views/view_base.hpp"

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace settings {

enum class GlobalMenuActionKind : uint16_t {
    None = 0,
    OpenSection,
    FocusSearch,
    ClearSearch,
    GoBack,
    GoForward,
    SetThemeDark,
    SetThemeLive,
    SetThemeLight,
    QuitApp,
};

struct GlobalMenuDispatch {
    GlobalMenuActionKind kind{GlobalMenuActionKind::None};
    SectionId            section{SectionId::Wifi};
};

struct GlobalMenuState {
    SectionId   current_section{SectionId::Wifi};
    std::string theme_mode{"dark"};
    bool        can_go_back{false};
    bool        can_go_forward{false};
    bool        has_search_query{false};

    [[nodiscard]] bool operator==(const GlobalMenuState& o) const noexcept {
        return current_section == o.current_section &&
               theme_mode == o.theme_mode &&
               can_go_back == o.can_go_back &&
               can_go_forward == o.can_go_forward &&
               has_search_query == o.has_search_query;
    }
};

class GlobalMenuExporter {
public:
    GlobalMenuExporter() = default;
    ~GlobalMenuExporter();

    GlobalMenuExporter(const GlobalMenuExporter&) = delete;
    GlobalMenuExporter& operator=(const GlobalMenuExporter&) = delete;

    /// Connects to the session D-Bus, exports /com/canonical/menu, and registers with AppMenu.Registrar.
    void start(const GlobalMenuState& initial_state);

    /// Unregisters and stops the background D-Bus worker thread cleanly.
    void stop();

    /// Updates menu checkmarks/enabled state (emits LayoutUpdated when changed).
    void sync_state(const GlobalMenuState& state);

    /// Drains queued menu item activations on the main GUI thread.
    [[nodiscard]] std::vector<GlobalMenuDispatch> take_pending_actions();

private:
    void worker_loop();

    std::atomic<bool> running_{false};
    std::atomic<bool> layout_dirty_{false};
    std::thread worker_;

    std::mutex state_mu_;
    GlobalMenuState state_{};
    uint32_t revision_{1};
    std::vector<GlobalMenuDispatch> pending_actions_;
};

} // namespace settings

