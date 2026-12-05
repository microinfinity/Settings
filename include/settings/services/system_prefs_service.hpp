#pragma once
/// @file system_prefs_service.hpp
/// @brief Asynchronous Date & Time, Timezone, Language, and Region backend via timedatectl & localectl.

#include <atomic>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

namespace settings::services {

struct LocaleEntry {
    std::string code;          ///< Canonical code e.g. "en_US.UTF-8" or "ar_IQ.UTF-8"
    std::string display_name;  ///< Friendly label e.g. "English (United States)"
};

struct SystemPrefsState {
    std::string timezone{"UTC"};
    bool ntp_enabled{true};
    bool ntp_synced{false};
    bool local_rtc{false};

    std::string language{"en_US.UTF-8"};
    std::string region{"en_US.UTF-8"};

    std::vector<std::string> timezones;
    std::vector<LocaleEntry> locales;

    std::string status_message;
    bool status_is_error{false};
};

class SystemPrefsService {
public:
    static SystemPrefsService& instance() {
        static SystemPrefsService s_instance;
        return s_instance;
    }

    SystemPrefsService(const SystemPrefsService&) = delete;
    SystemPrefsService& operator=(const SystemPrefsService&) = delete;

    void init();
    void refresh_async();

    [[nodiscard]] SystemPrefsState snapshot() const;

    void set_ntp(bool enabled);
    void set_local_rtc(bool enabled);
    void set_timezone(const std::string& tz);
    void set_manual_datetime(int year, int month, int day, int hour, int minute);
    void set_language(const std::string& locale_code);
    void set_region(const std::string& locale_code);

private:
    SystemPrefsService() = default;
    ~SystemPrefsService() = default;

    void refresh_sync();
    void run_async_command(std::vector<std::string> args, const std::string& ok_msg, const std::string& err_prefix);

    mutable std::mutex mutex_;
    SystemPrefsState state_;
    std::atomic<bool> initialized_{false};
};

} // namespace settings::services
