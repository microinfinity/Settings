#include "settings/services/output_manager_service.hpp"
#include <iostream>
#include <algorithm>
#include <cstring>
#include <unistd.h>
#include <poll.h>
#include <fcntl.h>
#include <set>

namespace settings::services {

// ── Static Listener Callbacks ────────────────────────────────────

const struct wl_registry_listener OutputManagerService::s_registry_listener = {
    .global = [](void* data, struct wl_registry* reg, uint32_t name, const char* iface, uint32_t ver) {
        static_cast<OutputManagerService*>(data)->handle_global(reg, name, iface, ver);
    },
    .global_remove = [](void* /*data*/, struct wl_registry* /*reg*/, uint32_t /*name*/) {}
};

const struct zwlr_output_manager_v1_listener OutputManagerService::s_manager_listener = {
    .head = [](void* data, struct zwlr_output_manager_v1* /*mgr*/, struct zwlr_output_head_v1* head) {
        static_cast<OutputManagerService*>(data)->handle_head(head);
    },
    .done = [](void* data, struct zwlr_output_manager_v1* /*mgr*/, uint32_t serial) {
        static_cast<OutputManagerService*>(data)->handle_done(serial);
    },
    .finished = [](void* /*data*/, struct zwlr_output_manager_v1* /*mgr*/) {}
};

const struct zwlr_output_head_v1_listener OutputManagerService::s_head_listener = {
    .name = [](void* data, struct zwlr_output_head_v1* head, const char* name) {
        static_cast<OutputManagerService*>(data)->on_head_name(head, name);
    },
    .description = [](void* data, struct zwlr_output_head_v1* head, const char* desc) {
        static_cast<OutputManagerService*>(data)->on_head_description(head, desc);
    },
    .physical_size = [](void* data, struct zwlr_output_head_v1* head, int32_t w, int32_t h) {
        static_cast<OutputManagerService*>(data)->on_head_physical_size(head, w, h);
    },
    .mode = [](void* data, struct zwlr_output_head_v1* head, struct zwlr_output_mode_v1* mode) {
        static_cast<OutputManagerService*>(data)->on_head_mode(head, mode);
    },
    .enabled = [](void* data, struct zwlr_output_head_v1* head, int32_t enabled) {
        static_cast<OutputManagerService*>(data)->on_head_enabled(head, enabled);
    },
    .current_mode = [](void* data, struct zwlr_output_head_v1* head, struct zwlr_output_mode_v1* mode) {
        static_cast<OutputManagerService*>(data)->on_head_current_mode(head, mode);
    },
    .position = [](void* data, struct zwlr_output_head_v1* head, int32_t x, int32_t y) {
        static_cast<OutputManagerService*>(data)->on_head_position(head, x, y);
    },
    .transform = [](void* data, struct zwlr_output_head_v1* head, int32_t transform) {
        static_cast<OutputManagerService*>(data)->on_head_transform(head, transform);
    },
    .scale = [](void* data, struct zwlr_output_head_v1* head, wl_fixed_t scale) {
        static_cast<OutputManagerService*>(data)->on_head_scale(head, scale);
    },
    .finished = [](void* data, struct zwlr_output_head_v1* head) {
        static_cast<OutputManagerService*>(data)->on_head_finished(head);
    },
    .make = [](void* data, struct zwlr_output_head_v1* head, const char* make) {
        static_cast<OutputManagerService*>(data)->on_head_make(head, make);
    },
    .model = [](void* data, struct zwlr_output_head_v1* head, const char* model) {
        static_cast<OutputManagerService*>(data)->on_head_model(head, model);
    },
    .serial_number = [](void* data, struct zwlr_output_head_v1* head, const char* serial) {
        static_cast<OutputManagerService*>(data)->on_head_serial_number(head, serial);
    },
    .adaptive_sync = [](void* data, struct zwlr_output_head_v1* head, uint32_t state) {
        static_cast<OutputManagerService*>(data)->on_head_adaptive_sync(head, state);
    }
};

const struct zwlr_output_mode_v1_listener OutputManagerService::s_mode_listener = {
    .size = [](void* data, struct zwlr_output_mode_v1* mode, int32_t w, int32_t h) {
        static_cast<OutputManagerService*>(data)->on_mode_size(mode, w, h);
    },
    .refresh = [](void* data, struct zwlr_output_mode_v1* mode, int32_t refresh) {
        static_cast<OutputManagerService*>(data)->on_mode_refresh(mode, refresh);
    },
    .preferred = [](void* data, struct zwlr_output_mode_v1* mode) {
        static_cast<OutputManagerService*>(data)->on_mode_preferred(mode);
    },
    .finished = [](void* data, struct zwlr_output_mode_v1* mode) {
        static_cast<OutputManagerService*>(data)->on_mode_finished(mode);
    }
};

const struct zwlr_output_configuration_v1_listener OutputManagerService::s_config_listener = {
    .succeeded = [](void* /*data*/, struct zwlr_output_configuration_v1* config) {
        std::cout << "[+] [OutputManager] Output configuration succeeded.\n";
        zwlr_output_configuration_v1_destroy(config);
    },
    .failed = [](void* /*data*/, struct zwlr_output_configuration_v1* config) {
        std::cerr << "[-] [OutputManager] Output configuration failed.\n";
        zwlr_output_configuration_v1_destroy(config);
    },
    .cancelled = [](void* /*data*/, struct zwlr_output_configuration_v1* config) {
        std::cerr << "[*] [OutputManager] Output configuration cancelled due to outdated serial.\n";
        zwlr_output_configuration_v1_destroy(config);
    }
};

// ── Lifecycle ────────────────────────────────────────────────────

OutputManagerService::OutputManagerService() = default;

OutputManagerService::~OutputManagerService() {
    shutdown();
}

bool OutputManagerService::init() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (running_) return true;

