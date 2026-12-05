#include "settings/views/general_views.hpp"
#include "settings/vaxp_ui.hpp"
#include "nisaba/canvas/paint.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <pwd.h>
#include <set>
#include <sstream>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>

namespace settings {

namespace {

std::string run_capture_cmd(const std::string& cmd, int* out_code = nullptr) {
    FILE* pipe = popen(cmd.c_str(), "r");
    if (!pipe) {
        if (out_code) *out_code = -1;
        return {};
    }
    std::string result;
    char buf[512];
    while (std::fgets(buf, sizeof(buf), pipe)) {
        result += buf;
        if (result.size() > 256 * 1024) break;
    }
    int status = pclose(pipe);
    if (out_code) *out_code = status;
    return result;
}

std::string trim_str(std::string s) {
    while (!s.empty() && (s.back() == '\n' || s.back() == '\r' || s.back() == ' ' || s.back() == '\t')) s.pop_back();
    size_t i = 0;
    while (i < s.size() && (s[i] == ' ' || s[i] == '\t')) ++i;
    return s.substr(i);
}

bool command_exists(const char* bin) {
    std::string cmd = std::string("command -v ") + bin + " >/dev/null 2>&1";
    return std::system(cmd.c_str()) == 0;
}

bool list_contains_token(const std::string& semicolon_list, const std::string& token) {
    std::istringstream iss(semicolon_list);
    std::string part;
    while (std::getline(iss, part, ';')) {
        if (part == token) return true;
    }
    return false;
}

bool list_starts_with_token(const std::string& semicolon_list, const std::string& prefix) {
    std::istringstream iss(semicolon_list);
    std::string part;
    while (std::getline(iss, part, ';')) {
        if (part.starts_with(prefix)) return true;
    }
    return false;
}

std::string shell_escape_single(const std::string& s) {
    std::string out = "'";
    for (char c : s) {
        if (c == '\'') out += "'\\''";
        else out.push_back(c);
    }
    out += "'";
    return out;
}

const std::array<const char*, DefaultAppsView::kKindCount> kKindTitles = {
    "Web browser", "Email client", "Text editor", "Music player",
    "Video player", "Image viewer", "Terminal"
};

const std::array<const char*, DefaultAppsView::kKindCount> kKindQueryMimes = {
    "x-scheme-handler/http",
    "x-scheme-handler/mailto",
    "text/plain",
    "audio/mpeg",
    "video/mp4",
    "image/jpeg",
    "x-scheme-handler/terminal"
};

} // namespace

// =============================================================================
// 1. DefaultAppsView — 1:1 VAXP defaultappspage.cpp + Real XDG Backend
// =============================================================================

DefaultAppsView::DefaultAppsView() {
    scan_async();
}

void DefaultAppsView::scan_async() {
    if (loading_.exchange(true)) return;
    std::thread([this]() {
        std::vector<AppEntry> found[kKindCount];
        std::set<std::string> seen[kKindCount];

        std::vector<std::filesystem::path> dirs = {
            "/usr/share/applications",
            "/usr/local/share/applications"
        };
        if (const char* home = std::getenv("HOME")) {
            dirs.push_back(std::filesystem::path(home) / ".local/share/applications");
        }

        std::error_code ec;
        for (const auto& dir : dirs) {
            if (!std::filesystem::exists(dir, ec)) continue;
            for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
                if (!entry.is_regular_file(ec) || entry.path().extension() != ".desktop") continue;
                std::ifstream f(entry.path());
                if (!f.is_open()) continue;

                bool in_main = false;
                bool hidden = false;
                std::string name, cats, mimes;
                std::string line;
                while (std::getline(f, line)) {
                    std::string t = trim_str(line);
                    if (t.empty() || t[0] == '#') continue;
                    if (t[0] == '[') {
                        in_main = (t == "[Desktop Entry]");
                        continue;
                    }
                    if (!in_main) continue;
                    if (t.starts_with("NoDisplay=true") || t.starts_with("Hidden=true")) {
                        hidden = true;
                        break;
                    }
                    if (name.empty() && t.starts_with("Name=")) name = t.substr(5);
                    else if (t.starts_with("Categories=")) cats = t.substr(11);
                    else if (t.starts_with("MimeType=")) mimes = t.substr(9);
                }
                if (hidden || name.empty()) continue;

                std::string id = entry.path().filename().string();
                auto add = [&](int kind) {
                    if (seen[kind].insert(id).second) {
                        found[kind].push_back({id, name});
                    }
                };

                if (list_contains_token(cats, "WebBrowser") && list_contains_token(mimes, "x-scheme-handler/http")) add(0);
                if (list_contains_token(cats, "Email") && list_contains_token(mimes, "x-scheme-handler/mailto")) add(1);
                if (list_contains_token(cats, "TextEditor") && list_contains_token(mimes, "text/plain")) add(2);
                if (list_contains_token(cats, "AudioVideo") && list_starts_with_token(mimes, "audio/")) add(3);
                if (list_contains_token(cats, "AudioVideo") && list_starts_with_token(mimes, "video/")) add(4);
                if (list_contains_token(cats, "Viewer") && list_starts_with_token(mimes, "image/")) add(5);
                if (list_contains_token(cats, "TerminalEmulator")) add(6);
            }
        }

        int defs[kKindCount];
        for (int k = 0; k < kKindCount; ++k) {
            std::sort(found[k].begin(), found[k].end(), [](const AppEntry& a, const AppEntry& b) {
                return a.name < b.name;
            });
            defs[k] = found[k].empty() ? -1 : 0;

            std::string cur = trim_str(run_capture_cmd(std::string("xdg-mime query default ") + kKindQueryMimes[k] + " 2>/dev/null"));
            if (!cur.empty()) {
                for (size_t i = 0; i < found[k].size(); ++i) {
                    if (found[k][i].desktop_id == cur) {
                        defs[k] = static_cast<int>(i);
                        break;
                    }
                }
            }
        }

        {
            std::lock_guard<std::mutex> lock(data_mutex_);
            for (int k = 0; k < kKindCount; ++k) {
                apps_[k] = std::move(found[k]);
                defaults_[k] = defs[k];
            }
        }
        loading_.store(false);
    }).detach();
}

