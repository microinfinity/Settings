#include "settings/services/network_service.hpp"
#include <dbus/dbus.h>
#include <iostream>
#include <fstream>
#include <thread>
#include <chrono>
#include <vector>
#include <algorithm>
#include <queue>
#include <condition_variable>
#include <dirent.h>
#include <unistd.h>
#include <cstring>

namespace settings::services {

namespace {

const char* NM_SERVICE = "org.freedesktop.NetworkManager";
const char* NM_PATH = "/org/freedesktop/NetworkManager";
const char* NM_IFACE = "org.freedesktop.NetworkManager";
const char* NM_DEV_IFACE = "org.freedesktop.NetworkManager.Device";
const char* NM_DEV_WIRELESS_IFACE = "org.freedesktop.NetworkManager.Device.Wireless";
const char* NM_AP_IFACE = "org.freedesktop.NetworkManager.AccessPoint";
const char* NM_ACTIVE_CONN_IFACE = "org.freedesktop.NetworkManager.Connection.Active";
const char* DBUS_PROPS_IFACE = "org.freedesktop.DBus.Properties";

constexpr uint32_t NM_DEVICE_TYPE_ETHERNET = 1;
constexpr uint32_t NM_DEVICE_TYPE_WIFI = 2;
constexpr uint32_t NM_DEVICE_STATE_ACTIVATED = 100;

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

uint8_t read_variant_byte(DBusMessageIter* iter, uint8_t default_val = 0) {
    if (!iter || dbus_message_iter_get_arg_type(iter) != DBUS_TYPE_VARIANT) return default_val;
    DBusMessageIter sub;
    dbus_message_iter_recurse(iter, &sub);
    if (dbus_message_iter_get_arg_type(&sub) == DBUS_TYPE_BYTE) {
        uint8_t val = 0;
        dbus_message_iter_get_basic(&sub, &val);
        return val;
    }
    return default_val;
}

std::string read_variant_string(DBusMessageIter* iter) {
    if (!iter || dbus_message_iter_get_arg_type(iter) != DBUS_TYPE_VARIANT) return {};
    DBusMessageIter sub;
    dbus_message_iter_recurse(iter, &sub);
    return read_basic_string(&sub);
}

std::string read_variant_byte_array_as_string(DBusMessageIter* iter) {
    if (!iter || dbus_message_iter_get_arg_type(iter) != DBUS_TYPE_VARIANT) return {};
    DBusMessageIter sub;
    dbus_message_iter_recurse(iter, &sub);
    if (dbus_message_iter_get_arg_type(&sub) == DBUS_TYPE_ARRAY) {
        DBusMessageIter arr;
        dbus_message_iter_recurse(&sub, &arr);
        std::string res;
        while (dbus_message_iter_get_arg_type(&arr) == DBUS_TYPE_BYTE) {
            uint8_t b = 0;
            dbus_message_iter_get_basic(&arr, &b);
            if (b != 0) res.push_back(static_cast<char>(b));
            dbus_message_iter_next(&arr);
        }
        return res;
    }
    return {};
}

bool set_rfkill_wifi(bool unblock) {
    DIR* dir = opendir("/sys/class/rfkill");
    if (!dir) return false;
    bool found = false;
    struct dirent* entry = nullptr;
    while ((entry = readdir(dir)) != nullptr) {
        if (entry->d_name[0] == '.') continue;
        std::string type_path = std::string("/sys/class/rfkill/") + entry->d_name + "/type";
        std::ifstream tf(type_path);
        if (tf.is_open()) {
            std::string type;
            tf >> type;
            if (type.find("wlan") != std::string::npos || type.find("wireless") != std::string::npos) {
                std::string soft_path = std::string("/sys/class/rfkill/") + entry->d_name + "/soft";
                std::ofstream sf(soft_path);
                if (sf.is_open()) {
                    sf << (unblock ? "0" : "1");
                    found = true;
                }
            }
        }
    }
    closedir(dir);
    return found;
}

} // namespace

struct NetworkService::Impl {
    NetworkService* parent{nullptr};