    display_ = wl_display_connect(nullptr);
    if (!display_) {
        std::cerr << "[-] [OutputManager] Failed to connect to Wayland display.\n";
        return false;
    }

    if (pipe(stop_pipe_) != 0) {
        stop_pipe_[0] = stop_pipe_[1] = -1;
    }

    registry_ = wl_display_get_registry(display_);
    wl_registry_add_listener(registry_, &s_registry_listener, this);

    // Initial roundtrips to discover globals and initial head configurations
    wl_display_roundtrip(display_);
    if (manager_) {
        wl_display_roundtrip(display_);
    }

    running_ = true;
    worker_thread_ = std::thread(&OutputManagerService::worker_loop, this);

    std::cout << "[+] [OutputManager] Initialized on Wayland display. Supported: "
              << (supported_ ? "YES" : "NO") << ", Heads: " << heads_.size() << "\n";
    return true;
}

void OutputManagerService::shutdown() {
    if (!running_) return;
    running_ = false;

    if (stop_pipe_[1] >= 0) {
        char b = 1;
        ssize_t ret = write(stop_pipe_[1], &b, 1);
        (void)ret;
    }

    if (worker_thread_.joinable()) {
        worker_thread_.join();
    }

    if (stop_pipe_[0] >= 0) close(stop_pipe_[0]);
    if (stop_pipe_[1] >= 0) close(stop_pipe_[1]);
    stop_pipe_[0] = stop_pipe_[1] = -1;

    std::lock_guard<std::mutex> lock(mutex_);
    heads_.clear();

    if (manager_) {
        zwlr_output_manager_v1_destroy(manager_);
        manager_ = nullptr;
    }
    if (registry_) {
        wl_registry_destroy(registry_);
        registry_ = nullptr;
    }
    if (display_) {
        wl_display_disconnect(display_);
        display_ = nullptr;
    }
}

bool OutputManagerService::is_supported() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return supported_;
}

void OutputManagerService::update() {
    if (dirty_.exchange(false)) {
        std::function<void()> cb;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            cb = on_changed_cb_;
        }
        if (cb) cb();
    }
}

// ── Wayland Event Thread Loop ───────────────────────────────────

void OutputManagerService::worker_loop() {
    int wl_fd = wl_display_get_fd(display_);
    struct pollfd fds[2];
    fds[0].fd = wl_fd;
    fds[0].events = POLLIN;
    fds[1].fd = stop_pipe_[0];
    fds[1].events = POLLIN;

    while (running_) {
        while (wl_display_prepare_read(display_) != 0) {
            std::lock_guard<std::mutex> lock(mutex_);
            wl_display_dispatch_pending(display_);
        }
        wl_display_flush(display_);

        int ret = poll(fds, 2, -1);
        if (ret > 0) {
            if (fds[1].revents & POLLIN) {
                wl_display_cancel_read(display_);
                break;
            }
            if (fds[0].revents & POLLIN) {
                wl_display_read_events(display_);
                {
                    std::lock_guard<std::mutex> lock(mutex_);
                    wl_display_dispatch_pending(display_);
                }
            } else {
                wl_display_cancel_read(display_);
            }
        } else {
            wl_display_cancel_read(display_);
        }
    }
}