void DefaultAppsView::apply_default(int kind, int index) {
    if (kind < 0 || kind >= kKindCount) return;
    std::string desktop_id;
    {
        std::lock_guard<std::mutex> lock(data_mutex_);
        if (index < 0 || index >= static_cast<int>(apps_[kind].size())) return;
        defaults_[kind] = index;
        desktop_id = apps_[kind][index].desktop_id;
    }

    std::thread([kind, desktop_id]() {
        std::vector<const char*> mimes;
        switch (kind) {
            case 0: mimes = {"x-scheme-handler/http", "x-scheme-handler/https", "text/html"}; break;
            case 1: mimes = {"x-scheme-handler/mailto"}; break;
            case 2: mimes = {"text/plain"}; break;
            case 3: mimes = {"audio/mpeg", "audio/flac", "audio/ogg", "audio/x-wav"}; break;
            case 4: mimes = {"video/mp4", "video/x-matroska", "video/webm"}; break;
            case 5: mimes = {"image/jpeg", "image/png", "image/webp"}; break;
            case 6: mimes = {"x-scheme-handler/terminal"}; break;
        }
        std::string cmd = "xdg-mime default " + shell_escape_single(desktop_id);
        for (const char* m : mimes) {
            cmd += " ";
            cmd += m;
        }
        cmd += " >/dev/null 2>&1";
        int rc = std::system(cmd.c_str());
        (void)rc;
    }).detach();
}

