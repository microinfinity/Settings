#include "settings/services/power_service.hpp"
#include "settings/services/config_service.hpp"
#include <iostream>
#include <vector>
#include <string>
#include <thread>
#include <chrono>
#include <cstring>
#include <cstdlib>
#include <unistd.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <poll.h>
#include <dbus/dbus.h>

namespace settings::services {

namespace {

const char* DBUS_PROPS_IFACE = "org.freedesktop.DBus.Properties";
const char* PPD_BUS = "net.hadess.PowerProfiles";
const char* PPD_PATH = "/net/hadess/PowerProfiles";
const char* PPD_IFACE = "net.hadess.PowerProfiles";

const char* UPOWER_BUS = "org.freedesktop.UPower";
const char* UPOWER_PATH = "/org/freedesktop/UPower";
const char* UPOWER_IFACE = "org.freedesktop.UPower";
const char* UPOWER_DEVICE_IFACE = "org.freedesktop.UPower.Device";

const char* LOGIN1_BUS = "org.freedesktop.login1";
const char* LOGIN1_PATH = "/org/freedesktop/login1";
const char* LOGIN1_MANAGER_IFACE = "org.freedesktop.login1.Manager";

std::string read_basic_string(DBusMessageIter* iter) {
    if (!iter) return {};
    int type = dbus_message_iter_get_arg_type(iter);
    if (type == DBUS_TYPE_STRING || type == DBUS_TYPE_OBJECT_PATH) {
        const char* s = nullptr;
        dbus_message_iter_get_basic(iter, &s);
        return s ? std::string(s) : std::string();
    }
    return {};
}

bool read_variant_bool(DBusMessageIter* iter, bool default_val = false) {
    if (!iter || dbus_message_iter_get_arg_type(iter) != DBUS_TYPE_VARIANT) return default_val;
    DBusMessageIter sub;
    dbus_message_iter_recurse(iter, &sub);
    if (dbus_message_iter_get_arg_type(&sub) == DBUS_TYPE_BOOLEAN) {
        dbus_bool_t b = FALSE;
        dbus_message_iter_get_basic(&sub, &b);
        return b != FALSE;
    }
    return default_val;
}

uint32_t read_variant_uint32(DBusMessageIter* iter, uint32_t default_val = 0) {
    if (!iter || dbus_message_iter_get_arg_type(iter) != DBUS_TYPE_VARIANT) return default_val;
    DBusMessageIter sub;
    dbus_message_iter_recurse(iter, &sub);
    int type = dbus_message_iter_get_arg_type(&sub);
    if (type == DBUS_TYPE_UINT32) {
        uint32_t val = 0;
        dbus_message_iter_get_basic(&sub, &val);
        return val;
    }
    return default_val;
}

int32_t read_variant_int32(DBusMessageIter* iter, int32_t default_val = 0) {
    if (!iter || dbus_message_iter_get_arg_type(iter) != DBUS_TYPE_VARIANT) return default_val;
    DBusMessageIter sub;
    dbus_message_iter_recurse(iter, &sub);
    int type = dbus_message_iter_get_arg_type(&sub);
    if (type == DBUS_TYPE_INT32) {
        int32_t val = 0;
        dbus_message_iter_get_basic(&sub, &val);
        return val;
    }
    return default_val;
}

int64_t read_variant_int64(DBusMessageIter* iter, int64_t default_val = 0) {
    if (!iter || dbus_message_iter_get_arg_type(iter) != DBUS_TYPE_VARIANT) return default_val;
    DBusMessageIter sub;
    dbus_message_iter_recurse(iter, &sub);
    int type = dbus_message_iter_get_arg_type(&sub);
    if (type == DBUS_TYPE_INT64) {
        int64_t val = 0;
        dbus_message_iter_get_basic(&sub, &val);
        return val;
    } else if (type == DBUS_TYPE_UINT64) {
        uint64_t val = 0;
        dbus_message_iter_get_basic(&sub, &val);
        return static_cast<int64_t>(val);
    }
    return default_val;
}

double read_variant_double(DBusMessageIter* iter, double default_val = 0.0) {
    if (!iter || dbus_message_iter_get_arg_type(iter) != DBUS_TYPE_VARIANT) return default_val;
    DBusMessageIter sub;
    dbus_message_iter_recurse(iter, &sub);
    int type = dbus_message_iter_get_arg_type(&sub);
    if (type == DBUS_TYPE_DOUBLE) {
        double val = 0.0;
        dbus_message_iter_get_basic(&sub, &val);
        return val;
    } else if (type == DBUS_TYPE_UINT32) {
        uint32_t val = 0;
        dbus_message_iter_get_basic(&sub, &val);
        return static_cast<double>(val);
    } else if (type == DBUS_TYPE_INT32) {
        int32_t val = 0;
        dbus_message_iter_get_basic(&sub, &val);
        return static_cast<double>(val);
    }
    return default_val;
}

std::string read_variant_string(DBusMessageIter* iter) {
    if (!iter || dbus_message_iter_get_arg_type(iter) != DBUS_TYPE_VARIANT) return {};
    DBusMessageIter sub;
    dbus_message_iter_recurse(iter, &sub);
    return read_basic_string(&sub);
}

} // namespace

struct PowerService::Impl {
    PowerService* parent{nullptr};
    DBusConnection* sys_bus{nullptr};