    std::atomic<bool> running_{false};
    std::atomic<bool> wifi_enabled_{false};
    std::atomic<bool> is_connected_{false};
    std::atomic<bool> is_ethernet_{false};
    std::atomic<bool> is_wifi_{false};
    std::atomic<uint8_t> wifi_strength_{0};

    mutable std::mutex data_mutex;
    std::string active_ssid_;
    std::string connection_name_;
    std::string interface_name_;
    std::string wifi_device_path_;
    std::vector<WifiAccessPoint> access_points_;

    std::vector<std::string> saved_networks_;

    std::function<void()> on_changed_cb;

    std::thread worker_thread;
    DBusConnection* conn_{nullptr};

    std::mutex queue_mutex;
    std::condition_variable queue_cv;
    enum class CommandType {
        SetWifi,
        ScanWifi,
        ConnectNetwork,
        DisconnectNetwork,
        ForgetNetwork,
        Refresh
    };
    struct Command {
        CommandType type;
        bool bool_arg{false};
        std::string str_arg;
        std::string str_arg2;
    };
    std::queue<Command> cmd_queue;

    void push_command(Command cmd) {
        {
            std::lock_guard<std::mutex> lock(queue_mutex);
            cmd_queue.push(std::move(cmd));
        }
        queue_cv.notify_one();
    }

    void notify_changed() {
        std::function<void()> cb;
        {
            std::lock_guard<std::mutex> lock(data_mutex);
            cb = on_changed_cb;
        }
        if (cb) {
            cb();
        }
    }

    void init_dbus_internal() {
        dbus_threads_init_default();

        DBusError err;
        dbus_error_init(&err);

        conn_ = dbus_bus_get_private(DBUS_BUS_SYSTEM, &err);
        if (dbus_error_is_set(&err) || !conn_) {
            std::cerr << "[-] [NetworkService] Failed to connect to system D-Bus: "
                      << (err.message ? err.message : "unknown") << "\n";
            dbus_error_free(&err);
            return;
        }

        dbus_connection_set_exit_on_disconnect(conn_, FALSE);

        // Subscribe to NM property change signals
        dbus_bus_add_match(conn_,
            "type='signal',sender='org.freedesktop.NetworkManager',interface='org.freedesktop.DBus.Properties',member='PropertiesChanged'",
            &err);
        if (dbus_error_is_set(&err)) dbus_error_free(&err);

        dbus_bus_add_match(conn_,
            "type='signal',sender='org.freedesktop.NetworkManager',interface='org.freedesktop.NetworkManager',member='DeviceAdded'",
            &err);
        if (dbus_error_is_set(&err)) dbus_error_free(&err);

        dbus_bus_add_match(conn_,
            "type='signal',sender='org.freedesktop.NetworkManager',interface='org.freedesktop.NetworkManager',member='DeviceRemoved'",
            &err);
        if (dbus_error_is_set(&err)) dbus_error_free(&err);

        dbus_connection_flush(conn_);
    }

    void cleanup_dbus_internal() {
        if (conn_) {
            dbus_connection_close(conn_);
            dbus_connection_unref(conn_);
            conn_ = nullptr;
        }
    }

    // Read a property on a given D-Bus object
    DBusMessage* call_get_property(const std::string& path, const std::string& iface, const std::string& prop) {
        if (!conn_) return nullptr;
        DBusMessage* msg = dbus_message_new_method_call(NM_SERVICE, path.c_str(), DBUS_PROPS_IFACE, "Get");
        if (!msg) return nullptr;

        DBusMessageIter iter;
        dbus_message_iter_init_append(msg, &iter);
        const char* iface_c = iface.c_str();
        const char* prop_c = prop.c_str();
        dbus_message_iter_append_basic(&iter, DBUS_TYPE_STRING, &iface_c);
        dbus_message_iter_append_basic(&iter, DBUS_TYPE_STRING, &prop_c);

        DBusError err;
        dbus_error_init(&err);
        DBusMessage* reply = dbus_connection_send_with_reply_and_block(conn_, msg, 2000, &err);
        dbus_message_unref(msg);
        if (dbus_error_is_set(&err)) {
            dbus_error_free(&err);
            return nullptr;
        }
        return reply;
    }