void DefaultAppsView::render(nisaba::gpu::GpuCanvas& canvas, const nisaba::Rect& content_rect, const Palette& pal, const UnitScale& scale) {
    last_content_rect_ = content_rect;
    dropdown_item_rects_.clear();
    dropdown_menu_rect_ = {};

    std::vector<AppEntry> snap_apps[kKindCount];
    int snap_defs[kKindCount];
    {
        std::lock_guard<std::mutex> lock(data_mutex_);
        for (int k = 0; k < kKindCount; ++k) {
            snap_apps[k] = apps_[k];
            snap_defs[k] = defaults_[k];
        }
    }

    const float u = scale.u;
    auto col = vaxp::compute_column(content_rect, u);
    const float cx = col.x;
    const float avail_w = col.w;
    const float start_y = content_rect.top() + 12.0f * u;
    float cy = start_y - scroll_y_;

    const float row_h = 44.0f * u;
    const float card_h = static_cast<float>(kKindCount) * row_h;
    vaxp::draw_group_box(canvas, *nisaba::Rect::from_xywh(cx, cy, avail_w, card_h), pal, u);

    const float eff_mx = (open_kind_ < 0) ? mouse_x_ : -1000.0f;
    const float eff_my = (open_kind_ < 0) ? mouse_y_ : -1000.0f;

    for (int k = 0; k < kKindCount; ++k) {
        float ry = cy + static_cast<float>(k) * row_h;
        std::string val = loading_.load() ? "Loading..." : "None";
        if (!snap_apps[k].empty()) {
            int idx = std::clamp(snap_defs[k], 0, static_cast<int>(snap_apps[k].size()) - 1);
            val = snap_apps[k][idx].name;
        }
        trigger_rects_[k] = vaxp::draw_inline_dropdown_row(
            canvas, cx, avail_w, ry, row_h, kKindTitles[k], val,
            open_kind_ == k, eff_mx, eff_my, pal, u, k + 1 < kKindCount);
    }

    cy += card_h + 24.0f * u;
    const float total_h = (cy + scroll_y_) - start_y + 16.0f * u;
    max_scroll_ = std::max(0.0f, total_h - content_rect.height());
    scroll_y_ = std::clamp(scroll_y_, 0.0f, max_scroll_);
    vaxp::draw_scrollbar(canvas, content_rect, scroll_y_, max_scroll_, total_h, pal, u);

    if (open_kind_ >= 0 && open_kind_ < kKindCount && !snap_apps[open_kind_].empty()) {
        std::vector<std::string> items;
        for (const auto& app : snap_apps[open_kind_]) items.push_back(app.name);
        dropdown_menu_rect_ = vaxp::draw_dropdown_menu(
            canvas, trigger_rects_[open_kind_], content_rect, items, snap_defs[open_kind_],
            dropdown_scroll_, dropdown_max_scroll_, dropdown_item_rects_, mouse_x_, mouse_y_, pal, u);
    }
}

bool DefaultAppsView::handle_pointer_down(float x, float y) {
    if (last_content_rect_.width() > 0.0f && !rect_contains(last_content_rect_, x, y)) {
        open_kind_ = -1;
        return false;
    }

    if (open_kind_ >= 0) {
        for (const auto& [r, idx] : dropdown_item_rects_) {
            if (rect_contains(r, x, y)) {
                int k = open_kind_;
                open_kind_ = -1;
                apply_default(k, idx);
                return true;
            }
        }
        if (dropdown_menu_rect_.width() > 0.0f && rect_contains(dropdown_menu_rect_, x, y)) return true;

        for (int k = 0; k < kKindCount; ++k) {
            if (rect_contains(trigger_rects_[k], x, y)) {
                open_kind_ = (open_kind_ == k) ? -1 : k;
                dropdown_scroll_ = 0.0f;
                return true;
            }
        }
        open_kind_ = -1;
        return true;
    }

    for (int k = 0; k < kKindCount; ++k) {
        if (rect_contains(trigger_rects_[k], x, y)) {
            std::lock_guard<std::mutex> lock(data_mutex_);
            if (!apps_[k].empty()) {
                open_kind_ = k;
                dropdown_scroll_ = 0.0f;
            }
            return true;
        }
    }
    return false;
}

bool DefaultAppsView::handle_scroll(float x, float y, float dy) {
    if (last_content_rect_.width() > 0.0f && !rect_contains(last_content_rect_, x, y)) return false;
    if (open_kind_ >= 0) {
        if (dropdown_menu_rect_.width() > 0.0f && rect_contains(dropdown_menu_rect_, x, y)) {
            if (dropdown_max_scroll_ > 0.5f) {
                float step = (std::abs(dy) > 10.0f) ? (dy * 1.8f) : (dy * 28.0f);
                dropdown_scroll_ = std::clamp(dropdown_scroll_ - step, 0.0f, dropdown_max_scroll_);
            }
            return true;
        }
        open_kind_ = -1;
    }
    if (max_scroll_ <= 0.0f) return false;
    float step = (std::abs(dy) > 10.0f) ? (dy * 2.5f) : (dy * 36.0f);
    scroll_y_ = std::clamp(scroll_y_ - step, 0.0f, max_scroll_);
    return true;
}

