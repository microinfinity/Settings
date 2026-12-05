#pragma once
/// @file power_service.hpp
/// @brief Sovereign Power & Battery Management Service for Obsidian Desktop Shell.
/// Interacts directly with net.hadess.PowerProfiles, org.freedesktop.UPower, and org.freedesktop.login1.

#include <string>
#include <vector>
#include <memory>
#include <functional>
#include <mutex>
#include <atomic>
#include <cstdint>

namespace settings::services {

enum class BatteryState : uint32_t {
    Unknown = 0,
    Charging = 1,
    Discharging = 2,
    Empty = 3,
    FullyCharged = 4,
    PendingCharge = 5,
    PendingDischarge = 6
};

struct BatteryTelemetry {
    bool has_battery{false};
    bool is_present{false};
    bool on_battery{false};
    bool on_ac{false};
    double percentage{0.0};
    BatteryState state{BatteryState::Unknown};
    double energy{0.0};              // Current Energy (Wh)
    double energy_full{0.0};         // Full Charge Energy (Wh)
    double energy_full_design{0.0};  // Design Capacity Energy (Wh)
    double energy_rate{0.0};         // Power consumption / charging rate (W)
    double voltage{0.0};             // Voltage (V)
    double capacity{0.0};            // Health percentage (0..100)
    int32_t charge_cycles{0};        // Cycle count
    int64_t time_to_empty{0};        // Seconds remaining on battery
    int64_t time_to_full{0};         // Seconds remaining until fully charged
    std::string vendor;
    std::string model;
    std::string icon_name;
};

enum class PowerProfileType {
    PowerSaver,
    Balanced,
    Performance
};

struct PowerProfileEntry {
    PowerProfileType type{PowerProfileType::Balanced};
    std::string id;                  // "power-saver", "balanced", "performance"
    std::string label;               // "Power Saver", "Balanced", "Performance"
    std::string description;         // Subtitle description
    std::string cpu_driver;          // e.g. "intel_pstate"
    bool is_active{false};
};

class PowerService {
public:
    static PowerService& instance() {
        static PowerService s_instance;
        return s_instance;
    }

    PowerService(const PowerService&) = delete;
    PowerService& operator=(const PowerService&) = delete;

    /// Initialize D-Bus connections, discover hardware, and start telemetry polling
    bool init();

    /// Gracefully shutdown background threads and free D-Bus handles
    void shutdown();

    /// Trigger immediate telemetry & profile sync from D-Bus
    void refresh();

    // ----------------------------------------------------
    // Battery Telemetry
    // ----------------------------------------------------
    [[nodiscard]] BatteryTelemetry get_battery_telemetry() const;
    [[nodiscard]] bool has_battery() const;
    [[nodiscard]] double get_percentage() const;
    [[nodiscard]] bool is_on_ac() const;
    [[nodiscard]] bool is_charging() const;
    [[nodiscard]] std::string get_state_label() const;
    [[nodiscard]] std::string get_status_badge() const;

    // ----------------------------------------------------
    // Power Profiles (net.hadess.PowerProfiles)
    // ----------------------------------------------------
    [[nodiscard]] std::vector<PowerProfileEntry> get_available_profiles() const;
    [[nodiscard]] std::string get_active_profile_id() const;
    [[nodiscard]] PowerProfileType get_active_profile_type() const;
    bool set_profile(const std::string& profile_id);
    bool set_profile(PowerProfileType type);

    // ----------------------------------------------------
    // Power Session Actions (org.freedesktop.login1)
    // ----------------------------------------------------
    bool lock_screen();
    bool suspend();
    bool reboot();
    bool power_off();
    bool logout();

    // ----------------------------------------------------
    // Screen Blanking / Sleep Timeout Preference
    // ----------------------------------------------------
    [[nodiscard]] int get_sleep_timeout_minutes() const;
    void set_sleep_timeout_minutes(int minutes);

    // ----------------------------------------------------
    // Callbacks
    // ----------------------------------------------------
    using TelemetryCallback = std::function<void(const BatteryTelemetry&)>;
    using ProfileCallback = std::function<void(const std::string& active_profile)>;

    void set_on_telemetry_changed(TelemetryCallback cb);
    void set_on_profile_changed(ProfileCallback cb);

private:
    PowerService();
    ~PowerService();

    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace settings::services