    mutable std::mutex data_mutex;
    BatteryTelemetry telemetry;
    std::string active_profile{"balanced"};
    std::vector<PowerProfileEntry> profiles;
    std::string battery_device_path;
    std::string ac_device_path;
    int sleep_timeout_minutes{15};

    TelemetryCallback on_telemetry_cb;
    ProfileCallback on_profile_cb;

    std::atomic<bool> worker_running{false};
    std::thread worker_thread;
    int stop_pipe[2]{-1, -1};

    Impl(PowerService* p) : parent(p) {
        profiles = {
            {PowerProfileType::PowerSaver,  "power-saver",  "Power Saver",  "Low power consumption & extended battery", "intel_pstate", false},
            {PowerProfileType::Balanced,    "balanced",     "Balanced",     "Optimal balance of performance and energy", "intel_pstate", true},
            {PowerProfileType::Performance, "performance",  "Performance",  "Maximum clock speed & peak responsiveness", "intel_pstate", false}
        };
    }

    ~Impl() {
        shutdown();
    }

    void init_dbus() {
        if (sys_bus) return;
        DBusError err;
        dbus_error_init(&err);
        sys_bus = dbus_bus_get(DBUS_BUS_SYSTEM, &err);
        if (dbus_error_is_set(&err)) {
            std::cerr << "[-] [PowerService] Failed to connect to System D-Bus: " << err.message << "\n";
            dbus_error_free(&err);
            sys_bus = nullptr;
        }
    }

    void discover_upower_devices() {
        if (!sys_bus) return;

        DBusMessage* msg = dbus_message_new_method_call(
            UPOWER_BUS,
            UPOWER_PATH,
            UPOWER_IFACE,
            "EnumerateDevices"
        );
        if (!msg) return;

        DBusError err;
        dbus_error_init(&err);
        DBusMessage* reply = dbus_connection_send_with_reply_and_block(sys_bus, msg, 2000, &err);
        dbus_message_unref(msg);

        if (dbus_error_is_set(&err)) {
            dbus_error_free(&err);
            // Default fallbacks
            battery_device_path = "/org/freedesktop/UPower/devices/battery_BAT0";
            ac_device_path = "/org/freedesktop/UPower/devices/line_power_AC";
            return;
        }

        DBusMessageIter root_it, arr_it;
        if (dbus_message_iter_init(reply, &root_it) &&
            dbus_message_iter_get_arg_type(&root_it) == DBUS_TYPE_ARRAY) {
            dbus_message_iter_recurse(&root_it, &arr_it);

            while (dbus_message_iter_get_arg_type(&arr_it) == DBUS_TYPE_OBJECT_PATH) {
                const char* path_str = nullptr;
                dbus_message_iter_get_basic(&arr_it, &path_str);
                if (path_str) {
                    std::string p(path_str);
                    if (p.find("battery_") != std::string::npos && battery_device_path.empty()) {
                        battery_device_path = p;
                    } else if (p.find("line_power_") != std::string::npos && ac_device_path.empty()) {
                        ac_device_path = p;
                    }
                }
                dbus_message_iter_next(&arr_it);
            }
        }
        dbus_message_unref(reply);

        if (battery_device_path.empty()) {
            battery_device_path = "/org/freedesktop/UPower/devices/battery_BAT0";
        }
        if (ac_device_path.empty()) {
            ac_device_path = "/org/freedesktop/UPower/devices/line_power_AC";
        }
    }