// =============================================================================
// 2. SoftwareUpdateView — Live PackageKit (`pkcon`) Remote Check & Real Install
// =============================================================================

namespace {

std::string current_hhmm() {
    std::time_t now = std::time(nullptr);
    std::tm lt{};
    localtime_r(&now, &lt);
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%02d:%02d", lt.tm_hour, lt.tm_min);
    return std::string(buf);
}

std::string trim_line(std::string_view s) {
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.remove_prefix(1);
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.remove_suffix(1);
    return std::string(s);
}

// Parse a `pkcon -p get-updates` result row:
//   "Normal      \tfoo-1.2.3-1ubuntu1.amd64 (ubuntu-noble-updates)   Summary text"
// or
//   "Security    \tlibssl3t64-3.0.13-0ubuntu3.5.amd64 (noble-sec)    SSL shared library"
bool parse_pkcon_update_line(const std::string& raw,
                             std::string& out_name,
                             std::string& out_ver,
                             std::string& out_summary,
                             bool& out_sec) {
    std::string line = trim_line(raw);
    if (line.empty()) return false;
    if (line.starts_with("There are no updates") || line.starts_with("Results:") ||
        line.starts_with("Transaction:") || line.starts_with("Status:") ||
        line.starts_with("Percentage:") || line.starts_with("Fatal error:")) {
        return false;
    }

    // First token is severity (Normal, Security, Bugfix, Enhancement, Important, Low, etc.)
    size_t sp1 = line.find_first_of(" \t");
    if (sp1 == std::string::npos) return false;
    std::string sev = line.substr(0, sp1);
    out_sec = (sev == "Security" || sev == "Important" || sev == "Critical");

    std::string rest = trim_line(std::string_view(line).substr(sp1));
    if (rest.empty()) return false;

    // Next token is package-version.arch
    size_t sp2 = rest.find_first_of(" \t");
    std::string pkg_spec = (sp2 == std::string::npos) ? rest : rest.substr(0, sp2);
    std::string tail = (sp2 == std::string::npos) ? "" : trim_line(std::string_view(rest).substr(sp2));

    // Strip optional "(repo)" prefix from summary tail
    if (!tail.empty() && tail.front() == '(') {
        size_t close_p = tail.find(')');
        if (close_p != std::string::npos) {
            tail = trim_line(std::string_view(tail).substr(close_p + 1));
        }
    }
    out_summary = tail;

    // Strip trailing ".arch" (.amd64 / .all / .i386 / .arm64 / .noarch / .x86_64)
    size_t last_dot = pkg_spec.rfind('.');
    if (last_dot != std::string::npos) {
        std::string arch = pkg_spec.substr(last_dot + 1);
        if (arch == "amd64" || arch == "all" || arch == "i386" || arch == "arm64" ||
            arch == "x86_64" || arch == "noarch" || arch == "any") {
            pkg_spec = pkg_spec.substr(0, last_dot);
        }
    }

    // Split name-version at the first '-' followed by a digit (standard Debian/RPM/PK nevra split)
    size_t split_dash = std::string::npos;
    for (size_t i = 1; i + 1 < pkg_spec.size(); ++i) {
        if (pkg_spec[i] == '-' && std::isdigit(static_cast<unsigned char>(pkg_spec[i + 1]))) {
            split_dash = i;
            break;
        }
    }
    if (split_dash != std::string::npos) {
        out_name = pkg_spec.substr(0, split_dash);
        out_ver = pkg_spec.substr(split_dash + 1);
    } else {
        out_name = pkg_spec;
        out_ver.clear();
    }
    return !out_name.empty();
}

} // namespace

SoftwareUpdateView::SoftwareUpdateView() {
    // Fast initial cached check on startup; clicking "Check" forces live remote refresh
    check_updates_async(false);
}

