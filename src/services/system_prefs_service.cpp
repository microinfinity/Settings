#include "settings/services/system_prefs_service.hpp"
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include <unordered_map>

namespace settings::services {

namespace {

struct CmdResult {
    int exit_code{-1};
    std::string output;
};

/// Safe execvp runner (no shell expansion / injection).
CmdResult run_exec(const std::vector<std::string>& args) {
    CmdResult res;
    if (args.empty()) return res;

    int pipefd[2];
    if (pipe(pipefd) != 0) return res;

    pid_t pid = fork();
    if (pid < 0) {
        close(pipefd[0]);
        close(pipefd[1]);
        return res;
    }

    if (pid == 0) {
        close(pipefd[0]);
        dup2(pipefd[1], STDOUT_FILENO);
        dup2(pipefd[1], STDERR_FILENO);
        close(pipefd[1]);

        std::vector<char*> argv;
        argv.reserve(args.size() + 1);
        for (const auto& a : args) {
            argv.push_back(const_cast<char*>(a.c_str()));
        }
        argv.push_back(nullptr);

        execvp(argv[0], argv.data());
        _exit(127);
    }

    close(pipefd[1]);
    char buf[512];
    ssize_t n = 0;
    while ((n = read(pipefd[0], buf, sizeof(buf))) > 0) {
        res.output.append(buf, static_cast<size_t>(n));
    }
    close(pipefd[0]);

    int status = 0;
    if (waitpid(pid, &status, 0) > 0 && WIFEXITED(status)) {
        res.exit_code = WEXITSTATUS(status);
    }
    return res;
}

std::string trim_str(std::string s) {
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.erase(s.begin());
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.pop_back();
    return s;
}

std::string normalize_utf8_locale(std::string raw) {
    raw = trim_str(raw);
    auto dot = raw.find('.');
    if (dot != std::string::npos) {
        std::string enc = raw.substr(dot + 1);
        std::string lower_enc = enc;
        std::transform(lower_enc.begin(), lower_enc.end(), lower_enc.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (lower_enc == "utf8" || lower_enc == "utf-8") {
            return raw.substr(0, dot) + ".UTF-8";
        }
    }
    return raw;
}

std::string format_locale_display(const std::string& code) {
    static const std::unordered_map<std::string, std::string> kLangNames = {
        {"ar", "Arabic"},    {"en", "English"},    {"fr", "French"},
        {"de", "German"},    {"es", "Spanish"},    {"it", "Italian"},
        {"pt", "Portuguese"},{"ru", "Russian"},    {"tr", "Turkish"},
        {"zh", "Chinese"},   {"ja", "Japanese"},   {"ko", "Korean"},
        {"fa", "Persian"},   {"ur", "Urdu"},       {"hi", "Hindi"},
        {"nl", "Dutch"},     {"pl", "Polish"},     {"sv", "Swedish"},
        {"uk", "Ukrainian"}, {"el", "Greek"},      {"he", "Hebrew"},
        {"id", "Indonesian"},{"ms", "Malay"},      {"vi", "Vietnamese"},
        {"th", "Thai"},      {"ku", "Kurdish"}
    };
    static const std::unordered_map<std::string, std::string> kRegionNames = {
        {"IQ", "Iraq"},          {"SA", "Saudi Arabia"}, {"AE", "UAE"},
        {"EG", "Egypt"},         {"JO", "Jordan"},       {"KW", "Kuwait"},
        {"QA", "Qatar"},         {"BH", "Bahrain"},      {"OM", "Oman"},
        {"LB", "Lebanon"},       {"SY", "Syria"},        {"MA", "Morocco"},
        {"DZ", "Algeria"},       {"TN", "Tunisia"},      {"LY", "Libya"},
        {"US", "United States"}, {"GB", "United Kingdom"},{"CA", "Canada"},
        {"AU", "Australia"},     {"NZ", "New Zealand"},  {"IE", "Ireland"},
        {"IN", "India"},         {"SG", "Singapore"},    {"ZA", "South Africa"},
        {"DE", "Germany"},       {"FR", "France"},       {"ES", "Spain"},
        {"IT", "Italy"},         {"BR", "Brazil"},       {"PT", "Portugal"},
        {"RU", "Russia"},        {"TR", "Turkey"},       {"CN", "China"},
        {"TW", "Taiwan"},        {"HK", "Hong Kong"},    {"JP", "Japan"},
        {"KR", "South Korea"},   {"NL", "Netherlands"},  {"PL", "Poland"},
        {"SE", "Sweden"},        {"UA", "Ukraine"},      {"IR", "Iran"},
        {"PK", "Pakistan"},      {"MX", "Mexico"},       {"AR", "Argentina"},
        {"PH", "Philippines"},   {"DK", "Denmark"},      {"NO", "Norway"}
    };

    std::string base = code;
    auto dot = base.find('.');
    if (dot != std::string::npos) base = base.substr(0, dot);
    auto at = base.find('@');
    if (at != std::string::npos) base = base.substr(0, at);

    auto us = base.find('_');
    std::string lang = (us != std::string::npos) ? base.substr(0, us) : base;
    std::string reg = (us != std::string::npos) ? base.substr(us + 1) : "";

    auto lit = kLangNames.find(lang);
    std::string lang_str = (lit != kLangNames.end()) ? lit->second : lang;

    if (!reg.empty()) {
        auto rit = kRegionNames.find(reg);
        std::string reg_str = (rit != kRegionNames.end()) ? rit->second : reg;
        return lang_str + " (" + reg_str + ")";
    }
    return lang_str;
}

std::string detect_fallback_timezone() {
    std::ifstream tz_file("/etc/timezone");
    if (tz_file.is_open()) {
        std::string line;
        if (std::getline(tz_file, line)) {
            line = trim_str(line);
            if (!line.empty()) return line;
        }
    }
    std::error_code ec;
    auto link = std::filesystem::read_symlink("/etc/localtime", ec);
    if (!ec) {
        std::string p = link.string();
        auto pos = p.find("zoneinfo/");
        if (pos != std::string::npos) {
            return p.substr(pos + 9);
        }
    }
    return "UTC";
}

} // namespace

void SystemPrefsService::init() {
    if (initialized_.exchange(true)) return;

    // Seed immediate fast fallback values before async probe finishes
    {
        std::lock_guard<std::mutex> lock(mutex_);
        state_.timezone = detect_fallback_timezone();
        const char* env_lang = std::getenv("LANG");
        if (env_lang && env_lang[0] != '\0') {
            state_.language = normalize_utf8_locale(env_lang);
            state_.region = state_.language;
        }
    }

    refresh_async();
}

void SystemPrefsService::refresh_async() {
    std::thread([this]() {
        refresh_sync();
    }).detach();
}

SystemPrefsState SystemPrefsService::snapshot() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return state_;
}

void SystemPrefsService::refresh_sync() {
    SystemPrefsState next;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        next = state_;
    }