    void refresh_network_state_internal() {
        if (!conn_) return;

        // 1. Query WirelessEnabled on NM
        bool wifi_on = false;
        {
            DBusMessage* reply = call_get_property(NM_PATH, NM_IFACE, "WirelessEnabled");
            if (reply) {
                DBusMessageIter iter;
                if (dbus_message_iter_init(reply, &iter)) {
                    wifi_on = read_variant_bool(&iter, false);
                }
                dbus_message_unref(reply);
            }
        }
        wifi_enabled_.store(wifi_on);

        // 2. Query GetDevices on NM
        DBusMessage* dev_msg = dbus_message_new_method_call(NM_SERVICE, NM_PATH, NM_IFACE, "GetDevices");
        if (!dev_msg) return;

        DBusError err;
        dbus_error_init(&err);
        DBusMessage* dev_reply = dbus_connection_send_with_reply_and_block(conn_, dev_msg, 3000, &err);
        dbus_message_unref(dev_msg);

        if (dbus_error_is_set(&err) || !dev_reply) {
            dbus_error_free(&err);
            notify_changed();
            return;
        }

        std::vector<std::string> device_paths;
        DBusMessageIter root_it;
        if (dbus_message_iter_init(dev_reply, &root_it) &&
            dbus_message_iter_get_arg_type(&root_it) == DBUS_TYPE_ARRAY) {
            DBusMessageIter arr_it;
            dbus_message_iter_recurse(&root_it, &arr_it);
            while (dbus_message_iter_get_arg_type(&arr_it) == DBUS_TYPE_OBJECT_PATH) {
                std::string p = read_basic_string(&arr_it);
                if (!p.empty()) device_paths.push_back(p);
                dbus_message_iter_next(&arr_it);
            }
        }
        dbus_message_unref(dev_reply);

        // 3. Inspect devices to find active link and Wi-Fi device
        std::string found_wifi_path;
        std::string active_conn_name;
        std::string active_iface;
        std::string active_wifi_ssid;
        bool is_eth = false;
        bool is_w = false;
        uint8_t signal_str = 0;

        for (const auto& dpath : device_paths) {
            uint32_t dtype = 0;
            uint32_t dstate = 0;
            std::string diface;
            std::string dact_conn;

            // DeviceType
            if (DBusMessage* r = call_get_property(dpath, NM_DEV_IFACE, "DeviceType")) {
                DBusMessageIter it;
                if (dbus_message_iter_init(r, &it)) dtype = read_variant_uint32(&it, 0);
                dbus_message_unref(r);
            }
            // State
            if (DBusMessage* r = call_get_property(dpath, NM_DEV_IFACE, "State")) {
                DBusMessageIter it;
                if (dbus_message_iter_init(r, &it)) dstate = read_variant_uint32(&it, 0);
                dbus_message_unref(r);
            }
            // Interface
            if (DBusMessage* r = call_get_property(dpath, NM_DEV_IFACE, "Interface")) {
                DBusMessageIter it;
                if (dbus_message_iter_init(r, &it)) diface = read_variant_string(&it);
                dbus_message_unref(r);
            }
            // ActiveConnection
            if (DBusMessage* r = call_get_property(dpath, NM_DEV_IFACE, "ActiveConnection")) {
                DBusMessageIter it;
                if (dbus_message_iter_init(r, &it)) dact_conn = read_variant_string(&it);
                dbus_message_unref(r);
            }

            if (dtype == NM_DEVICE_TYPE_WIFI && found_wifi_path.empty()) {
                found_wifi_path = dpath;
            }

            if (dstate == NM_DEVICE_STATE_ACTIVATED && !dact_conn.empty() && dact_conn != "/") {
                std::string conn_id;
                if (DBusMessage* r = call_get_property(dact_conn, NM_ACTIVE_CONN_IFACE, "Id")) {
                    DBusMessageIter it;
                    if (dbus_message_iter_init(r, &it)) conn_id = read_variant_string(&it);
                    dbus_message_unref(r);
                }

                if (dtype == NM_DEVICE_TYPE_WIFI) {
                    is_w = true;
                    active_iface = diface;
                    active_conn_name = conn_id;

                    // Query ActiveAccessPoint on Wireless device
                    std::string ap_path;
                    if (DBusMessage* r = call_get_property(dpath, NM_DEV_WIRELESS_IFACE, "ActiveAccessPoint")) {
                        DBusMessageIter it;
                        if (dbus_message_iter_init(r, &it)) ap_path = read_variant_string(&it);
                        dbus_message_unref(r);
                    }
                    if (!ap_path.empty() && ap_path != "/") {
                        if (DBusMessage* r = call_get_property(ap_path, NM_AP_IFACE, "Ssid")) {
                            DBusMessageIter it;
                            if (dbus_message_iter_init(r, &it)) active_wifi_ssid = read_variant_byte_array_as_string(&it);
                            dbus_message_unref(r);
                        }
                        if (DBusMessage* r = call_get_property(ap_path, NM_AP_IFACE, "Strength")) {
                            DBusMessageIter it;
                            if (dbus_message_iter_init(r, &it)) signal_str = read_variant_byte(&it, 0);
                            dbus_message_unref(r);
                        }
                    }
                    if (active_conn_name.empty()) active_conn_name = active_wifi_ssid;
                } else if (dtype == NM_DEVICE_TYPE_ETHERNET && !is_w) {
                    is_eth = true;
                    active_iface = diface;
                    active_conn_name = conn_id.empty() ? "Ethernet" : conn_id;
                }
            }
        }

        bool connected = is_w || is_eth;
        is_connected_.store(connected);
        is_ethernet_.store(is_eth);
        is_wifi_.store(is_w);
        wifi_strength_.store(signal_str);

        {
            std::lock_guard<std::mutex> lock(data_mutex);
            wifi_device_path_ = found_wifi_path;
            active_ssid_ = active_wifi_ssid;
            connection_name_ = active_conn_name;
            interface_name_ = active_iface;
        }

        notify_changed();
    }