void SoftwareUpdateView::update(float dt) {
    const bool busy = checking_.load() || installing_.load();
    if (busy) {
        spin_phase_ += dt * 4.0f;
        if (spin_phase_ > 6.2831853f) spin_phase_ -= 6.2831853f;

        int raw = progress_pct_.load();
        float target = (raw >= 0) ? (std::clamp(raw, 0, 100) / 100.0f) : 0.0f;
        if (raw >= 0) {
            smooth_progress_ += (target - smooth_progress_) * std::min(1.0f, dt * 10.0f);
        }
    } else {
        smooth_progress_ = 0.0f;
    }
}

void SoftwareUpdateView::check_updates_async(bool refresh_remote) {
    if (checking_.load() || installing_.load()) return;
    if (checking_.exchange(true)) return;
    progress_pct_.store(-1);

    {
        std::lock_guard<std::mutex> lock(data_mutex_);
        error_text_.clear();
        detail_text_ = refresh_remote
            ? "Connecting to repositories…"
            : "Checking local package cache…";
    }

    std::thread([this, refresh_remote]() {
        std::vector<UpdatePkg> pkgs;
        std::string mgr = "PackageKit";
        std::string err_msg;

        auto stream_pkcon = [&](const std::string& cmd, bool collect_results, int& out_rc) {
            FILE* pipe = popen(cmd.c_str(), "r");
            if (!pipe) {
                out_rc = -1;
                return;
            }
            char buf[1024];
            bool in_results = false;
            while (std::fgets(buf, sizeof(buf), pipe)) {
                std::string line = trim_line(buf);
                if (line.empty()) continue;

                if (line.starts_with("Status:")) {
                    std::string st = trim_line(std::string_view(line).substr(7));
                    if (!st.empty() && st != "Finished") {
                        std::lock_guard<std::mutex> lock(data_mutex_);
                        detail_text_ = st + "…";
                    }
                } else if (line.starts_with("Percentage:")) {
                    std::string ps = trim_line(std::string_view(line).substr(11));
                    try {
                        int pct = std::stoi(ps);
                        if (pct >= 0 && pct <= 100) progress_pct_.store(pct);
                    } catch (...) {}
                } else if (line.starts_with("Fatal error:")) {
                    err_msg = trim_line(std::string_view(line).substr(12));
                } else if (line == "Results:") {
                    in_results = true;
                } else if (collect_results && in_results) {
                    UpdatePkg pkg;
                    if (parse_pkcon_update_line(line, pkg.name, pkg.version, pkg.summary, pkg.is_security)) {
                        pkgs.push_back(std::move(pkg));
                    }
                }
            }
            out_rc = pclose(pipe);
        };

        if (command_exists("pkcon")) {
            mgr = "PackageKit";
            int rc = 0;
            if (refresh_remote) {
                stream_pkcon("pkcon --noninteractive -p refresh force 2>&1", false, rc);
                progress_pct_.store(-1);
            }
            int qrc = 0;
            stream_pkcon("pkcon --noninteractive -p get-updates 2>&1", true, qrc);
            // pkcon returns exit code 5 when there are no updates (not an error)
            if (qrc == 0 || (WIFEXITED(qrc) && WEXITSTATUS(qrc) == 5)) {
                err_msg.clear();
            }
        } else if (command_exists("apt")) {
            mgr = "APT";
            if (refresh_remote) {
                int urc = std::system("pkexec apt-get update -qq >/dev/null 2>&1");
                (void)urc;
            }
            std::string out = run_capture_cmd("apt list --upgradable 2>/dev/null");
            std::istringstream iss(out);
            std::string line;
            while (std::getline(iss, line)) {
                if (line.starts_with("Listing") || line.find('/') == std::string::npos) continue;
                std::string name = line.substr(0, line.find('/'));
                std::istringstream ls(line.substr(line.find(' ') + 1));
                std::string ver;
                ls >> ver;
                pkgs.push_back({name, ver, "", false});
            }
        }

        // Security updates first, then alphabetical
        std::sort(pkgs.begin(), pkgs.end(), [](const UpdatePkg& a, const UpdatePkg& b) {
            if (a.is_security != b.is_security) return a.is_security > b.is_security;
            return a.name < b.name;
        });

        {
            std::lock_guard<std::mutex> lock(data_mutex_);
            backend_name_ = mgr;
            packages_ = std::move(pkgs);
            error_text_ = err_msg;
            std::string ts = current_hhmm();
            if (!err_msg.empty()) {
                detail_text_ = "Check failed via " + mgr + " at " + ts;
            } else if (packages_.empty()) {
                detail_text_ = "Last checked at " + ts + " via " + mgr;
            } else {
                detail_text_ = "Checked at " + ts + " via " + mgr + " — ready to install";
            }
        }
        progress_pct_.store(-1);
        has_checked_.store(true);
        checking_.store(false);
    }).detach();
}