// ── Internal Protocol Handlers ───────────────────────────────────

void OutputManagerService::handle_global(struct wl_registry* registry, uint32_t name, const char* interface, uint32_t version) {
    if (std::strcmp(interface, zwlr_output_manager_v1_interface.name) == 0) {
        manager_version_ = std::min(version, 4u);
        manager_ = static_cast<struct zwlr_output_manager_v1*>(
            wl_registry_bind(registry, name, &zwlr_output_manager_v1_interface, manager_version_));
        zwlr_output_manager_v1_add_listener(manager_, &s_manager_listener, this);
        supported_ = true;
    }
}

void OutputManagerService::handle_head(struct zwlr_output_head_v1* head) {
    DisplayHeadInfo info;
    info.proxy = head;
    heads_.push_back(std::move(info));
    zwlr_output_head_v1_add_listener(head, &s_head_listener, this);
}

void OutputManagerService::handle_done(uint32_t serial) {
    current_serial_ = serial;

    // Sort modes for all heads: descending resolution, then descending refresh rate
    for (auto& h : heads_) {
        std::sort(h.modes.begin(), h.modes.end(), [](const DisplayModeInfo& a, const DisplayModeInfo& b) {
            int64_t pa = static_cast<int64_t>(a.width) * a.height;
            int64_t pb = static_cast<int64_t>(b.width) * b.height;
            if (pa != pb) return pa > pb;
            return a.refresh_mHz > b.refresh_mHz;
        });
    }

    dirty_ = true;
}

DisplayHeadInfo* OutputManagerService::find_head_locked(struct zwlr_output_head_v1* head) {
    for (auto& h : heads_) {
        if (h.proxy == head) return &h;
    }
    return nullptr;
}

DisplayHeadInfo* OutputManagerService::find_head_by_name_locked(const std::string& name) {
    for (auto& h : heads_) {
        if (h.name == name) return &h;
    }
    return nullptr;
}

void OutputManagerService::on_head_name(struct zwlr_output_head_v1* head, const char* name) {
    if (auto* h = find_head_locked(head)) {
        h->name = name ? name : "";
    }
}

void OutputManagerService::on_head_description(struct zwlr_output_head_v1* head, const char* description) {
    if (auto* h = find_head_locked(head)) {
        h->description = description ? description : "";
    }
}

void OutputManagerService::on_head_physical_size(struct zwlr_output_head_v1* head, int32_t width, int32_t height) {
    if (auto* h = find_head_locked(head)) {
        h->phys_width_mm = width;
        h->phys_height_mm = height;
    }
}

void OutputManagerService::on_head_mode(struct zwlr_output_head_v1* head, struct zwlr_output_mode_v1* mode) {
    if (auto* h = find_head_locked(head)) {
        DisplayModeInfo minfo;
        minfo.proxy = mode;
        h->modes.push_back(minfo);
        zwlr_output_mode_v1_add_listener(mode, &s_mode_listener, this);
    }
}

void OutputManagerService::on_head_enabled(struct zwlr_output_head_v1* head, int32_t enabled) {
    if (auto* h = find_head_locked(head)) {
        h->enabled = (enabled != 0);
    }
}

void OutputManagerService::on_head_current_mode(struct zwlr_output_head_v1* head, struct zwlr_output_mode_v1* mode) {
    if (auto* h = find_head_locked(head)) {
        h->current_mode_proxy = mode;
    }
}

void OutputManagerService::on_head_position(struct zwlr_output_head_v1* head, int32_t x, int32_t y) {
    if (auto* h = find_head_locked(head)) {
        h->x = x;
        h->y = y;
    }
}

void OutputManagerService::on_head_transform(struct zwlr_output_head_v1* head, int32_t transform) {
    if (auto* h = find_head_locked(head)) {
        h->transform = static_cast<DisplayTransform>(transform);
    }
}