    void set_wifi_internal(bool enabled) {
        if (!conn_) return;

        // 1. Sync rfkill
        set_rfkill_wifi(enabled);

        // 2. Set WirelessEnabled on NM
        DBusMessage* msg = dbus_message_new_method_call(NM_SERVICE, NM_PATH, DBUS_PROPS_IFACE, "Set");
        if (!msg) return;

        DBusMessageIter iter;
        dbus_message_iter_init_append(msg, &iter);

        const char* iface = NM_IFACE;
        const char* prop = "WirelessEnabled";
        dbus_message_iter_append_basic(&iter, DBUS_TYPE_STRING, &iface);
        dbus_message_iter_append_basic(&iter, DBUS_TYPE_STRING, &prop);

        DBusMessageIter var_iter;
        dbus_message_iter_open_container(&iter, DBUS_TYPE_VARIANT, "b", &var_iter);
        dbus_bool_t b_val = enabled ? TRUE : FALSE;
        dbus_message_iter_append_basic(&var_iter, DBUS_TYPE_BOOLEAN, &b_val);
        dbus_message_iter_close_container(&iter, &var_iter);

        DBusError err;
        dbus_error_init(&err);
        DBusMessage* reply = dbus_connection_send_with_reply_and_block(conn_, msg, 3000, &err);
        dbus_message_unref(msg);
        if (reply) dbus_message_unref(reply);
        if (dbus_error_is_set(&err)) dbus_error_free(&err);

        wifi_enabled_.store(enabled);
        refresh_network_state_internal();
    }