    // 1. Date & Time status via timedatectl show
    auto td = run_exec({"timedatectl", "show",
                        "--property=Timezone",
                        "--property=NTP",
                        "--property=NTPSynchronized",
                        "--property=LocalRTC"});
    if (td.exit_code == 0) {
        std::istringstream iss(td.output);
        std::string line;
        while (std::getline(iss, line)) {
            auto eq = line.find('=');
            if (eq == std::string::npos) continue;
            std::string k = trim_str(line.substr(0, eq));
            std::string v = trim_str(line.substr(eq + 1));
            if (k == "Timezone" && !v.empty()) next.timezone = v;
            else if (k == "NTP") next.ntp_enabled = (v == "yes" || v == "true" || v == "1");
            else if (k == "NTPSynchronized") next.ntp_synced = (v == "yes" || v == "true" || v == "1");
            else if (k == "LocalRTC") next.local_rtc = (v == "yes" || v == "true" || v == "1");
        }
    }

    // 2. Timezone list (fetch once)
    if (next.timezones.empty()) {
        auto tzl = run_exec({"timedatectl", "list-timezones"});
        if (tzl.exit_code == 0) {
            std::istringstream iss(tzl.output);
            std::string line;
            while (std::getline(iss, line)) {
                line = trim_str(line);
                if (!line.empty()) next.timezones.push_back(line);
            }
        }
        if (next.timezones.empty()) {
            next.timezones = {
                "UTC", "Asia/Baghdad", "Asia/Riyadh", "Asia/Dubai", "Asia/Amman",
                "Asia/Cairo", "Europe/London", "Europe/Berlin", "Europe/Paris",
                "America/New_York", "America/Los_Angeles", "Asia/Tokyo"
            };
        }
    }

    // 3. Current Language & Region via localectl status
    auto lc = run_exec({"localectl", "status"});
    if (lc.exit_code == 0) {
        std::istringstream iss(lc.output);
        std::string line;
        std::string found_lang;
        std::string found_region;
        while (std::getline(iss, line)) {
            auto pos_lang = line.find("LANG=");
            if (pos_lang != std::string::npos) {
                std::string rest = line.substr(pos_lang + 5);
                auto sp = rest.find_first_of(" \t\r\n");
                found_lang = normalize_utf8_locale(sp != std::string::npos ? rest.substr(0, sp) : rest);
            }
            for (const char* key : {"LC_TIME=", "LC_MEASUREMENT=", "LC_MONETARY=", "LC_NUMERIC="}) {
                auto p = line.find(key);
                if (p != std::string::npos && found_region.empty()) {
                    std::string rest = line.substr(p + std::strlen(key));
                    auto sp = rest.find_first_of(" \t\r\n");
                    found_region = normalize_utf8_locale(sp != std::string::npos ? rest.substr(0, sp) : rest);
                }
            }
        }
        if (!found_lang.empty()) next.language = found_lang;
        next.region = !found_region.empty() ? found_region : next.language;
    }