void SoftwareUpdateView::install_updates_async() {
    if (checking_.load() || installing_.load()) return;
    if (installing_.exchange(true)) return;
    progress_pct_.store(-1);

    {
        std::lock_guard<std::mutex> lock(data_mutex_);
        error_text_.clear();
        detail_text_ = "Waiting for Polkit authentication…";
    }

    std::thread([this]() {
        std::string err_msg;
        bool ok = false;

        // Uses pkexec so polkitd invokes the session's native Polkit AUTH agent,
        // then runs pkcon -p update -y as root to stream live progress without extra prompts.
        if (command_exists("pkcon") && command_exists("pkexec")) {
            FILE* pipe = popen("pkexec pkcon -p update -y 2>&1", "r");
            if (pipe) {
                char buf[1024];
                while (std::fgets(buf, sizeof(buf), pipe)) {
                    std::string line = trim_line(buf);
                    if (line.empty()) continue;
                    if (line.starts_with("Status:")) {
                        std::string st = trim_line(std::string_view(line).substr(7));
                        if (!st.empty()) {
                            std::lock_guard<std::mutex> lock(data_mutex_);
                            detail_text_ = st + "…";
                        }
                    } else if (line.starts_with("Percentage:")) {
                        std::string ps = trim_line(std::string_view(line).substr(11));
                        try {
                            int pct = std::stoi(ps);
                            if (pct >= 0 && pct <= 100) progress_pct_.store(pct);
                        } catch (...) {}
                    } else if (line.starts_with("Fatal error:")) {
                        err_msg = trim_line(std::string_view(line).substr(12));
                    } else if (line.find("Error executing command as another user") != std::string::npos ||
                               line.find("dismissed") != std::string::npos ||
                               line.find("Not authorized") != std::string::npos) {
                        err_msg = "Authentication was cancelled or denied.";
                    }
                }
                int rc = pclose(pipe);
                int code = WIFEXITED(rc) ? WEXITSTATUS(rc) : -1;
                ok = (code == 0 || code == 5);
                if (!ok && err_msg.empty()) {
                    err_msg = (code == 126 || code == 127)
                        ? "Authentication was cancelled or denied."
                        : ("Update failed (exit code " + std::to_string(code) + ").");
                }
            } else {
                err_msg = "Failed to launch Polkit updater.";
            }
        } else if (command_exists("apt-get") && command_exists("pkexec")) {
            int rc = std::system("pkexec env DEBIAN_FRONTEND=noninteractive apt-get upgrade -y >/dev/null 2>&1");
            ok = (rc == 0);
            if (!ok) err_msg = "Authentication cancelled or upgrade failed.";
        }

        progress_pct_.store(-1);
        installing_.store(false);

        if (ok) {
            check_updates_async(false);
        } else {
            std::lock_guard<std::mutex> lock(data_mutex_);
            error_text_ = err_msg;
            detail_text_ = "Update did not complete";
        }
    }).detach();
}