    void fetch_power_profile() {
        if (!sys_bus) return;

        DBusMessage* msg = dbus_message_new_method_call(
            PPD_BUS,
            PPD_PATH,
            DBUS_PROPS_IFACE,
            "Get"
        );
        if (!msg) return;

        DBusMessageIter iter;
        dbus_message_iter_init_append(msg, &iter);
        const char* iface = PPD_IFACE;
        const char* prop = "ActiveProfile";
        dbus_message_iter_append_basic(&iter, DBUS_TYPE_STRING, &iface);
        dbus_message_iter_append_basic(&iter, DBUS_TYPE_STRING, &prop);

        DBusError err;
        dbus_error_init(&err);
        DBusMessage* reply = dbus_connection_send_with_reply_and_block(sys_bus, msg, 1500, &err);
        dbus_message_unref(msg);

        if (dbus_error_is_set(&err)) {
            dbus_error_free(&err);
            return;
        }

        DBusMessageIter r_it;
        if (dbus_message_iter_init(reply, &r_it)) {
            std::string cur = read_variant_string(&r_it);
            if (!cur.empty()) {
                std::lock_guard<std::mutex> lock(data_mutex);
                active_profile = cur;
                for (auto& p : profiles) {
                    p.is_active = (p.id == cur);
                }
            }
        }
        dbus_message_unref(reply);
    }

    void fetch_battery_telemetry() {
        if (!sys_bus) return;

        BatteryTelemetry telem;

        // 1. Check AC status from line power device
        if (!ac_device_path.empty()) {
            DBusMessage* ac_msg = dbus_message_new_method_call(
                UPOWER_BUS,
                ac_device_path.c_str(),
                DBUS_PROPS_IFACE,
                "Get"
            );
            if (ac_msg) {
                DBusMessageIter iter;
                dbus_message_iter_init_append(ac_msg, &iter);
                const char* iface = UPOWER_DEVICE_IFACE;
                const char* prop = "Online";
                dbus_message_iter_append_basic(&iter, DBUS_TYPE_STRING, &iface);
                dbus_message_iter_append_basic(&iter, DBUS_TYPE_STRING, &prop);

                DBusError err;
                dbus_error_init(&err);
                DBusMessage* ac_reply = dbus_connection_send_with_reply_and_block(sys_bus, ac_msg, 1000, &err);
                dbus_message_unref(ac_msg);

                if (!dbus_error_is_set(&err) && ac_reply) {
                    DBusMessageIter r_it;
                    if (dbus_message_iter_init(ac_reply, &r_it)) {
                        telem.on_ac = read_variant_bool(&r_it, false);
                    }
                    dbus_message_unref(ac_reply);
                } else {
                    dbus_error_free(&err);
                }
            }
        }

        // 2. Query Battery Device GetAll
        if (!battery_device_path.empty()) {
            DBusMessage* msg = dbus_message_new_method_call(
                UPOWER_BUS,
                battery_device_path.c_str(),
                DBUS_PROPS_IFACE,
                "GetAll"
            );
            if (msg) {
                DBusMessageIter iter;
                dbus_message_iter_init_append(msg, &iter);
                const char* iface = UPOWER_DEVICE_IFACE;
                dbus_message_iter_append_basic(&iter, DBUS_TYPE_STRING, &iface);

                DBusError err;
                dbus_error_init(&err);
                DBusMessage* reply = dbus_connection_send_with_reply_and_block(sys_bus, msg, 1500, &err);
                dbus_message_unref(msg);

                if (!dbus_error_is_set(&err) && reply) {
                    DBusMessageIter root_it, arr_it;
                    if (dbus_message_iter_init(reply, &root_it) &&
                        dbus_message_iter_get_arg_type(&root_it) == DBUS_TYPE_ARRAY) {
                        
                        dbus_message_iter_recurse(&root_it, &arr_it);
                        telem.has_battery = true;

                        while (dbus_message_iter_get_arg_type(&arr_it) == DBUS_TYPE_DICT_ENTRY) {
                            DBusMessageIter entry_it;
                            dbus_message_iter_recurse(&arr_it, &entry_it);

                            std::string key = read_basic_string(&entry_it);
                            dbus_message_iter_next(&entry_it);

                            if (key == "Percentage") {
                                telem.percentage = read_variant_double(&entry_it, 0.0);
                            } else if (key == "State") {
                                telem.state = static_cast<BatteryState>(read_variant_uint32(&entry_it, 0));
                            } else if (key == "Energy") {
                                telem.energy = read_variant_double(&entry_it, 0.0);
                            } else if (key == "EnergyFull") {
                                telem.energy_full = read_variant_double(&entry_it, 0.0);
                            } else if (key == "EnergyFullDesign") {
                                telem.energy_full_design = read_variant_double(&entry_it, 0.0);
                            } else if (key == "EnergyRate") {
                                telem.energy_rate = read_variant_double(&entry_it, 0.0);
                            } else if (key == "Voltage") {
                                telem.voltage = read_variant_double(&entry_it, 0.0);
                            } else if (key == "Capacity") {
                                telem.capacity = read_variant_double(&entry_it, 0.0);
                            } else if (key == "ChargeCycles") {
                                telem.charge_cycles = read_variant_int32(&entry_it, 0);
                            } else if (key == "TimeToEmpty") {
                                telem.time_to_empty = read_variant_int64(&entry_it, 0);
                            } else if (key == "TimeToFull") {
                                telem.time_to_full = read_variant_int64(&entry_it, 0);
                            } else if (key == "Vendor") {
                                telem.vendor = read_variant_string(&entry_it);
                            } else if (key == "Model") {
                                telem.model = read_variant_string(&entry_it);
                            } else if (key == "IconName") {
                                telem.icon_name = read_variant_string(&entry_it);
                            } else if (key == "IsPresent") {
                                telem.is_present = read_variant_bool(&entry_it, false);
                            }

                            dbus_message_iter_next(&arr_it);
                        }
                    }
                    dbus_message_unref(reply);
                } else {
                    dbus_error_free(&err);
                }
            }
        }

        // Calculate fallback capacity health if needed
        if (telem.capacity <= 0.0 && telem.energy_full > 0.0 && telem.energy_full_design > 0.0) {
            telem.capacity = (telem.energy_full / telem.energy_full_design) * 100.0;
        }

        telem.on_battery = !telem.on_ac;

        {
            std::lock_guard<std::mutex> lock(data_mutex);
            telemetry = telem;
        }
    }

