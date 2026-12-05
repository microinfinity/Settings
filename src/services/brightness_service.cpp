#include "settings/services/brightness_service.hpp"
#include "settings/services/asgard_config_service.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <mutex>
#include <thread>

namespace settings::services {

namespace {
// Imperceptible ~30Hz pacing interval that prevents flooding DRM gamma / ControlSocket
constexpr auto kDispatchInterval = std::chrono::milliseconds(32);
} // namespace

struct BrightnessService::Impl {
    std::atomic<int> current_pct{100};
    std::atomic<bool> running{false};

    std::mutex dispatch_mutex;
    std::condition_variable dispatch_cv;
    int pending_pct{-1};
    int last_sent_pct{-1};
    std::thread worker_thread;

    mutable std::mutex cb_mutex;
    std::function<void(int)> on_changed_cb;

    void worker_loop() {
        auto last_send = std::chrono::steady_clock::now() - kDispatchInterval;

        while (true) {
            int target = -1;
            {
                std::unique_lock<std::mutex> lock(dispatch_mutex);
                dispatch_cv.wait(lock, [this]() {
                    return !running.load() || (pending_pct >= 0 && pending_pct != last_sent_pct);
                });
                if (!running.load()) break;

                auto now = std::chrono::steady_clock::now();
                auto next_allowed = last_send + kDispatchInterval;
                if (now < next_allowed) {
                    dispatch_cv.wait_until(lock, next_allowed, [this]() {
                        return !running.load();
                    });
                    if (!running.load()) break;
                }

                if (pending_pct < 0 || pending_pct == last_sent_pct) continue;
                target = pending_pct;
                last_sent_pct = target;
            }

            // Perform socket IPC entirely off the UI thread with the latest coalesced value
            (void)AsgardConfigService::instance().dispatch("brightness_set", std::to_string(target));
            last_send = std::chrono::steady_clock::now();
        }
    }
};

BrightnessService::BrightnessService()
    : impl_(std::make_unique<Impl>()) {}

BrightnessService::~BrightnessService() {
    shutdown();
}

bool BrightnessService::init() {
    AsgardConfigService::instance().init();
    if (!impl_->running.exchange(true)) {
        impl_->worker_thread = std::thread([this]() { impl_->worker_loop(); });
    }
    return true;
}

void BrightnessService::shutdown() {
    if (!impl_->running.exchange(false)) return;
    impl_->dispatch_cv.notify_all();
    if (impl_->worker_thread.joinable()) {
        impl_->worker_thread.join();
    }
}

bool BrightnessService::has_device() const {
    auto& svc = AsgardConfigService::instance();
    return svc.is_connected() || svc.exists();
}

std::string BrightnessService::device_name() const {
    return "niflheim";
}

int BrightnessService::brightness() const {
    return impl_->current_pct.load();
}

void BrightnessService::set_brightness(int percent) {
    auto& svc = AsgardConfigService::instance();
    const int min_floor = std::clamp(static_cast<int>(std::lround(svc.get().brightness.min_brightness)), 1, 50);
    const int clamped = std::clamp(percent, min_floor, 100);

    impl_->current_pct.store(clamped);

    if (!impl_->running.load()) {
        init();
    }
    {
        std::lock_guard<std::mutex> lock(impl_->dispatch_mutex);
        impl_->pending_pct = clamped;
    }
    impl_->dispatch_cv.notify_one();

    std::function<void(int)> cb;
    {
        std::lock_guard<std::mutex> lock(impl_->cb_mutex);
        cb = impl_->on_changed_cb;
    }
    if (cb) {
        cb(clamped);
    }
}

void BrightnessService::set_on_changed(std::function<void(int)> cb) {
    std::lock_guard<std::mutex> lock(impl_->cb_mutex);
    impl_->on_changed_cb = std::move(cb);
}

} // namespace settings::services