    void scan_wifi_internal() {
        if (!conn_ || !wifi_enabled_.load()) return;
        std::string wpath;
        {
            std::lock_guard<std::mutex> lock(data_mutex);
            wpath = wifi_device_path_;
        }
        if (wpath.empty()) return;

        // RequestScan
        DBusMessage* s_msg = dbus_message_new_method_call(NM_SERVICE, wpath.c_str(), NM_DEV_WIRELESS_IFACE, "RequestScan");
        if (s_msg) {
            DBusMessageIter it;
            dbus_message_iter_init_append(s_msg, &it);
            DBusMessageIter dict;
            dbus_message_iter_open_container(&it, DBUS_TYPE_ARRAY, "{sv}", &dict);
            dbus_message_iter_close_container(&it, &dict);

            DBusError err;
            dbus_error_init(&err);
            DBusMessage* reply = dbus_connection_send_with_reply_and_block(conn_, s_msg, 4000, &err);
            dbus_message_unref(s_msg);
            if (reply) dbus_message_unref(reply);
            if (dbus_error_is_set(&err)) dbus_error_free(&err);
        }

        // GetAllAccessPoints
        DBusMessage* ap_msg = dbus_message_new_method_call(NM_SERVICE, wpath.c_str(), NM_DEV_WIRELESS_IFACE, "GetAllAccessPoints");
        if (!ap_msg) return;

        DBusError err;
        dbus_error_init(&err);
        DBusMessage* reply = dbus_connection_send_with_reply_and_block(conn_, ap_msg, 5000, &err);
        dbus_message_unref(ap_msg);

        if (dbus_error_is_set(&err) || !reply) {
            if (dbus_error_is_set(&err)) dbus_error_free(&err);
            return;
        }

        std::vector<std::string> ap_paths;
        DBusMessageIter root_it;
        if (dbus_message_iter_init(reply, &root_it) &&
            dbus_message_iter_get_arg_type(&root_it) == DBUS_TYPE_ARRAY) {
            DBusMessageIter arr_it;
            dbus_message_iter_recurse(&root_it, &arr_it);
            while (dbus_message_iter_get_arg_type(&arr_it) == DBUS_TYPE_OBJECT_PATH) {
                std::string p = read_basic_string(&arr_it);
                if (!p.empty()) ap_paths.push_back(p);
                dbus_message_iter_next(&arr_it);
            }
        }
        dbus_message_unref(reply);

        std::vector<WifiAccessPoint> aps;
        std::string cur_ssid;
        {
            std::lock_guard<std::mutex> lock(data_mutex);
            cur_ssid = active_ssid_;
        }

        for (const auto& ap_path : ap_paths) {
            WifiAccessPoint ap;
            if (DBusMessage* r = call_get_property(ap_path, NM_AP_IFACE, "Ssid")) {
                DBusMessageIter it;
                if (dbus_message_iter_init(r, &it)) ap.ssid = read_variant_byte_array_as_string(&it);
                dbus_message_unref(r);
            }
            if (ap.ssid.empty()) continue; // Skip hidden SSIDs

            if (DBusMessage* r = call_get_property(ap_path, NM_AP_IFACE, "HwAddress")) {
                DBusMessageIter it;
                if (dbus_message_iter_init(r, &it)) ap.bssid = read_variant_string(&it);
                dbus_message_unref(r);
            }
            if (DBusMessage* r = call_get_property(ap_path, NM_AP_IFACE, "Strength")) {
                DBusMessageIter it;
                if (dbus_message_iter_init(r, &it)) ap.strength = read_variant_byte(&it, 0);
                dbus_message_unref(r);
            }
            if (DBusMessage* r = call_get_property(ap_path, NM_AP_IFACE, "Frequency")) {
                DBusMessageIter it;
                if (dbus_message_iter_init(r, &it)) ap.frequency = read_variant_uint32(&it, 0);
                dbus_message_unref(r);
            }
            uint32_t wpa_flags = 0, rsn_flags = 0;
            if (DBusMessage* r = call_get_property(ap_path, NM_AP_IFACE, "WpaFlags")) {
                DBusMessageIter it;
                if (dbus_message_iter_init(r, &it)) wpa_flags = read_variant_uint32(&it, 0);
                dbus_message_unref(r);
            }
            if (DBusMessage* r = call_get_property(ap_path, NM_AP_IFACE, "RsnFlags")) {
                DBusMessageIter it;
                if (dbus_message_iter_init(r, &it)) rsn_flags = read_variant_uint32(&it, 0);
                dbus_message_unref(r);
            }
            ap.secured = (wpa_flags != 0 || rsn_flags != 0);
            ap.connected = (!cur_ssid.empty() && ap.ssid == cur_ssid);
            aps.push_back(std::move(ap));
        }

        auto saved_list = get_saved_networks_internal();
        for (auto& ap : aps) {
            ap.saved = (std::find(saved_list.begin(), saved_list.end(), ap.ssid) != saved_list.end());
        }

        std::sort(aps.begin(), aps.end(), [](const WifiAccessPoint& a, const WifiAccessPoint& b) {
            if (a.connected != b.connected) return a.connected > b.connected;
            return a.strength > b.strength;
        });

        {
            std::lock_guard<std::mutex> lock(data_mutex);
            access_points_ = std::move(aps);
        }
        notify_changed();
    }