void SoftwareUpdateView::render(nisaba::gpu::GpuCanvas& canvas, const nisaba::Rect& content_rect, const Palette& pal, const UnitScale& scale) {
    last_content_rect_ = content_rect;
    rect_install_btn_ = {};

    std::vector<UpdatePkg> snap_pkgs;
    std::string detail;
    std::string err_txt;
    {
        std::lock_guard<std::mutex> lock(data_mutex_);
        snap_pkgs = packages_;
        detail = detail_text_;
        err_txt = error_text_;
    }

    const bool is_checking = checking_.load();
    const bool is_installing = installing_.load();
    const bool busy = is_checking || is_installing;
    const int raw_pct = progress_pct_.load();

    const float u = scale.u;
    auto col = vaxp::compute_column(content_rect, u);
    const float cx = col.x;
    const float avail_w = col.w;
    const float start_y = content_rect.top() + 12.0f * u;
    float cy = start_y - scroll_y_;

    // Card 1: StatusRow (`softwareupdatepage.cpp` two-line row + live progress bar + Check / Update Now)
    {
        const float extra_h = (busy ? 18.0f : 0.0f) * u + (!err_txt.empty() ? 20.0f * u : 0.0f);
        const float card_h = 66.0f * u + extra_h;
        vaxp::draw_group_box(canvas, *nisaba::Rect::from_xywh(cx, cy, avail_w, card_h), pal, u);

        std::string status_title;
        if (is_installing) {
            status_title = (raw_pct >= 0)
                ? ("Installing updates… " + std::to_string(raw_pct) + "%")
                : "Installing updates…";
        } else if (is_checking) {
            status_title = (raw_pct >= 0)
                ? ("Checking for updates… " + std::to_string(raw_pct) + "%")
                : "Checking for updates…";
        } else if (snap_pkgs.empty()) {
            status_title = "Your system is up to date";
        } else {
            status_title = std::to_string(snap_pkgs.size()) +
                           (snap_pkgs.size() == 1 ? " update available" : " updates available");
        }

        canvas.draw_text(cx + 16.0f * u, cy + 27.0f * u, status_title, nisaba::Paint(pal.ink), 13.8f * u, "sans");
        canvas.draw_text(cx + 16.0f * u, cy + 46.0f * u, detail, nisaba::Paint(pal.faint), 11.6f * u, "sans");

        const float bh = 30.0f * u;
        const float btn_y = cy + 18.0f * u;
        float right_x = cx + avail_w - 16.0f * u;

        if (!busy && !snap_pkgs.empty()) {
            const float iw = 104.0f * u;
            rect_install_btn_ = *nisaba::Rect::from_xywh(right_x - iw, btn_y, iw, bh);
            vaxp::draw_button(canvas, rect_install_btn_, "Update Now",
                               rect_contains(rect_install_btn_, mouse_x_, mouse_y_), true, pal, u);
            right_x = rect_install_btn_.left() - 8.0f * u;
        }

        const float bw = 88.0f * u;
        rect_check_btn_ = *nisaba::Rect::from_xywh(right_x - bw, btn_y, bw, bh);
        bool hov = !busy && rect_contains(rect_check_btn_, mouse_x_, mouse_y_);
        vaxp::draw_button(canvas, rect_check_btn_,
                           is_installing ? "Installing" : (is_checking ? "Checking" : "Check"),
                           hov, false, pal, u);

        float sub_y = cy + 62.0f * u;
        if (busy) {
            const float px = cx + 16.0f * u;
            const float pw = avail_w - 32.0f * u;
            const float ph = 4.0f * u;
            canvas.fill_round_rect(*nisaba::Rect::from_xywh(px, sub_y, pw, ph),
                                   ph * 0.5f, ph * 0.5f, nisaba::Paint(vaxp::slider_track(pal)));
            if (raw_pct >= 0) {
                float fw = std::max(ph, pw * std::clamp(smooth_progress_, 0.0f, 1.0f));
                canvas.fill_round_rect(*nisaba::Rect::from_xywh(px, sub_y, fw, ph),
                                       ph * 0.5f, ph * 0.5f, nisaba::Paint(pal.mint));
            } else {
                // Smooth indeterminate gliding bar
                float seg_w = pw * 0.28f;
                float phase = 0.5f - 0.5f * std::cos(spin_phase_ * 0.7f);
                float sx = px + (pw - seg_w) * phase;
                canvas.fill_round_rect(*nisaba::Rect::from_xywh(sx, sub_y, seg_w, ph),
                                       ph * 0.5f, ph * 0.5f, nisaba::Paint(pal.mint));
            }
            sub_y += 16.0f * u;
        }

        if (!err_txt.empty()) {
            std::string shown_err = err_txt.size() > 74 ? (err_txt.substr(0, 72) + "…") : err_txt;
            canvas.draw_text(cx + 16.0f * u, sub_y + 4.0f * u, shown_err, nisaba::Paint(pal.alert), 11.4f * u, "sans");
        }

        cy += card_h + 24.0f * u;
    }

    // Card 2: Available Packages List (real packages from PackageKit / APT)
    if (!snap_pkgs.empty()) {
        cy += vaxp::draw_section_header(canvas, cx, cy, "Available Updates", pal, u);
        const float row_h = 52.0f * u;
        const size_t n = std::min<size_t>(snap_pkgs.size(), 80);
        const float list_h = static_cast<float>(n) * row_h;
        vaxp::draw_group_box(canvas, *nisaba::Rect::from_xywh(cx, cy, avail_w, list_h), pal, u);

        for (size_t i = 0; i < n; ++i) {
            const auto& pkg = snap_pkgs[i];
            float ry = cy + static_cast<float>(i) * row_h;
            if (ry + row_h < content_rect.top() - 40.0f || ry > content_rect.bottom() + 40.0f) continue;

            canvas.draw_text(cx + 16.0f * u, ry + 22.0f * u, pkg.name, nisaba::Paint(pal.ink), 13.0f * u, "sans");

            if (pkg.is_security) {
                float bx = cx + 16.0f * u + static_cast<float>(pkg.name.size()) * 7.2f * u + 8.0f * u;
                auto badge_r = *nisaba::Rect::from_xywh(bx, ry + 10.0f * u, 58.0f * u, 16.0f * u);
                auto ac = pal.alert.to_color_u8();
                canvas.fill_round_rect(badge_r, 8.0f * u, 8.0f * u,
                                       nisaba::Paint(nisaba::Color::from_rgba8(ac.r, ac.g, ac.b, 36)));
                canvas.draw_text(bx + 8.0f * u, ry + 21.0f * u, "Security", nisaba::Paint(pal.alert), 10.2f * u, "sans");
            }

            if (!pkg.summary.empty()) {
                std::string sum = pkg.summary.size() > 54 ? (pkg.summary.substr(0, 52) + "…") : pkg.summary;
                canvas.draw_text(cx + 16.0f * u, ry + 39.5f * u, sum, nisaba::Paint(pal.faint), 11.2f * u, "sans");
            }

            if (!pkg.version.empty()) {
                std::string v = pkg.version.size() > 26 ? (pkg.version.substr(0, 24) + "…") : pkg.version;
                float vw = static_cast<float>(v.size()) * 6.2f * u;
                canvas.draw_text(cx + avail_w - 16.0f * u - vw, ry + row_h * 0.5f + 4.5f * u,
                                 v, nisaba::Paint(pal.faint), 11.8f * u, "sans");
            }

            if (i + 1 < n) vaxp::draw_row_divider(canvas, cx, avail_w, ry + row_h, pal, u);
        }
        cy += list_h + 24.0f * u;
    }

    const float total_h = (cy + scroll_y_) - start_y + 16.0f * u;
    max_scroll_ = std::max(0.0f, total_h - content_rect.height());
    scroll_y_ = std::clamp(scroll_y_, 0.0f, max_scroll_);
    vaxp::draw_scrollbar(canvas, content_rect, scroll_y_, max_scroll_, total_h, pal, u);
}

bool SoftwareUpdateView::handle_pointer_down(float x, float y) {
    if (last_content_rect_.width() > 0.0f && !rect_contains(last_content_rect_, x, y)) return false;
    if (checking_.load() || installing_.load()) return false;
    if (rect_install_btn_.width() > 0.0f && rect_contains(rect_install_btn_, x, y)) {
        install_updates_async();
        return true;
    }
    if (rect_contains(rect_check_btn_, x, y)) {
        check_updates_async(true);
        return true;
    }
    return false;
}

bool SoftwareUpdateView::handle_scroll(float x, float y, float dy) {
    if (last_content_rect_.width() > 0.0f && !rect_contains(last_content_rect_, x, y)) return false;
    if (max_scroll_ <= 0.0f) return false;
    float step = (std::abs(dy) > 10.0f) ? (dy * 2.5f) : (dy * 36.0f);
    scroll_y_ = std::clamp(scroll_y_ - step, 0.0f, max_scroll_);
    return true;
}

} // namespace settings