void OutputManagerService::on_head_scale(struct zwlr_output_head_v1* head, wl_fixed_t scale) {
    if (auto* h = find_head_locked(head)) {
        h->scale = wl_fixed_to_double(scale);
    }
}

void OutputManagerService::on_head_finished(struct zwlr_output_head_v1* head) {
    heads_.erase(std::remove_if(heads_.begin(), heads_.end(),
                                [head](const DisplayHeadInfo& h) { return h.proxy == head; }),
                 heads_.end());
    dirty_ = true;
}

void OutputManagerService::on_head_make(struct zwlr_output_head_v1* head, const char* make) {
    if (auto* h = find_head_locked(head)) {
        h->make = make ? make : "";
    }
}

void OutputManagerService::on_head_model(struct zwlr_output_head_v1* head, const char* model) {
    if (auto* h = find_head_locked(head)) {
        h->model = model ? model : "";
    }
}

void OutputManagerService::on_head_serial_number(struct zwlr_output_head_v1* head, const char* serial) {
    if (auto* h = find_head_locked(head)) {
        h->serial_number = serial ? serial : "";
    }
}

void OutputManagerService::on_head_adaptive_sync(struct zwlr_output_head_v1* head, uint32_t state) {
    if (auto* h = find_head_locked(head)) {
        h->adaptive_sync = (state != 0);
    }
}

void OutputManagerService::on_mode_size(struct zwlr_output_mode_v1* mode, int32_t width, int32_t height) {
    for (auto& h : heads_) {
        for (auto& m : h.modes) {
            if (m.proxy == mode) {
                m.width = width;
                m.height = height;
                return;
            }
        }
    }
}

void OutputManagerService::on_mode_refresh(struct zwlr_output_mode_v1* mode, int32_t refresh) {
    for (auto& h : heads_) {
        for (auto& m : h.modes) {
            if (m.proxy == mode) {
                m.refresh_mHz = refresh;
                return;
            }
        }
    }
}

void OutputManagerService::on_mode_preferred(struct zwlr_output_mode_v1* mode) {
    for (auto& h : heads_) {
        for (auto& m : h.modes) {
            if (m.proxy == mode) {
                m.is_preferred = true;
                return;
            }
        }
    }
}

void OutputManagerService::on_mode_finished(struct zwlr_output_mode_v1* mode) {
    for (auto& h : heads_) {
        h.modes.erase(std::remove_if(h.modes.begin(), h.modes.end(),
                                     [mode](const DisplayModeInfo& m) { return m.proxy == mode; }),
                      h.modes.end());
    }
}

// ── Public Accessors ─────────────────────────────────────────────

std::vector<DisplayHeadInfo> OutputManagerService::get_heads() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return heads_;
}

std::optional<DisplayHeadInfo> OutputManagerService::get_head(const std::string& name) const {
    std::lock_guard<std::mutex> lock(mutex_);
    for (const auto& h : heads_) {
        if (h.name == name) return h;
    }
    return std::nullopt;
}

std::optional<DisplayHeadInfo> OutputManagerService::get_primary_head() const {
    std::lock_guard<std::mutex> lock(mutex_);
    for (const auto& h : heads_) {
        if (h.enabled) return h;
    }
    if (!heads_.empty()) return heads_.front();
    return std::nullopt;
}

std::vector<std::pair<int32_t, int32_t>> OutputManagerService::get_available_resolutions(const std::string& head_name) const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<std::pair<int32_t, int32_t>> res;

    for (const auto& h : heads_) {
        if (h.name == head_name || head_name.empty()) {
            std::set<std::pair<int32_t, int32_t>> seen;
            for (const auto& m : h.modes) {
                if (m.width > 0 && m.height > 0 && seen.insert({m.width, m.height}).second) {
                    res.push_back({m.width, m.height});
                }
            }
            break;
        }
    }

    std::sort(res.begin(), res.end(), [](const auto& a, const auto& b) {
        int64_t pa = static_cast<int64_t>(a.first) * a.second;
        int64_t pb = static_cast<int64_t>(b.first) * b.second;
        if (pa != pb) return pa > pb;
        return a.first > b.first;
    });

    return res;
}