    bool set_power_profile(const std::string& profile_id) {
        init_dbus();
        if (!sys_bus) return false;

        DBusMessage* msg = dbus_message_new_method_call(
            PPD_BUS,
            PPD_PATH,
            DBUS_PROPS_IFACE,
            "Set"
        );
        if (!msg) return false;

        DBusMessageIter iter;
        dbus_message_iter_init_append(msg, &iter);
        const char* iface = PPD_IFACE;
        const char* prop = "ActiveProfile";
        dbus_message_iter_append_basic(&iter, DBUS_TYPE_STRING, &iface);
        dbus_message_iter_append_basic(&iter, DBUS_TYPE_STRING, &prop);

        DBusMessageIter var_iter;
        dbus_message_iter_open_container(&iter, DBUS_TYPE_VARIANT, "s", &var_iter);
        const char* val = profile_id.c_str();
        dbus_message_iter_append_basic(&var_iter, DBUS_TYPE_STRING, &val);
        dbus_message_iter_close_container(&iter, &var_iter);

        DBusError err;
        dbus_error_init(&err);
        DBusMessage* reply = dbus_connection_send_with_reply_and_block(sys_bus, msg, 2000, &err);
        dbus_message_unref(msg);

        if (dbus_error_is_set(&err)) {
            std::cerr << "[-] [PowerService] Failed to set profile: " << err.message << "\n";
            dbus_error_free(&err);
            return false;
        }

        if (reply) dbus_message_unref(reply);

        {
            std::lock_guard<std::mutex> lock(data_mutex);
            active_profile = profile_id;
            for (auto& p : profiles) {
                p.is_active = (p.id == profile_id);
            }
        }

        if (on_profile_cb) {
            on_profile_cb(profile_id);
        }
        return true;
    }

    bool call_logind_method(const char* method_name, bool interactive = true) {
        init_dbus();
        if (!sys_bus) return false;

        DBusMessage* msg = dbus_message_new_method_call(
            LOGIN1_BUS,
            LOGIN1_PATH,
            LOGIN1_MANAGER_IFACE,
            method_name
        );
        if (!msg) return false;

        dbus_bool_t b = interactive ? TRUE : FALSE;
        dbus_message_append_args(msg, DBUS_TYPE_BOOLEAN, &b, DBUS_TYPE_INVALID);

        DBusError err;
        dbus_error_init(&err);
        DBusMessage* reply = dbus_connection_send_with_reply_and_block(sys_bus, msg, 3000, &err);
        dbus_message_unref(msg);

        if (dbus_error_is_set(&err)) {
            std::cerr << "[-] [PowerService] logind." << method_name << " failed: " << err.message << "\n";
            dbus_error_free(&err);
            return false;
        }

        if (reply) dbus_message_unref(reply);
        return true;
    }