    // 4. Installed UTF-8 locales via locale -a (fetch once)
    if (next.locales.empty()) {
        auto la = run_exec({"locale", "-a"});
        std::set<std::string> seen;
        if (la.exit_code == 0) {
            std::istringstream iss(la.output);
            std::string line;
            while (std::getline(iss, line)) {
                line = trim_str(line);
                if (line.empty() || line == "C" || line == "POSIX" || line == "C.utf8" || line == "C.UTF-8") {
                    continue;
                }
                std::string lower = line;
                std::transform(lower.begin(), lower.end(), lower.begin(),
                               [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                if (lower.find("utf8") == std::string::npos && lower.find("utf-8") == std::string::npos) {
                    continue;
                }
                std::string norm = normalize_utf8_locale(line);
                if (seen.insert(norm).second) {
                    next.locales.push_back({norm, format_locale_display(norm)});
                }
            }
        }
        if (next.locales.empty()) {
            next.locales.push_back({next.language, format_locale_display(next.language)});
        }
    }

    {
        std::lock_guard<std::mutex> lock(mutex_);
        state_.timezone = next.timezone;
        state_.ntp_enabled = next.ntp_enabled;
        state_.ntp_synced = next.ntp_synced;
        state_.local_rtc = next.local_rtc;
        state_.language = next.language;
        state_.region = next.region;
        state_.timezones = std::move(next.timezones);
        state_.locales = std::move(next.locales);
    }
}

void SystemPrefsService::run_async_command(std::vector<std::string> args,
                                           const std::string& ok_msg,
                                           const std::string& err_prefix) {
    std::thread([this, args = std::move(args), ok_msg, err_prefix]() {
        auto res = run_exec(args);
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (res.exit_code == 0) {
                state_.status_message = ok_msg;
                state_.status_is_error = false;
            } else {
                std::string err = trim_str(res.output);
                auto nl = err.find('\n');
                if (nl != std::string::npos) err = err.substr(0, nl);
                state_.status_message = err.empty() ? err_prefix : (err_prefix + ": " + err);
                state_.status_is_error = true;
            }
        }
        refresh_sync();
    }).detach();
}

void SystemPrefsService::set_ntp(bool enabled) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        state_.ntp_enabled = enabled;
    }
    run_async_command({"timedatectl", "set-ntp", enabled ? "true" : "false"},
                      enabled ? "Automatic NTP time enabled" : "Automatic NTP time disabled",
                      "Failed to toggle NTP");
}

void SystemPrefsService::set_local_rtc(bool enabled) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        state_.local_rtc = enabled;
    }
    run_async_command({"timedatectl", "set-local-rtc", enabled ? "1" : "0"},
                      enabled ? "Hardware clock set to Local Time" : "Hardware clock set to UTC",
                      "Failed to update RTC");
}

void SystemPrefsService::set_timezone(const std::string& tz) {
    if (tz.empty()) return;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        state_.timezone = tz;
    }
    run_async_command({"timedatectl", "set-timezone", tz},
                      "Timezone set to " + tz,
                      "Failed to set timezone");
}

void SystemPrefsService::set_manual_datetime(int year, int month, int day, int hour, int minute) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%04d-%02d-%02d %02d:%02d:00",
                  std::clamp(year, 2000, 2099),
                  std::clamp(month, 1, 12),
                  std::clamp(day, 1, 31),
                  std::clamp(hour, 0, 23),
                  std::clamp(minute, 0, 59));
    run_async_command({"timedatectl", "set-time", buf},
                      std::string("Time updated to ") + buf,
                      "Failed to set time");
}

void SystemPrefsService::set_language(const std::string& locale_code) {
    if (locale_code.empty()) return;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        state_.language = locale_code;
    }
    run_async_command({"localectl", "set-locale", "LANG=" + locale_code},
                      "Language set to " + locale_code + " (re-login to apply)",
                      "Failed to set language");
}

void SystemPrefsService::set_region(const std::string& locale_code) {
    if (locale_code.empty()) return;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        state_.region = locale_code;
    }
    run_async_command({"localectl", "set-locale",
                       "LC_TIME=" + locale_code,
                       "LC_NUMERIC=" + locale_code,
                       "LC_MONETARY=" + locale_code,
                       "LC_MEASUREMENT=" + locale_code,
                       "LC_PAPER=" + locale_code},
                      "Region formats set to " + locale_code,
                      "Failed to set region");
}

} // namespace settings::services
