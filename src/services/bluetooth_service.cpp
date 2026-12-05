#include "settings/services/bluetooth_service.hpp"
#include <functional>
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

namespace settings::services {

namespace {

// Helper: Safely reads a basic string from a DBusMessageIter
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

// Helper: Safely unwraps a variant and reads a boolean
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

// Helper: Safely unwraps a variant and reads a string
std::string read_variant_string(DBusMessageIter* iter) {
    if (!iter || dbus_message_iter_get_arg_type(iter) != DBUS_TYPE_VARIANT) return {};
    DBusMessageIter sub;
    dbus_message_iter_recurse(iter, &sub);
    return read_basic_string(&sub);
}

// Helper: Safely unwraps a variant and reads an int16
int16_t read_variant_int16(DBusMessageIter* iter, int16_t default_val = 0) {
    if (!iter || dbus_message_iter_get_arg_type(iter) != DBUS_TYPE_VARIANT) return default_val;
    DBusMessageIter sub;
    dbus_message_iter_recurse(iter, &sub);
    if (dbus_message_iter_get_arg_type(&sub) == DBUS_TYPE_INT16) {
        int16_t val = 0;
        dbus_message_iter_get_basic(&sub, &val);
        return val;
    }
    return default_val;
}

// rfkill soft-block/unblock helper directly inspecting sysfs
bool set_rfkill_bluetooth(bool unblock) {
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
            if (type.find("bluetooth") != std::string::npos) {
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

struct BluetoothService::Impl {
    BluetoothService* parent{nullptr};

    std::atomic<bool> running_{false};
    std::atomic<bool> has_adapter_{false};
    std::atomic<bool> is_powered_{false};
    std::atomic<bool> is_discovering_{false};

    mutable std::mutex data_mutex;
    std::string adapter_path_;  // e.g. "/org/bluez/hci0"
    std::string adapter_name_;  // e.g. "x-HP-ZBook-15u-G6"
    std::string connected_device_name_;
    std::vector<BluetoothDevice> devices_;

    std::function<void()> on_changed_cb;
    std::function<void(const BluetoothAuthRequest&)> on_auth_requested_cb;
    std::function<void()> on_auth_cancelled_cb;

    // Active Agent authorization / passkey state
    DBusMessage* pending_auth_msg_{nullptr};
    std::string pending_auth_device_;
    std::string current_pin_{"0000"};

    // Worker thread and communication queue
    std::thread worker_thread;
    DBusConnection* conn_{nullptr};

    std::mutex queue_mutex;
    std::condition_variable queue_cv;
    enum class CommandType {
        SetPower,
        StartDiscovery,
        StopDiscovery,
        ConnectDevice,
        DisconnectDevice,
        PairDevice,
        ConfirmAuth,
        RemoveDevice,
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

    std::string get_device_name_by_path(const std::string& object_path) {
        std::lock_guard<std::mutex> lock(data_mutex);
        for (const auto& dev : devices_) {
            if (dev.object_path == object_path) {
                return dev.name.empty() ? dev.address : dev.name;
            }
        }
        return object_path;
    }

    void notify_auth_requested(const BluetoothAuthRequest& req) {
        std::function<void(const BluetoothAuthRequest&)> cb;
        {
            std::lock_guard<std::mutex> lock(data_mutex);
            cb = on_auth_requested_cb;
        }
        if (cb) {
            cb(req);
        }
    }

    void init_dbus_internal() {
        dbus_threads_init_default();

        DBusError err;
        dbus_error_init(&err);

        conn_ = dbus_bus_get_private(DBUS_BUS_SYSTEM, &err);
        if (dbus_error_is_set(&err) || !conn_) {
            std::cerr << "[-] [BluetoothService] Failed to connect to system D-Bus: "
                      << (err.message ? err.message : "unknown") << "\n";
            dbus_error_free(&err);
            return;
        }

        dbus_connection_set_exit_on_disconnect(conn_, FALSE);

        // Add match rules for BlueZ signals
        dbus_bus_add_match(conn_,
            "type='signal',sender='org.bluez',interface='org.freedesktop.DBus.Properties',member='PropertiesChanged'",
            &err);
        if (dbus_error_is_set(&err)) dbus_error_free(&err);

        dbus_bus_add_match(conn_,
            "type='signal',sender='org.bluez',interface='org.freedesktop.DBus.ObjectManager',member='InterfacesAdded'",
            &err);
        if (dbus_error_is_set(&err)) dbus_error_free(&err);

        dbus_bus_add_match(conn_,
            "type='signal',sender='org.bluez',interface='org.freedesktop.DBus.ObjectManager',member='InterfacesRemoved'",
            &err);
        if (dbus_error_is_set(&err)) dbus_error_free(&err);

        // Register sovereign BlueZ Agent object path
        static const DBusObjectPathVTable agent_vtable = {
            nullptr,
            [](DBusConnection* conn, DBusMessage* msg, void* user_data) -> DBusHandlerResult {
                (void)conn;
                auto* self = static_cast<BluetoothService::Impl*>(user_data);
                return self->handle_agent_message(msg);
            },
            nullptr,
            nullptr,
            nullptr,
            nullptr
        };
        dbus_connection_register_object_path(conn_, "/io/obsidian/bluetooth/agent", &agent_vtable, this);

        dbus_connection_flush(conn_);

        // Register agent with BlueZ daemon
        register_agent_internal();
    }

    void register_agent_internal() {
        if (!conn_) return;

        // 1. AgentManager1.RegisterAgent
        DBusMessage* msg = dbus_message_new_method_call(
            "org.bluez",
            "/org/bluez",
            "org.bluez.AgentManager1",
            "RegisterAgent"
        );
        if (msg) {
            const char* path = "/io/obsidian/bluetooth/agent";
            const char* cap = "KeyboardDisplay";
            DBusMessageIter iter;
            dbus_message_iter_init_append(msg, &iter);
            dbus_message_iter_append_basic(&iter, DBUS_TYPE_OBJECT_PATH, &path);
            dbus_message_iter_append_basic(&iter, DBUS_TYPE_STRING, &cap);

            DBusError err;
            dbus_error_init(&err);
            DBusMessage* reply = dbus_connection_send_with_reply_and_block(conn_, msg, 3000, &err);
            dbus_message_unref(msg);
            if (reply) dbus_message_unref(reply);
            if (dbus_error_is_set(&err)) {
                dbus_error_free(&err);
            }
        }

        // 2. AgentManager1.RequestDefaultAgent
        DBusMessage* msg2 = dbus_message_new_method_call(
            "org.bluez",
            "/org/bluez",
            "org.bluez.AgentManager1",
            "RequestDefaultAgent"
        );
        if (msg2) {
            const char* path = "/io/obsidian/bluetooth/agent";
            DBusMessageIter iter;
            dbus_message_iter_init_append(msg2, &iter);
            dbus_message_iter_append_basic(&iter, DBUS_TYPE_OBJECT_PATH, &path);

            DBusError err;
            dbus_error_init(&err);
            DBusMessage* reply = dbus_connection_send_with_reply_and_block(conn_, msg2, 3000, &err);
            dbus_message_unref(msg2);
            if (reply) dbus_message_unref(reply);
            if (dbus_error_is_set(&err)) {
                dbus_error_free(&err);
            }
        }
    }

    void cleanup_dbus_internal() {
        if (pending_auth_msg_) {
            dbus_message_unref(pending_auth_msg_);
            pending_auth_msg_ = nullptr;
        }
        if (conn_) {
            dbus_connection_unregister_object_path(conn_, "/io/obsidian/bluetooth/agent");
            dbus_connection_close(conn_);
            dbus_connection_unref(conn_);
            conn_ = nullptr;
        }
    }

    void refresh_managed_objects_internal() {
        if (!conn_) return;

        DBusMessage* msg = dbus_message_new_method_call(
            "org.bluez",
            "/",
            "org.freedesktop.DBus.ObjectManager",
            "GetManagedObjects"
        );
        if (!msg) return;

        DBusError err;
        dbus_error_init(&err);
        DBusMessage* reply = dbus_connection_send_with_reply_and_block(conn_, msg, 3000, &err);
        dbus_message_unref(msg);

        if (dbus_error_is_set(&err) || !reply) {
            dbus_error_free(&err);
            return;
        }

        std::string found_adapter_path;
        std::string found_adapter_name;
        bool found_powered = false;
        bool found_discovering = false;
        std::vector<BluetoothDevice> new_devices;
        std::string first_connected_name;

        DBusMessageIter root_iter;
        if (dbus_message_iter_init(reply, &root_iter) &&
            dbus_message_iter_get_arg_type(&root_iter) == DBUS_TYPE_ARRAY) {
            
            DBusMessageIter obj_array;
            dbus_message_iter_recurse(&root_iter, &obj_array);

            while (dbus_message_iter_get_arg_type(&obj_array) == DBUS_TYPE_DICT_ENTRY) {
                DBusMessageIter obj_entry;
                dbus_message_iter_recurse(&obj_array, &obj_entry);

                std::string obj_path = read_basic_string(&obj_entry);
                dbus_message_iter_next(&obj_entry);

                if (dbus_message_iter_get_arg_type(&obj_entry) == DBUS_TYPE_ARRAY) {
                    DBusMessageIter iface_array;
                    dbus_message_iter_recurse(&obj_entry, &iface_array);

                    while (dbus_message_iter_get_arg_type(&iface_array) == DBUS_TYPE_DICT_ENTRY) {
                        DBusMessageIter iface_entry;
                        dbus_message_iter_recurse(&iface_array, &iface_entry);

                        std::string iface_name = read_basic_string(&iface_entry);
                        dbus_message_iter_next(&iface_entry);

                        if (iface_name == "org.bluez.Adapter1") {
                            found_adapter_path = obj_path;
                            if (dbus_message_iter_get_arg_type(&iface_entry) == DBUS_TYPE_ARRAY) {
                                DBusMessageIter prop_array;
                                dbus_message_iter_recurse(&iface_entry, &prop_array);
                                while (dbus_message_iter_get_arg_type(&prop_array) == DBUS_TYPE_DICT_ENTRY) {
                                    DBusMessageIter prop_entry;
                                    dbus_message_iter_recurse(&prop_array, &prop_entry);
                                    std::string prop_name = read_basic_string(&prop_entry);
                                    dbus_message_iter_next(&prop_entry);

                                    if (prop_name == "Powered") {
                                        found_powered = read_variant_bool(&prop_entry, false);
                                    } else if (prop_name == "Name" || prop_name == "Alias") {
                                        if (found_adapter_name.empty()) {
                                            found_adapter_name = read_variant_string(&prop_entry);
                                        }
                                    } else if (prop_name == "Discovering") {
                                        found_discovering = read_variant_bool(&prop_entry, false);
                                    }
                                    dbus_message_iter_next(&prop_array);
                                }
                            }
                        } else if (iface_name == "org.bluez.Device1") {
                            BluetoothDevice dev;
                            dev.object_path = obj_path;

                            if (dbus_message_iter_get_arg_type(&iface_entry) == DBUS_TYPE_ARRAY) {
                                DBusMessageIter prop_array;
                                dbus_message_iter_recurse(&iface_entry, &prop_array);
                                while (dbus_message_iter_get_arg_type(&prop_array) == DBUS_TYPE_DICT_ENTRY) {
                                    DBusMessageIter prop_entry;
                                    dbus_message_iter_recurse(&prop_array, &prop_entry);
                                    std::string prop_name = read_basic_string(&prop_entry);
                                    dbus_message_iter_next(&prop_entry);

                                    if (prop_name == "Name" || prop_name == "Alias") {
                                        if (dev.name.empty()) {
                                            dev.name = read_variant_string(&prop_entry);
                                        }
                                    } else if (prop_name == "Address") {
                                        dev.address = read_variant_string(&prop_entry);
                                    } else if (prop_name == "Icon") {
                                        dev.icon = read_variant_string(&prop_entry);
                                    } else if (prop_name == "Connected") {
                                        dev.connected = read_variant_bool(&prop_entry, false);
                                    } else if (prop_name == "Paired") {
                                        dev.paired = read_variant_bool(&prop_entry, false);
                                    } else if (prop_name == "Trusted") {
                                        dev.trusted = read_variant_bool(&prop_entry, false);
                                    } else if (prop_name == "RSSI") {
                                        dev.rssi = read_variant_int16(&prop_entry, 0);
                                    }
                                    dbus_message_iter_next(&prop_array);
                                }
                            }

                            if (dev.name.empty()) {
                                dev.name = dev.address.empty() ? "Bluetooth Device" : dev.address;
                            }
                            if (dev.connected && first_connected_name.empty()) {
                                first_connected_name = dev.name;
                            }
                            new_devices.push_back(std::move(dev));
                        }

                        dbus_message_iter_next(&iface_array);
                    }
                }
                dbus_message_iter_next(&obj_array);
            }
        }

        dbus_message_unref(reply);

        // Sort devices: Connected first, then Paired, then by name
        std::sort(new_devices.begin(), new_devices.end(), [](const BluetoothDevice& a, const BluetoothDevice& b) {
            if (a.connected != b.connected) return a.connected > b.connected;
            if (a.paired != b.paired) return a.paired > b.paired;
            return a.name < b.name;
        });

        {
            std::lock_guard<std::mutex> lock(data_mutex);
            if (!found_adapter_path.empty()) {
                adapter_path_ = found_adapter_path;
                adapter_name_ = found_adapter_name;
                has_adapter_.store(true);
            }
            is_powered_.store(found_powered);
            is_discovering_.store(found_discovering);
            connected_device_name_ = first_connected_name;
            devices_ = std::move(new_devices);
        }

        notify_changed();
    }

    void set_powered_internal(bool powered) {
        if (!conn_) return;

        std::string cur_adapter;
        {
            std::lock_guard<std::mutex> lock(data_mutex);
            cur_adapter = adapter_path_;
        }
        if (cur_adapter.empty()) {
            refresh_managed_objects_internal();
            {
                std::lock_guard<std::mutex> lock(data_mutex);
                cur_adapter = adapter_path_;
            }
            if (cur_adapter.empty()) return;
        }

        // 1. Sync rfkill soft-block state
        set_rfkill_bluetooth(powered);

        // 2. Set D-Bus property "Powered" on Adapter1
        DBusMessage* msg = dbus_message_new_method_call(
            "org.bluez",
            cur_adapter.c_str(),
            "org.freedesktop.DBus.Properties",
            "Set"
        );
        if (!msg) return;

        DBusMessageIter iter;
        dbus_message_iter_init_append(msg, &iter);

        const char* iface = "org.bluez.Adapter1";
        const char* prop = "Powered";
        dbus_message_iter_append_basic(&iter, DBUS_TYPE_STRING, &iface);
        dbus_message_iter_append_basic(&iter, DBUS_TYPE_STRING, &prop);

        DBusMessageIter var_iter;
        dbus_message_iter_open_container(&iter, DBUS_TYPE_VARIANT, "b", &var_iter);
        dbus_bool_t b_val = powered ? TRUE : FALSE;
        dbus_message_iter_append_basic(&var_iter, DBUS_TYPE_BOOLEAN, &b_val);
        dbus_message_iter_close_container(&iter, &var_iter);

        DBusError err;
        dbus_error_init(&err);
        DBusMessage* reply = dbus_connection_send_with_reply_and_block(conn_, msg, 3000, &err);
        dbus_message_unref(msg);

        if (reply) {
            dbus_message_unref(reply);
        }
        if (dbus_error_is_set(&err)) {
            dbus_error_free(&err);
        }

        is_powered_.store(powered);
        notify_changed();
    }

    void start_discovery_internal() {
        if (!conn_ || !is_powered_.load()) return;
        std::string path;
        {
            std::lock_guard<std::mutex> lock(data_mutex);
            path = adapter_path_;
        }
        if (path.empty()) return;

        DBusMessage* msg = dbus_message_new_method_call(
            "org.bluez", path.c_str(), "org.bluez.Adapter1", "StartDiscovery");
        if (msg) {
            DBusError err;
            dbus_error_init(&err);
            DBusMessage* reply = dbus_connection_send_with_reply_and_block(conn_, msg, 3000, &err);
            dbus_message_unref(msg);
            if (reply) dbus_message_unref(reply);
            if (dbus_error_is_set(&err)) dbus_error_free(&err);
        }
    }

    void stop_discovery_internal() {
        if (!conn_) return;
        std::string path;
        {
            std::lock_guard<std::mutex> lock(data_mutex);
            path = adapter_path_;
        }
        if (path.empty()) return;

        DBusMessage* msg = dbus_message_new_method_call(
            "org.bluez", path.c_str(), "org.bluez.Adapter1", "StopDiscovery");
        if (msg) {
            DBusError err;
            dbus_error_init(&err);
            DBusMessage* reply = dbus_connection_send_with_reply_and_block(conn_, msg, 3000, &err);
            dbus_message_unref(msg);
            if (reply) dbus_message_unref(reply);
            if (dbus_error_is_set(&err)) dbus_error_free(&err);
        }
    }

    void connect_device_internal(const std::string& object_path) {
        if (!conn_ || object_path.empty()) return;
        DBusMessage* msg = dbus_message_new_method_call(
            "org.bluez", object_path.c_str(), "org.bluez.Device1", "Connect");
        if (msg) {
            DBusError err;
            dbus_error_init(&err);
            DBusMessage* reply = dbus_connection_send_with_reply_and_block(conn_, msg, 10000, &err);
            dbus_message_unref(msg);
            if (reply) dbus_message_unref(reply);
            if (dbus_error_is_set(&err)) dbus_error_free(&err);
        }
    }

    void disconnect_device_internal(const std::string& object_path) {
        if (!conn_ || object_path.empty()) return;
        DBusMessage* msg = dbus_message_new_method_call(
            "org.bluez", object_path.c_str(), "org.bluez.Device1", "Disconnect");
        if (msg) {
            DBusError err;
            dbus_error_init(&err);
            DBusMessage* reply = dbus_connection_send_with_reply_and_block(conn_, msg, 5000, &err);
            dbus_message_unref(msg);
            if (reply) dbus_message_unref(reply);
            if (dbus_error_is_set(&err)) dbus_error_free(&err);
        }
    }

    void pair_device_internal(const std::string& object_path, const std::string& pin) {
        if (!conn_ || object_path.empty()) return;
        {
            std::lock_guard<std::mutex> lock(data_mutex);
            current_pin_ = pin.empty() ? "0000" : pin;
        }

        DBusMessage* msg = dbus_message_new_method_call(
            "org.bluez", object_path.c_str(), "org.bluez.Device1", "Pair");
        if (msg) {
            // Asynchronous send — non-blocking so BlueZ agent methods can be processed concurrently
            dbus_connection_send(conn_, msg, nullptr);
            dbus_message_unref(msg);
            dbus_connection_flush(conn_);
        }
    }

    void confirm_auth_internal(bool accept) {
        if (!conn_ || !pending_auth_msg_) return;

        std::string target_dev = pending_auth_device_;
        if (accept) {
            DBusMessage* reply = dbus_message_new_method_return(pending_auth_msg_);
            if (reply) {
                dbus_connection_send(conn_, reply, nullptr);
                dbus_message_unref(reply);
            }
        } else {
            DBusMessage* reply = dbus_message_new_error(
                pending_auth_msg_, "org.bluez.Error.Rejected", "Pairing rejected by user");
            if (reply) {
                dbus_connection_send(conn_, reply, nullptr);
                dbus_message_unref(reply);
            }
        }

        dbus_message_unref(pending_auth_msg_);
        pending_auth_msg_ = nullptr;
        pending_auth_device_.clear();
        dbus_connection_flush(conn_);

        if (accept && !target_dev.empty()) {
            std::this_thread::sleep_for(std::chrono::milliseconds(200));
            connect_device_internal(target_dev);
            refresh_managed_objects_internal();
        }
    }

    DBusHandlerResult handle_agent_message(DBusMessage* msg) {
        if (!msg) return DBUS_HANDLER_RESULT_NOT_YET_HANDLED;

        if (dbus_message_get_type(msg) != DBUS_MESSAGE_TYPE_METHOD_CALL) {
            return DBUS_HANDLER_RESULT_NOT_YET_HANDLED;
        }

        const char* iface = dbus_message_get_interface(msg);
        const char* member = dbus_message_get_member(msg);
        if (!iface || !member) return DBUS_HANDLER_RESULT_NOT_YET_HANDLED;

        if (std::string(iface) != "org.bluez.Agent1") {
            return DBUS_HANDLER_RESULT_NOT_YET_HANDLED;
        }

        std::string method = member;

        if (method == "Release") {
            DBusMessage* reply = dbus_message_new_method_return(msg);
            if (reply) {
                dbus_connection_send(conn_, reply, nullptr);
                dbus_message_unref(reply);
            }
            return DBUS_HANDLER_RESULT_HANDLED;
        }

        if (method == "Cancel") {
            if (pending_auth_msg_) {
                dbus_message_unref(pending_auth_msg_);
                pending_auth_msg_ = nullptr;
                pending_auth_device_.clear();
            }
            std::function<void()> cb;
            {
                std::lock_guard<std::mutex> lock(data_mutex);
                cb = on_auth_cancelled_cb;
            }
            if (cb) cb();

            DBusMessage* reply = dbus_message_new_method_return(msg);
            if (reply) {
                dbus_connection_send(conn_, reply, nullptr);
                dbus_message_unref(reply);
            }
            return DBUS_HANDLER_RESULT_HANDLED;
        }

        if (method == "RequestPinCode") {
            DBusMessageIter iter;
            std::string dev_path;
            if (dbus_message_iter_init(msg, &iter)) {
                dev_path = read_basic_string(&iter);
            }
            std::string pin_to_send;
            {
                std::lock_guard<std::mutex> lock(data_mutex);
                pin_to_send = current_pin_.empty() ? "0000" : current_pin_;
            }

            DBusMessage* reply = dbus_message_new_method_return(msg);
            if (reply) {
                DBusMessageIter riter;
                dbus_message_iter_init_append(reply, &riter);
                const char* pin_c = pin_to_send.c_str();
                dbus_message_iter_append_basic(&riter, DBUS_TYPE_STRING, &pin_c);
                dbus_connection_send(conn_, reply, nullptr);
                dbus_message_unref(reply);
            }
            return DBUS_HANDLER_RESULT_HANDLED;
        }

        if (method == "RequestPasskey") {
            DBusMessage* reply = dbus_message_new_method_return(msg);
            if (reply) {
                DBusMessageIter riter;
                dbus_message_iter_init_append(reply, &riter);
                uint32_t passkey = 0;
                dbus_message_iter_append_basic(&riter, DBUS_TYPE_UINT32, &passkey);
                dbus_connection_send(conn_, reply, nullptr);
                dbus_message_unref(reply);
            }
            return DBUS_HANDLER_RESULT_HANDLED;
        }

        if (method == "DisplayPinCode") {
            DBusMessageIter iter;
            std::string dev_path;
            std::string pincode;
            if (dbus_message_iter_init(msg, &iter)) {
                dev_path = read_basic_string(&iter);
                dbus_message_iter_next(&iter);
                pincode = read_basic_string(&iter);
            }
            BluetoothAuthRequest req;
            req.type = "display_pin";
            req.device_path = dev_path;
            req.pin = pincode;
            req.device_name = get_device_name_by_path(dev_path);
            notify_auth_requested(req);

            DBusMessage* reply = dbus_message_new_method_return(msg);
            if (reply) {
                dbus_connection_send(conn_, reply, nullptr);
                dbus_message_unref(reply);
            }
            return DBUS_HANDLER_RESULT_HANDLED;
        }

        if (method == "DisplayPasskey") {
            DBusMessageIter iter;
            std::string dev_path;
            uint32_t pkey = 0;
            if (dbus_message_iter_init(msg, &iter)) {
                dev_path = read_basic_string(&iter);
                dbus_message_iter_next(&iter);
                if (dbus_message_iter_get_arg_type(&iter) == DBUS_TYPE_UINT32) {
                    dbus_message_iter_get_basic(&iter, &pkey);
                }
            }
            BluetoothAuthRequest req;
            req.type = "display_passkey";
            req.device_path = dev_path;
            req.passkey = pkey;
            req.device_name = get_device_name_by_path(dev_path);
            notify_auth_requested(req);

            DBusMessage* reply = dbus_message_new_method_return(msg);
            if (reply) {
                dbus_connection_send(conn_, reply, nullptr);
                dbus_message_unref(reply);
            }
            return DBUS_HANDLER_RESULT_HANDLED;
        }

        if (method == "RequestConfirmation") {
            DBusMessageIter iter;
            std::string dev_path;
            uint32_t passkey = 0;
            if (dbus_message_iter_init(msg, &iter)) {
                dev_path = read_basic_string(&iter);
                dbus_message_iter_next(&iter);
                if (dbus_message_iter_get_arg_type(&iter) == DBUS_TYPE_UINT32) {
                    dbus_message_iter_get_basic(&iter, &passkey);
                }
            }

            if (pending_auth_msg_) {
                DBusMessage* err_reply = dbus_message_new_error(
                    pending_auth_msg_, "org.bluez.Error.Rejected", "New request received");
                if (err_reply) {
                    dbus_connection_send(conn_, err_reply, nullptr);
                    dbus_message_unref(err_reply);
                }
                dbus_message_unref(pending_auth_msg_);
                pending_auth_msg_ = nullptr;
            }

            pending_auth_msg_ = dbus_message_ref(msg);
            pending_auth_device_ = dev_path;

            BluetoothAuthRequest req;
            req.type = "confirm";
            req.device_path = dev_path;
            req.passkey = passkey;
            req.device_name = get_device_name_by_path(dev_path);
            notify_auth_requested(req);

            return DBUS_HANDLER_RESULT_HANDLED;
        }

        if (method == "RequestAuthorization" || method == "AuthorizeService") {
            DBusMessage* reply = dbus_message_new_method_return(msg);
            if (reply) {
                dbus_connection_send(conn_, reply, nullptr);
                dbus_message_unref(reply);
            }
            return DBUS_HANDLER_RESULT_HANDLED;
        }

        return DBUS_HANDLER_RESULT_NOT_YET_HANDLED;
    }

    void remove_device_internal(const std::string& object_path) {
        if (!conn_ || object_path.empty()) return;
        std::string a_path;
        {
            std::lock_guard<std::mutex> lock(data_mutex);
            a_path = adapter_path_;
        }
        if (a_path.empty()) return;

        DBusMessage* msg = dbus_message_new_method_call(
            "org.bluez", a_path.c_str(), "org.bluez.Adapter1", "RemoveDevice");
        if (msg) {
            DBusMessageIter iter;
            dbus_message_iter_init_append(msg, &iter);
            const char* dev_c = object_path.c_str();
            dbus_message_iter_append_basic(&iter, DBUS_TYPE_OBJECT_PATH, &dev_c);

            DBusError err;
            dbus_error_init(&err);
            DBusMessage* reply = dbus_connection_send_with_reply_and_block(conn_, msg, 5000, &err);
            dbus_message_unref(msg);
            if (reply) dbus_message_unref(reply);
            if (dbus_error_is_set(&err)) dbus_error_free(&err);
        }
        refresh_managed_objects_internal();
    }

    void handle_message(DBusMessage* msg) {
        if (!msg) return;

        // Also check if this is an Agent method call
        if (dbus_message_get_type(msg) == DBUS_MESSAGE_TYPE_METHOD_CALL) {
            const char* iface = dbus_message_get_interface(msg);
            if (iface && std::string(iface) == "org.bluez.Agent1") {
                handle_agent_message(msg);
                return;
            }
        }

        if (dbus_message_is_signal(msg, "org.freedesktop.DBus.Properties", "PropertiesChanged")) {
            DBusMessageIter iter;
            if (dbus_message_iter_init(msg, &iter)) {
                std::string iface = read_basic_string(&iter);
                dbus_message_iter_next(&iter);

                if (iface == "org.bluez.Adapter1") {
                    if (dbus_message_iter_get_arg_type(&iter) == DBUS_TYPE_ARRAY) {
                        DBusMessageIter prop_array;
                        dbus_message_iter_recurse(&iter, &prop_array);
                        while (dbus_message_iter_get_arg_type(&prop_array) == DBUS_TYPE_DICT_ENTRY) {
                            DBusMessageIter prop_entry;
                            dbus_message_iter_recurse(&prop_array, &prop_entry);
                            std::string prop_name = read_basic_string(&prop_entry);
                            dbus_message_iter_next(&prop_entry);

                            if (prop_name == "Powered") {
                                bool pw = read_variant_bool(&prop_entry, false);
                                is_powered_.store(pw);
                                notify_changed();
                            } else if (prop_name == "Discovering") {
                                bool disc = read_variant_bool(&prop_entry, false);
                                is_discovering_.store(disc);
                                notify_changed();
                            }
                            dbus_message_iter_next(&prop_array);
                        }
                    }
                } else if (iface == "org.bluez.Device1") {
                    // Device property changed (Connected, Paired, RSSI, etc.)
                    refresh_managed_objects_internal();
                }
            }
        } else if (dbus_message_is_signal(msg, "org.freedesktop.DBus.ObjectManager", "InterfacesAdded") ||
                   dbus_message_is_signal(msg, "org.freedesktop.DBus.ObjectManager", "InterfacesRemoved")) {
            refresh_managed_objects_internal();
        }
    }

    void worker_loop() {
        init_dbus_internal();
        refresh_managed_objects_internal();

        auto last_poll = std::chrono::steady_clock::now();

        while (running_.load()) {
            // 1. Process queued commands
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
                    case CommandType::SetPower:
                        set_powered_internal(cmd.bool_arg);
                        break;
                    case CommandType::StartDiscovery:
                        start_discovery_internal();
                        break;
                    case CommandType::StopDiscovery:
                        stop_discovery_internal();
                        break;
                    case CommandType::ConnectDevice:
                        connect_device_internal(cmd.str_arg);
                        break;
                    case CommandType::DisconnectDevice:
                        disconnect_device_internal(cmd.str_arg);
                        break;
                    case CommandType::PairDevice:
                        pair_device_internal(cmd.str_arg, cmd.str_arg2);
                        break;
                    case CommandType::ConfirmAuth:
                        confirm_auth_internal(cmd.bool_arg);
                        break;
                    case CommandType::RemoveDevice:
                        remove_device_internal(cmd.str_arg);
                        break;
                    case CommandType::Refresh:
                        refresh_managed_objects_internal();
                        break;
                }
            }

            // 2. Process incoming D-Bus events & dispatch handlers
            if (conn_) {
                dbus_connection_read_write(conn_, 0);
                while (dbus_connection_get_dispatch_status(conn_) == DBUS_DISPATCH_DATA_REMAINS) {
                    dbus_connection_dispatch(conn_);
                }
                DBusMessage* msg = nullptr;
                while ((msg = dbus_connection_pop_message(conn_)) != nullptr) {
                    handle_message(msg);
                    dbus_message_unref(msg);
                }
            }

            // 3. Periodic refresh every 5 seconds as fallback
            auto now = std::chrono::steady_clock::now();
            if (std::chrono::duration_cast<std::chrono::seconds>(now - last_poll).count() >= 5) {
                last_poll = now;
                refresh_managed_objects_internal();
            }

            // 4. Wait for commands or timeout
            std::unique_lock<std::mutex> lock(queue_mutex);
            queue_cv.wait_for(lock, std::chrono::milliseconds(100), [this]() {
                return !cmd_queue.empty() || !running_.load();
            });
        }

        cleanup_dbus_internal();
    }
};

BluetoothService::BluetoothService() : impl_(std::make_unique<Impl>()) {
    impl_->parent = this;
    init();
}

BluetoothService::~BluetoothService() {
    shutdown();
}

bool BluetoothService::init() {
    if (impl_->running_.load()) return true;

    impl_->running_.store(true);
    impl_->worker_thread = std::thread([this]() {
        impl_->worker_loop();
    });

    std::cout << "[+] [BluetoothService] Sovereign BlueZ engine initialized successfully.\n";
    return true;
}

void BluetoothService::shutdown() {
    if (!impl_->running_.load()) return;

    impl_->running_.store(false);
    impl_->queue_cv.notify_all();

    if (impl_->worker_thread.joinable()) {
        impl_->worker_thread.join();
    }
}

bool BluetoothService::has_adapter() const {
    return impl_->has_adapter_.load();
}

bool BluetoothService::is_powered() const {
    return impl_->is_powered_.load();
}

void BluetoothService::set_powered(bool powered) {
    impl_->push_command({Impl::CommandType::SetPower, powered, "", ""});
}

void BluetoothService::toggle_powered() {
    bool next = !is_powered();
    impl_->is_powered_.store(next); // optimistic immediate feedback
    impl_->notify_changed();
    set_powered(next);
}

std::string BluetoothService::adapter_name() const {
    std::lock_guard<std::mutex> lock(impl_->data_mutex);
    return impl_->adapter_name_;
}

std::string BluetoothService::adapter_path() const {
    std::lock_guard<std::mutex> lock(impl_->data_mutex);
    return impl_->adapter_path_;
}

std::string BluetoothService::connected_device_name() const {
    std::lock_guard<std::mutex> lock(impl_->data_mutex);
    return impl_->connected_device_name_;
}

std::vector<BluetoothDevice> BluetoothService::get_devices() const {
    std::lock_guard<std::mutex> lock(impl_->data_mutex);
    return impl_->devices_;
}

bool BluetoothService::is_discovering() const {
    return impl_->is_discovering_.load();
}

void BluetoothService::start_discovery() {
    impl_->push_command({Impl::CommandType::StartDiscovery, true, "", ""});
}

void BluetoothService::stop_discovery() {
    impl_->push_command({Impl::CommandType::StopDiscovery, false, "", ""});
}

void BluetoothService::connect_device(const std::string& object_path) {
    impl_->push_command({Impl::CommandType::ConnectDevice, false, object_path, ""});
}

void BluetoothService::disconnect_device(const std::string& object_path) {
    impl_->push_command({Impl::CommandType::DisconnectDevice, false, object_path, ""});
}

void BluetoothService::pair_device(const std::string& object_path, const std::string& pin) {
    impl_->push_command({Impl::CommandType::PairDevice, false, object_path, pin});
}

void BluetoothService::confirm_pairing(bool accept) {
    impl_->push_command({Impl::CommandType::ConfirmAuth, accept, "", ""});
}

void BluetoothService::remove_device(const std::string& object_path) {
    impl_->push_command({Impl::CommandType::RemoveDevice, false, object_path, ""});
}

void BluetoothService::set_on_changed(std::function<void()> cb) {
    std::lock_guard<std::mutex> lock(impl_->data_mutex);
    impl_->on_changed_cb = std::move(cb);
}

void BluetoothService::set_on_auth_requested(std::function<void(const BluetoothAuthRequest&)> cb) {
    std::lock_guard<std::mutex> lock(impl_->data_mutex);
    impl_->on_auth_requested_cb = std::move(cb);
}

void BluetoothService::set_on_auth_cancelled(std::function<void()> cb) {
    std::lock_guard<std::mutex> lock(impl_->data_mutex);
    impl_->on_auth_cancelled_cb = std::move(cb);
}

} // namespace settings::services