    std::vector<std::string> get_saved_networks_internal() {
        if (!conn_) return {};
        DBusMessage* msg = dbus_message_new_method_call(
            NM_SERVICE, "/org/freedesktop/NetworkManager/Settings",
            "org.freedesktop.NetworkManager.Settings", "ListConnections");
        if (!msg) return {};

        DBusError err;
        dbus_error_init(&err);
        DBusMessage* reply = dbus_connection_send_with_reply_and_block(conn_, msg, 4000, &err);
        dbus_message_unref(msg);
        if (dbus_error_is_set(&err) || !reply) {
            if (dbus_error_is_set(&err)) dbus_error_free(&err);
            return {};
        }

        std::vector<std::string> saved;
        DBusMessageIter root_it;
        if (dbus_message_iter_init(reply, &root_it) &&
            dbus_message_iter_get_arg_type(&root_it) == DBUS_TYPE_ARRAY) {
            DBusMessageIter arr_it;
            dbus_message_iter_recurse(&root_it, &arr_it);
            while (dbus_message_iter_get_arg_type(&arr_it) == DBUS_TYPE_OBJECT_PATH) {
                std::string conn_path = read_basic_string(&arr_it);
                dbus_message_iter_next(&arr_it);

                DBusMessage* s_msg = dbus_message_new_method_call(
                    NM_SERVICE, conn_path.c_str(),
                    "org.freedesktop.NetworkManager.Settings.Connection", "GetSettings");
                if (s_msg) {
                    DBusError s_err;
                    dbus_error_init(&s_err);
                    DBusMessage* s_reply = dbus_connection_send_with_reply_and_block(conn_, s_msg, 2000, &s_err);
                    dbus_message_unref(s_msg);
                    if (s_reply) {
                        DBusMessageIter s_root;
                        if (dbus_message_iter_init(s_reply, &s_root) &&
                            dbus_message_iter_get_arg_type(&s_root) == DBUS_TYPE_ARRAY) {
                            DBusMessageIter sect_arr;
                            dbus_message_iter_recurse(&s_root, &sect_arr);
                            while (dbus_message_iter_get_arg_type(&sect_arr) == DBUS_TYPE_DICT_ENTRY) {
                                DBusMessageIter sect_entry;
                                dbus_message_iter_recurse(&sect_arr, &sect_entry);
                                std::string sect_name = read_basic_string(&sect_entry);
                                dbus_message_iter_next(&sect_entry);

                                if (sect_name == "802-11-wireless" && dbus_message_iter_get_arg_type(&sect_entry) == DBUS_TYPE_ARRAY) {
                                    DBusMessageIter prop_arr;
                                    dbus_message_iter_recurse(&sect_entry, &prop_arr);
                                    while (dbus_message_iter_get_arg_type(&prop_arr) == DBUS_TYPE_DICT_ENTRY) {
                                        DBusMessageIter prop_entry;
                                        dbus_message_iter_recurse(&prop_arr, &prop_entry);
                                        std::string prop_name = read_basic_string(&prop_entry);
                                        dbus_message_iter_next(&prop_entry);
                                        if (prop_name == "ssid") {
                                            std::string ssid = read_variant_byte_array_as_string(&prop_entry);
                                            if (!ssid.empty() && std::find(saved.begin(), saved.end(), ssid) == saved.end()) {
                                                saved.push_back(ssid);
                                            }
                                        }
                                        dbus_message_iter_next(&prop_arr);
                                    }
                                }
                                dbus_message_iter_next(&sect_arr);
                            }
                        }
                        dbus_message_unref(s_reply);
                    }
                    if (dbus_error_is_set(&s_err)) dbus_error_free(&s_err);
                }
            }
        }
        dbus_message_unref(reply);

        {
            std::lock_guard<std::mutex> lock(data_mutex);
            saved_networks_ = saved;
        }
        return saved;
    }