std::vector<int32_t> OutputManagerService::get_refresh_rates_for_resolution(const std::string& head_name, int32_t width, int32_t height) const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<int32_t> rates;

    for (const auto& h : heads_) {
        if (h.name == head_name || head_name.empty()) {
            for (const auto& m : h.modes) {
                if (m.width == width && m.height == height) {
                    // Check if already present within 50 mHz (0.05 Hz)
                    bool duplicate = false;
                    for (int32_t r : rates) {
                        if (std::abs(r - m.refresh_mHz) < 50) {
                            duplicate = true;
                            break;
                        }
                    }
                    if (!duplicate) {
                        rates.push_back(m.refresh_mHz);
                    }
                }
            }
            break;
        }
    }

    std::sort(rates.begin(), rates.end(), std::greater<int32_t>());
    return rates;
}

// ── Control Operations ───────────────────────────────────────────

bool OutputManagerService::apply_mode(const std::string& head_name, int32_t width, int32_t height, int32_t refresh_mHz) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto* h = find_head_by_name_locked(head_name);
    if (!h) return false;
    return apply_configuration(head_name, width, height, refresh_mHz, h->scale, h->transform);
}

bool OutputManagerService::apply_scale(const std::string& head_name, double scale) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto* h = find_head_by_name_locked(head_name);
    if (!h) return false;
    const auto* cur_mode = h->current_mode();
    int32_t w = cur_mode ? cur_mode->width : 1920;
    int32_t ht = cur_mode ? cur_mode->height : 1080;
    int32_t ref = cur_mode ? cur_mode->refresh_mHz : 60000;
    return apply_configuration(head_name, w, ht, ref, scale, h->transform);
}

bool OutputManagerService::apply_transform(const std::string& head_name, DisplayTransform transform) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto* h = find_head_by_name_locked(head_name);
    if (!h) return false;
    const auto* cur_mode = h->current_mode();
    int32_t w = cur_mode ? cur_mode->width : 1920;
    int32_t ht = cur_mode ? cur_mode->height : 1080;
    int32_t ref = cur_mode ? cur_mode->refresh_mHz : 60000;
    return apply_configuration(head_name, w, ht, ref, h->scale, transform);
}

bool OutputManagerService::apply_configuration(const std::string& head_name,
                                               int32_t width, int32_t height, int32_t refresh_mHz,
                                               double scale,
                                               DisplayTransform transform) {
    if (!manager_ || heads_.empty()) return false;

    struct zwlr_output_configuration_v1* config =
        zwlr_output_manager_v1_create_configuration(manager_, current_serial_);
    if (!config) return false;

    zwlr_output_configuration_v1_add_listener(config, &s_config_listener, this);

    for (auto& h : heads_) {
        if (!h.enabled) {
            zwlr_output_configuration_v1_disable_head(config, h.proxy);
            continue;
        }

        struct zwlr_output_configuration_head_v1* chead =
            zwlr_output_configuration_v1_enable_head(config, h.proxy);
        if (!chead) continue;

        if (h.name == head_name) {
            // Find existing mode matching width, height, refresh_mHz
            struct zwlr_output_mode_v1* target_mode_proxy = nullptr;
            for (const auto& m : h.modes) {
                if (m.width == width && m.height == height) {
                    if (refresh_mHz <= 0 || std::abs(m.refresh_mHz - refresh_mHz) < 1000) {
                        target_mode_proxy = m.proxy;
                        break;
                    }
                }
            }

            if (target_mode_proxy) {
                zwlr_output_configuration_head_v1_set_mode(chead, target_mode_proxy);
            } else {
                zwlr_output_configuration_head_v1_set_custom_mode(chead, width, height, refresh_mHz);
            }

            zwlr_output_configuration_head_v1_set_position(chead, h.x, h.y);
            zwlr_output_configuration_head_v1_set_scale(chead, wl_fixed_from_double(scale));
            zwlr_output_configuration_head_v1_set_transform(chead, static_cast<int32_t>(transform));
        } else {
            // Preserve configuration of other heads
            if (h.current_mode_proxy) {
                zwlr_output_configuration_head_v1_set_mode(chead, h.current_mode_proxy);
            }
            zwlr_output_configuration_head_v1_set_position(chead, h.x, h.y);
            zwlr_output_configuration_head_v1_set_scale(chead, wl_fixed_from_double(h.scale));
            zwlr_output_configuration_head_v1_set_transform(chead, static_cast<int32_t>(h.transform));
        }
    }

    zwlr_output_configuration_v1_apply(config);
    wl_display_flush(display_);
    return true;
}

} // namespace settings::services

