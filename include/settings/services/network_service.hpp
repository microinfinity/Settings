#pragma once
/// @file network_service.hpp
/// @brief Sovereign NetworkManager D-Bus client for Obsidian Desktop Shell.
/// Provides real-time Wi-Fi radio management, active connection monitoring (Wi-Fi & Ethernet),
/// access point scanning, and rfkill synchronization without external toolkit dependencies.

#include <string>
#include <vector>
#include <memory>
#include <functional>
#include <mutex>
#include <atomic>
#include <cstdint>

namespace settings::services {

struct WifiAccessPoint {
    std::string ssid;
    std::string bssid;
    uint8_t strength{0};  // 0 - 100%
    uint32_t frequency{0}; // MHz
    bool secured{false};
    bool saved{false};
    bool connected{false};
};

struct NetworkState {
    bool wifi_enabled{false};
    bool is_connected{false};
    bool is_ethernet{false};
    bool is_wifi{false};
    std::string active_ssid;
    uint8_t wifi_strength{0};
    std::string connection_name; // e.g. "HomeNetwork" or "Wired connection 1"
    std::string interface_name;  // e.g. "wlp0s20f3" or "enp0s31f6"
    std::vector<WifiAccessPoint> access_points;
};

class NetworkService {
public:
    static NetworkService& instance() {
        static NetworkService s_instance;
        return s_instance;
    }

    NetworkService(const NetworkService&) = delete;
    NetworkService& operator=(const NetworkService&) = delete;

    /// Initializes connection to system D-Bus and NetworkManager daemon
    bool init();

    /// Shuts down worker thread and releases resources
    void shutdown();

    /// Whether Wi-Fi radio is enabled
    [[nodiscard]] bool is_wifi_enabled() const;

    /// Set Wi-Fi radio enabled/disabled
    void set_wifi_enabled(bool enabled);

    /// Toggle Wi-Fi radio on/off
    void toggle_wifi();

    /// Whether any network link is actively connected (Ethernet or Wi-Fi)
    [[nodiscard]] bool is_connected() const;

    /// Whether active link is wired Ethernet
    [[nodiscard]] bool is_ethernet() const;

    /// Whether active link is Wi-Fi
    [[nodiscard]] bool is_wifi() const;

    /// Formatted active connection title/SSID
    [[nodiscard]] std::string active_connection_name() const;

    /// Active Wi-Fi signal strength (0 - 100%)
    [[nodiscard]] uint8_t wifi_signal_strength() const;

    /// List of available Wi-Fi access points
    [[nodiscard]] std::vector<WifiAccessPoint> get_access_points() const;

    /// List of saved SSIDs configured in NetworkManager
    [[nodiscard]] std::vector<std::string> get_saved_networks() const;

    /// Requests a Wi-Fi scan for nearby networks
    void scan_wifi();

    /// Connect to a Wi-Fi network by SSID
    void connect_network(const std::string& ssid, const std::string& password = "");

    /// Disconnect from current Wi-Fi network
    void disconnect_network();

    /// Forget / remove a saved network profile
    void forget_network(const std::string& ssid);

    /// Register a callback invoked whenever network or Wi-Fi state changes
    void set_on_changed(std::function<void()> cb);

private:
    NetworkService();
    ~NetworkService();

    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace settings::services