    void connect_network_internal(const std::string& ssid, const std::string& password) {
        if (!conn_ || ssid.empty()) return;
        std::string wpath;
        {
            std::lock_guard<std::mutex> lock(data_mutex);
            wpath = wifi_device_path_;
        }
        if (wpath.empty()) return;

        // Try activating via system command for full WPA2/WPA3 handshake
        std::string cmd;
        if (!password.empty()) {
            cmd = "nmcli dev wifi connect \"" + ssid + "\" password \"" + password + "\" &";
        } else {
            cmd = "nmcli dev wifi connect \"" + ssid + "\" &";
        }
        int r1 = ::system(cmd.c_str());
        (void)r1;

        // Refresh state after slight delay
        std::this_thread::sleep_for(std::chrono::milliseconds(800));
        refresh_network_state_internal();
    }

    void disconnect_network_internal() {
        if (!conn_) return;
        std::string wpath;
        {
            std::lock_guard<std::mutex> lock(data_mutex);
            wpath = wifi_device_path_;
        }
        if (wpath.empty()) return;

        DBusMessage* msg = dbus_message_new_method_call(NM_SERVICE, wpath.c_str(), NM_DEV_IFACE, "Disconnect");
        if (msg) {
            DBusError err;
            dbus_error_init(&err);
            DBusMessage* reply = dbus_connection_send_with_reply_and_block(conn_, msg, 5000, &err);
            dbus_message_unref(msg);
            if (reply) dbus_message_unref(reply);
            if (dbus_error_is_set(&err)) dbus_error_free(&err);
        }
        refresh_network_state_internal();
    }

    void forget_network_internal(const std::string& target_ssid) {
        if (!conn_ || target_ssid.empty()) return;
        std::string cmd = "nmcli connection delete id \"" + target_ssid + "\" &";
        int r2 = ::system(cmd.c_str());
        (void)r2;
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
        get_saved_networks_internal();
        scan_wifi_internal();
    }

    void handle_message(DBusMessage* msg) {
        if (!msg) return;

        if (dbus_message_is_signal(msg, DBUS_PROPS_IFACE, "PropertiesChanged")) {
            DBusMessageIter iter;
            if (dbus_message_iter_init(msg, &iter)) {
                std::string iface = read_basic_string(&iter);
                dbus_message_iter_next(&iter);

                if (iface == NM_IFACE) {
                    if (dbus_message_iter_get_arg_type(&iter) == DBUS_TYPE_ARRAY) {
                        DBusMessageIter prop_array;
                        dbus_message_iter_recurse(&iter, &prop_array);
                        while (dbus_message_iter_get_arg_type(&prop_array) == DBUS_TYPE_DICT_ENTRY) {
                            DBusMessageIter prop_entry;
                            dbus_message_iter_recurse(&prop_array, &prop_entry);
                            std::string prop_name = read_basic_string(&prop_entry);
                            dbus_message_iter_next(&prop_entry);

                            if (prop_name == "WirelessEnabled") {
                                bool we = read_variant_bool(&prop_entry, false);
                                wifi_enabled_.store(we);
                                notify_changed();
                            }
                            dbus_message_iter_next(&prop_array);
                        }
                    }
                    refresh_network_state_internal();
                } else if (iface == NM_DEV_IFACE || iface == NM_DEV_WIRELESS_IFACE) {
                    refresh_network_state_internal();
                }
            }
        } else if (dbus_message_is_signal(msg, NM_IFACE, "DeviceAdded") ||
                   dbus_message_is_signal(msg, NM_IFACE, "DeviceRemoved")) {
            refresh_network_state_internal();
        }
    }