    bool lock_screen() {
        // Trigger Obsidian Shell's native sovereign LockScreen directly via Unix Socket IPC
        if (ConfigService::instance().ipc_send_command("LOCK")) {
            return true;
        }
        std::cerr << "[-] [PowerService] Failed to reach obsidian-shell.sock for LOCK command\n";
        return false;
    }

    bool logout() {
        const char* session_id = getenv("XDG_SESSION_ID");
        init_dbus();
        if (sys_bus) {
            std::string path = session_id ? (std::string("/org/freedesktop/login1/session/") + session_id)
                                          : "/org/freedesktop/login1/session/auto";
            DBusMessage* msg = dbus_message_new_method_call(
                LOGIN1_BUS,
                path.c_str(),
                "org.freedesktop.login1.Session",
                "Terminate"
            );
            if (msg) {
                DBusError err;
                dbus_error_init(&err);
                DBusMessage* reply = dbus_connection_send_with_reply_and_block(sys_bus, msg, 2000, &err);
                dbus_message_unref(msg);
                if (!dbus_error_is_set(&err)) {
                    if (reply) dbus_message_unref(reply);
                    return true;
                }
                dbus_error_free(&err);
            }

            // Fallback: Manager TerminateSession
            if (session_id) {
                DBusMessage* m_msg = dbus_message_new_method_call(
                    LOGIN1_BUS,
                    LOGIN1_PATH,
                    LOGIN1_MANAGER_IFACE,
                    "TerminateSession"
                );
                if (m_msg) {
                    dbus_message_append_args(m_msg, DBUS_TYPE_STRING, &session_id, DBUS_TYPE_INVALID);
                    DBusError m_err;
                    dbus_error_init(&m_err);
                    DBusMessage* m_rep = dbus_connection_send_with_reply_and_block(sys_bus, m_msg, 2000, &m_err);
                    dbus_message_unref(m_msg);
                    if (!dbus_error_is_set(&m_err)) {
                        if (m_rep) dbus_message_unref(m_rep);
                        return true;
                    }
                    dbus_error_free(&m_err);
                }
            }
        }
        return false;
    }

    void worker_loop() {
        struct pollfd pfd;
        pfd.fd = stop_pipe[0];
        pfd.events = POLLIN;

        while (worker_running.load()) {
            fetch_battery_telemetry();
            fetch_power_profile();

            TelemetryCallback t_cb;
            {
                std::lock_guard<std::mutex> lock(data_mutex);
                t_cb = on_telemetry_cb;
            }
            if (t_cb) {
                t_cb(telemetry);
            }

            // Poll with timeout 2000ms
            int ret = poll(&pfd, 1, 2000);
            if (ret > 0 && (pfd.revents & POLLIN)) {
                break;
            }
        }
    }

    void start_worker() {
        if (worker_running.load()) return;
        if (pipe(stop_pipe) != 0) {
            std::cerr << "[-] [PowerService] Failed to create stop pipe\n";
            return;
        }
        worker_running.store(true);
        worker_thread = std::thread(&Impl::worker_loop, this);
    }

