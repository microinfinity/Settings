#pragma once
/// @file bluetooth_service.hpp
/// @brief Sovereign BlueZ D-Bus integration for Obsidian Desktop Shell.
/// Provides real-time Bluetooth adapter power management, device discovery,
/// connection state tracking, and rfkill synchronization without external toolkit dependencies.

#include <string>
#include <vector>
#include <memory>
#include <functional>
#include <mutex>
#include <atomic>
#include <cstdint>

namespace settings::services {

struct BluetoothDevice {
    std::string object_path;  // D-Bus object path: /org/bluez/hci0/dev_XX_...
    std::string name;         // Friendly display name (e.g. "Sony WH-1000XM4")
    std::string address;      // MAC address
    std::string icon;         // BlueZ icon hint (e.g. "audio-headset")
    int16_t rssi{0};          // Signal strength in dBm
    bool paired{false};
    bool connected{false};
    bool trusted{false};
};

struct BluetoothAuthRequest {
    std::string type;         // "pin", "confirm", "display_pin", "display_passkey"
    std::string device_path;  // D-Bus object path of device
    std::string device_name;  // Friendly name or address
    std::string pin;          // PIN if requested/displayed
    uint32_t passkey{0};      // Numeric passkey if requested/displayed
};

class BluetoothService {
public:
    static BluetoothService& instance() {
        static BluetoothService s_instance;
        return s_instance;
    }

    BluetoothService(const BluetoothService&) = delete;
    BluetoothService& operator=(const BluetoothService&) = delete;

    /// Initializes connection to system D-Bus and BlueZ daemon
    bool init();

    /// Shuts down worker thread and releases D-Bus resources
    void shutdown();

    /// Whether Bluetooth adapter is available in the system
    [[nodiscard]] bool has_adapter() const;

    /// Adapter powered state (true = on, false = off)
    [[nodiscard]] bool is_powered() const;

    /// Set adapter powered state
    void set_powered(bool powered);

    /// Toggle adapter powered state on/off
    void toggle_powered();

    /// Adapter name / alias
    [[nodiscard]] std::string adapter_name() const;

    /// Adapter D-Bus object path (e.g. "/org/bluez/hci0")
    [[nodiscard]] std::string adapter_path() const;

    /// Currently connected device name (returns first connected device, or empty string if none)
    [[nodiscard]] std::string connected_device_name() const;

    /// List of all known/paired/discovered devices
    [[nodiscard]] std::vector<BluetoothDevice> get_devices() const;

    /// Start a discovery / scan pass
    void start_discovery();

    /// Stop an active discovery / scan pass
    void stop_discovery();

    /// Whether an active discovery pass is currently in progress
    [[nodiscard]] bool is_discovering() const;

    /// Connect to a device by object path
    void connect_device(const std::string& object_path);

    /// Disconnect a connected device by object path
    void disconnect_device(const std::string& object_path);

    /// Pair with an unpaired device by object path, with optional PIN
    void pair_device(const std::string& object_path, const std::string& pin = "0000");

    /// Confirm or reject an active authentication request (passkey confirmation or authorization)
    void confirm_pairing(bool accept);

    /// Forget / remove a paired device by object path
    void remove_device(const std::string& object_path);

    /// Register a callback invoked whenever adapter state, power, or devices change
    void set_on_changed(std::function<void()> cb);

    /// Register callback invoked when BlueZ requests pairing authentication
    void set_on_auth_requested(std::function<void(const BluetoothAuthRequest&)> cb);

    /// Register callback invoked when BlueZ cancels pairing authentication
    void set_on_auth_cancelled(std::function<void()> cb);

private:
    BluetoothService();
    ~BluetoothService();

    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace settings::services