    void worker_loop() {
        init_dbus_internal();
        refresh_network_state_internal();

        auto last_poll = std::chrono::steady_clock::now();

        while (running_.load()) {
            // Process commands
            std::vector<Command> cmds;
            {
                std::lock_guard<std::mutex> lock(queue_mutex);
                while (!cmd_queue.empty()) {
                    cmds.push_back(cmd_queue.front());
                    cmd_queue.pop();
                }
            }

            for (const auto& cmd : cmds) {
                switch (cmd.type) {
                    case CommandType::SetWifi:
                        set_wifi_internal(cmd.bool_arg);
                        break;
                    case CommandType::ScanWifi:
                        scan_wifi_internal();
                        break;
                    case CommandType::ConnectNetwork:
                        connect_network_internal(cmd.str_arg, cmd.str_arg2);
                        break;
                    case CommandType::DisconnectNetwork:
                        disconnect_network_internal();
                        break;
                    case CommandType::ForgetNetwork:
                        forget_network_internal(cmd.str_arg);
                        break;
                    case CommandType::Refresh:
                        refresh_network_state_internal();
                        break;
                }
            }

            // Process D-Bus events
            if (conn_) {
                dbus_connection_read_write(conn_, 0);
                DBusMessage* msg = nullptr;
                while ((msg = dbus_connection_pop_message(conn_)) != nullptr) {
                    handle_message(msg);
                    dbus_message_unref(msg);
                }
            }

            // Periodic refresh every 3 seconds
            auto now = std::chrono::steady_clock::now();
            if (std::chrono::duration_cast<std::chrono::seconds>(now - last_poll).count() >= 3) {
                last_poll = now;
                refresh_network_state_internal();
            }

            std::unique_lock<std::mutex> lock(queue_mutex);
            queue_cv.wait_for(lock, std::chrono::milliseconds(100), [this]() {
                return !cmd_queue.empty() || !running_.load();
            });
        }

        cleanup_dbus_internal();
    }
};

NetworkService::NetworkService() : impl_(std::make_unique<Impl>()) {
    impl_->parent = this;
    init();
}

NetworkService::~NetworkService() {
    shutdown();
}

bool NetworkService::init() {
    if (impl_->running_.load()) return true;

    impl_->running_.store(true);
    impl_->worker_thread = std::thread([this]() {
        impl_->worker_loop();
    });

    std::cout << "[+] [NetworkService] Sovereign NetworkManager engine initialized successfully.\n";
    return true;
}

void NetworkService::shutdown() {
    if (!impl_->running_.load()) return;

    impl_->running_.store(false);
    impl_->queue_cv.notify_all();

    if (impl_->worker_thread.joinable()) {
        impl_->worker_thread.join();
    }
}

bool NetworkService::is_wifi_enabled() const {
    return impl_->wifi_enabled_.load();
}

void NetworkService::set_wifi_enabled(bool enabled) {
    impl_->push_command({Impl::CommandType::SetWifi, enabled, "", ""});
}

void NetworkService::toggle_wifi() {
    bool next = !is_wifi_enabled();
    impl_->wifi_enabled_.store(next);
    impl_->notify_changed();
    set_wifi_enabled(next);
}

bool NetworkService::is_connected() const {
    return impl_->is_connected_.load();
}

bool NetworkService::is_ethernet() const {
    return impl_->is_ethernet_.load();
}

bool NetworkService::is_wifi() const {
    return impl_->is_wifi_.load();
}

std::string NetworkService::active_connection_name() const {
    std::lock_guard<std::mutex> lock(impl_->data_mutex);
    return impl_->connection_name_;
}

uint8_t NetworkService::wifi_signal_strength() const {
    return impl_->wifi_strength_.load();
}

std::vector<WifiAccessPoint> NetworkService::get_access_points() const {
    std::lock_guard<std::mutex> lock(impl_->data_mutex);
    return impl_->access_points_;
}

std::vector<std::string> NetworkService::get_saved_networks() const {
    std::lock_guard<std::mutex> lock(impl_->data_mutex);
    return impl_->saved_networks_;
}

void NetworkService::scan_wifi() {
    impl_->push_command({Impl::CommandType::ScanWifi, true, "", ""});
}

void NetworkService::connect_network(const std::string& ssid, const std::string& password) {
    impl_->push_command({Impl::CommandType::ConnectNetwork, false, ssid, password});
}

void NetworkService::disconnect_network() {
    impl_->push_command({Impl::CommandType::DisconnectNetwork, false, "", ""});
}

void NetworkService::forget_network(const std::string& ssid) {
    impl_->push_command({Impl::CommandType::ForgetNetwork, false, ssid, ""});
}

void NetworkService::set_on_changed(std::function<void()> cb) {
    std::lock_guard<std::mutex> lock(impl_->data_mutex);
    impl_->on_changed_cb = std::move(cb);
}

} // namespace settings::services