    void shutdown() {
        if (!worker_running.load()) return;
        worker_running.store(false);
        if (stop_pipe[1] >= 0) {
            char b = 1;
            ssize_t ret = write(stop_pipe[1], &b, 1);
            (void)ret;
        }
        if (worker_thread.joinable()) {
            worker_thread.join();
        }
        if (stop_pipe[0] >= 0) { close(stop_pipe[0]); stop_pipe[0] = -1; }
        if (stop_pipe[1] >= 0) { close(stop_pipe[1]); stop_pipe[1] = -1; }

        if (sys_bus) {
            dbus_connection_unref(sys_bus);
            sys_bus = nullptr;
        }
    }
};

PowerService::PowerService() : impl_(std::make_unique<Impl>(this)) {}

PowerService::~PowerService() = default;

bool PowerService::init() {
    impl_->init_dbus();
    impl_->discover_upower_devices();
    impl_->fetch_power_profile();
    impl_->fetch_battery_telemetry();
    impl_->start_worker();

    std::cout << "[+] [PowerService] Initialized. Battery: " 
              << (has_battery() ? (std::to_string(static_cast<int>(get_percentage())) + "% (" + get_state_label() + ")") : "None (AC)")
              << " | Active Profile: " << get_active_profile_id() << "\n";
    return true;
}

void PowerService::shutdown() {
    impl_->shutdown();
}

void PowerService::refresh() {
    impl_->fetch_battery_telemetry();
    impl_->fetch_power_profile();
}

BatteryTelemetry PowerService::get_battery_telemetry() const {
    std::lock_guard<std::mutex> lock(impl_->data_mutex);
    return impl_->telemetry;
}

bool PowerService::has_battery() const {
    std::lock_guard<std::mutex> lock(impl_->data_mutex);
    return impl_->telemetry.has_battery && impl_->telemetry.is_present;
}

double PowerService::get_percentage() const {
    std::lock_guard<std::mutex> lock(impl_->data_mutex);
    return impl_->telemetry.percentage;
}

bool PowerService::is_on_ac() const {
    std::lock_guard<std::mutex> lock(impl_->data_mutex);
    return impl_->telemetry.on_ac;
}

bool PowerService::is_charging() const {
    std::lock_guard<std::mutex> lock(impl_->data_mutex);
    return impl_->telemetry.state == BatteryState::Charging;
}

std::string PowerService::get_state_label() const {
    std::lock_guard<std::mutex> lock(impl_->data_mutex);
    switch (impl_->telemetry.state) {
        case BatteryState::Charging: return "Charging";
        case BatteryState::Discharging: return "Discharging";
        case BatteryState::Empty: return "Empty";
        case BatteryState::FullyCharged: return "Fully Charged";
        case BatteryState::PendingCharge: return "Pending Charge";
        case BatteryState::PendingDischarge: return "Pending Discharge";
        default: return impl_->telemetry.on_ac ? "AC Connected" : "Battery";
    }
}

std::string PowerService::get_status_badge() const {
    std::lock_guard<std::mutex> lock(impl_->data_mutex);
    if (!impl_->telemetry.has_battery || !impl_->telemetry.is_present) {
        return impl_->telemetry.on_ac ? "AC" : "N/A";
    }
    int pct = static_cast<int>(impl_->telemetry.percentage + 0.5);
    if (impl_->telemetry.state == BatteryState::Charging) {
        return std::to_string(pct) + "% ⚡";
    }
    return std::to_string(pct) + "%";
}

std::vector<PowerProfileEntry> PowerService::get_available_profiles() const {
    std::lock_guard<std::mutex> lock(impl_->data_mutex);
    return impl_->profiles;
}

std::string PowerService::get_active_profile_id() const {
    std::lock_guard<std::mutex> lock(impl_->data_mutex);
    return impl_->active_profile;
}

PowerProfileType PowerService::get_active_profile_type() const {
    std::lock_guard<std::mutex> lock(impl_->data_mutex);
    if (impl_->active_profile == "power-saver") return PowerProfileType::PowerSaver;
    if (impl_->active_profile == "performance") return PowerProfileType::Performance;
    return PowerProfileType::Balanced;
}

bool PowerService::set_profile(const std::string& profile_id) {
    return impl_->set_power_profile(profile_id);
}

bool PowerService::set_profile(PowerProfileType type) {
    switch (type) {
        case PowerProfileType::PowerSaver: return set_profile("power-saver");
        case PowerProfileType::Balanced: return set_profile("balanced");
        case PowerProfileType::Performance: return set_profile("performance");
    }
    return false;
}

bool PowerService::lock_screen() {
    return impl_->lock_screen();
}

bool PowerService::suspend() {
    return impl_->call_logind_method("Suspend", true);
}

bool PowerService::reboot() {
    return impl_->call_logind_method("Reboot", true);
}

bool PowerService::power_off() {
    return impl_->call_logind_method("PowerOff", true);
}

bool PowerService::logout() {
    return impl_->logout();
}

int PowerService::get_sleep_timeout_minutes() const {
    std::lock_guard<std::mutex> lock(impl_->data_mutex);
    return impl_->sleep_timeout_minutes;
}

void PowerService::set_sleep_timeout_minutes(int minutes) {
    std::lock_guard<std::mutex> lock(impl_->data_mutex);
    impl_->sleep_timeout_minutes = minutes;
}

void PowerService::set_on_telemetry_changed(TelemetryCallback cb) {
    std::lock_guard<std::mutex> lock(impl_->data_mutex);
    impl_->on_telemetry_cb = cb;
}

void PowerService::set_on_profile_changed(ProfileCallback cb) {
    std::lock_guard<std::mutex> lock(impl_->data_mutex);
    impl_->on_profile_cb = cb;
}

} // namespace settings::services
